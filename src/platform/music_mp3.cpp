// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/music.h"

#define MINIMP3_IMPLEMENTATION
#include "minimp3_ex.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <mutex>

namespace s2 {

namespace {

class Mp3MusicPlayer final : public MusicPlayer {
public:
    explicit Mp3MusicPlayer(std::vector<std::string> files) : files_(std::move(files)) {}
    ~Mp3MusicPlayer() override {
        if (stream_) SDL_DestroyAudioStream(stream_);
        std::lock_guard<std::mutex> lock(mutex_);
        close();
    }
    void setSongs(std::vector<Bytes>) override {}
    void start() override {
        if (files_.empty()) return;
        if (!stream_) {
            SDL_AudioSpec spec{SDL_AUDIO_S16, 2, 44100};
            stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &Mp3MusicPlayer::feed, this);
            if (!stream_) return;
        }
        SDL_SetAudioStreamGain(stream_, volume_);
        if (playing_ < 0) playing_ = static_cast<int>(next_ % files_.size());
        SDL_ResumeAudioStreamDevice(stream_);
    }
    void stop() override {
        if (stream_) SDL_PauseAudioStreamDevice(stream_);
        playing_ = -1;
    }
    int current() const override { return playing_; }
    void suspend(bool away) override {
        if (away) {
            if (stream_) SDL_DestroyAudioStream(stream_);
            stream_ = nullptr;
        } else if (playing_ >= 0) {
            start();
        }
    }
    void update() override {}  // the audio thread moves on by itself
    void setVolume(int v) override {
        volume_ = std::clamp(v, 0, 100) / 100.0f;
        if (stream_) SDL_SetAudioStreamGain(stream_, volume_);
    }
    void play(std::size_t index) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            close();
            next_ = index % std::max<std::size_t>(files_.size(), 1);
            if (stream_) SDL_ClearAudioStream(stream_);
        }
        start();
    }

private:
    static void SDLCALL feed(void* self, SDL_AudioStream* stream, int additional, int) {
        auto* p = static_cast<Mp3MusicPlayer*>(self);
        std::lock_guard<std::mutex> lock(p->mutex_);
        std::size_t samples = static_cast<std::size_t>(std::max(additional, 0)) / sizeof(mp3d_sample_t);
        samples &= ~std::size_t{1};
        p->buffer_.resize(samples);
        std::size_t got = 0;
        for (int tries = 0; got < samples && tries <= static_cast<int>(p->files_.size()); ) {
            if (!p->open_ && !p->openNext()) break;
            const std::size_t n = mp3dec_ex_read(&p->dec_, p->buffer_.data() + got, samples - got);
            got += n;
            if (n == 0) p->close(), ++tries;  // the end of the track: the next one
            else tries = 0;
        }
        if (got) SDL_PutAudioStreamData(stream, p->buffer_.data(), static_cast<int>(got * sizeof(mp3d_sample_t)));
    }
    bool openNext() {
        for (std::size_t k = 0; k < files_.size(); ++k) {
            const std::size_t i = next_ % files_.size();
            next_ = after(i, files_.size());
            const std::string& f = files_[i];
            playing_ = static_cast<int>(i);
            std::size_t size = 0;
            void* d = SDL_LoadFile(f.c_str(), &size);
            if (!d) continue;
            data_.assign(static_cast<u8*>(d), static_cast<u8*>(d) + size);
            SDL_free(d);
            if (mp3dec_ex_open_buf(&dec_, data_.data(), data_.size(), MP3D_SEEK_TO_SAMPLE) == 0 && dec_.info.channels == 2 && dec_.info.hz == 44100)
                return open_ = true;
            mp3dec_ex_close(&dec_);
        }
        return false;
    }
    void close() {
        if (open_) mp3dec_ex_close(&dec_);
        open_ = false;
    }

    std::vector<std::string> files_;
    std::size_t next_ = 0;
    SDL_AudioStream* stream_ = nullptr;
    std::mutex mutex_;
    mp3dec_ex_t dec_{};
    bool open_ = false;
    Bytes data_;
    std::vector<mp3d_sample_t> buffer_;
    float volume_ = 1.0f;
    std::atomic<int> playing_{-1};
};

}  // namespace

std::size_t MusicPlayer::after(std::size_t current, std::size_t count) {
    if (count == 0) return 0;
    switch (order_) {
        case Order::Repeat: return current;
        case Order::Random:
            random_ = random_ * 1103515245u + 12345u;
            return (random_ >> 16) % count;
        case Order::Next: break;
    }
    return (current + 1) % count;
}

std::unique_ptr<MusicPlayer> createMp3MusicPlayer(std::vector<std::string> files) {
    return std::make_unique<Mp3MusicPlayer>(std::move(files));
}

std::vector<s16> decodeMp3(const Bytes& mp3) {
    mp3dec_ex_t dec{};
    if (mp3dec_ex_open_buf(&dec, mp3.data(), mp3.size(), MP3D_SEEK_TO_SAMPLE) != 0) return {};
    std::vector<s16> out(static_cast<std::size_t>(dec.samples));
    out.resize(mp3dec_ex_read(&dec, out.data(), out.size()));
    const bool ok = dec.info.channels == 2 && dec.info.hz == 44100;
    mp3dec_ex_close(&dec);
    return ok ? out : std::vector<s16>{};
}

}  // namespace s2
