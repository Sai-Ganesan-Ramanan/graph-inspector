#include "server.hpp"

#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace gi {
namespace {

#ifdef _WIN32
using Socket = SOCKET;
constexpr Socket no_socket = INVALID_SOCKET;
void close_socket(Socket s) { closesocket(s); }
#else
using Socket = int;
constexpr Socket no_socket = -1;
void close_socket(Socket s) { ::close(s); }
#endif

constexpr std::size_t max_head = 16 * 1024;
constexpr std::size_t max_body = 4 * 1024 * 1024;
constexpr int max_connections = 32;

void set_timeout(Socket s) {
#ifdef _WIN32
    const DWORD wait = 10'000;
#else
    const timeval wait{10, 0};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof wait);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&wait), sizeof wait);
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

/// Value of a header, matched without regard to case.
std::optional<std::string_view> header(std::string_view head, std::string_view name) {
    while (!head.empty()) {
        const std::size_t end = head.find("\r\n");
        const std::string_view line = head.substr(0, end);
        head = end == std::string_view::npos ? std::string_view{} : head.substr(end + 2);
        const std::size_t colon = line.find(':');
        if (colon != std::string_view::npos && lower(line.substr(0, colon)) == name) {
            return trim(line.substr(colon + 1));
        }
    }
    return std::nullopt;
}

const char* reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 400: return "Bad Request";
        case 403: return "Forbidden";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Content Too Large";
        default: return "Internal Server Error";
    }
}

void send_response(Socket s, const Response& response) {
    std::string out = "HTTP/1.1 " + std::to_string(response.status) + ' ' + reason(response.status) +
                      "\r\nContent-Type: " + response.type +
                      "\r\nContent-Length: " + std::to_string(response.body.size()) +
                      "\r\nConnection: close"
                      "\r\nCache-Control: no-store"
                      "\r\nX-Content-Type-Options: nosniff"
                      "\r\nContent-Security-Policy: default-src 'self'; style-src 'self' 'unsafe-inline'; "
                      "img-src 'self' data: blob:; frame-ancestors 'none'"
                      "\r\n\r\n" + response.body;
#ifdef _WIN32
    constexpr int flags = 0;
#else
    constexpr int flags = MSG_NOSIGNAL;
#endif
    std::size_t sent = 0;
    while (sent < out.size()) {
        const auto chunk = static_cast<int>(std::min<std::size_t>(out.size() - sent, 1 << 20));
        const auto n = send(s, out.data() + sent, chunk, flags);
        if (n <= 0) return;
        sent += static_cast<std::size_t>(n);
    }
}

Response text_error(int status, std::string message) {
    return {status, "text/plain; charset=utf-8", std::move(message)};
}

/// Reads one request and answers it; returns nothing if the peer went away.
std::optional<Response> respond(Socket s, int port, const Handler& handler) {
    std::string data;
    char buffer[16 * 1024];
    std::size_t head_end;
    while ((head_end = data.find("\r\n\r\n")) == std::string::npos) {
        if (data.size() > max_head) return text_error(400, "Request header too large");
        const auto n = recv(s, buffer, sizeof buffer, 0);
        if (n <= 0) return std::nullopt;
        data.append(buffer, static_cast<std::size_t>(n));
    }
    const std::string head = data.substr(0, head_end);
    const std::size_t line_end = std::min(head.find("\r\n"), head.size());
    const std::string_view line = std::string_view(head).substr(0, line_end);
    const std::string_view headers = std::string_view(head).substr(std::min(line_end + 2, head.size()));

    const std::size_t a = line.find(' ');
    const std::size_t b = line.find(' ', a == std::string_view::npos ? a : a + 1);
    if (a == std::string_view::npos || b == std::string_view::npos) return text_error(400, "Bad request");

    // Reject foreign Host names so a website cannot reach this server by
    // pointing its own domain at 127.0.0.1 (DNS rebinding).
    const std::string host = lower(header(headers, "host").value_or(""));
    const std::string suffix = ':' + std::to_string(port);
    if (host != "127.0.0.1" + suffix && host != "localhost" + suffix) {
        return text_error(403, "Unexpected Host header");
    }

    std::size_t length = 0;
    if (const auto value = header(headers, "content-length")) {
        const auto [end, ec] = std::from_chars(value->data(), value->data() + value->size(), length);
        if (ec != std::errc{} || end != value->data() + value->size()) return text_error(400, "Bad Content-Length");
    }
    if (length > max_body) return text_error(413, "Request body too large");

    Request request;
    request.method = line.substr(0, a);
    const std::string_view target = line.substr(a + 1, b - a - 1);
    request.path = target.substr(0, target.find('?'));
    request.body = data.substr(head_end + 4);
    while (request.body.size() < length) {
        const auto n = recv(s, buffer, sizeof buffer, 0);
        if (n <= 0) return std::nullopt;
        request.body.append(buffer, static_cast<std::size_t>(n));
    }
    request.body.resize(length);
    try {
        return handler(request);
    } catch (const std::exception&) {
        return text_error(500, "Internal error");
    }
}

Socket listen_on(int port) {
    const Socket s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == no_socket) return no_socket;
    const int on = 1;
#ifdef _WIN32
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on), sizeof on);
#else
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<unsigned short>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, reinterpret_cast<const sockaddr*>(&address), sizeof address) != 0 || listen(s, 16) != 0) {
        close_socket(s);
        return no_socket;
    }
    return s;
}

}  // namespace

void serve(int port, const Handler& handler, const std::function<void(int)>& ready) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw std::runtime_error("could not start networking");
#endif
    const int first = port;
    Socket listener = no_socket;
    for (; port < first + 20 && port <= 65535; ++port) {
        listener = listen_on(port);
        if (listener != no_socket) break;
    }
    if (listener == no_socket) {
        throw std::runtime_error("no free port between " + std::to_string(first) + " and " +
                                 std::to_string(first + 19));
    }
    ready(port);

    static std::atomic<int> active{0};
    for (;;) {
        const Socket client = accept(listener, nullptr, nullptr);
        if (client == no_socket) continue;
        if (active.load() >= max_connections) {
            close_socket(client);
            continue;
        }
        ++active;
        std::thread([client, port, handler] {
            set_timeout(client);
            if (const auto response = respond(client, port, handler)) send_response(client, *response);
#ifdef _WIN32
            shutdown(client, SD_SEND);
#else
            shutdown(client, SHUT_WR);
#endif
            close_socket(client);
            --active;
        }).detach();
    }
}

}  // namespace gi
