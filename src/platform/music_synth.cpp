// SPDX-License-Identifier: GPL-3.0-or-later
// A small General MIDI software synthesizer through SDL audio, for systems
// without a system synthesizer (Linux, and later the web and iOS). The
// instruments are approximated by families: simple waveforms with envelopes;
// drums from noise and pitch sweeps.
#include "platform/music.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace s2 {

namespace {

constexpr int kRate = 44100;
constexpr int kVoices = 32;
constexpr float kPi = 3.14159265358979f;

struct Event {
    std::uint64_t tick;
    u8 status, a, b;
    u32 tempo = 0;  // a tempo change (microseconds per quarter), status 0xFF
};

struct Song {
    int division = 96;
    std::vector<Event> events;  // all tracks, in time order
};

u32 readVar(const u8*& p, const u8* end) {
    u32 v = 0;
    while (p < end) {
        const u8 c = *p++;
        v = v << 7 | (c & 0x7F);
        if (!(c & 0x80)) break;
    }
    return v;
}

// Standard MIDI file (format 0 or 1) into one list of events.
Song parseSmf(const Bytes& d) {
    Song s;
    if (d.size() < 14 || std::memcmp(d.data(), "MThd", 4) != 0) return s;
    const int tracks = d[10] << 8 | d[11];
    s.division = std::max(1, d[12] << 8 | d[13]);
    std::size_t pos = 8 + (static_cast<std::size_t>(d[4]) << 24 | d[5] << 16 | d[6] << 8 | d[7]);
    for (int t = 0; t < tracks && pos + 8 <= d.size(); ++t) {
        const std::size_t len = static_cast<std::size_t>(d[pos + 4]) << 24 | d[pos + 5] << 16 | d[pos + 6] << 8 | d[pos + 7];
        const u8* p = d.data() + pos + 8;
        const u8* end = d.data() + std::min(d.size(), pos + 8 + len);
        pos += 8 + len;
        std::uint64_t tick = 0;
        u8 running = 0;
        while (p < end) {
            tick += readVar(p, end);
            if (p >= end) break;
            u8 st = *p;
            if (st & 0x80) ++p, running = st < 0xF0 ? st : running;
            else st = running;
            if (st == 0xFF) {
                if (p >= end) break;
                const u8 type = *p++;
                const u32 l = readVar(p, end);
                if (type == 0x51 && l == 3 && p + 3 <= end) s.events.push_back({tick, 0xFF, 0, 0, static_cast<u32>(p[0] << 16 | p[1] << 8 | p[2])});
                if (type == 0x2F) break;
                p += std::min<std::size_t>(l, static_cast<std::size_t>(end - p));
            } else if (st == 0xF0 || st == 0xF7) {
                const u32 l = readVar(p, end);
                p += std::min<std::size_t>(l, static_cast<std::size_t>(end - p));
            } else if (st >= 0x80) {
                const int n = (st & 0xF0) == 0xC0 || (st & 0xF0) == 0xD0 ? 1 : 2;
                if (p + n > end) break;
                s.events.push_back({tick, st, p[0], n == 2 ? p[1] : u8{0}});
                p += n;
            } else {
                break;
            }
        }
    }
    std::stable_sort(s.events.begin(), s.events.end(), [](const Event& x, const Event& y) { return x.tick < y.tick; });
    return s;
}

struct Channel {
    int program = 0;
    float volume = 100 / 127.0f, expression = 1, pan = 0.5f, bend = 0;  // bend in semitones
    bool sustain = false;
};

struct Voice {
    bool on = false, held = false, released = false, drum = false;
    int channel = 0, note = 0, family = 0;
    float freq = 0, phase = 0, phase2 = 0, velocity = 0, env = 0, time = 0, lp = 0, bp = 0, sweep = 0;
};

// The instrument family of a program (GM groups of eight) and its sound: a
// band-limited wave (two slightly detuned for the ensembles) through a
// low-pass whose cut-off follows the note and, for plucked sounds, the
// envelope.
struct Timbre {
    int wave;  // 0 sine, 1 triangle, 2 saw, 3 square
    float attack, decay, sustain, release;
    float cutoff;  // Hz at full envelope (also at most 6 times the note)
    bool detune, pluck;
};
constexpr std::array<Timbre, 16> kTimbres = {{
    {1, 0.004f, 1.2f, 0.20f, 0.30f, 3000, false, true},   // piano
    {0, 0.003f, 0.6f, 0.00f, 0.30f, 4000, false, false},  // chromatic percussion
    {3, 0.012f, 0.1f, 0.85f, 0.08f, 1800, false, false},  // organ
    {2, 0.004f, 0.9f, 0.05f, 0.25f, 2200, false, true},   // guitar
    {1, 0.006f, 0.6f, 0.50f, 0.12f, 900, false, false},   // bass
    {2, 0.120f, 0.3f, 0.80f, 0.35f, 1600, true, false},   // strings
    {2, 0.180f, 0.3f, 0.80f, 0.45f, 1100, true, false},   // ensemble, choir
    {2, 0.045f, 0.2f, 0.75f, 0.18f, 1800, false, false},  // brass
    {3, 0.035f, 0.2f, 0.75f, 0.15f, 1400, false, false},  // reed
    {0, 0.060f, 0.2f, 0.80f, 0.18f, 3000, false, false},  // pipe (flute)
    {3, 0.012f, 0.2f, 0.75f, 0.15f, 1600, false, false},  // synth lead
    {2, 0.300f, 0.5f, 0.80f, 0.60f, 1000, true, false},   // synth pad
    {2, 0.060f, 0.5f, 0.60f, 0.40f, 1400, true, false},   // synth effects
    {2, 0.004f, 0.8f, 0.05f, 0.25f, 2000, false, true},   // ethnic (plucked)
    {0, 0.003f, 0.3f, 0.00f, 0.10f, 3000, false, false},  // percussive
    {0, 0.060f, 0.5f, 0.50f, 0.30f, 1500, false, false},  // sound effects
}};

// PolyBLEP: takes the step out of a saw or square so high notes do not alias.
float blep(float t, float dt) {
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

float oscillator(int wave, float ph, float dt) {
    switch (wave) {
        case 0: return std::sin(2 * kPi * ph);
        case 1: return 4.0f * std::abs(ph - 0.5f) - 1.0f;
        case 2: return 2.0f * ph - 1.0f - blep(ph, dt);
        default: {
            float s = ph < 0.5f ? 1.0f : -1.0f;
            s += blep(ph, dt);
            float h = ph + 0.5f;
            h -= std::floor(h);
            return s - blep(h, dt);
        }
    }
}

class SynthMusicPlayer final : public MusicPlayer {
public:
    ~SynthMusicPlayer() override {
        if (stream_) SDL_DestroyAudioStream(stream_);
    }
    void setSongs(std::vector<Bytes> smfs) override {
        std::lock_guard<std::mutex> lock(mutex_);
        songs_.clear();
        for (const Bytes& b : smfs) {
            Song s = parseSmf(b);
            if (!s.events.empty()) songs_.push_back(std::move(s));
        }
        song_ = 0;
        restart();
    }
    void start() override {
        if (!stream_) {
            SDL_AudioSpec spec{SDL_AUDIO_F32, 2, kRate};
            stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, &SynthMusicPlayer::feed, this);
            if (!stream_) return;
        }
        playing_ = true;
        SDL_ResumeAudioStreamDevice(stream_);
    }
    void stop() override {
        playing_ = false;
        if (stream_) SDL_PauseAudioStreamDevice(stream_);
        std::lock_guard<std::mutex> lock(mutex_);
        for (Voice& v : voices_) v.on = false;
    }
    void update() override {}  // the audio thread moves on by itself
    int current() const override { return playing_ && !songs_.empty() ? static_cast<int>(song_ % songs_.size()) : -1; }
    void suspend(bool away) override {
        if (away) {
            if (stream_) SDL_DestroyAudioStream(stream_);
            stream_ = nullptr;
        } else if (playing_) {
            start();
        }
    }
    void play(std::size_t index) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (songs_.empty()) return;
            song_ = index % songs_.size();
            restart();
        }
        start();
    }
    // Without a device: the next `frames` stereo frames of the songs.
    std::vector<float> renderOffline(int frames) {
        playing_ = true;
        std::vector<float> out(static_cast<std::size_t>(frames) * 2);
        render(out.data(), frames);
        return out;
    }
    void setVolume(int v) override { volume_ = std::clamp(v, 0, 100) / 100.0f; }

