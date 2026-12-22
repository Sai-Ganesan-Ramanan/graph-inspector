#pragma once

#include <functional>
#include <string>

namespace gi {

struct Request {
    std::string method;
    std::string path;  ///< without the query string
    std::string body;
};

struct Response {
    int status = 200;
    std::string type = "application/json; charset=utf-8";
    std::string body;
};

using Handler = std::function<Response(const Request&)>;

/// Serves HTTP on 127.0.0.1 only and blocks until the process ends. Tries
/// `port` and the next 19; `ready` receives the port that was free.
/// Throws std::runtime_error if none is available.
void serve(int port, const Handler& handler, const std::function<void(int)>& ready);

}  // namespace gi
