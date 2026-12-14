// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <memory>
#include <string>
#include <vector>

namespace s2::net {

// Finding games on the same network. A host announces its game; the devices
// that want to join see a list. Two ways, both used where they work:
// - Bonjour (service `_s2g._tcp`) on Apple systems: the only way on iOS 14
//   and newer, which refuse UDP broadcasts without an entitlement Apple
//   grants on request (it needs NSBonjourServices and
//   NSLocalNetworkUsageDescription in the app's Info.plist);
// - a UDP broadcast on port kDiscoveryPort elsewhere and on macOS, so Macs
//   and PCs find each other (iPhones and iPads join those by address).
// Typing the host's address always works, also where neither reaches (and
// over the internet later). Everything is polled once a frame, nothing blocks.

constexpr u16 kDiscoveryPort = 31525;  // UDP (the game itself: TCP kDefaultPort)
constexpr const char* kBonjourType = "_s2g._tcp";

struct FoundGame {
    std::string name;     // the host's name for the game
    std::string address;  // to connect to
    u16 port = 0;
    bool operator==(const FoundGame&) const = default;
};

class Announcer {
public:
    virtual ~Announcer() = default;
    virtual void poll() = 0;  // answers devices asking
};

class Browser {
public:
    virtual ~Browser() = default;
    // Asks and listens; returns the games seen in the last few seconds.
    virtual std::vector<FoundGame> poll() = 0;
};

// Announces a game listening on TCP `port` under `name` in every way available here.
std::unique_ptr<Announcer> announce(const std::string& name, u16 port);
std::unique_ptr<Browser> browse();

// The single ways (for tests).
std::unique_ptr<Announcer> announceUdp(const std::string& name, u16 port, u16 discoveryPort = kDiscoveryPort);
std::unique_ptr<Browser> browseUdp(u16 discoveryPort = kDiscoveryPort, const std::string& to = "255.255.255.255");
std::unique_ptr<Announcer> announceBonjour(const std::string& name, u16 port);  // null where there is none
std::unique_ptr<Browser> browseBonjour();

// A name for this device's game ("Game of <device name>" is up to the caller).
std::string deviceName();

}  // namespace s2::net
