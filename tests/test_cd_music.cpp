// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"

#include "audio/cd_music.h"
#include "formats/cd_image.h"
#if S2_HAVE_SYNTH
#include "platform/music.h"
#endif

#include <cmath>
#include <cstdlib>
#include <filesystem>

using namespace s2;

TEST_CASE("cd image: a cue sheet's tracks") {
    const char* cue =
        "FILE \"GAME DISC.bin\" BINARY\r\n"
        "  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
        "  TRACK 02 AUDIO\r\n    INDEX 00 00:02:00\r\n    INDEX 01 00:02:21\r\n"
        "  TRACK 03 AUDIO\r\n    INDEX 01 01:00:00\r\n"
        "FILE \"other.bin\" BINARY\r\n  TRACK 04 AUDIO\r\n    INDEX 01 00:00:00\r\n";
    auto tracks = parseCueSheet(cue, [](const std::string& f, void*) -> u64 { return f == "other.bin" ? 2352 * 75 : 2352 * 75 * 70; }, nullptr);
    REQUIRE(tracks.size() == 4);
    CHECK(!tracks[0].audio);
    CHECK(tracks[0].file == "GAME DISC.bin");
    CHECK(tracks[0].length == (2 * 75 + 21) * 2352);
    CHECK(tracks[1].audio);
    CHECK(tracks[1].offset == (2 * 75 + 21) * 2352);
    CHECK(tracks[1].length == (60 * 75 - (2 * 75 + 21)) * 2352);
    CHECK(tracks[2].length == 10 * 75 * 2352);  // to the end of its file
    CHECK(tracks[3].file == "other.bin");
    CHECK(tracks[3].offset == 0);
    CHECK(tracks[3].length == 75 * 2352);
}

#if S2_HAVE_SYNTH
TEST_CASE("cd music: a tone survives the MP3 round trip") {
    const std::size_t frames = 44100;
    std::vector<s16> pcm(frames * 2);
    for (std::size_t i = 0; i < frames; ++i) {
        const double v = 8000 * std::sin(2 * 3.14159265358979 * 440 * static_cast<double>(i) / 44100);
        pcm[2 * i] = pcm[2 * i + 1] = static_cast<s16>(v);
    }
    Bytes mp3 = encodeMp3(pcm.data(), frames);
    CHECK(mp3.size() > 20000);  // about 192 kbit/s
    CHECK(mp3.size() < 30000);
    std::vector<s16> back = decodeMp3(mp3);
    REQUIRE(back.size() >= frames * 2 - 4 * 1152);
    // The same tone: the decoded samples match the original after the
    // encoder's delay, apart from a little noise.
    double best = 0;
    std::size_t bestLag = 0;
    for (std::size_t lag = 0; lag < 3000; ++lag) {
        double dot = 0, na = 0, nb = 0;
        for (std::size_t i = 4410; i < 30000; ++i) {
            const double x = pcm[2 * i], y = back[2 * (i + lag)];
            dot += x * y, na += x * x, nb += y * y;
        }
        const double c = dot / std::sqrt(na * nb);
        if (c > best) best = c, bestLag = lag;
    }
    double err = 0, sig = 0;
    for (std::size_t i = 4410; i < 30000; ++i) {
        const double x = pcm[2 * i], y = back[2 * (i + bestLag)];
        err += (x - y) * (x - y), sig += x * x;
    }
    MESSAGE("delay " << bestLag << ", correlation " << best << ", noise " << 10 * std::log10(err / sig) << " dB");
    CHECK(best > 0.99);
    CHECK(10 * std::log10(err / sig) < -30);  // as loud as the original, little noise
}

TEST_CASE("game: the CD's music is imported when the game folder has the CD") {
    const char* dir = std::getenv("S2_GAME_DIR");
    if (!dir || !*dir || !findCdImage(dir)) {
        MESSAGE("no CD image in the game folder, skipping");
        return;
    }
    const auto out = std::filesystem::temp_directory_path() / "s2g_cd_test";
    std::filesystem::remove_all(out);
    REQUIRE(importCdMusic(dir, out));
    auto tracks = importedCdTracks(out);
    MESSAGE(tracks.size() << " tracks imported");
    REQUIRE(!tracks.empty());
    std::uintmax_t total = 0;
    for (const auto& t : tracks) total += std::filesystem::file_size(t);
    MESSAGE("MP3 size: " << total / (1024 * 1024) << " MB");
    std::filesystem::remove_all(out);
}
#endif
