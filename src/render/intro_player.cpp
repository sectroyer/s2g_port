// SPDX-License-Identifier: GPL-3.0-or-later
#include "render/intro_player.h"

#include <algorithm>

namespace s2 {

IntroPlayer::IntroPlayer(SDL_Renderer* renderer, Bytes video, int volume) : renderer_(renderer), video_(std::move(video)) {
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, video_.width(), video_.height());
    if (texture_) SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
    if (video_.audioRate() > 0) {
        const SDL_AudioSpec spec{video_.audioBits() == 16 ? SDL_AUDIO_S16LE : SDL_AUDIO_U8, video_.audioChannels(), video_.audioRate()};
        // The video's sound is recorded at full level: played a little softer, and with the music volume.
        const float gain = 0.7f * static_cast<float>(std::clamp(volume, 0, 100)) / 100.0f;
        opening_ = std::thread([this, spec, gain] {
            SDL_AudioStream* a = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
            if (!a) return;
            SDL_SetAudioStreamGain(a, gain);
            SDL_ResumeAudioStreamDevice(a);
            audio_ = a;
        });
    }
    startMs_ = SDL_GetTicks();
}

IntroPlayer::~IntroPlayer() {
    if (opening_.joinable()) opening_.join();
    if (SDL_AudioStream* a = audio_.load()) SDL_DestroyAudioStream(a);
    if (texture_) SDL_DestroyTexture(texture_);
}

bool IntroPlayer::draw(int windowW, int windowH) {
    if (done_) return false;
    // Decode up to the frame that is due now.
    const auto due = static_cast<int>(static_cast<double>(SDL_GetTicks() - startMs_) / video_.frameMs());
    bool changed = false;
    while (video_.current() < due) {
        if (!video_.next()) {
            done_ = true;
            return false;
        }
        if (SDL_AudioStream* a = audio_.load(); a && !video_.audio().empty()) SDL_PutAudioStreamData(a, video_.audio().data(), static_cast<int>(video_.audio().size()));
        changed = true;
    }
    if (changed && texture_) {
        std::vector<u8> rgba(video_.pixels().size() * 4);
        const Palette& pal = video_.palette();
        for (std::size_t i = 0; i < video_.pixels().size(); ++i) {
            const Rgb& c = pal.colors[video_.pixels()[i]];
            rgba[4 * i] = c.r, rgba[4 * i + 1] = c.g, rgba[4 * i + 2] = c.b, rgba[4 * i + 3] = 255;
        }
        SDL_UpdateTexture(texture_, nullptr, rgba.data(), video_.width() * 4);
    }
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    if (texture_) {
        // 320x200 shown at 4:3, as on the screens of the time.
        const float w = static_cast<float>(windowW), h = static_cast<float>(windowH);
        const float k = std::min(w / 640.0f, h / 480.0f);
        SDL_FRect dst{(w - 640 * k) / 2, (h - 480 * k) / 2, 640 * k, 480 * k};
        SDL_RenderTexture(renderer_, texture_, nullptr, &dst);
    }
    return true;
}

}  // namespace s2
