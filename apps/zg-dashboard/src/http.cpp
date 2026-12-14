// ---------------------------------------------------------------------------
// http.cpp -- see http.hpp for the security posture.
// ---------------------------------------------------------------------------
#include "http.hpp"

#include "json.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

#ifdef _WIN32
#  include <winsock2.h>
#  include <ws2tcpip.h>
using socket_t = SOCKET;
#  define ZG_CLOSE_SOCKET closesocket
#else
#  include <arpa/inet.h>
#  include <netinet/in.h>
#  include <sys/select.h>
#  include <sys/socket.h>
#  include <unistd.h>
using socket_t = int;
#  define ZG_CLOSE_SOCKET ::close
#endif

namespace zg::dashboard {

namespace {

#ifdef _WIN32
/// Winsock must be initialised once per process.
struct WinsockSession {
    WinsockSession() { WSADATA data; WSAStartup(MAKEWORD(2, 2), &data); }
    ~WinsockSession() { WSACleanup(); }
};
void ensure_sockets() { static WinsockSession session; }
#else
void ensure_sockets() {}
#endif

constexpr int kSocketTimeoutMs = 5000;

void set_timeouts(socket_t s) {
#ifdef _WIN32
    const DWORD ms = kSocketTimeoutMs;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&ms), sizeof(ms));
#else
    timeval tv{kSocketTimeoutMs / 1000, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
}

bool send_all(socket_t s, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
        const auto n = ::send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
        if (n <= 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/// Decode %XX and '+' in a query component.  nullopt on a bad escape.
std::optional<std::string> url_decode(const std::string& in) {
    std::string out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '+') {
            out += ' ';
        } else if (in[i] == '%') {
            if (i + 2 >= in.size()) return std::nullopt;
            const int hi = hex_value(in[i + 1]);
            const int lo = hex_value(in[i + 2]);
            if (hi < 0 || lo < 0) return std::nullopt;
            out += static_cast<char>(hi * 16 + lo);
            i += 2;
        } else {
            out += in[i];
        }
    }
    return out;
}

const char* status_text(int status) {
    switch (status) {
        case 200: return "OK";
        case 301: return "Moved Permanently";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        default:  return "Internal Server Error";
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------

std::optional<HttpRequest> parse_request(const std::string& raw) {
    const auto header_end = raw.find("\r\n\r\n");
    if (header_end == std::string::npos) return std::nullopt;

    HttpRequest req;
    const auto line_end = raw.find("\r\n");
    const std::string request_line = raw.substr(0, line_end);

    // "METHOD SP target SP HTTP/1.x"
    const auto sp1 = request_line.find(' ');
    const auto sp2 = request_line.rfind(' ');
    if (sp1 == std::string::npos || sp2 == sp1) return std::nullopt;
    req.method = request_line.substr(0, sp1);
    const std::string target  = request_line.substr(sp1 + 1, sp2 - sp1 - 1);
    const std::string version = request_line.substr(sp2 + 1);
    if (version.rfind("HTTP/1.", 0) != 0 || target.empty() || target[0] != '/') return std::nullopt;

    const auto qmark = target.find('?');
    const auto path  = url_decode(target.substr(0, qmark));
    if (!path) return std::nullopt;
    req.path = *path;

    if (qmark != std::string::npos) {
        std::size_t pos = qmark + 1;
        while (pos <= target.size()) {
            auto amp = target.find('&', pos);
            if (amp == std::string::npos) amp = target.size();
            const std::string pair = target.substr(pos, amp - pos);
            if (!pair.empty()) {
                const auto eq    = pair.find('=');
                const auto key   = url_decode(pair.substr(0, eq));
                const auto value = url_decode(eq == std::string::npos ? "" : pair.substr(eq + 1));
                if (!key || !value) return std::nullopt;
                req.query[*key] = *value;
            }
            pos = amp + 1;
        }
    }

    std::size_t pos = line_end + 2;
    while (pos < header_end) {
        const auto next  = raw.find("\r\n", pos);
        const std::string line = raw.substr(pos, next - pos);
        const auto colon = line.find(':');
        if (colon == std::string::npos) return std::nullopt;
        std::string name = line.substr(0, colon);
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::string value = line.substr(colon + 1);
        value.erase(0, value.find_first_not_of(' '));
        req.headers[name] = value;
        pos = next + 2;
    }
    return req;
}

std::string serialize_response(const HttpResponse& r) {
    std::string out = "HTTP/1.1 " + std::to_string(r.status) + " " + status_text(r.status) + "\r\n";
    out += "Content-Type: " + r.content_type + "\r\n";
    out += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    out += "Connection: close\r\n";
    out += "Cache-Control: no-store\r\n";
    out += "X-Content-Type-Options: nosniff\r\n";
    out += "X-Frame-Options: DENY\r\n";
    out += "Content-Security-Policy: default-src 'self'; style-src 'self'; script-src 'self'\r\n";
    for (const auto& [name, value] : r.extra_headers) out += name + ": " + value + "\r\n";
    out += "\r\n";
    out += r.body;
    return out;
}

HttpResponse error_response(int status, const std::string& message) {
    return HttpResponse{status, "application/json", JsonObject().add("error", message).str(), {}};
}

// ---------------------------------------------------------------------------
// Server
// ---------------------------------------------------------------------------

bool HttpServer::listen(uint16_t port, std::string* error) {
    ensure_sockets();
    const socket_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == static_cast<socket_t>(-1)) {
        if (error) *error = "socket() failed";
        return false;
    }
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1 only, by design
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        ::listen(s, 8) != 0) {
        ZG_CLOSE_SOCKET(s);
        if (error) *error = "cannot listen on 127.0.0.1:" + std::to_string(port) + " (port in use?)";
        return false;
    }
    socklen_t len = sizeof(addr);
    getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len);
    port_          = ntohs(addr.sin_port);
    listen_socket_ = static_cast<std::intptr_t>(s);
    return true;
}

