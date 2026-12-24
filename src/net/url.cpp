#include "tb/net/url.hpp"

#include <algorithm>

namespace tb::net {

std::optional<Url> parse_url(std::string_view s) {
    Url u;
    const auto sep = s.find("://");
    if (sep == std::string_view::npos) return std::nullopt;
    u.scheme = std::string(s.substr(0, sep));
    if (u.scheme != "wss" && u.scheme != "https") return std::nullopt;
    s.remove_prefix(sep + 3);

    const auto slash = s.find_first_of("/?");
    const std::string_view authority = s.substr(0, slash);
    u.target = slash == std::string_view::npos ? "/" : std::string(s.substr(slash));
    if (!u.target.empty() && u.target.front() == '?') u.target.insert(0, "/");

    if (authority.empty()) return std::nullopt;
    const auto colon = authority.rfind(':');
    if (colon != std::string_view::npos) {
        u.host = std::string(authority.substr(0, colon));
        u.port = std::string(authority.substr(colon + 1));
        if (u.port.empty() || !std::all_of(u.port.begin(), u.port.end(),
                                           [](char c) { return c >= '0' && c <= '9'; })) {
            return std::nullopt;
        }
    } else {
        u.host = std::string(authority);
        u.port = "443";
    }
    if (u.host.empty()) return std::nullopt;
    return u;
}

}  // namespace tb::net