private:
    static void SDLCALL feed(void* self, SDL_AudioStream* stream, int additional, int) {
        auto* p = static_cast<SynthMusicPlayer*>(self);
        const int frames = additional / static_cast<int>(2 * sizeof(float));
        if (frames <= 0) return;
        std::vector<float> buf(static_cast<std::size_t>(frames) * 2);
        p->render(buf.data(), frames);
        SDL_PutAudioStreamData(stream, buf.data(), static_cast<int>(buf.size() * sizeof(float)));
    }

    void restart() {
        next_ = 0, tick_ = 0, tickFrac_ = 0, tempo_ = 500000;
        for (Channel& c : channels_) c = Channel{};
        for (Voice& v : voices_) v.on = false;
    }

    void noteOn(int ch, int note, int vel) {
        if (vel == 0) return noteOff(ch, note);
        // A free voice, else the quietest.
        Voice* v = &voices_[0];
        for (Voice& o : voices_) {
            if (!o.on) {
                v = &o;
                break;
            }
            if (o.env * o.velocity < v->env * v->velocity) v = &o;
        }
        *v = Voice{};
        v->on = v->held = true;
        v->channel = ch, v->note = note, v->velocity = static_cast<float>(vel) / 127.0f;
        v->drum = ch == 9;
        v->family = std::clamp(channels_[static_cast<std::size_t>(ch)].program / 8, 0, 15);
        v->freq = 440.0f * std::pow(2.0f, static_cast<float>(note - 69) / 12.0f);
    }
    void noteOff(int ch, int note) {
        for (Voice& v : voices_)
            if (v.on && v.held && v.channel == ch && v.note == note) {
                v.held = false;
                if (!channels_[static_cast<std::size_t>(ch)].sustain) v.released = true;
            }
    }
    void apply(const Event& e) {
        if (e.status == 0xFF) {
            tempo_ = e.tempo ? e.tempo : 500000;
            return;
        }
        const int ch = e.status & 0x0F;
        Channel& c = channels_[static_cast<std::size_t>(ch)];
        switch (e.status & 0xF0) {
            case 0x90: noteOn(ch, e.a, e.b); break;
            case 0x80: noteOff(ch, e.a); break;
            case 0xC0: c.program = e.a; break;
            case 0xE0: c.bend = (static_cast<float>(e.b << 7 | e.a) - 8192.0f) / 8192.0f * 2.0f; break;
            case 0xB0:
                switch (e.a) {
                    case 7: c.volume = static_cast<float>(e.b) / 127.0f; break;
                    case 10: c.pan = static_cast<float>(e.b) / 127.0f; break;
                    case 11: c.expression = static_cast<float>(e.b) / 127.0f; break;
                    case 64:
                        c.sustain = e.b >= 64;
                        if (!c.sustain)
                            for (Voice& v : voices_)
                                if (v.on && v.channel == ch && !v.held) v.released = true;
                        break;
                    case 120: case 123:
                        for (Voice& v : voices_)
                            if (v.on && v.channel == ch) v.released = true;
                        break;
                    default: break;
                }
                break;
            default: break;
        }
    }

    // One voice's next sample (mono).
    float sample(Voice& v) {
        const float dt = 1.0f / kRate;
        v.time += dt;
        float s;
        if (v.drum) {
            // General MIDI drums: bass drums and toms are pitch sweeps, snares
            // noise with a body, hats and cymbals filtered noise kept quiet;
            // other percussion a short soft knock.
            const int n = v.note;
            float decay = 0.08f, tone = 0, gain = 0.5f;
            auto noise = [&] {
                rng_ = rng_ * 1664525u + 1013904223u;
                return static_cast<float>(rng_ >> 9) / static_cast<float>(1 << 23) * 2.0f - 1.0f;
            };
            auto band = [&](float x, float fc) {  // a band-pass around fc
                const float k = 2.0f * std::sin(kPi * std::min(fc, 9000.0f) / kRate);
                v.lp += k * v.bp;
                v.bp += k * (x - v.lp - 1.2f * v.bp);
                return v.bp;
            };
            if (n == 35 || n == 36) {  // bass drum
                decay = 0.22f, gain = 0.9f;
                v.phase += (50.0f + 100.0f * std::exp(-v.time * 35.0f)) * dt;
                tone = std::sin(2 * kPi * v.phase);
            } else if (n == 38 || n == 40) {  // snare
                decay = 0.14f, gain = 0.45f;
                v.phase += 180.0f * dt;
                tone = 0.6f * band(noise(), 2500.0f) + 0.5f * std::sin(2 * kPi * v.phase) * std::exp(-v.time * 30.0f);
            } else if (n == 42 || n == 44 || n == 46) {  // hi-hats
                decay = n == 46 ? 0.2f : 0.04f, gain = 0.18f;
                tone = band(noise(), 7000.0f);
            } else if (n == 49 || n == 51 || n == 52 || n == 53 || n == 55 || n == 57 || n == 59) {  // cymbals
                decay = 0.6f, gain = 0.12f;
                tone = band(noise(), 5000.0f);
            } else if ((n >= 41 && n <= 50) || (n >= 60 && n <= 66)) {  // toms, bongos, congas, timbales
                decay = 0.25f, gain = 0.6f;
                const float base = n >= 60 ? 180.0f + 25.0f * static_cast<float>(n - 60) : 70.0f + 12.0f * static_cast<float>(n - 41);
                v.phase += (base + 40.0f * std::exp(-v.time * 20.0f)) * dt;
                tone = std::sin(2 * kPi * v.phase);
            } else {  // other percussion: a short knock
                decay = 0.06f, gain = 0.3f;
                v.phase += (300.0f + 10.0f * static_cast<float>(n % 24)) * dt;
                tone = std::sin(2 * kPi * v.phase);
            }
            const float amp = std::exp(-v.time / decay) * std::min(1.0f, v.time * 500.0f);
            if (v.time > 0.01f && amp < 0.001f) v.on = false;
            return tone * amp * v.velocity * gain * 0.5f;
        }
        const Timbre& t = kTimbres[static_cast<std::size_t>(v.family)];
        // Envelope: attack, decay to the sustain level, release.
        if (v.released) {
            v.env -= dt / std::max(0.01f, t.release) * std::max(v.env, 0.05f) * 3.0f;
            if (v.env <= 0.001f) {
                v.on = false;
                return 0;
            }
        } else if (v.time < std::max(t.attack, 0.003f)) {
            v.env = v.time / std::max(t.attack, 0.003f);
        } else {
            const float k = std::exp(-(v.time - t.attack) / std::max(0.01f, t.decay));
            v.env = t.sustain + (1.0f - t.sustain) * k;
            if (t.sustain == 0 && v.env < 0.001f) v.on = false;
        }
        const Channel& c = channels_[static_cast<std::size_t>(v.channel)];
        const float f = v.freq * std::pow(2.0f, c.bend / 12.0f);
        const float inc = f * dt;
        v.phase += inc;
        v.phase -= std::floor(v.phase);
        s = oscillator(t.wave, v.phase, inc);
        if (t.detune) {  // a second one 0.6 % higher: an ensemble, not a buzz
            v.phase2 += inc * 1.006f;
            v.phase2 -= std::floor(v.phase2);
            s = 0.5f * (s + oscillator(t.wave, v.phase2, inc * 1.006f));
        }
        // A two-pole low-pass (state variable): softer when quieter, and for
        // plucked sounds closing with the envelope.
        float fc = std::min(t.cutoff * (0.5f + 0.5f * v.velocity), 6.0f * f);
        if (t.pluck) fc *= 0.3f + 0.7f * v.env;
        fc = std::clamp(fc, 60.0f, 8000.0f);
        const float k = 2.0f * std::sin(kPi * fc / kRate);
        v.lp += k * v.bp;
        v.bp += k * (s - v.lp - 0.9f * v.bp);
        return v.lp * v.env * v.velocity * 0.22f;
    }

    void render(float* out, int frames) {
        std::lock_guard<std::mutex> lock(mutex_);
        std::fill(out, out + frames * 2, 0.0f);
        if (!playing_ || songs_.empty()) return;
        for (int i = 0; i < frames; ++i) {
            // The song's clock: ticks per sample from the tempo.
            Song& song = songs_[song_ % songs_.size()];
            tickFrac_ += static_cast<double>(song.division) * 1e6 / static_cast<double>(tempo_) / kRate;
            while (tickFrac_ >= 1.0) tickFrac_ -= 1.0, ++tick_;
            while (next_ < song.events.size() && song.events[next_].tick <= tick_) apply(song.events[next_++]);
            if (next_ >= song.events.size()) {
                bool sounding = false;
                for (const Voice& v : voices_) sounding |= v.on;
                if (!sounding) {  // the next song
                    song_ = after(song_ % songs_.size(), songs_.size());
                    restart();
                }
            }
            float l = 0, r = 0;
            for (Voice& v : voices_) {
                if (!v.on) continue;
                const Channel& c = channels_[static_cast<std::size_t>(v.channel)];
                const float s = sample(v) * c.volume * c.expression;
                l += s * std::sqrt(1.0f - c.pan), r += s * std::sqrt(c.pan);
            }
            // A gentle limiter.
            out[2 * i] = std::tanh(1.6f * l * volume_);
            out[2 * i + 1] = std::tanh(1.6f * r * volume_);
        }
    }

    SDL_AudioStream* stream_ = nullptr;
    std::mutex mutex_;
    std::vector<Song> songs_;
    std::size_t song_ = 0, next_ = 0;
    std::uint64_t tick_ = 0;
    double tickFrac_ = 0;
    u32 tempo_ = 500000;
    std::array<Channel, 16> channels_{};
    std::array<Voice, kVoices> voices_{};
    std::atomic<bool> playing_{false};
    std::atomic<float> volume_{1.0f};
    u32 rng_ = 12345;
};

}  // namespace

std::unique_ptr<MusicPlayer> createSynthMusicPlayer() { return std::make_unique<SynthMusicPlayer>(); }

std::vector<float> renderSynth(const Bytes& smf, int frames) {
    SynthMusicPlayer p;
    p.setSongs({smf});
    return p.renderOffline(frames);
}

}  // namespace s2
