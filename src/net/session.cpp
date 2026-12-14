// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/session.h"

#include <algorithm>

namespace s2::net {

namespace {

// The session's own messages (the lockstep's are below 10).
enum class SessionMsg : u8 { Hello = 10, Welcome = 11, Refuse = 12, Lobby = 13, Start = 14, Leader = 15 };

struct Hello {
    u32 protocol = kProtocolVersion;
    Identity id;
    std::string name;
    template <typename A>
    void serialize(A& a) {
        io(a, protocol), io(a, id.build), io(a, id.rules), io(a, name);
    }
};

template <typename T>
Bytes message(SessionMsg type, const T& body) {
    Writer w;
    w.out.push_back(static_cast<u8>(type));
    io(w, const_cast<T&>(body));
    return std::move(w.out);
}

template <typename T>
T read(ByteSpan msg) {
    Reader r{msg.subspan(1)};
    T v{};
    io(r, v);
    return v;
}

struct StartMsg {
    StartInfo s;
    template <typename A>
    void serialize(A& a) {
        io(a, s.lobby), io(a, s.mapFile), io(a, s.seed), io(a, s.shuffle), io(a, s.savedGame), io(a, s.startTick);
        s32 me = s.me;
        io(a, me);
        s.me = me;
    }
};

}  // namespace

std::unique_ptr<Session> Session::host(const std::string& name, const Identity& id, std::string* error) {
    std::unique_ptr<Session> s(new Session);
    s->host_ = true, s->name_ = name, s->id_ = id;
    s->listener_ = listen(kDefaultPort, error);
    if (!s->listener_) s->listener_ = listen(0, error);  // the usual port is taken (another game on this device)
    if (!s->listener_) return nullptr;
    s->announcer_ = announce(name, s->listener_->port());
    s->state_ = State::Lobby;
    return s;
}

std::unique_ptr<Session> Session::join(const std::string& address, u16 port, const std::string& name, const Identity& id) {
    std::unique_ptr<Session> s(new Session);
    s->name_ = name, s->id_ = id;
    s->toHost_ = connect(address, port);
    Hello h;
    h.id = id, h.name = name;
    s->toHost_->send(message(SessionMsg::Hello, h));
    return s;
}

Session::~Session() { close(); }

u16 Session::port() const { return listener_ ? listener_->port() : 0; }

void Session::close() {
    if (state_ == State::Closed) return;
    state_ = State::Closed;
    // Out goes what was still waiting (a refusal, the last turn), then the connections close.
    for (auto& c : players_)
        if (c) c->flush(), c->close();
    if (toHost_) toHost_->flush(), toHost_->close();
    announcer_.reset();
    listener_.reset();
}

void Session::poll() {
    if (state_ == State::Closed) return;
    if (host_) hostPoll();
    else clientPoll();
}

void Session::publish() {
    if (host_ && state_ == State::Lobby) sendLobby();
}

void Session::sendLobby() {
    const Bytes m = message(SessionMsg::Lobby, lobby_);
    for (auto& c : players_)
        if (c) c->send(m);
}

void Session::chooseLeader(int leader) {
    if (host_ || !toHost_ || state_ != State::Lobby) return;
    s32 l = leader;
    toHost_->send(message(SessionMsg::Leader, l));
}

void Session::kick(int slot) {
    if (!host_ || slot < 0 || slot >= 7 || !players_[static_cast<std::size_t>(slot)]) return;
    players_[static_cast<std::size_t>(slot)]->send(message(SessionMsg::Refuse, std::string("the host took the place away")));
    players_[static_cast<std::size_t>(slot)]->flush();
    players_[static_cast<std::size_t>(slot)].reset();
    if (lobby_.slots[static_cast<std::size_t>(slot)].kind == Slot::Joined) lobby_.slots[static_cast<std::size_t>(slot)] = {Slot::Open, {}, -1};
}

void Session::hostPoll() {
    if (announcer_ && state_ == State::Lobby) announcer_->poll();
    if (listener_)
        while (auto c = listener_->accept()) {
            if (state_ == State::Lobby) pending_.push_back(std::move(c));
            // (once the game runs, nobody joins: the connection just closes)
        }
    // Devices that have not said hello yet.
    for (std::size_t i = 0; i < pending_.size(); ++i)
        for (Bytes& m : pending_[i]->poll()) hostMessage(i, std::move(m));
    pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [](const auto& c) { return !c || !c->open(); }), pending_.end());
    // The players.
    for (std::size_t p = 0; p < 7; ++p) {
        auto& c = players_[p];
        if (!c) continue;
        std::vector<Bytes> got = c->poll();
        try {
            for (Bytes& m : got) {
                if (m.empty()) continue;
                if (m[0] < 10) {
                    if (lockstep_) lockstep_->receive(static_cast<int>(p), m);
                } else if (m[0] == static_cast<u8>(SessionMsg::Leader) && state_ == State::Lobby) {
                    const s32 l = read<s32>(m);
                    lobby_.slots[p].leader = static_cast<s8>(std::clamp<s32>(l, -1, 11));
                    sendLobby();
                }
            }
        } catch (const std::exception&) {
            c->close();  // a device sending nonsense is let go
        }
        if (!c->open()) {
            const std::string who = lobby_.slots[p].name;
            c.reset();
            if (state_ == State::Lobby) {
                lobby_.slots[p].kind = Slot::Open, lobby_.slots[p].name.clear();
                sendLobby();
            } else if (lockstep_) {
                lockstep_->dropPlayer(static_cast<int>(p));
            }
            notices_.push_back({false, who});
        }
    }
    if (lockstep_)
        for (auto& o : lockstep_->takeOutgoing())
            if (o.to >= 0 && o.to < 7 && players_[static_cast<std::size_t>(o.to)]) players_[static_cast<std::size_t>(o.to)]->send(o.msg);
    for (auto& c : players_)
        if (c) c->flush();  // out at once
}

