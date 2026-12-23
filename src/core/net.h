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

    virtual bool sendBinary(const std::string&) { return false; }

    /// waits up to timeoutMs for one message; Closed also fills closeCode (1006 = dropped)
    virtual Result recv(std::string& msg, int timeoutMs, int& closeCode) = 0;
    virtual void close(int code) = 0;

    /// was the message recv() just handed out a binary one?
    virtual bool binary() const { return false; }
};

/// datagrams to and from one address (sound in voice channels)
class UdpSocket {
public:
    virtual ~UdpSocket() {}

    virtual bool send(const std::string& packet) = 0;
    // false = nothing came in time
    virtual bool recv(std::string& packet, int timeoutMs) = 0;
};

/// an answer that is read piece by piece because it never ends (internet radio)
class HttpStream {
public:
    virtual ~HttpStream() {}

    HttpResponse head;
    // waits for more; 0 = over
    virtual size_t read(char* out, size_t max) = 0;
    // from another thread: makes a waiting read() return 0
    virtual void cancel() = 0;
};

class Net {
public:
    virtual ~Net() {}

    virtual HttpResponse http(const HttpRequest& req) = 0;
    /// wss://... ; returns null and fills err when it cannot connect
    virtual std::unique_ptr<WebSocket> openSocket(const std::string& url, std::string& err) = 0;

    virtual std::unique_ptr<UdpSocket> openUdp(const std::string& host, int port, std::string& err) {
        (void)host, (void)port;
        err = "Voice is not available here.";
        return nullptr;
    }

    virtual std::unique_ptr<HttpStream> openStream(const std::string& url, const Headers& headers,
                                                   std::string& err) {
        (void)url, (void)headers;
        err = "Radio is not available here.";
        return nullptr;
    }
};

}  // namespace vg
