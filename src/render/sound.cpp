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

}  // namespace s2
