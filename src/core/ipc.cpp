// ipc.cpp - talks to the Discord APP on this computer (named pipe on Windows, unix socket on Linux/Mac) so
// Rich Presence shows on your profile. Frame = [op u32 little-endian][length u32][JSON].  op 0 handshake, 1
// frame, 2 close, 3 ping, 4 pong.
#include <algorithm>
#include <cstring>
#include "bot.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace vg {
namespace presence {
std::string ipcFrame(int op, const Json& body) {
    std::string j = body.dump();
    std::string out(8, '\0');
    uint32_t o = (uint32_t)op, n = (uint32_t)j.size();
    for (int i = 0; i < 4; i++) {
        out[i] = (char)((o >> (8 * i)) & 0xFF);
        out[4 + i] = (char)((n >> (8 * i)) & 0xFF);
    }
    return out + j;
}

// namespace presence
}  // namespace presence

namespace {

// One connection to a pipe/socket. waitRead: >0 data, 0 timeout, <0 closed.
class Pipe {
public:
    ~Pipe() { close(); }

    bool open(const std::string& dir);
    bool write(const std::string& s);
    int waitRead(int ms);
    int read(char* b, size_t n);
    void close();
    bool isOpen() const;

private:
#ifdef _WIN32
    HANDLE h_ = INVALID_HANDLE_VALUE;
#else
    int fd_ = -1;
#endif
};

#ifdef _WIN32
bool Pipe::open(const std::string& dir) {
    for (int i = 0; i < 10; i++) {
        std::string p = dir.empty() ? "\\\\?\\pipe\\discord-ipc-" + std::to_string(i)
                                    : pathJoin(dir, "discord-ipc-" + std::to_string(i));
        HANDLE h =
            CreateFileA(p.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            h_ = h;
            return true;
        }
    }
    return false;
}

bool Pipe::write(const std::string& s) {
    if (h_ == INVALID_HANDLE_VALUE)
        return false;
    DWORD w = 0;
    return WriteFile(h_, s.data(), (DWORD)s.size(), &w, nullptr) && w == s.size();
}

int Pipe::waitRead(int ms) {
    if (h_ == INVALID_HANDLE_VALUE)
        return -1;
    long long end = nowMs() + ms;
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(h_, nullptr, 0, nullptr, &avail, nullptr))
            return -1;
        if (avail > 0)
            return 1;
        if (nowMs() >= end)
            return 0;
        Sleep(10);
    }
}

int Pipe::read(char* b, size_t n) {
    if (h_ == INVALID_HANDLE_VALUE)
        return -1;
    DWORD avail = 0;
    if (!PeekNamedPipe(h_, nullptr, 0, nullptr, &avail, nullptr))
        return -1;
    DWORD want = (DWORD)std::min<size_t>(n, avail), got = 0;
    if (!want)
        return 0;
    if (!ReadFile(h_, b, want, &got, nullptr))
        return -1;
    return (int)got;
}

void Pipe::close() {
    if (h_ != INVALID_HANDLE_VALUE) {
        CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
    }
}

bool Pipe::isOpen() const {
    return h_ != INVALID_HANDLE_VALUE;
}
#else
bool Pipe::open(const std::string& dir) {
    std::vector<std::string> bases;
    if (!dir.empty())
        bases.push_back(dir);
    else {
        for (const char* v : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"}) {
            std::string e = envVar(v);
            if (!e.empty())
                bases.push_back(e);
        }
        bases.push_back("/tmp");
        std::vector<std::string> more;
        for (const auto& b : bases) {
            more.push_back(pathJoin(b, "app/com.discordapp.Discord"));
            more.push_back(pathJoin(b, "snap.discord"));
        }
        bases.insert(bases.end(), more.begin(), more.end());
    }
    for (int i = 0; i < 10; i++)
        for (const auto& b : bases) {
            std::string p = pathJoin(b, "discord-ipc-" + std::to_string(i));
            if (p.size() >= sizeof(sockaddr_un::sun_path))
                continue;
            int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
            if (fd < 0)
                continue;
            sockaddr_un a;
            std::memset(&a, 0, sizeof a);
            a.sun_family = AF_UNIX;
            std::memcpy(a.sun_path, p.c_str(), p.size());
            if (::connect(fd, (sockaddr*)&a, sizeof a) == 0) {
                fd_ = fd;
                return true;
            }
            ::close(fd);
        }
    return false;
}

bool Pipe::write(const std::string& s) {
    if (fd_ < 0)
        return false;
    size_t off = 0;
    while (off < s.size()) {
        ssize_t n = ::send(fd_, s.data() + off, s.size() - off, MSG_NOSIGNAL);
        if (n <= 0)
            return false;
        off += (size_t)n;
    }
    return true;
}

int Pipe::waitRead(int ms) {
    if (fd_ < 0)
        return -1;
    pollfd p{fd_, POLLIN, 0};
    int r = ::poll(&p, 1, ms);
    if (r < 0)
        return -1;
    if (r == 0)
        return 0;
    if (p.revents & (POLLERR | POLLNVAL))
        return -1;
    // POLLIN or POLLHUP: read() will say which
    return 1;
}

int Pipe::read(char* b, size_t n) {
    if (fd_ < 0)
        return -1;
    ssize_t r = ::recv(fd_, b, n, 0);
    return r > 0 ? (int)r : -1;
}

void Pipe::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool Pipe::isOpen() const {
    return fd_ >= 0;
}
#endif

