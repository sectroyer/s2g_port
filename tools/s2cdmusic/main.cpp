// SPDX-License-Identifier: GPL-3.0-or-later
// Imports the CD music of a game folder (its CD image) into MP3 files, as
// S2G_Port does on its first start.
#include "audio/cd_music.h"
#include "formats/cd_image.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::fprintf(stderr, "usage: s2cdmusic GAME_DIR OUT_DIR\n");
        return 2;
    }
    auto image = s2::findCdImage(argv[1]);
    if (!image) {
        std::fprintf(stderr, "no CD image (.cue or .ins with its tracks) in %s\n", argv[1]);
        return 1;
    }
    std::printf("%s:\n", image->cue.string().c_str());
    for (const s2::CdTrack& t : image->tracks) {
        const unsigned secs = static_cast<unsigned>(t.length / 2352 / s2::kCdFramesPerSecond);
        std::printf("  track %02d %s %u:%02u\n", t.number, t.audio ? "audio" : "data ", secs / 60, secs % 60);
    }
    std::atomic<int> progress{0};
    std::atomic<bool> ok{false}, done{false};
    const auto start = std::chrono::steady_clock::now();
    std::thread work([&] { ok = s2::importCdMusic(argv[1], argv[2], &progress), done = true; });
    while (!done) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        std::printf("\r%3d%%", progress.load() / 10), std::fflush(stdout);
    }
    work.join();
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("\r%s in %.1f s\n", ok.load() ? "imported" : "failed", secs);
    for (const auto& f : s2::importedCdTracks(argv[2])) std::printf("  %s\n", f.string().c_str());
    return ok ? 0 : 1;
}
