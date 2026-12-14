// SPDX-License-Identifier: GPL-3.0-or-later
// TCP connections with POSIX sockets (macOS, iOS, Linux) or Winsock.
#include "net/transport.h"

#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
constexpr Socket kNoSocket = -1;
#endif

namespace s2::net {

namespace {

#ifdef _WIN32
struct WinsockStart {
    bool ok = false;
    WinsockStart() {
        WSADATA d;
        ok = WSAStartup(MAKEWORD(2, 2), &d) == 0;
    }
    ~WinsockStart() {
        if (ok) WSACleanup();
    }
};
void startSockets() { static WinsockStart s; }
int lastError() { return WSAGetLastError(); }
bool wouldBlock(int e) { return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
void closeSocket(Socket s) { closesocket(s); }
bool setNonBlocking(Socket s) {
    u_long on = 1;
    return ioctlsocket(s, FIONBIO, &on) == 0;
}
std::string errorText(int e) { return "error " + std::to_string(e); }
#else
void startSockets() {}
int lastError() { return errno; }
bool wouldBlock(int e) { return e == EAGAIN || e == EWOULDBLOCK || e == EINPROGRESS; }
void closeSocket(Socket s) { ::close(s); }
bool setNonBlocking(Socket s) {
    const int f = fcntl(s, F_GETFL, 0);
    return f >= 0 && fcntl(s, F_SETFL, f | O_NONBLOCK) == 0;
}
std::string errorText(int e) { return std::strerror(e); }
#endif

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif

void tune(Socket s) {
    int on = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof on);  // turns are small and urgent
#ifdef SO_NOSIGPIPE
    setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);  // a closed peer is an error, not a signal
#endif
    setNonBlocking(s);
}

std::string addressText(const sockaddr* a) {
    char buf[INET6_ADDRSTRLEN] = {};
    if (a->sa_family == AF_INET) inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(a)->sin_addr, buf, sizeof buf);
    else if (a->sa_family == AF_INET6) inet_ntop(AF_INET6, &reinterpret_cast<const sockaddr_in6*>(a)->sin6_addr, buf, sizeof buf);
    return buf;
}

class TcpConnection final : public Connection {
public:
    TcpConnection(Socket s, bool connecting, std::string peer) : s_(s), connecting_(connecting), peer_(std::move(peer)) {}
    explicit TcpConnection(std::string error) : error_(std::move(error)) {}
    ~TcpConnection() override { close(); }

    void send(const Bytes& msg) override {
        if (s_ == kNoSocket) return;
        const auto n = static_cast<u32>(msg.size());
        for (int i = 0; i < 4; ++i) out_.push_back(static_cast<u8>(n >> (8 * i)));
        out_.insert(out_.end(), msg.begin(), msg.end());
    }

    std::vector<Bytes> poll() override {
        std::vector<Bytes> got;
        if (s_ == kNoSocket) return got;
        flush();
        if (s_ == kNoSocket || connecting_) return got;
        // In: whatever arrived, cut into messages.
        u8 buf[16384];
        for (;;) {
            const auto n = ::recv(s_, reinterpret_cast<char*>(buf), sizeof buf, 0);
            if (n > 0) {
                in_.insert(in_.end(), buf, buf + n);
                continue;
            }
            if (n == 0) {
                fail("the other side closed the connection");
                break;
            }
            if (wouldBlock(lastError())) break;
            fail("receiving: " + errorText(lastError()));
            break;
        }
        std::size_t at = 0;
        while (in_.size() - at >= 4) {
            const u32 len = static_cast<u32>(in_[at] | in_[at + 1] << 8 | in_[at + 2] << 16 | static_cast<u32>(in_[at + 3]) << 24);
            if (len > kMaxMessage) {
                fail("a message too large");
                break;
            }
            if (in_.size() - at - 4 < len) break;
            got.emplace_back(in_.begin() + static_cast<std::ptrdiff_t>(at + 4), in_.begin() + static_cast<std::ptrdiff_t>(at + 4 + len));
            at += 4 + len;
        }
        in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(at));
        return got;
    }

    void flush() override {
        if (s_ == kNoSocket || (connecting_ && !finishConnect())) return;
        // Out: as much as the socket takes.
        while (sent_ < out_.size()) {
            const auto n = ::send(s_, reinterpret_cast<const char*>(out_.data() + sent_), static_cast<int>(out_.size() - sent_), kSendFlags);
            if (n > 0) {
                sent_ += static_cast<std::size_t>(n);
                continue;
            }
            if (n < 0 && wouldBlock(lastError())) break;
            fail("sending: " + errorText(lastError()));
            return;
        }
        if (sent_ == out_.size()) out_.clear(), sent_ = 0;
        else if (sent_ > (1u << 20)) out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(sent_)), sent_ = 0;
    }

    bool open() const override { return s_ != kNoSocket; }
    bool connected() const override { return s_ != kNoSocket && !connecting_; }
    std::string peer() const override { return peer_; }
    std::string error() const override { return error_; }
    void close() override {
        if (s_ != kNoSocket) closeSocket(s_), s_ = kNoSocket;
    }

