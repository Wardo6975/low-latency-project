#pragma once
// Minimal URL splitter for the wss:// and https:// endpoints we connect to.

#include <optional>
#include <string>
#include <string_view>

namespace tb::net {

struct Url {
    std::string scheme;  // "wss" or "https"
    std::string host;
    std::string port;    // defaults to "443"
    std::string target;  // path + query, at least "/"
};

// Accepts only wss:// and https:// (we never talk to an exchange unencrypted).
[[nodiscard]] std::optional<Url> parse_url(std::string_view s);

}  // namespace tb::net
