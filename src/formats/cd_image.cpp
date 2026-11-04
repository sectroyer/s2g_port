// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/cd_image.h"

#include "core/vfs.h"

#include <cstdio>

#include <fstream>
#include <sstream>
#include <system_error>

namespace s2 {

namespace fs = std::filesystem;

namespace {

// "FILE "name with spaces.bin" BINARY" -> the name.
std::string quotedOrWord(std::istringstream& in) {
    in >> std::ws;
    std::string out;
    if (in.peek() == '"') {
        in.get();
        std::getline(in, out, '"');
    } else {
        in >> out;
    }
    return out;
}

// "mm:ss:ff" -> frames.
u64 msf(const std::string& s) {
    unsigned m = 0, sec = 0, f = 0;
    if (std::sscanf(s.c_str(), "%u:%u:%u", &m, &sec, &f) != 3) return 0;
    return (static_cast<u64>(m) * 60 + sec) * kCdFramesPerSecond + f;
}

}  // namespace

std::vector<CdTrack> parseCueSheet(std::string_view text, u64 (*fileSize)(const std::string&, void*), void* ctx) {
    std::vector<CdTrack> tracks;
    std::string file;
    std::istringstream lines{std::string(text)};
    for (std::string line; std::getline(lines, line);) {
        std::istringstream in(line);
        std::string word;
        in >> word;
        word = toLowerAscii(word);
        if (word == "file") {
            file = quotedOrWord(in);
        } else if (word == "track") {
            CdTrack t;
            std::string mode;
            in >> t.number >> mode;
            mode = toLowerAscii(mode);
            t.audio = mode == "audio";
            t.sectorSize = mode.size() > 6 && mode.compare(mode.size() - 4, 4, "2048") == 0 ? 2048 : 2352;
            t.file = file;
            t.length = ~u64{0};  // the start is not known before INDEX 01
            tracks.push_back(t);
        } else if (word == "index" && !tracks.empty()) {
            int n = -1;
            std::string at;
            in >> n >> at;
            if (n == 1) tracks.back().offset = msf(at) * static_cast<u64>(tracks.back().sectorSize);
        }
    }
    // Each track runs to the next one in its file, the last to the file's end.
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        CdTrack& t = tracks[i];
        u64 end = 0;
        if (i + 1 < tracks.size() && tracks[i + 1].file == t.file) end = tracks[i + 1].offset;
        else if (fileSize) end = fileSize(t.file, ctx);
        t.length = end > t.offset ? end - t.offset : 0;
    }
    return tracks;
}

std::optional<CdImage> findCdImage(const fs::path& gameDir) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(gameDir, ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string ext = toLowerAscii(e.path().extension().string());
        if (ext != ".cue" && ext != ".ins") continue;
        std::ifstream in(e.path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        if (toLowerAscii(text.str()).find("track") == std::string::npos) continue;
        CdImage img;
        img.cue = e.path();
        // The binary files, next to the cue sheet, in any letter case.
        auto resolve = [&](const std::string& name) -> fs::path {
            const fs::path direct = gameDir / name;
            if (fs::exists(direct, ec)) return direct;
            for (const auto& f : fs::directory_iterator(gameDir, ec))
                if (toLowerAscii(f.path().filename().string()) == toLowerAscii(fs::path(name).filename().string())) return f.path();
            return {};
        };
        struct Ctx {
            decltype(resolve)* resolve;
        } ctx{&resolve};
        img.tracks = parseCueSheet(text.str(), [](const std::string& name, void* c) -> u64 {
            std::error_code err;
            const fs::path p = (*static_cast<Ctx*>(c)->resolve)(name);
            if (p.empty()) return 0;
            const auto size = fs::file_size(p, err);
            return err ? 0 : static_cast<u64>(size);
        }, &ctx);
        for (const CdTrack& t : img.tracks) img.files.push_back(resolve(t.file));
        bool anyAudio = false;
        for (std::size_t i = 0; i < img.tracks.size(); ++i) anyAudio |= img.tracks[i].audio && !img.files[i].empty() && img.tracks[i].length > 0;
        if (anyAudio) return img;
    }
    return std::nullopt;
}

}  // namespace s2