private:
    bool finishConnect() {
#ifdef _WIN32
        fd_set w, e;
        FD_ZERO(&w), FD_ZERO(&e);
        FD_SET(s_, &w), FD_SET(s_, &e);
        timeval t{0, 0};
        if (select(0, nullptr, &w, &e, &t) <= 0) return false;
#else
        pollfd p{s_, POLLOUT, 0};
        if (::poll(&p, 1, 0) <= 0) return false;
#endif
        int err = 0;
        socklen_t len = sizeof err;
        getsockopt(s_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
        if (err != 0) {
            fail("connecting to " + peer_ + ": " + errorText(err));
            return false;
        }
        connecting_ = false;
        return true;
    }
    void fail(std::string why) {
        if (error_.empty()) error_ = std::move(why);
        close();
    }

    Socket s_ = kNoSocket;
    bool connecting_ = false;
    std::string peer_, error_;
    Bytes out_, in_;
    std::size_t sent_ = 0;
};

class TcpListener final : public Listener {
public:
    TcpListener(Socket s, u16 port) : s_(s), port_(port) {}
    ~TcpListener() override { closeSocket(s_); }
    std::unique_ptr<Connection> accept() override {
        sockaddr_storage a{};
        socklen_t len = sizeof a;
        const Socket c = ::accept(s_, reinterpret_cast<sockaddr*>(&a), &len);
        if (c == kNoSocket) return nullptr;
        tune(c);
        return std::make_unique<TcpConnection>(c, false, addressText(reinterpret_cast<sockaddr*>(&a)));
    }
    u16 port() const override { return port_; }

private:
    Socket s_;
    u16 port_;
};

}  // namespace

std::unique_ptr<Listener> listen(u16 port, std::string* error) {
    startSockets();
    // IPv6 with IPv4 mapped in where possible, else IPv4 alone.
    for (int family : {AF_INET6, AF_INET}) {
        const Socket s = ::socket(family, SOCK_STREAM, IPPROTO_TCP);
        if (s == kNoSocket) continue;
        int on = 1, off = 0;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof on);
        sockaddr_storage a{};
        socklen_t len = 0;
        if (family == AF_INET6) {
            setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, reinterpret_cast<const char*>(&off), sizeof off);
            auto* a6 = reinterpret_cast<sockaddr_in6*>(&a);
            a6->sin6_family = AF_INET6, a6->sin6_addr = in6addr_any, a6->sin6_port = htons(port);
            len = sizeof(sockaddr_in6);
        } else {
            auto* a4 = reinterpret_cast<sockaddr_in*>(&a);
            a4->sin_family = AF_INET, a4->sin_addr.s_addr = htonl(INADDR_ANY), a4->sin_port = htons(port);
            len = sizeof(sockaddr_in);
        }
        if (::bind(s, reinterpret_cast<sockaddr*>(&a), len) != 0 || ::listen(s, 8) != 0 || !setNonBlocking(s)) {
            if (error) *error = "cannot listen on port " + std::to_string(port) + ": " + errorText(lastError());
            closeSocket(s);
            continue;
        }
        sockaddr_storage b{};
        socklen_t blen = sizeof b;
        getsockname(s, reinterpret_cast<sockaddr*>(&b), &blen);
        const u16 got = ntohs(b.ss_family == AF_INET6 ? reinterpret_cast<sockaddr_in6*>(&b)->sin6_port : reinterpret_cast<sockaddr_in*>(&b)->sin_port);
        return std::make_unique<TcpListener>(s, got);
    }
    return nullptr;
}

std::unique_ptr<Connection> connect(const std::string& host, u16 port) {
    startSockets();
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC, hints.ai_socktype = SOCK_STREAM, hints.ai_protocol = IPPROTO_TCP;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res)
        return std::make_unique<TcpConnection>("unknown address: " + host);
    std::string why = "cannot connect to " + host;
    std::unique_ptr<Connection> result;
    for (addrinfo* r = res; r && !result; r = r->ai_next) {
        const Socket s = ::socket(r->ai_family, r->ai_socktype, r->ai_protocol);
        if (s == kNoSocket) continue;
        tune(s);
        const int rc = ::connect(s, r->ai_addr, static_cast<socklen_t>(r->ai_addrlen));
        if (rc == 0 || wouldBlock(lastError())) {
            result = std::make_unique<TcpConnection>(s, rc != 0, addressText(r->ai_addr));
        } else {
            why = "connecting to " + host + ": " + errorText(lastError());
            closeSocket(s);
        }
    }
    freeaddrinfo(res);
    return result ? std::move(result) : std::make_unique<TcpConnection>(why);
}

void startNetwork() { startSockets(); }

std::vector<std::string> localAddresses() {
    std::vector<std::string> out;
#ifdef _WIN32
    startSockets();
    char name[256] = {};
    if (gethostname(name, sizeof name) != 0) return out;
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_INET;
    if (getaddrinfo(name, nullptr, &hints, &res) != 0) return out;
    for (addrinfo* r = res; r; r = r->ai_next) {
        std::string a = addressText(r->ai_addr);
        if (a.rfind("127.", 0) != 0) out.push_back(a);
    }
    freeaddrinfo(res);
#else
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) != 0) return out;
    for (ifaddrs* i = list; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP)) continue;
        out.push_back(addressText(i->ifa_addr));
    }
    freeifaddrs(list);
#endif
    return out;
}

}  // namespace s2::net
