// win_net.cpp - the real network on Windows. Web requests, radio and the Discord connections go through
// WinHTTP, so the PC's proxy settings and certificate store are used automatically. The sound of a voice
// channel is sent with plain UDP. Nothing else in Vanguard talks to the network.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "win_net.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "winrules.h"
#include "winstr.h"
#include "../core/util.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "ws2_32.lib")

namespace vg {
namespace {

using winplat::toWide;

// nothing Vanguard downloads is anywhere near this
constexpr size_t kMaxBody = 256u * 1024u * 1024u;

std::string describeError(DWORD e) {
    switch (e) {
        case ERROR_WINHTTP_TIMEOUT:
            return "The connection timed out. Check your internet connection and try again.";
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
            return "Could not find the server. Check your internet connection.";
        case ERROR_WINHTTP_CANNOT_CONNECT:
            return "Could not connect to the server. Check your internet connection (or a firewall or proxy).";
        case ERROR_WINHTTP_CONNECTION_ERROR:
            return "The connection was lost. Check your internet connection and try again.";
        case ERROR_WINHTTP_SECURE_FAILURE:
            return "The secure connection failed. Check that this computer's date and time are right.";
        case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED:
            return "The server asked for a certificate that this computer does not have.";
        case ERROR_WINHTTP_INVALID_URL:
            return "That web address is not valid.";
        case ERROR_WINHTTP_UNRECOGNIZED_SCHEME:
            return "That web address is not valid.";
        case ERROR_WINHTTP_OPERATION_CANCELLED:
            return "The connection was cancelled.";
        case ERROR_WINHTTP_AUTODETECTION_FAILED:
            return "Could not work out this computer's proxy settings.";
        default:
            break;
    }
    return "The network request failed (Windows error " + std::to_string((unsigned long)e) + ").";
}

/// closes a WinHTTP handle exactly once, from any thread
struct Handle {
    HINTERNET h = nullptr;
    std::mutex m;
    bool closed = false;

    explicit Handle(HINTERNET x = nullptr) : h(x) {}

    ~Handle() { close(); }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    void close() {
        std::lock_guard<std::mutex> l(m);
        if (!closed && h) {
            WinHttpCloseHandle(h);
        }
        closed = true;
    }
};

HttpResponse failure(const std::string& what) {
    HttpResponse r;
    r.status = 0;
    r.error = what;
    return r;
}

std::string queryString(HINTERNET rq, DWORD what) {
    DWORD bytes = 0;
    WinHttpQueryHeaders(rq, what, WINHTTP_HEADER_NAME_BY_INDEX, WINHTTP_NO_OUTPUT_BUFFER, &bytes,
                        WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || bytes == 0)
        return "";
    std::vector<wchar_t> buf(bytes / sizeof(wchar_t) + 2, 0);
    if (!WinHttpQueryHeaders(rq, what, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &bytes,
                             WINHTTP_NO_HEADER_INDEX))
        return "";
    return winplat::toUtf8(std::wstring(buf.data(), bytes / sizeof(wchar_t)));
}

Headers parseRawHeaders(const std::string& raw) {
    Headers out;
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t eol = raw.find("\r\n", pos);
        std::string line = raw.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
        pos = eol == std::string::npos ? raw.size() : eol + 2;
        size_t colon = line.find(':');
        // the status line and blanks
        if (colon == std::string::npos || colon == 0)
            continue;
        out.push_back({trim(line.substr(0, colon)), trim(line.substr(colon + 1))});
    }
    return out;
}

class WinSocket : public WebSocket {
public:
    WinSocket(HINTERNET con, HINTERNET ws) : con_(con), ws_(ws) {
        reader_ = std::thread([this] { readLoop(); });
    }

    ~WinSocket() override { shutdown(1000); }

    bool send(const std::string& text) override {
        return sendAs(WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE, text);
    }

    bool sendBinary(const std::string& data) override {
        return sendAs(WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE, data);
    }

    bool binary() const override { return lastBinary_; }

