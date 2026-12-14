// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/lockstep.h"

#include "core/serialize.h"

#include <algorithm>
#include <stdexcept>

namespace s2::net {

namespace {

void setPlayer(Command& c, int player) {
    std::visit([&](auto& x) { x.player = player; }, c);
}

template <typename A>
void ioCommands(A& a, std::vector<Command>& v) {
    std::vector<ScheduledCommand> s;
    if constexpr (!A::kReading)
        for (const Command& c : v) s.push_back({0, c});
    io(a, s);
    if constexpr (A::kReading) {
        v.clear();
        for (ScheduledCommand& x : s) v.push_back(std::move(x.command));
    }
}

template <typename A>
void ioBatch(A& a, BatchMsg& m) {
    io(a, m.turn);
    ioCommands(a, m.commands);
    bool has = m.hash.has_value();
    io(a, has);
    if (has) {
        if constexpr (A::kReading) m.hash.emplace();
        io(a, m.hash->first), io(a, m.hash->second);
    }
}

template <typename A>
void ioTurn(A& a, TurnMsg& m) {
    io(a, m.turn);
    ioCommands(a, m.commands);
    io(a, m.left), io(a, m.speed), io(a, m.pause);
}

Bytes withType(MsgType t, Bytes payload) {
    payload.insert(payload.begin(), static_cast<u8>(t));
    return payload;
}

}  // namespace

Bytes encode(const BatchMsg& m) {
    Writer w;
    ioBatch(w, const_cast<BatchMsg&>(m));
    return withType(MsgType::Batch, std::move(w.out));
}

Bytes encode(const TurnMsg& m) {
    Writer w;
    ioTurn(w, const_cast<TurnMsg&>(m));
    return withType(MsgType::Turn, std::move(w.out));
}

Bytes encodeDesync(u32 turn) {
    Writer w;
    io(w, turn);
    return withType(MsgType::Desync, std::move(w.out));
}

Bytes encodeResume(u32 pause) {
    Writer w;
    io(w, pause);
    return withType(MsgType::Resume, std::move(w.out));
}

Lockstep::Lockstep(const LockstepConfig& c) : cfg_(c) {
    if (cfg_.turnSteps < 1 || cfg_.delay < 1 || cfg_.hashEvery < 1) throw std::invalid_argument("lockstep: bad timing");
    cfg_.humans[static_cast<std::size_t>(cfg_.me)] = true;
    active_ = cfg_.humans;
    nextTurn_ = static_cast<u32>(cfg_.delay);  // the first turns hold nothing
}

void Lockstep::submit(Command c) {
    setPlayer(c, cfg_.me);
    local_.push_back(std::move(c));
}

bool Lockstep::beginStep(Game& game) {
    if (desync_) return false;
    const std::uint64_t now = game.currentTick();
    if (now < cfg_.startTick) return true;
    const std::uint64_t r = now - cfg_.startTick;
    if (r % static_cast<std::uint64_t>(cfg_.turnSteps) != 0) return true;  // inside a turn
    const u32 turn = static_cast<u32>(r / static_cast<std::uint64_t>(cfg_.turnSteps));

    // This device's commands so far go out for turn + delay (once per turn).
    if (sentFor_ != now) {
        sentFor_ = now;
        std::optional<std::pair<u32, std::uint64_t>> hash;
        if (turn % static_cast<u32>(cfg_.hashEvery) == 0) hash = std::make_pair(turn, game.stateHash());
        sendBatch(turn + static_cast<u32>(cfg_.delay), hash);
    }
    if (turn < static_cast<u32>(cfg_.delay)) return true;  // the first turns hold nothing

    auto it = turns_.find(turn);
    if (it == turns_.end()) {
        waiting_ = true;
        return false;
    }
    TurnMsg& t = it->second;
    if (t.pause != 0 && t.pause > resumed_) {
        pausedAt_ = t.pause;
        waiting_ = false;
        return false;
    }
    waiting_ = false;
    for (u8 p : t.left) {
        active_[p] = false;
        if (onLeft) onLeft(p);
    }
    for (Command& c : t.commands) game.submit(std::move(c), now);
    speed_ = std::max<int>(1, t.speed);
    turns_.erase(it);
    return true;
}

void Lockstep::sendBatch(u32 turn, std::optional<std::pair<u32, std::uint64_t>> hash) {
    BatchMsg b{turn, std::exchange(local_, {}), hash};
    if (cfg_.host) hostTakeBatch(cfg_.me, std::move(b));
    else out_.push_back({-1, encode(b)});
}

void Lockstep::receive(int from, ByteSpan msg) {
    if (msg.empty()) throw std::runtime_error("network: empty message");
    Reader r{msg.subspan(1)};
    switch (static_cast<MsgType>(msg[0])) {
        case MsgType::Batch: {
            if (!cfg_.host || from < 0 || from >= 7 || !active_[static_cast<std::size_t>(from)]) return;  // only the host collects
            BatchMsg b;
            ioBatch(r, b);
            for (Command& c : b.commands) setPlayer(c, from);  // a device gives only its own player's commands
            hostTakeBatch(from, std::move(b));
            break;
        }
        case MsgType::Turn: {
            if (cfg_.host) return;
            TurnMsg t;
            ioTurn(r, t);
            takeTurn(std::move(t));
            break;
        }
        case MsgType::Desync: {
            u32 turn = 0;
            io(r, turn);
            desync_ = turn;
            break;
        }
        case MsgType::Resume: {
            u32 n = 0;
            io(r, n);
            resumed_ = std::max(resumed_, n);
            if (pausedAt_ <= resumed_) pausedAt_ = 0;
            break;
        }
        default: throw std::runtime_error("network: unknown message");
    }
}

void Lockstep::takeTurn(TurnMsg t) {
    const u32 n = t.turn;
    turns_[n] = std::move(t);
}

void Lockstep::hostTakeBatch(int player, BatchMsg b) {
    const auto p = static_cast<std::size_t>(player);
    if (b.hash) {
        hashes_[b.hash->first][p] = b.hash->second;
        hostCheckHashes();
    }
    if (b.turn < nextTurn_) return;  // too late (cannot happen with an ordered connection)
    batches_[b.turn][p] = std::move(b);
    hostComplete();
}

void Lockstep::hostComplete() {
    for (;;) {
        auto& got = batches_[nextTurn_];
        for (std::size_t p = 0; p < 7; ++p)
            if (active_[p] && !got[p]) return;
        TurnMsg t;
        t.turn = nextTurn_;
        for (std::size_t p = 0; p < 7; ++p)
            if (got[p])
                for (Command& c : got[p]->commands) t.commands.push_back(std::move(c));
        t.left = std::exchange(leftPending_, {});
        t.speed = speedWanted_;
        if (pauseWanted_) t.pause = ++pauseNumber_, pauseWanted_ = false;
        broadcast(encode(t));
        batches_.erase(nextTurn_);
        ++nextTurn_;
        takeTurn(std::move(t));
    }
}

void Lockstep::hostCheckHashes() {
    for (auto it = hashes_.begin(); it != hashes_.end();) {
        bool all = true;
        std::optional<std::uint64_t> first;
        bool same = true;
        for (std::size_t p = 0; p < 7; ++p) {
            if (!active_[p]) continue;
            if (!it->second[p]) {
                all = false;
                break;
            }
            if (!first) first = it->second[p];
            else if (*first != *it->second[p]) same = false;
        }
        if (!all) {
            ++it;
            continue;
        }
        if (!same && !desync_) {
            desync_ = it->first;
            broadcast(encodeDesync(it->first));
        }
        it = hashes_.erase(it);
    }
}

void Lockstep::broadcast(const Bytes& msg) {
    for (int p = 0; p < 7; ++p)
        if (p != cfg_.me && active_[static_cast<std::size_t>(p)]) out_.push_back({p, msg});
}

void Lockstep::dropPlayer(int player) {
    if (!cfg_.host || player < 0 || player >= 7 || player == cfg_.me || !active_[static_cast<std::size_t>(player)]) return;
    active_[static_cast<std::size_t>(player)] = false;
    leftPending_.push_back(static_cast<u8>(player));
    hostCheckHashes();
    hostComplete();
}

void Lockstep::pause() {
    if (cfg_.host) pauseWanted_ = true;
}

void Lockstep::resume() {
    if (!cfg_.host) return;
    pauseWanted_ = false;
    if (pauseNumber_ > resumed_) {
        resumed_ = pauseNumber_;
        broadcast(encodeResume(resumed_));
    }
    pausedAt_ = 0;
}

std::vector<int> Lockstep::waitingFor() const {
    std::vector<int> v;
    if (!cfg_.host) return v;
    auto it = batches_.find(nextTurn_);
    for (std::size_t p = 0; p < 7; ++p)
        if (active_[p] && (it == batches_.end() || !it->second[p])) v.push_back(static_cast<int>(p));
    return v;
}

}  // namespace s2::net
