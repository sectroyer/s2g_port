#include "render/sound.h"

namespace s2 {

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
    // A free voice, or none (the effect is skipped, like the game's full mixer).
    for (auto& v : voices_)
        if (v && SDL_GetAudioStreamQueued(v) == 0) {
            SDL_PutAudioStreamData(v, s->data.data(), static_cast<int>(s->data.size()));
            return;
        }
}

void SoundPlayer::setVolume(int v) {
    const float gain = static_cast<float>(v < 0 ? 0 : v > 100 ? 100 : v) / 100.0f;
    for (auto& s : voices_)
        if (s) SDL_SetAudioStreamGain(s, gain);
}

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