    Result recv(std::string& msg, int timeoutMs, int& closeCode) override {
        std::unique_lock<std::mutex> l(mu_);
        cv_.wait_for(l, std::chrono::milliseconds(std::max(0, timeoutMs)),
                     [this] { return !queue_.empty() || closed_; });
        if (!queue_.empty()) {
            msg = std::move(queue_.front().first);
            lastBinary_ = queue_.front().second;
            queue_.pop_front();
            return Message;
        }
        if (closed_) {
            closeCode = code_;
            return Closed;
        }
        return Timeout;
    }

    void close(int code) override { shutdown(code); }

private:
    bool sendAs(WINHTTP_WEB_SOCKET_BUFFER_TYPE type, const std::string& data) {
        std::lock_guard<std::mutex> l(sendMu_);
        if (stopped_.load() || sentClose_ || data.size() > 0xFFFFFFF0u)
            return false;
        return WinHttpWebSocketSend(ws_.h, type, (PVOID)data.data(), (DWORD)data.size()) == ERROR_SUCCESS;
    }

    void finish(int code) {
        {
            std::lock_guard<std::mutex> l(mu_);
            if (!closed_) {
                closed_ = true;
                code_ = code;
            }
        }
        cv_.notify_all();
    }

    void readLoop() {
        std::vector<char> buf(16384);
        std::string acc;
        int timeouts = 0;
        while (!stopped_.load()) {
            DWORD got = 0;
            WINHTTP_WEB_SOCKET_BUFFER_TYPE type = WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE;
            DWORD e = WinHttpWebSocketReceive(ws_.h, buf.data(), (DWORD)buf.size(), &got, &type);
            // a quiet line is not a dead one
            if (e == ERROR_WINHTTP_TIMEOUT && timeouts++ < 3)
                continue;
            if (e != ERROR_SUCCESS) {
                finish(1006);
                return;
            }
            timeouts = 0;
            if (type == WINHTTP_WEB_SOCKET_CLOSE_BUFFER_TYPE) {
                USHORT status = 0;
                DWORD n = 0;
                char reason[128];
                if (WinHttpWebSocketQueryCloseStatus(ws_.h, &status, reason, (DWORD)sizeof reason, &n) !=
                    ERROR_SUCCESS)
                    status = 0;
                finish(status ? (int)status : 1005);
                return;
            }
            acc.append(buf.data(), (size_t)got);
            if (acc.size() > kMaxBody) {
                finish(1009);
                return;
            }
            if (type == WINHTTP_WEB_SOCKET_UTF8_MESSAGE_BUFFER_TYPE ||
                type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE) {
                {
                    std::lock_guard<std::mutex> l(mu_);
                    queue_.emplace_back(std::move(acc),
                                        type == WINHTTP_WEB_SOCKET_BINARY_MESSAGE_BUFFER_TYPE);
                }
                acc.clear();
                cv_.notify_all();
            }
        }
    }

    // send the close frame, give the server a moment to answer, then cut the line and stop the reader
    void shutdown(int code) {
        std::lock_guard<std::mutex> once(shutdownMu_);
        if (stopped_.load())
            return;
        {
            std::lock_guard<std::mutex> l(sendMu_);
            if (!sentClose_) {
                sentClose_ = true;
                // WinHTTP accepts only these
                USHORT c = (code == 1000 || (code >= 3000 && code <= 4999)) ? (USHORT)code : (USHORT)4000;
                WinHttpWebSocketShutdown(ws_.h, c, nullptr, 0);
            }
        }
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait_for(l, std::chrono::milliseconds(1500), [this] { return closed_; });
        }
        stopped_.store(true);
        // wakes a read that is still waiting
        ws_.close();
        if (reader_.joinable())
            reader_.join();
        con_.close();
        finish(1000);
    }

    Handle con_, ws_;
    std::thread reader_;
    std::mutex mu_, sendMu_, shutdownMu_;
    std::condition_variable cv_;
    // message, was it binary
    std::deque<std::pair<std::string, bool>> queue_;
    bool closed_ = false, sentClose_ = false, lastBinary_ = false;
    int code_ = 1006;
    std::atomic<bool> stopped_{false};
};

class WinUdp : public UdpSocket {
public:
    explicit WinUdp(SOCKET s) : s_(s) {}

    ~WinUdp() override { closesocket(s_); }

    bool send(const std::string& packet) override {
        return ::send(s_, packet.data(), (int)packet.size(), 0) == (int)packet.size();
    }

