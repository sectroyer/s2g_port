// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/sound.h"

#include <algorithm>

namespace s2 {

namespace {

// The game's settings for each effect: volume (0..127, 100 usual), random
// variation, playback rate in Hz.
struct EffectSettings {
    int volume, variation, rate;
};
constexpr EffectSettings kEffects[71] = {
    {0, 0, 0}, {60, 0, 9000}, {70, 0, 16000}, {75, 0, 11000}, {30, 0, 11025}, {28, 0, 11025},
    {90, 0, 8000}, {80, 0, 11000}, {50, 0, 11000}, {100, 5, 11000}, {100, 5, 11000}, {30, 0, 8000},
    {100, 0, 8000}, {100, 5, 11000}, {50, 0, 8000}, {100, 5, 13000}, {100, 5, 11000}, {8, 0, 6000},
    {100, 5, 11000}, {100, 0, 7000}, {100, 5, 11000}, {70, 0, 11000}, {100, 0, 11000}, {100, 5, 11000},
    {100, 5, 16000}, {100, 5, 11000}, {20, 0, 11000}, {18, 0, 6000}, {50, 5, 6000}, {100, 5, 11000},
    {100, 5, 11000}, {70, 0, 11000}, {80, 5, 8000}, {100, 5, 8000}, {30, 45, 8000}, {80, 0, 8000},
    {100, 5, 11000}, {13, 10, 16000}, {8, 26, 11000}, {11, 30, 21000}, {9, 15, 16000}, {11, 30, 8000},
    {100, 5, 11000}, {70, 50, 11000}, {10, 30, 6500}, {20, 30, 11000}, {40, 80, 8000}, {70, 0, 11000},
    {18, 15, 6500}, {19, 13, 7500}, {19, 12, 7500}, {60, 55, 11000}, {35, 30, 7000}, {20, 65, 11200},
    {38, 75, 6500}, {45, 55, 8000}, {100, 5, 11000}, {70, 45, 9000}, {70, 0, 10000}, {100, 5, 8000},
    {70, 0, 8800}, {100, 0, 22000}, {100, 0, 22000}, {70, 0, 11000}, {90, 0, 11000}, {100, 0, 4000},
    {100, 5, 11000}, {100, 5, 11000}, {100, 5, 11000}, {100, 5, 11000}, {100, 5, 11000}};

}  // namespace

SoundPlayer::SoundPlayer(const ItemArchive& sounds) : sounds_(sounds) {
    SDL_AudioSpec spec{SDL_AUDIO_U8, 1, kSampleRate};
    device_ = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec);
    if (!device_) return;
    for (auto& v : voices_) {
        v = SDL_CreateAudioStream(&spec, nullptr);
        if (v) SDL_BindAudioStream(device_, v);
    }
}

SoundPlayer::~SoundPlayer() {
    for (auto& v : voices_)
        if (v) SDL_DestroyAudioStream(v);
    if (device_) SDL_CloseAudioDevice(device_);
}

void SoundPlayer::play(int effect) {
    if (!device_ || effect <= 0) return;
    const Sound* s = sounds_.sound(static_cast<std::size_t>(effect + 50));
    if (!s || s->kind != Sound::Kind::Pcm8 || s->data.empty()) return;
    // Its volume and rate, each varied at random by up to half the
    // variation (the game's rule; 127 is full volume).
    EffectSettings e = effect < 71 ? kEffects[effect] : EffectSettings{100, 0, 11000};
    if (e.volume == 0) e.volume = 100;
    if (e.rate == 0) e.rate = 11000;
    if (e.variation) {
        const int span = 100 * e.variation;
        e.volume = std::clamp(e.volume + (static_cast<int>(random(static_cast<unsigned>(span - 1))) - span / 2) / 100, 0, 127);
        e.rate = std::clamp(e.rate + (static_cast<int>(random(static_cast<unsigned>(span - 1))) - span / 2) / 100, 1000, 44100);
    }
    // A free voice, or none (the effect is skipped, like the game's full mixer).
    for (auto& v : voices_)
        if (v && SDL_GetAudioStreamQueued(v) == 0) {
            const SDL_AudioSpec src{SDL_AUDIO_U8, 1, e.rate};
            SDL_SetAudioStreamFormat(v, &src, nullptr);
            SDL_SetAudioStreamGain(v, volume_ * static_cast<float>(e.volume) / 127.0f);
            SDL_PutAudioStreamData(v, s->data.data(), static_cast<int>(s->data.size()));
            return;
        }
}

void SoundPlayer::setVolume(int v) { volume_ = static_cast<float>(std::clamp(v, 0, 100)) / 100.0f; }

unsigned SoundPlayer::random(unsigned n) {
    rng_ ^= rng_ << 13, rng_ ^= rng_ >> 17, rng_ ^= rng_ << 5;
    return rng_ % (n + 1);
}

void SoundPlayer::ambient(int trees, int ducks, int sheep, int water, int pigs) {
    // The game's chance: 1 in 51, rising to 1 in 8 as the count passes 3, 6,
    // 9 and 12 times the kind's threshold.
    auto chance = [&](int count, int threshold) {
        if (count <= 0) return false;
        unsigned n = 50;
        if (count > 3 * threshold) n = 20;
        if (count > 6 * threshold) n = 15;
        if (count > 9 * threshold) n = 10;
        if (count > 12 * threshold) n = 7;
        return random(n) == 0;
    };
    if (chance(ducks, 1)) return play(0x2D);
    if (chance(pigs, 1)) {
        static constexpr int kPigs[3] = {0x24, 0x2A, 0x2B};
        unsigned r = random(3);
        if (r < 3) play(kPigs[r]);
        return;
    }
    if (chance(trees, 2)) {
        static constexpr int kBirds[6] = {0x25, 0x26, 0x27, 0x28, 0x29, 0x29};
        return play(kBirds[random(5)]);
    }
    if (chance(water, 3)) {
        unsigned r = random(3);
        if (r < 3) play(0x30 + static_cast<int>(r));
        return;
    }
    if (chance(sheep, 3)) play(0x2C);
}

}  // namespace s2
