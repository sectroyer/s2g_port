// SPDX-License-Identifier: GPL-3.0-or-later
// Finding games with Bonjour (DNS service discovery) on Apple systems: the
// host registers `_s2g._tcp`; a browser follows the services that come and
// go, resolves each to its host name and port and that name to an IPv4
// address. All of it asynchronous, processed when its socket has news.
// Also: announce() and browse(), which use every way available here.
#include "net/discovery.h"

#include <list>

#if defined(__APPLE__)
#include <arpa/inet.h>
#include <TargetConditionals.h>
#include <dns_sd.h>
#include <poll.h>
#define S2_BONJOUR 1
#endif

namespace s2::net {

#ifdef S2_BONJOUR
namespace {

// Processes what is waiting on the services' sockets, without waiting.
void process(const std::vector<DNSServiceRef>& refs) {
    std::vector<pollfd> fds;
    for (DNSServiceRef r : refs)
        if (r) fds.push_back({DNSServiceRefSockFD(r), POLLIN, 0});
    if (fds.empty() || ::poll(fds.data(), static_cast<nfds_t>(fds.size()), 0) <= 0) return;
    std::size_t k = 0;
    for (DNSServiceRef r : refs) {
        if (!r) continue;
        if (fds[k++].revents & (POLLIN | POLLHUP | POLLERR)) DNSServiceProcessResult(r);
    }
}

class BonjourAnnouncer final : public Announcer {
public:
    explicit BonjourAnnouncer(DNSServiceRef r) : ref_(r) {}
    ~BonjourAnnouncer() override { DNSServiceRefDeallocate(ref_); }
    void poll() override { process({ref_}); }

private:
    DNSServiceRef ref_;
};

void DNSSD_API registered(DNSServiceRef, DNSServiceFlags, DNSServiceErrorType, const char*, const char*, const char*, void*) {}

class BonjourBrowser final : public Browser {
public:
    BonjourBrowser() {
        if (DNSServiceBrowse(&browse_, 0, 0, kBonjourType, nullptr, &BonjourBrowser::onBrowse, this) != kDNSServiceErr_NoError) browse_ = nullptr;
    }
    ~BonjourBrowser() override {
        services_.clear();
        if (browse_) DNSServiceRefDeallocate(browse_);
    }
    std::vector<FoundGame> poll() override {
        // Each pass may start new resolves; their references are gathered anew.
        for (int pass = 0; pass < 3; ++pass) {
            std::vector<DNSServiceRef> refs{browse_};
            for (Service& s : services_) refs.push_back(s.resolve), refs.push_back(s.address);
            process(refs);
        }
        std::vector<FoundGame> out;
        for (const Service& s : services_)
            if (!s.found.address.empty()) out.push_back(s.found);
        return out;
    }

private:
    struct Service {
        std::string key;  // name + interface
        uint32_t interface = 0;
        DNSServiceRef resolve = nullptr, address = nullptr;
        FoundGame found;
        Service() = default;
        Service(const Service&) = delete;
        Service& operator=(const Service&) = delete;
        ~Service() {
            if (resolve) DNSServiceRefDeallocate(resolve);
            if (address) DNSServiceRefDeallocate(address);
        }
    };

    static void DNSSD_API onBrowse(DNSServiceRef, DNSServiceFlags flags, uint32_t interface, DNSServiceErrorType err, const char* name,
                                   const char* type, const char* domain, void* ctx) {
        if (err != kDNSServiceErr_NoError) return;
        auto* self = static_cast<BonjourBrowser*>(ctx);
        const std::string key = std::string(name) + "#" + std::to_string(interface);
        if (!(flags & kDNSServiceFlagsAdd)) {
            self->services_.remove_if([&](const Service& s) { return s.key == key; });
            return;
        }
        for (const Service& s : self->services_)
            if (s.key == key) return;
        Service& s = self->services_.emplace_back();
        s.key = key, s.interface = interface, s.found.name = name;
        if (DNSServiceResolve(&s.resolve, 0, interface, name, type, domain, &BonjourBrowser::onResolve, &s) != kDNSServiceErr_NoError)
            s.resolve = nullptr;
    }

    static void DNSSD_API onResolve(DNSServiceRef, DNSServiceFlags, uint32_t interface, DNSServiceErrorType err, const char*,
                                    const char* host, uint16_t port, uint16_t, const unsigned char*, void* ctx) {
        auto* s = static_cast<Service*>(ctx);
        if (err != kDNSServiceErr_NoError || s->address) return;
        s->found.port = ntohs(port);
        if (DNSServiceGetAddrInfo(&s->address, 0, interface, kDNSServiceProtocol_IPv4, host, &BonjourBrowser::onAddress, s) !=
            kDNSServiceErr_NoError)
            s->address = nullptr;
    }

    static void DNSSD_API onAddress(DNSServiceRef, DNSServiceFlags, uint32_t, DNSServiceErrorType err, const char*, const sockaddr* a, uint32_t,
                                    void* ctx) {
        auto* s = static_cast<Service*>(ctx);
        if (err != kDNSServiceErr_NoError || !a || a->sa_family != AF_INET) return;
        char buf[INET_ADDRSTRLEN] = {};
        inet_ntop(AF_INET, &reinterpret_cast<const sockaddr_in*>(a)->sin_addr, buf, sizeof buf);
        s->found.address = buf;
    }

    DNSServiceRef browse_ = nullptr;
    std::list<Service> services_;  // a list: the callbacks hold their element's address
};

}  // namespace

std::unique_ptr<Announcer> announceBonjour(const std::string& name, u16 port) {
    DNSServiceRef r = nullptr;
    if (DNSServiceRegister(&r, 0, 0, name.c_str(), kBonjourType, nullptr, nullptr, htons(port), 0, nullptr, &registered, nullptr) !=
        kDNSServiceErr_NoError)
        return nullptr;
    return std::make_unique<BonjourAnnouncer>(r);
}

std::unique_ptr<Browser> browseBonjour() { return std::make_unique<BonjourBrowser>(); }

#else

std::unique_ptr<Announcer> announceBonjour(const std::string&, u16) { return nullptr; }
std::unique_ptr<Browser> browseBonjour() { return nullptr; }

#endif

namespace {

class AllAnnouncers final : public Announcer {
public:
    std::vector<std::unique_ptr<Announcer>> all;
    void poll() override {
        for (auto& a : all) a->poll();
    }
};

class AllBrowsers final : public Browser {
public:
    std::vector<std::unique_ptr<Browser>> all;
    std::vector<FoundGame> poll() override {
        // The same game seen both ways is listed once (by address and port).
        std::vector<FoundGame> out;
        for (auto& b : all)
            for (FoundGame& g : b->poll()) {
                bool known = false;
                for (const FoundGame& o : out) known = known || (o.address == g.address && o.port == g.port);
                if (!known) out.push_back(std::move(g));
            }
        return out;
    }
};

}  // namespace

std::unique_ptr<Announcer> announce(const std::string& name, u16 port) {
    auto all = std::make_unique<AllAnnouncers>();
    if (auto b = announceBonjour(name, port)) all->all.push_back(std::move(b));
#if !(defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    if (auto u = announceUdp(name, port)) all->all.push_back(std::move(u));
#endif
    return all;
}

std::unique_ptr<Browser> browse() {
    auto all = std::make_unique<AllBrowsers>();
    if (auto b = browseBonjour()) all->all.push_back(std::move(b));
#if !(defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    if (auto u = browseUdp()) all->all.push_back(std::move(u));
#endif
    return all;
}

}  // namespace s2::net
