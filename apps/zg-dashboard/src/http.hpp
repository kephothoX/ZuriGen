#pragma once
// ---------------------------------------------------------------------------
// http.hpp -- the smallest HTTP/1.1 server the dashboard needs.
//
// Security posture (local developer tool):
//   * binds 127.0.0.1 only -- never reachable from the network
//   * Host header must be 127.0.0.1:<port> or localhost:<port>
//     (blocks DNS-rebinding pages from talking to it)
//   * requests are size-bounded and time-limited; one request per connection
//   * mutating endpoints are POST + a custom header, which a foreign web page
//     cannot send without a CORS preflight this server never approves
// ---------------------------------------------------------------------------

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace zg::dashboard {

inline constexpr std::size_t kMaxRequestBytes = std::size_t{16} * 1024;

struct HttpRequest {
    std::string method;                          ///< "GET", "POST", ...
    std::string path;                            ///< "/api/state" (no query)
    std::map<std::string, std::string> query;    ///< decoded query parameters
    std::map<std::string, std::string> headers;  ///< lower-case names
};

struct HttpResponse {
    int         status{200};
    std::string content_type{"application/json"};
    std::string body;
    std::vector<std::pair<std::string, std::string>> extra_headers;
};

/// Parse the request line and headers.  nullopt = malformed.
[[nodiscard]] std::optional<HttpRequest> parse_request(const std::string& raw);

/// Status line + security headers + body, ready to send.
[[nodiscard]] std::string serialize_response(const HttpResponse& response);

/// JSON error body {"error": "..."} with the given status.
[[nodiscard]] HttpResponse error_response(int status, const std::string& message);

using Handler = std::function<HttpResponse(const HttpRequest&)>;

class HttpServer {
public:
    /// Bind 127.0.0.1:port (port 0 = let the OS choose).  Returns false on failure.
    [[nodiscard]] bool listen(uint16_t port, std::string* error = nullptr);
    [[nodiscard]] uint16_t port() const { return port_; }

    /// Accept and answer requests until `stop` becomes true.
    void serve(const Handler& handler, const std::atomic<bool>& stop);

    ~HttpServer();

private:
    void handle_connection(std::intptr_t client, const Handler& handler) const;

    std::intptr_t listen_socket_{-1};
    uint16_t      port_{0};
};

/// Minimal blocking client used by the built-in self-test.
/// Returns the raw response (status line, headers, body) or "" on failure.
[[nodiscard]] std::string http_roundtrip(uint16_t port, const std::string& raw_request);

}  // namespace zg::dashboard
