// SPDX-License-Identifier: GPL-3.0-or-later
// Finding games by UDP broadcast: a device asks ("S2GQ" and the protocol
// version) on the discovery port, hosts answer it directly ("S2GH", the
// version, the game's TCP port and its name).
#include "net/discovery.h"
#include "net/lockstep.h"
#include "net/transport.h"

#include <chrono>
#include <cstring>
#include <map>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using Socket = SOCKET;
constexpr Socket kNoSocket = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
constexpr Socket kNoSocket = -1;
#endif

namespace s2::net {

namespace {

#ifdef _WIN32
void closeSocket(Socket s) { closesocket(s); }
void nonBlocking(Socket s) {
    u_long on = 1;
    ioctlsocket(s, FIONBIO, &on);
}
#else
void closeSocket(Socket s) { ::close(s); }
void nonBlocking(Socket s) { fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK); }
#endif

constexpr char kAsk[4] = {'S', '2', 'G', 'Q'};
constexpr char kAnswer[4] = {'S', '2', 'G', 'H'};

void put32(Bytes& b, u32 v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<u8>(v >> (8 * i)));
}
u32 get32(const u8* p) { return static_cast<u32>(p[0] | p[1] << 8 | p[2] << 16 | static_cast<u32>(p[3]) << 24); }

Socket udpSocket(u16 bindPort) {
    const Socket s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == kNoSocket) return s;
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof on);
#ifdef SO_REUSEPORT
    setsockopt(s, SOL_SOCKET, SO_REUSEPORT, reinterpret_cast<const char*>(&on), sizeof on);  // several games on one computer
#endif
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&on), sizeof on);
    sockaddr_in a{};
    a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_ANY), a.sin_port = htons(bindPort);
    if (::bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        closeSocket(s);
        return kNoSocket;
    }
    nonBlocking(s);
    return s;
}

class UdpAnnouncer final : public Announcer {
public:
    UdpAnnouncer(Socket s, std::string name, u16 port) : s_(s), port_(port) {
        reply_.assign(kAnswer, kAnswer + 4);
        put32(reply_, kProtocolVersion);
        reply_.push_back(static_cast<u8>(port_)), reply_.push_back(static_cast<u8>(port_ >> 8));
        if (name.size() > 200) name.resize(200);
        reply_.insert(reply_.end(), name.begin(), name.end());
    }
    ~UdpAnnouncer() override { closeSocket(s_); }
    void poll() override {
        u8 buf[512];
        for (int i = 0; i < 64; ++i) {
            sockaddr_in from{};
            socklen_t len = sizeof from;
            const auto n = recvfrom(s_, reinterpret_cast<char*>(buf), sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
            if (n <= 0) break;
            if (n < 8 || std::memcmp(buf, kAsk, 4) != 0) continue;
            sendto(s_, reinterpret_cast<const char*>(reply_.data()), static_cast<int>(reply_.size()), 0, reinterpret_cast<sockaddr*>(&from), len);
        }
    }

private:
    Socket s_;
    u16 port_;
    Bytes reply_;
};

class UdpBrowser final : public Browser {
public:
    UdpBrowser(Socket s, u16 discoveryPort, std::string to) : s_(s), port_(discoveryPort), to_(std::move(to)) {}
    ~UdpBrowser() override { closeSocket(s_); }
    std::vector<FoundGame> poll() override {
        const auto now = std::chrono::steady_clock::now();
        if (now - lastAsk_ > std::chrono::seconds(1)) {
            lastAsk_ = now;
            ask();
        }
        u8 buf[512];
        for (int i = 0; i < 64; ++i) {
            sockaddr_in from{};
            socklen_t len = sizeof from;
            const auto n = recvfrom(s_, reinterpret_cast<char*>(buf), sizeof buf, 0, reinterpret_cast<sockaddr*>(&from), &len);
            if (n <= 0) break;
            if (n < 10 || std::memcmp(buf, kAnswer, 4) != 0 || get32(buf + 4) != kProtocolVersion) continue;
            char addr[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &from.sin_addr, addr, sizeof addr);
            FoundGame g{std::string(reinterpret_cast<const char*>(buf + 10), static_cast<std::size_t>(n - 10)), addr,
                        static_cast<u16>(buf[8] | buf[9] << 8)};
            seen_[g.address + ":" + std::to_string(g.port)] = {g, now};
        }
        std::vector<FoundGame> out;
        for (auto it = seen_.begin(); it != seen_.end();) {
            if (now - it->second.second > std::chrono::seconds(4)) it = seen_.erase(it);
            else out.push_back((it++)->second.first);
        }
        return out;
    }

private:
    void ask() {
        Bytes q(kAsk, kAsk + 4);
        put32(q, kProtocolVersion);
        auto sendTo = [&](in_addr a) {
            sockaddr_in to{};
            to.sin_family = AF_INET, to.sin_addr = a, to.sin_port = htons(port_);
            sendto(s_, reinterpret_cast<const char*>(q.data()), static_cast<int>(q.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
        };
        in_addr a{};
        if (inet_pton(AF_INET, to_.c_str(), &a) == 1) sendTo(a);
#ifndef _WIN32
        // Also each network's own broadcast address (255.255.255.255 leaves
        // through one network only on some systems).
        if (to_ == "255.255.255.255") {
            ifaddrs* list = nullptr;
            if (getifaddrs(&list) == 0) {
                for (ifaddrs* i = list; i; i = i->ifa_next)
                    if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_BROADCAST) && i->ifa_broadaddr &&
                        !(i->ifa_flags & IFF_LOOPBACK))
                        sendTo(reinterpret_cast<sockaddr_in*>(i->ifa_broadaddr)->sin_addr);
                freeifaddrs(list);
            }
        }
#endif
    }

    Socket s_;
    u16 port_;
    std::string to_;
    std::chrono::steady_clock::time_point lastAsk_{};
    std::map<std::string, std::pair<FoundGame, std::chrono::steady_clock::time_point>> seen_;
};

}  // namespace

std::unique_ptr<Announcer> announceUdp(const std::string& name, u16 port, u16 discoveryPort) {
    startNetwork();
    const Socket s = udpSocket(discoveryPort);
    if (s == kNoSocket) return nullptr;
    return std::make_unique<UdpAnnouncer>(s, name, port);
}

std::unique_ptr<Browser> browseUdp(u16 discoveryPort, const std::string& to) {
    startNetwork();
    const Socket s = udpSocket(0);
    if (s == kNoSocket) return nullptr;
    return std::make_unique<UdpBrowser>(s, discoveryPort, to);
}

std::string deviceName() {
    startNetwork();
    char name[256] = {};
    if (gethostname(name, sizeof name - 1) != 0 || !*name) return "S2G_Port";
    std::string n = name;
    if (const auto dot = n.find('.'); dot != std::string::npos) n.resize(dot);  // "Name.local"
    return n;
}

}  // namespace s2::net
