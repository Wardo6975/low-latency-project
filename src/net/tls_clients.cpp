#include "tb/net/tls_clients.hpp"

#include <sys/socket.h>

#include <mutex>
#include <optional>

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/connect.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace tb::net {

namespace asio = boost::asio;
namespace ssl = asio::ssl;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = asio::ip::tcp;

namespace {

constexpr const char* kUserAgent = "tb-trading-bot/0.1";

ssl::context make_tls_context() {
    ssl::context ctx{ssl::context::tls_client};
    ctx.set_options(ssl::context::default_workarounds | ssl::context::no_sslv2 |
                    ssl::context::no_sslv3 | ssl::context::no_tlsv1 | ssl::context::no_tlsv1_1);
    ctx.set_default_verify_paths();
    ctx.set_verify_mode(ssl::verify_peer);
    return ctx;
}

// SNI + hostname verification on an SSL stream.
template <typename SslStream>
void prepare_tls(SslStream& s, const std::string& host) {
    if (!SSL_set_tlsext_host_name(s.native_handle(), host.c_str())) {
        throw NetError("failed to set TLS SNI host name");
    }
    s.set_verify_callback(ssl::host_name_verification(host));
}

std::string host_header(const Url& u) {
    return u.port == "443" ? u.host : u.host + ":" + u.port;
}

}  // namespace

// ============================================================== WebSocket

struct WsClient::Impl {
    using Stream = websocket::stream<ssl::stream<tcp::socket>>;

    asio::io_context ioc;
    ssl::context ctx = make_tls_context();
    std::unique_ptr<Stream> ws;
    beast::flat_buffer buffer;

    std::mutex fd_mu;  // guards fd against interrupt() racing close()
    int fd{-1};

    void set_fd(int f) {
        std::lock_guard lk(fd_mu);
        fd = f;
    }
};

WsClient::WsClient() : impl_(std::make_unique<Impl>()) {}
WsClient::~WsClient() { close(); }

void WsClient::connect(const Url& url) {
    close();
    auto& im = *impl_;
    try {
        im.ws = std::make_unique<Impl::Stream>(im.ioc, im.ctx);
        auto& sock = beast::get_lowest_layer(*im.ws);

        tcp::resolver resolver(im.ioc);
        const auto endpoints = resolver.resolve(url.host, url.port);
        asio::connect(sock, endpoints);
        im.set_fd(sock.native_handle());  // from here on, interrupt() works
        sock.set_option(tcp::no_delay(true));

        prepare_tls(im.ws->next_layer(), url.host);
        im.ws->next_layer().handshake(ssl::stream_base::client);

        im.ws->set_option(websocket::stream_base::decorator(
            [](websocket::request_type& req) { req.set(http::field::user_agent, kUserAgent); }));
        im.ws->read_message_max(64 * 1024 * 1024);
        im.ws->handshake(host_header(url), url.target);
    } catch (const std::exception& e) {
        close();
        throw NetError(std::string("websocket connect to ") + url.host + " failed: " + e.what());
    }
}

std::string_view WsClient::read() {
    auto& im = *impl_;
    if (!im.ws) throw NetError("websocket not connected");
    im.buffer.clear();
    beast::error_code ec;
    im.ws->read(im.buffer, ec);
    if (ec) throw NetError("websocket read: " + ec.message());
    const auto data = im.buffer.cdata();
    return {static_cast<const char*>(data.data()), data.size()};
}

void WsClient::close() noexcept {
    auto& im = *impl_;
    {
        std::lock_guard lk(im.fd_mu);
        im.fd = -1;
    }
    if (im.ws) {
        beast::error_code ec;
        beast::get_lowest_layer(*im.ws).shutdown(tcp::socket::shutdown_both, ec);
        beast::get_lowest_layer(*im.ws).close(ec);
        im.ws.reset();
    }
    im.buffer.clear();
}

void WsClient::interrupt() noexcept {
    std::lock_guard lk(impl_->fd_mu);
    // shutdown(2) on the raw fd is async-signal/thread safe and wakes any
    // thread blocked in recv/poll on it, without touching Asio's state.
    if (impl_->fd >= 0) ::shutdown(impl_->fd, SHUT_RDWR);
}

// ============================================================== HTTPS GET

namespace {

asio::awaitable<void> do_get(const Url& url, ssl::context& ctx, HttpResponse& out) {
    auto ex = co_await asio::this_coro::executor;

    tcp::resolver resolver(ex);
    const auto endpoints = co_await resolver.async_resolve(url.host, url.port, asio::use_awaitable);

    beast::ssl_stream<beast::tcp_stream> stream(ex, ctx);
    prepare_tls(stream, url.host);
    co_await beast::get_lowest_layer(stream).async_connect(endpoints, asio::use_awaitable);
    beast::get_lowest_layer(stream).socket().set_option(tcp::no_delay(true));
    co_await stream.async_handshake(ssl::stream_base::client, asio::use_awaitable);

    http::request<http::empty_body> req{http::verb::get, url.target, 11};
    req.set(http::field::host, host_header(url));
    req.set(http::field::user_agent, kUserAgent);
    req.set(http::field::accept, "application/json");
    co_await http::async_write(stream, req, asio::use_awaitable);

    beast::flat_buffer buf;
    http::response_parser<http::string_body> parser;
    parser.body_limit(64 * 1024 * 1024);
    co_await http::async_read(stream, buf, parser, asio::use_awaitable);

    auto res = parser.release();
    out.status = static_cast<int>(res.result_int());
    out.body = std::move(res.body());

    beast::error_code ec;
    beast::get_lowest_layer(stream).socket().shutdown(tcp::socket::shutdown_both, ec);
}

}  // namespace

HttpResponse https_get(const Url& url, std::chrono::milliseconds timeout) {
    asio::io_context ioc;
    ssl::context ctx = make_tls_context();
    HttpResponse out;
    std::exception_ptr err;
    bool done = false;

    asio::co_spawn(ioc, do_get(url, ctx, out), [&](std::exception_ptr e) {
        err = e;
        done = true;
    });
    ioc.run_for(timeout);

    if (!done) throw NetError("HTTPS GET " + url.host + url.target + " timed out");
    if (err) {
        try {
            std::rethrow_exception(err);
        } catch (const std::exception& e) {
            throw NetError("HTTPS GET " + url.host + " failed: " + e.what());
        }
    }
    return out;
}

}  // namespace tb::net
