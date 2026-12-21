// net.h - the network, as an interface. Windows uses WinHTTP; the tests use an in-process fake Discord.
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vg {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct HttpRequest {
    std::string method = "GET", url, body;
    Headers headers;
    int timeoutMs = 30000;
};

struct HttpResponse {
    // 0 = no answer at all (see error)
    int status = 0;
    Headers headers;
    std::string body, error;
    std::string header(const std::string& lowerName) const;
};

class WebSocket {
public:
    enum Result { Message, Timeout, Closed };

    virtual ~WebSocket() {}

    virtual bool send(const std::string& text) = 0;
    /// waits up to timeoutMs for one message; Closed also fills closeCode (1006 = dropped)
    virtual Result recv(std::string& msg, int timeoutMs, int& closeCode) = 0;
    virtual void close(int code) = 0;
};

class Net {
public:
    virtual ~Net() {}

    virtual HttpResponse http(const HttpRequest& req) = 0;
    /// wss://... ; returns null and fills err when it cannot connect
    virtual std::unique_ptr<WebSocket> openSocket(const std::string& url, std::string& err) = 0;
};

// namespace vg
}  // namespace vg