HttpServer::~HttpServer() {
    if (listen_socket_ != -1) ZG_CLOSE_SOCKET(static_cast<socket_t>(listen_socket_));
}

void HttpServer::serve(const Handler& handler, const std::atomic<bool>& stop) {
    // Browsers open idle "pre-connect" sockets.  Reading each connection on
    // its own thread stops one silent socket from blocking the page's real
    // requests.  The handler itself still runs one request at a time (the
    // mutex), so the application needs no locking of its own.
    constexpr int kMaxConnections = 16;
    std::atomic<int> active{0};
    std::mutex       handler_mutex;
    const Handler    serialized = [&](const HttpRequest& r) {
        const std::lock_guard<std::mutex> lock(handler_mutex);
        return handler(r);
    };

    const auto ls = static_cast<socket_t>(listen_socket_);
    while (!stop.load()) {
        // Wake up every 200 ms so `stop` is honoured promptly.
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(ls, &readable);
        timeval tv{0, 200'000};
        if (select(static_cast<int>(ls) + 1, &readable, nullptr, nullptr, &tv) <= 0) continue;

        const socket_t client = ::accept(ls, nullptr, nullptr);
        if (client == static_cast<socket_t>(-1)) continue;
        if (active.load() >= kMaxConnections) {   // bounded: refuse rather than queue forever
            ZG_CLOSE_SOCKET(client);
            continue;
        }
        ++active;
        std::thread([this, client, &serialized, &active] {
            handle_connection(static_cast<std::intptr_t>(client), serialized);
            ZG_CLOSE_SOCKET(client);
            --active;
        }).detach();
    }
    // Let in-flight connections finish (each is bounded by the socket timeout).
    while (active.load() > 0) std::this_thread::sleep_for(std::chrono::milliseconds(20));
}

void HttpServer::handle_connection(std::intptr_t client_handle, const Handler& handler) const {
    const auto client = static_cast<socket_t>(client_handle);
    set_timeouts(client);

    // Read until the end of the headers, refusing anything oversized.
    std::string raw;
    char buf[2048];
    while (raw.find("\r\n\r\n") == std::string::npos) {
        const auto n = ::recv(client, buf, sizeof(buf), 0);
        if (n <= 0) return;   // closed or timed out
        raw.append(buf, static_cast<std::size_t>(n));
        if (raw.size() > kMaxRequestBytes) {
            send_all(client, serialize_response(error_response(413, "request too large")));
            return;
        }
    }

    const auto request = parse_request(raw);
    if (!request) {
        std::fprintf(stderr, "refused: malformed request\n");
        send_all(client, serialize_response(error_response(400, "malformed request")));
        return;
    }

    // Host check: only our own origin (defeats DNS rebinding).
    const auto host = request->headers.find("host");
    const std::string port_suffix = ":" + std::to_string(port_);
    const bool host_ok = host != request->headers.end() &&
                         (host->second == "127.0.0.1" + port_suffix ||
                          host->second == "localhost" + port_suffix);
    if (!host_ok) {
        std::fprintf(stderr, "refused: Host header %s\n", host == request->headers.end() ? "(none)" : host->second.c_str());
        send_all(client, serialize_response(error_response(403, "unexpected Host header")));
        return;
    }

    send_all(client, serialize_response(handler(*request)));
}

std::string http_roundtrip(uint16_t port, const std::string& raw_request) {
    ensure_sockets();
    const socket_t s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == static_cast<socket_t>(-1)) return {};
    set_timeouts(s);
    sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    std::string response;
    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 &&
        send_all(s, raw_request)) {
        char buf[4096];
        for (;;) {
            const auto n = ::recv(s, buf, sizeof(buf), 0);
            if (n <= 0) break;
            response.append(buf, static_cast<std::size_t>(n));
        }
    }
    ZG_CLOSE_SOCKET(s);
    return response;
}

}  // namespace zg::dashboard