    bool recv(std::string& packet, int timeoutMs) override {
        WSAPOLLFD p = {s_, POLLRDNORM, 0};
        if (WSAPoll(&p, 1, std::max(0, timeoutMs)) <= 0)
            return false;
        char buf[2048];
        int n = ::recv(s_, buf, (int)sizeof buf, 0);
        if (n <= 0)
            return false;
        packet.assign(buf, (size_t)n);
        return true;
    }

private:
    SOCKET s_;
};

class WinStream : public HttpStream {
public:
    WinStream(HINTERNET con, HINTERNET rq) : con_(con), rq_(rq) {}

    size_t read(char* out, size_t max) override {
        // cancel() closes the handle, and that ends a read that is still waiting
        DWORD got = 0;
        if (cancelled_ || !WinHttpReadData(rq_.h, out, (DWORD)std::min<size_t>(max, 65536), &got))
            return 0;
        return got;
    }

    void cancel() override {
        cancelled_ = true;
        rq_.close();
    }

private:
    Handle con_, rq_;
    std::atomic<bool> cancelled_{false};
};

class WinNet : public Net {
public:
    WinNet() {
        HINTERNET s = WinHttpOpen(L"Vanguard/11", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                  WINHTTP_NO_PROXY_BYPASS, 0);
        if (!s)
            s = WinHttpOpen(L"Vanguard/11", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
        session_.h = s;
        WSADATA wsa;
        winsock_ = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }

    ~WinNet() override {
        if (winsock_)
            WSACleanup();
    }

    HttpResponse http(const HttpRequest& req) override {
        if (!session_.h)
            return failure("Windows networking could not start.");
        std::string method = req.method.empty() ? "GET" : req.method;
        for (char& c : method)
            c = (char)toupper((unsigned char)c);
        std::string url = req.url, body = req.body;
        Headers headers = req.headers;
        for (int hop = 0; hop < 10; hop++) {
            winrules::ParsedUrl u = winrules::parseUrl(url);
            if (!u.ok || (u.scheme != "http" && u.scheme != "https"))
                return failure("That web address is not valid.");
            HttpResponse r = once(method, u, headers, body, req.timeoutMs);
            bool redirect =
                r.status == 301 || r.status == 302 || r.status == 303 || r.status == 307 || r.status == 308;
            if (!redirect)
                return r;
            std::string next = winrules::resolveLocation(url, r.header("location"));
            // nowhere to go: hand back the redirect itself
            if (next.empty())
                return r;
            winrules::ParsedUrl n = winrules::parseUrl(next);
            if (u.scheme == "https" && n.scheme == "http")
                return failure(
                    "A secure address tried to send the request to an insecure one, so it was stopped.");
            std::string newMethod = winrules::redirectMethod(r.status, method);
            if (newMethod != method) {
                body.clear();
                headers.erase(std::remove_if(headers.begin(), headers.end(),
                                             [](const std::pair<std::string, std::string>& h) {
                                                 std::string k = lower(h.first);
                                                 return k == "content-type" || k == "content-length";
                                             }),
                              headers.end());
            }
            // the token belongs to the first server only
            if (n.origin() != u.origin())
                headers.erase(std::remove_if(headers.begin(), headers.end(),
                                             [](const std::pair<std::string, std::string>& h) {
                                                 std::string k = lower(h.first);
                                                 return k == "authorization" || k == "cookie";
                                             }),
                              headers.end());
            method = newMethod;
            url = next;
        }
        return failure("The server sent too many redirects.");
    }

    std::unique_ptr<WebSocket> openSocket(const std::string& url, std::string& err) override {
        if (!session_.h) {
            err = "Windows networking could not start.";
            return nullptr;
        }
        winrules::ParsedUrl u = winrules::parseUrl(url);
        if (!u.ok || (u.scheme != "wss" && u.scheme != "ws")) {
            err = "That web address is not valid.";
            return nullptr;
        }
        Handle con(WinHttpConnect(session_.h, toWide(u.host).c_str(), (INTERNET_PORT)u.port, 0));
        if (!con.h) {
            err = describeError(GetLastError());
            return nullptr;
        }
        Handle rq(WinHttpOpenRequest(con.h, L"GET", toWide(u.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, u.secure() ? WINHTTP_FLAG_SECURE : 0));
        if (!rq.h) {
            err = describeError(GetLastError());
            return nullptr;
        }
        // an open WebSocket may be quiet for a long time: no receive time limit (a watchdog below covers the
        // handshake itself)
        WinHttpSetTimeouts(rq.h, 15000, 15000, 15000, 0);
        if (!WinHttpSetOption(rq.h, WINHTTP_OPTION_UPGRADE_TO_WEB_SOCKET, nullptr, 0)) {
            err = describeError(GetLastError());
            return nullptr;
        }

        std::mutex wm;
        std::condition_variable wcv;
        bool finished = false;
        std::thread watchdog([&] {
            std::unique_lock<std::mutex> l(wm);
            // a handshake that never answers is cut
            if (!wcv.wait_for(l, std::chrono::seconds(20), [&] { return finished; }))
                rq.close();
        });
        auto stopWatchdog = [&] {
            {
                std::lock_guard<std::mutex> l(wm);
                finished = true;
            }
            wcv.notify_all();
            if (watchdog.joinable())
                watchdog.join();
        };

        BOOL ok =
            WinHttpSendRequest(rq.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(rq.h, nullptr);
        DWORD lastErr = ok ? 0 : GetLastError();
        int status = 0;
        if (ok) {
            std::string s = queryString(rq.h, WINHTTP_QUERY_STATUS_CODE);
            status = std::atoi(s.c_str());
        }
        HINTERNET sock = nullptr;
        if (ok && status == 101) {
            // the watchdog must not close the request while it is being upgraded
            std::lock_guard<std::mutex> l(wm);
            if (!finished)
                sock = WinHttpWebSocketCompleteUpgrade(rq.h, 0);
            if (!sock)
                lastErr = GetLastError();
        }
        stopWatchdog();
        if (!ok) {
            err = describeError(lastErr);
            return nullptr;
        }
        if (status != 101) {
            err = "Discord did not accept the connection (answer " + std::to_string(status) + ").";
            return nullptr;
        }
        if (!sock) {
            err = describeError(lastErr);
            return nullptr;
        }
        rq.close();
        // the connection handle now belongs to the socket
        HINTERNET conRaw = con.h;
        con.h = nullptr;
        con.closed = true;
        return std::unique_ptr<WebSocket>(new WinSocket(conRaw, sock));
    }

    std::unique_ptr<UdpSocket> openUdp(const std::string& host, int port, std::string& err) override {
        addrinfo hints = {}, *found = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_DGRAM;
        hints.ai_protocol = IPPROTO_UDP;
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found) != 0) {
            err = "Could not find the voice server.";
            return nullptr;
        }
        SOCKET s = INVALID_SOCKET;
        for (addrinfo* a = found; a && s == INVALID_SOCKET; a = a->ai_next) {
            s = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
            if (s != INVALID_SOCKET && connect(s, a->ai_addr, (int)a->ai_addrlen) != 0) {
                closesocket(s);
                s = INVALID_SOCKET;
            }
        }
        freeaddrinfo(found);
        if (s == INVALID_SOCKET) {
            err =
                "Could not reach the voice server (Windows error " + std::to_string(WSAGetLastError()) + ").";
            return nullptr;
        }
        return std::unique_ptr<UdpSocket>(new WinUdp(s));
    }

    std::unique_ptr<HttpStream> openStream(const std::string& url, const Headers& headers,
                                           std::string& err) override {
        winrules::ParsedUrl u = winrules::parseUrl(url);
        if (!session_.h || !u.ok || (u.scheme != "http" && u.scheme != "https")) {
            err = "That web address is not valid.";
            return nullptr;
        }
        auto failed = [&err] {
            err = describeError(GetLastError());
            return nullptr;
        };
        Handle con(WinHttpConnect(session_.h, toWide(u.host).c_str(), (INTERNET_PORT)u.port, 0));
        if (!con.h)
            return failed();
        Handle rq(WinHttpOpenRequest(con.h, L"GET", toWide(u.path).c_str(), nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, u.secure() ? WINHTTP_FLAG_SECURE : 0));
        if (!rq.h)
            return failed();
        WinHttpSetTimeouts(rq.h, 10000, 10000, 10000, 15000);
        std::wstring hdr;
        for (const auto& h : headers)
            hdr += toWide(winrules::cleanHeaderValue(h.first) + ": " + winrules::cleanHeaderValue(h.second) +
                          "\r\n");
        if (!WinHttpSendRequest(rq.h, hdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : hdr.c_str(), (DWORD)-1,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(rq.h, nullptr))
            return failed();
        HttpResponse head;
        head.status = std::atoi(queryString(rq.h, WINHTTP_QUERY_STATUS_CODE).c_str());
        head.headers = parseRawHeaders(queryString(rq.h, WINHTTP_QUERY_RAW_HEADERS_CRLF));
        std::unique_ptr<HttpStream> s(new WinStream(con.h, rq.h));
        // both handles belong to the stream now
        con.h = rq.h = nullptr;
        s->head = head;
        return s;
    }

private:
    HttpResponse once(const std::string& method, const winrules::ParsedUrl& u, const Headers& headers,
                      const std::string& body, int timeoutMs) {
        Handle con(WinHttpConnect(session_.h, toWide(u.host).c_str(), (INTERNET_PORT)u.port, 0));
        if (!con.h)
            return failure(describeError(GetLastError()));
        Handle rq(WinHttpOpenRequest(con.h, toWide(method).c_str(), toWide(u.path).c_str(), nullptr,
                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     u.secure() ? WINHTTP_FLAG_SECURE : 0));
        if (!rq.h)
            return failure(describeError(GetLastError()));
        // redirects are followed here, where the token can be dropped on the way
        DWORD noRedirects = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(rq.h, WINHTTP_OPTION_DISABLE_FEATURE, &noRedirects, sizeof noRedirects);
        int t = timeoutMs > 0 ? timeoutMs : 30000;
        WinHttpSetTimeouts(rq.h, t, t, t, t);
        std::wstring hdr;
        for (const auto& h : headers) {
            std::string k = winrules::cleanHeaderValue(h.first), v = winrules::cleanHeaderValue(h.second);
            if (k.empty() || k.find(':') != std::string::npos)
                continue;
            std::string lk = lower(k);
            // WinHTTP sets these itself
            if (lk == "content-length" || lk == "host" || lk == "transfer-encoding" || lk == "connection")
                continue;
            hdr += toWide(k + ": " + v + "\r\n");
        }
        if (!hdr.empty() && !WinHttpAddRequestHeaders(rq.h, hdr.c_str(), (DWORD)-1,
                                                      WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE))
            return failure(describeError(GetLastError()));
        if (body.size() > 0x7FFFFFF0u)
            return failure("That upload is too large.");
        LPVOID data = body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data();
        DWORD n = (DWORD)body.size();
        if (!WinHttpSendRequest(rq.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, data, n, n, 0))
            return failure(describeError(GetLastError()));
        if (!WinHttpReceiveResponse(rq.h, nullptr))
            return failure(describeError(GetLastError()));

        HttpResponse r;
        DWORD code = 0, sz = sizeof code;
        if (WinHttpQueryHeaders(rq.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX))
            r.status = (int)code;
        r.headers = parseRawHeaders(queryString(rq.h, WINHTTP_QUERY_RAW_HEADERS_CRLF));
        for (;;) {
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(rq.h, &avail)) {
                r.status = 0;
                r.error = describeError(GetLastError());
                r.body.clear();
                return r;
            }
            if (avail == 0)
                break;
            if (r.body.size() + avail > kMaxBody) {
                r.status = 0;
                r.error = "The answer was larger than expected, so it was stopped.";
                r.body.clear();
                return r;
            }
            size_t at = r.body.size();
            r.body.resize(at + avail);
            DWORD got = 0;
            if (!WinHttpReadData(rq.h, &r.body[at], avail, &got)) {
                r.status = 0;
                r.error = describeError(GetLastError());
                r.body.clear();
                return r;
            }
            r.body.resize(at + got);
            if (got == 0)
                break;
        }
        return r;
    }

    Handle session_;
    bool winsock_ = false;
};

}  // namespace

std::unique_ptr<Net> makeWinNet() {
    return std::unique_ptr<Net>(new WinNet());
}

}  // namespace vg
#endif  // _WIN32
