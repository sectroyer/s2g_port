#pragma once

#include "formats/archive.h"

#include <SDL3/SDL.h>

#include <array>

namespace s2 {

// Sound effects (SOUND.LST: 8-bit unsigned mono PCM at 11025 Hz; effect n is
// item n + 50), mixed on a few voices through SDL.
class SoundPlayer {
public:
    explicit SoundPlayer(const ItemArchive& sounds);
    ~SoundPlayer();
    SoundPlayer(const SoundPlayer&) = delete;
    SoundPlayer& operator=(const SoundPlayer&) = delete;

    bool ok() const { return device_ != 0; }
    void play(int effect);

    static constexpr int kSampleRate = 11025;
    static constexpr int kVoices = 8;

private:
    const ItemArchive& sounds_;
    SDL_AudioDeviceID device_ = 0;
    std::array<SDL_AudioStream*, kVoices> voices_{};
};

}  // namespace s2
