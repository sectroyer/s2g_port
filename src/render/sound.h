// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/archive.h"

#include <SDL3/SDL.h>

#include <array>
#include <cstdint>

namespace s2 {

// Sound effects (SOUND.LST: 8-bit unsigned mono PCM; effect n is item n + 50),
// each played at the game's volume and rate for it, on a few voices through SDL.
class SoundPlayer {
public:
    explicit SoundPlayer(const ItemArchive& sounds);
    ~SoundPlayer();
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    bool ok() const { return device_ != 0; }

    // The game's ambient sounds, once per game step, from what is on screen:
    // ducks, pigs, forest birds, waves, sheep. Each kind plays now and then, more
    // often the more of it is visible.
    void ambient(int trees, int ducks, int sheep, int water, int pigs);
    void play(int effect);
    // Volume 0..100.
    void setVolume(int v);
    // The app away (a phone's other app): the device closed, so that the
    // system may give the sound to others (a paused device still runs);
    // later opened again.
    void suspend(bool away) { away ? close() : open(); }

    static constexpr int kSampleRate = 11025;
    static constexpr int kVoices = 8;

private:
    void open();
    void close();
    const ItemArchive& sounds_;
    SDL_AudioDeviceID device_ = 0;
    std::array<SDL_AudioStream*, kVoices> voices_{};
    std::uint32_t rng_ = 12345;
    float volume_ = 1.0f;  // the effects volume
    unsigned random(unsigned n);  // 0..n
};

}  // namespace s2