void Session::hostMessage(std::size_t i, Bytes msg) {
    auto& c = pending_[i];
    if (!c || msg.empty() || msg[0] != static_cast<u8>(SessionMsg::Hello)) return;
    Hello h;
    try {
        h = read<Hello>(msg);
    } catch (const std::exception&) {
        c->close();
        return;
    }
    auto refuse = [&](const std::string& why) {
        c->send(message(SessionMsg::Refuse, const_cast<std::string&>(why)));
        c->flush();
        c->close();
    };
    if (h.protocol != kProtocolVersion || h.id.build != id_.build)
        return refuse("a different version of the game (host: " + id_.build + ", yours: " + h.id.build + ")");
    if (h.id.rules != id_.rules) return refuse("different game files (another edition or language of the game?)");
    std::size_t slot = 7;
    for (std::size_t p = 0; p < 7 && slot == 7; ++p)
        if (lobby_.slots[p].kind == Slot::Open) slot = p;
    if (slot == 7) return refuse("the game is full");
    lobby_.slots[slot].kind = Slot::Joined;
    lobby_.slots[slot].name = h.name.substr(0, 40);
    s32 s = static_cast<s32>(slot);
    c->send(message(SessionMsg::Welcome, s));
    players_[slot] = std::move(c);
    notices_.push_back({true, lobby_.slots[slot].name});
    sendLobby();
}

void Session::clientPoll() {
    if (!toHost_) return;
    std::vector<Bytes> got = toHost_->poll();
    try {
        for (Bytes& m : got) {
            if (m.empty()) continue;
            if (m[0] < 10) {
                if (lockstep_) lockstep_->receive(-1, m);
                continue;
            }
            switch (static_cast<SessionMsg>(m[0])) {
                case SessionMsg::Welcome:
                    slot_ = read<s32>(m);
                    state_ = State::Lobby;
                    break;
                case SessionMsg::Refuse:
                    error_ = "refused: " + read<std::string>(m);
                    close();
                    return;
                case SessionMsg::Lobby: lobby_ = read<Lobby>(m); break;
                case SessionMsg::Start: {
                    StartMsg s = read<StartMsg>(m);
                    s.s.me = slot_;
                    beginLockstep(s.s);
                    start_ = std::move(s.s);
                    state_ = State::Started;
                    break;
                }
                default: break;
            }
        }
    } catch (const std::exception& e) {
        error_ = std::string("a bad message from the host: ") + e.what();
        close();
        return;
    }
    if (lockstep_)
        for (auto& o : lockstep_->takeOutgoing()) toHost_->send(o.msg);
    toHost_->flush();
    if (!toHost_->open() && state_ != State::Closed) {
        error_ = state_ == State::Connecting ? toHost_->error() : "the host left the game";
        close();
    }
}

void Session::start(const Bytes& mapFile, u32 seed, u32 shuffle, const Bytes& savedGame, std::uint64_t startTick) {
    if (!host_ || state_ != State::Lobby) return;
    // Slots nobody joined stay empty.
    for (Slot& s : lobby_.slots)
        if (s.kind == Slot::Open) s.kind = Slot::Out, s.name.clear();
    StartInfo info{lobby_, mapFile, seed, shuffle, 0, savedGame, startTick};
    for (std::size_t p = 0; p < 7; ++p)
        if (lobby_.slots[p].kind == Slot::Host) info.me = static_cast<int>(p);
    for (std::size_t p = 0; p < 7; ++p)
        if (players_[p]) {
            StartMsg m{info};
            m.s.me = static_cast<int>(p);
            players_[p]->send(message(SessionMsg::Start, m));
        }
    pending_.clear();
    announcer_.reset();
    beginLockstep(info);
    start_ = std::move(info);
    state_ = State::Started;
    for (auto& c : players_)
        if (c) c->flush();
}

void Session::beginLockstep(const StartInfo& s) {
    LockstepConfig c;
    c.me = s.me, c.humans = s.lobby.humans(), c.host = host_, c.startTick = s.startTick;
    lockstep_ = std::make_unique<Lockstep>(c);
}

}  // namespace s2::net