class IpcImpl : public IpcClient {
public:
    explicit IpcImpl(std::string dir) : dir_(std::move(dir)) {}

    ~IpcImpl() override { close(); }

    bool connect(const std::string& clientId, std::string& err, bool& badId) override {
        close();
        badId = false;
        if (!pipe_.open(dir_)) {
            err = "Could not find the Discord app. Open Discord on this computer first.";
            return false;
        }
        if (!pipe_.write(presence::ipcFrame(0, jobj({{"v", 1}, {"client_id", clientId}})))) {
            err = "Discord closed the connection";
            close();
            return false;
        }
        long long end = nowMs() + timeoutMs;
        for (;;) {
            int op;
            Json msg;
            int r = readFrame(op, msg, (int)std::max<long long>(0, end - nowMs()));
            if (r == 0) {
                err = "Discord did not answer the handshake";
                close();
                return false;
            }
            if (r < 0) {
                err = "Discord closed the connection";
                close();
                return false;
            }
            if (op == 2) {
                badId = msg["code"].asInt() == 4000;
                err = msg["message"].isStr() ? msg["message"].asStr() : "Discord refused the connection";
                close();
                return false;
            }
            if (op == 3) {
                pipe_.write(presence::ipcFrame(4, msg));
                continue;
            }
            if (msg["evt"].asStr() == "READY")
                return true;
            if (msg["evt"].asStr() == "ERROR") {
                badId = true;
                err = msg["data"]["message"].isStr() ? msg["data"]["message"].asStr()
                                                     : "Discord refused the connection";
                close();
                return false;
            }
        }
    }

    bool setActivity(const Json& activity, std::string& err, bool& discordSaidNo) override {
        discordSaidNo = false;
        if (!pipe_.isOpen()) {
            err = "not connected";
            return false;
        }
        std::string nonce = "n" + std::to_string(++nonce_);
        Json args = jobj({{"pid", pid()}});
        args["activity"] = activity;
        if (!pipe_.write(
                presence::ipcFrame(1, jobj({{"cmd", "SET_ACTIVITY"}, {"args", args}, {"nonce", nonce}})))) {
            err = "Discord closed the connection";
            close();
            return false;
        }
        long long end = nowMs() + timeoutMs;
        for (;;) {
            int op;
            Json msg;
            int r = readFrame(op, msg, (int)std::max<long long>(0, end - nowMs()));
            if (r == 0) {
                err = "Discord did not answer";
                return false;
            }
            if (r < 0) {
                err = "Discord closed the connection";
                close();
                return false;
            }
            if (op == 2) {
                err = "Discord closed the connection";
                close();
                return false;
            }
            if (op == 3) {
                pipe_.write(presence::ipcFrame(4, msg));
                continue;
            }
            if (msg["nonce"].asStr() == nonce) {
                if (msg["evt"].asStr() == "ERROR") {
                    discordSaidNo = true;
                    err = msg["data"]["message"].isStr() ? msg["data"]["message"].asStr() : "Discord said no";
                    return false;
                }
                return true;
            }
        }
    }

    void close() override {
        pipe_.close();
        buf_.clear();
    }

    bool alive() override {
        // answer pings, notice a close
        for (;;) {
            if (!pipe_.isOpen())
                return false;
            int op;
            Json msg;
            int r = readFrame(op, msg, 0);
            if (r == 0)
                return true;
            if (r < 0 || op == 2) {
                close();
                return false;
            }
            if (op == 3)
                pipe_.write(presence::ipcFrame(4, msg));
        }
    }

private:
    static long long pid() {
#ifdef _WIN32
        return (long long)GetCurrentProcessId();
#else
        return (long long)::getpid();
#endif
    }

    /// 1 = a frame, 0 = nothing yet (timeout), -1 = closed / broken
    int readFrame(int& op, Json& body, int waitMs) {
        long long end = nowMs() + waitMs;
        for (;;) {
            if (buf_.size() >= 8) {
                uint32_t o = 0, n = 0;
                for (int i = 0; i < 4; i++) {
                    o |= (uint32_t)(unsigned char)buf_[i] << (8 * i);
                    n |= (uint32_t)(unsigned char)buf_[4 + i] << (8 * i);
                }
                if (n > (1u << 20))
                    return -1;
                if (buf_.size() >= 8 + (size_t)n) {
                    op = (int)o;
                    std::string j = buf_.substr(8, n);
                    buf_.erase(0, 8 + (size_t)n);
                    std::string e;
                    body = Json::parse(j, &e);
                    if (!e.empty())
                        body = Json::object();
                    return 1;
                }
            }
            long long left = end - nowMs();
            if (left < 0)
                left = 0;
            int w = pipe_.waitRead((int)left);
            if (w < 0)
                return -1;
            if (w == 0)
                return 0;
            char tmp[4096];
            int n = pipe_.read(tmp, sizeof tmp);
            if (n < 0)
                return -1;
            buf_.append(tmp, (size_t)n);
        }
    }

    std::string dir_;
    Pipe pipe_;
    std::string buf_;
    long long nonce_ = 0;
    int timeoutMs = 4000;
};

// namespace
}  // namespace

std::unique_ptr<IpcClient> makeIpcClient() {
    return std::unique_ptr<IpcClient>(new IpcImpl(""));
}

std::unique_ptr<IpcClient> makeIpcClientIn(const std::string& dir) {
    return std::unique_ptr<IpcClient>(new IpcImpl(dir));
}

// namespace vg
}  // namespace vg
