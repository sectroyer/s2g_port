// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "formats/smacker.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <memory>
#include <thread>

namespace s2 {

// Plays a Smacker video (the game's introduction) with its sound, scaled to
// the window; any click or key ends it.
class IntroPlayer {
public:
    // `volume` 0..100 (the game's music volume).
    IntroPlayer(SDL_Renderer* renderer, Bytes video, int volume = 100);  // throws FormatError
    ~IntroPlayer();
    IntroPlayer(const IntroPlayer&) = delete;
    IntroPlayer& operator=(const IntroPlayer&) = delete;

    // Draws the frame that is due; false once the video is over.
    bool draw(int windowW, int windowH);
    void stop() { done_ = true; }

private:
    SDL_Renderer* renderer_;
    SmackerVideo video_;
    SDL_Texture* texture_ = nullptr;
    // The sound's device is opened on a thread of its own (that may take a
    // moment); until it is there, the frames' sound is left out.
    std::atomic<SDL_AudioStream*> audio_{nullptr};
    std::thread opening_;
    std::uint64_t startMs_ = 0;
    bool done_ = false;
};

}  // namespace s2
