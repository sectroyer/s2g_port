// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <memory>
#include <string>
#include <vector>

namespace s2 {

// Plays Standard MIDI songs one after another, round and round. On Apple
// systems through the system's built-in synthesizer; elsewhere through a small
// software synthesizer of the port's own (SDL audio).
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
// The software synthesizer (the default where there is no system one).
std::unique_ptr<MusicPlayer> createSynthMusicPlayer();
// The software synthesizer's output for a song, without a device:
// `frames` stereo frames at 44100 Hz (for tests).
std::vector<float> renderSynth(const Bytes& smf, int frames);
constexpr int kSynthRate = 44100;
// The imported CD tracks (MP3 files), one after another, round and round
// (SDL audio; setSongs() is not used).
std::unique_ptr<MusicPlayer> createMp3MusicPlayer(std::vector<std::string> files);
// An MP3's samples as 16-bit stereo at 44100 Hz (for tests; empty on error).
std::vector<s16> decodeMp3(const Bytes& mp3);

}  // namespace s2
