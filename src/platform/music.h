#pragma once

#include "core/types.h"

#include <memory>
#include <vector>

namespace s2 {

// Plays Standard MIDI songs one after another, round and round. On Apple
// systems through the system's built-in synthesizer; elsewhere silent for now.
class MusicPlayer {
public:
    virtual ~MusicPlayer() = default;
    virtual void setSongs(std::vector<Bytes> smfs) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;
    // Call now and then (e.g. once per frame): moves on to the next song.
    virtual void update() = 0;
    // Volume 0..100.
    virtual void setVolume(int) {}
};

std::unique_ptr<MusicPlayer> createMusicPlayer();

}  // namespace s2
