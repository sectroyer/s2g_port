// SPDX-License-Identifier: GPL-3.0-or-later
#include "audio/cd_music.h"

#include "formats/cd_image.h"

extern "C" {
#include "layer3.h"
}

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace s2 {

namespace fs = std::filesystem;

namespace {

constexpr const char* kList = "tracks.txt";  // written last: the import is complete

std::string trackName(int number) {
    char name[32];
    std::snprintf(name, sizeof name, "track%02d.mp3", number);
    return name;
}

}  // namespace

Bytes encodeMp3(const s16* pcm, std::size_t frames, int kbps) {
    shine_config_t config;
    shine_set_config_mpeg_defaults(&config.mpeg);
    config.wave.channels = PCM_STEREO;
    config.wave.samplerate = 44100;
    config.mpeg.mode = JOINT_STEREO;
    config.mpeg.bitr = kbps;
    if (shine_check_config(config.wave.samplerate, config.mpeg.bitr) < 0) return {};
    shine_t enc = shine_initialise(&config);
    if (!enc) return {};
    const std::size_t pass = static_cast<std::size_t>(shine_samples_per_pass(enc));
    Bytes out;
    std::vector<s16> block(pass * 2);
    for (std::size_t at = 0; at < frames; at += pass) {
        const std::size_t n = std::min(pass, frames - at);
        std::fill(block.begin(), block.end(), s16{0});
        // The encoder plays 9/8 as loud as its input: scaled back so that the
        // MP3 is as loud as the CD (and full-scale music does not clip).
        for (std::size_t k = 0; k < 2 * n; ++k) block[k] = static_cast<s16>((pcm[2 * at + k] * 8 + (pcm[2 * at + k] < 0 ? -4 : 4)) / 9);
        int written = 0;
        const unsigned char* data = shine_encode_buffer_interleaved(enc, block.data(), &written);
        out.insert(out.end(), data, data + written);
    }
    int written = 0;
    const unsigned char* data = shine_flush(enc, &written);
    out.insert(out.end(), data, data + written);
    shine_close(enc);
    return out;
}

std::vector<fs::path> importedCdTracks(const fs::path& dir) {
    std::vector<fs::path> out;
    std::ifstream list(dir / kList);
    std::error_code ec;
    for (std::string name; std::getline(list, name);)
        if (!name.empty() && fs::exists(dir / name, ec)) out.push_back(dir / name);
    return out;
}

bool importCdMusic(const fs::path& gameDir, const fs::path& dir, std::atomic<int>* progress) {
    if (!importedCdTracks(dir).empty()) return true;
    auto image = findCdImage(gameDir);
    if (!image) return false;
    std::error_code ec;
    fs::create_directories(dir, ec);
    u64 total = 0, done = 0;
    for (const CdTrack& t : image->tracks)
        if (t.audio) total += t.length;
    std::ostringstream list;
    for (std::size_t i = 0; i < image->tracks.size(); ++i) {
        const CdTrack& t = image->tracks[i];
        if (!t.audio || image->files[i].empty() || t.length < 4) continue;
        // Audio sectors are 16-bit little-endian stereo samples at 44100 Hz.
        std::ifstream in(image->files[i], std::ios::binary);
        in.seekg(static_cast<std::streamoff>(t.offset));
        std::vector<s16> pcm(static_cast<std::size_t>(t.length / 4) * 2);
        std::vector<u8> raw(pcm.size() * 2);
        in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
        raw.resize(static_cast<std::size_t>(in.gcount()) & ~std::size_t{3});
        pcm.resize(raw.size() / 2);
        for (std::size_t k = 0; k < pcm.size(); ++k) pcm[k] = static_cast<s16>(raw[2 * k] | raw[2 * k + 1] << 8);
        Bytes mp3 = encodeMp3(pcm.data(), pcm.size() / 2);
        if (mp3.empty()) return false;
        const std::string name = trackName(t.number);
        std::ofstream out(dir / name, std::ios::binary);
        out.write(reinterpret_cast<const char*>(mp3.data()), static_cast<std::streamsize>(mp3.size()));
        if (!out) return false;
        list << name << '\n';
        done += t.length;
        if (progress && total) *progress = static_cast<int>(done * 1000 / total);
    }
    if (list.str().empty()) return false;
    std::ofstream out(dir / kList);
    out << list.str();
    return static_cast<bool>(out);
}

}  // namespace s2
