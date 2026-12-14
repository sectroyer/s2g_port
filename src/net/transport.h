// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <memory>
#include <string>
#include <vector>

namespace s2::net {

// Connections between devices: whole messages over TCP, each preceded by its
// length (4 bytes, little-endian). Nothing blocks: the game polls once a
// frame (the main loop must never wait, see PLAN.md). The same messages can
// later go over another transport (a WebSocket in the browser, a relay
// server for the internet) behind the same interface.

constexpr u16 kDefaultPort = 31525;
constexpr std::size_t kMaxMessage = 16u << 20;  // a map is the largest message

class Connection {
public:
    virtual ~Connection() = default;
    // Queues a message; it goes out during poll().
    virtual void send(const Bytes& msg) = 0;
    // Sends what is queued and reads what arrived; returns the whole
    // messages received. A broken connection is closed (see open()).
    virtual std::vector<Bytes> poll() = 0;
    // Sends what is queued, as far as it goes now (reads nothing).
    virtual void flush() = 0;
    // Connected (a connection being made counts as open until it fails).
    virtual bool open() const = 0;
    // Connected and ready to send.
    virtual bool connected() const = 0;
    virtual std::string peer() const = 0;  // the other side's address, for messages
    virtual std::string error() const = 0;  // why it closed
    virtual void close() = 0;
};

class Listener {
public:
    virtual ~Listener() = default;
    // A device that connected since the last call, or null.
    virtual std::unique_ptr<Connection> accept() = 0;
    virtual u16 port() const = 0;
};

// Listens on every address of this device (port 0: any free port).
std::unique_ptr<Listener> listen(u16 port, std::string* error);
// Starts connecting to `host` (a numeric address or a name) at `port`.
std::unique_ptr<Connection> connect(const std::string& host, u16 port);

// Starts the system's networking where it must be (Winsock); harmless elsewhere.
void startNetwork();

// This device's addresses on its networks (IPv4, not loopback), to show.
std::vector<std::string> localAddresses();

}  // namespace s2::net
