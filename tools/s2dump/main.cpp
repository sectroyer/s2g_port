// SPDX-License-Identifier: GPL-3.0-or-later
// s2dump — inspect, verify and export original Settlers II assets.
//
//   s2dump [--game-dir DIR] verify
//   s2dump [--game-dir DIR] info   <game-relative path>
//   s2dump [--game-dir DIR] export <game-relative path> <out dir> [--palette <rel path>]
//   s2dump [--game-dir DIR] export-all <out dir>
//   s2dump [--game-dir DIR] ios-folder <out dir>

#include "audio/cd_music.h"
#include "core/config.h"
#include "core/text_encoding.h"
#include "core/vfs.h"
#include "formats/archive.h"
#include "formats/bob.h"
#include "formats/iff.h"
#include "formats/map.h"
#include "formats/text.h"
#include "formats/anim.h"
#include "sim/game.h"
#include "png.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <cinttypes>
#include <iostream>
#include <map>
#include <optional>
#include <string>

namespace fs = s2::fs;
using namespace s2;
using namespace s2dump;

namespace {

constexpr const char* kDefaultPalette = "GFX/PALETTE/PAL5.BBM";
constexpr int kPcmSampleRate = 11025;

enum class Kind { Lst, IdxDat, Bob, Iff, Map, Text, Font, Skip };

std::string extensionOf(const std::string& path) {
    auto dot = path.find_last_of('.');
    return dot == std::string::npos ? "" : toLowerAscii(path.substr(dot + 1));
}

Kind classify(const std::string& rel) {
    std::string ext = extensionOf(rel);
    std::string lower = toLowerAscii(rel);
    if (lower.rfind("drivers/", 0) == 0) return Kind::Skip;
    if (ext == "lst") return Kind::Lst;
    if (ext == "idx") return Kind::IdxDat;
    if (ext == "bob") return Kind::Bob;
    if (ext == "bbm" || ext == "lbm") return Kind::Iff;
    if (ext == "wld" || ext == "swd") return Kind::Map;
    if (ext == "eng") return Kind::Text;
    if (ext == "fnt") return Kind::Font;
    return Kind::Skip;
}

std::string datPathFor(const std::string& idxRel) { return idxRel.substr(0, idxRel.size() - 3) + "DAT"; }

struct Context {
    Vfs vfs;
    Palette defaultPalette;
};

Palette loadPalette(const Vfs& vfs, const std::string& rel) {
    IffImage img = parseIff(vfs.read(rel));
    if (!img.palette) throw FormatError(rel + " has no palette");
    return *img.palette;
}

// ---- summaries -----------------------------------------------------------

std::string summarize(const ItemArchive& a) {
    std::map<std::string, int> counts;
    std::size_t used = 0;
    for (const auto& it : a.items) {
        if (std::holds_alternative<std::monostate>(it)) continue;
        ++used;
        ++counts[itemTypeName(itemTypeOf(it))];
    }
    std::string s = std::to_string(a.items.size()) + " slots, " + std::to_string(used) + " used:";
    for (const auto& [k, v] : counts) s += " " + k + "=" + std::to_string(v);
    return s;
}

std::string describe(const Context& ctx, const std::string& rel, Kind kind) {
    switch (kind) {
        case Kind::Lst: {
            Bytes d = ctx.vfs.read(rel);
            if (!isLst(d)) return "not an item archive (skipped)";
            return summarize(parseLst(d));
        }
        case Kind::IdxDat: return summarize(parseIdxDat(ctx.vfs.read(rel), ctx.vfs.read(datPathFor(rel))));
        case Kind::Bob: {
            BobSet b = parseBob(ctx.vfs.read(rel));
            return std::to_string(b.bodies.size()) + " bodies, " + std::to_string(b.overlays.size()) + " overlays, " +
                   std::to_string(b.links.size()) + " links";
        }
        case Kind::Iff: {
            IffImage img = parseIff(ctx.vfs.read(rel));
            return std::to_string(img.width) + "x" + std::to_string(img.height) + (img.palette ? " +palette" : "");
        }
        case Kind::Map: {
            MapFile m = parseMap(ctx.vfs.read(rel));
            return "'" + gameTextToUtf8(m.title) + "' " + std::to_string(m.width) + "x" + std::to_string(m.height) +
                   " landscape=" + std::to_string(m.landscape) + " players=" + std::to_string(m.players) +
                   " animals=" + std::to_string(m.animals.size());
        }
        case Kind::Text: {
            Bytes d = ctx.vfs.read(rel);
            if (!isTextArchive(d)) return "plain text, " + std::to_string(d.size()) + " bytes";
            return std::to_string(parseTextArchive(d).strings.size()) + " strings";
        }
        case Kind::Font: {
            Item it = parseSingleItem(ctx.vfs.read(rel));
            const Font* f = std::get_if<Font>(&it);
            if (!f) throw FormatError("not a font");
            int n = 0;
            for (const auto& g : f->glyphs) n += g.has_value();
            return "font " + std::to_string(f->dx) + "x" + std::to_string(f->dy) + ", " + std::to_string(n) + " glyphs";
        }
        case Kind::Skip: break;
    }
    return "skipped";
}

// ---- export --------------------------------------------------------------

void writeFile(const fs::path& p, const void* data, std::size_t n) {
    std::ofstream out(p, std::ios::binary);
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(n));
}

void writeWav(const fs::path& p, const Bytes& pcm) {
    auto u32le = [](std::string& s, u32 v) {
        for (int i = 0; i < 4; ++i) s += static_cast<char>((v >> (8 * i)) & 0xFF);
    };
    auto u16le = [](std::string& s, u16 v) {
        s += static_cast<char>(v & 0xFF);
        s += static_cast<char>(v >> 8);
    };
    std::string h = "RIFF";
    u32le(h, static_cast<u32>(36 + pcm.size()));
    h += "WAVEfmt ";
    u32le(h, 16);
    u16le(h, 1);
    u16le(h, 1);
    u32le(h, kPcmSampleRate);
    u32le(h, kPcmSampleRate);
    u16le(h, 1);
    u16le(h, 8);
    h += "data";
    u32le(h, static_cast<u32>(pcm.size()));
    std::ofstream out(p, std::ios::binary);
    out.write(h.data(), static_cast<std::streamsize>(h.size()));
    out.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
}

void exportBitmap(const fs::path& p, const Bitmap& b, const Palette& pal) {
    writePng(p, b.width, b.height, bitmapToRgba(b, pal));
}

void exportFont(const fs::path& dir, const std::string& base, const Font& f, const Palette& pal) {
    // One sheet: 16 glyphs per row.
    int cellW = 0, cellH = 0;
    for (const auto& g : f.glyphs)
        if (g) cellW = std::max(cellW, g->width), cellH = std::max(cellH, g->height);
    if (cellW == 0) return;
    cellW += 2, cellH += 2;
    int sheetW = cellW * 16, sheetH = cellH * 16;
    std::vector<u8> rgba(static_cast<std::size_t>(sheetW * sheetH) * 4, 0);
    for (int c = 0; c < 256; ++c) {
        const auto& g = f.glyphs[static_cast<std::size_t>(c)];
        if (!g) continue;
        auto px = bitmapToRgba(*g, pal);
        int ox = (c % 16) * cellW + 1, oy = (c / 16) * cellH + 1;
        for (int y = 0; y < g->height; ++y)
            for (int x = 0; x < g->width; ++x)
                for (int k = 0; k < 4; ++k)
                    rgba[static_cast<std::size_t>(((oy + y) * sheetW + ox + x) * 4 + k)] =
                        px[static_cast<std::size_t>((y * g->width + x) * 4 + k)];
    }
    writePng(dir / (base + "_font.png"), sheetW, sheetH, rgba);
}

int exportArchive(const fs::path& dir, const ItemArchive& a, const Palette& defaultPal) {
    // Archives that carry their own palette (map object LSTs) use it.
    Palette pal = defaultPal;
    for (const auto& it : a.items)
        if (const Palette* p = std::get_if<Palette>(&it)) {
            pal = *p;
            break;
        }
    fs::create_directories(dir);
    int n = 0;
    for (std::size_t i = 0; i < a.items.size(); ++i) {
        char num[16];
        std::snprintf(num, sizeof num, "%04u", static_cast<unsigned>(i % 10000));
        std::string base = num;
        if (!a.names.empty()) base += "_" + a.names[i];
        const Item& it = a.items[i];
        if (const Bitmap* b = std::get_if<Bitmap>(&it)) {
            exportBitmap(dir / (base + "_" + itemTypeName(b->source) + ".png"), *b, pal);
        } else if (const Font* f = std::get_if<Font>(&it)) {
            exportFont(dir, base, *f, pal);
        } else if (const Sound* s = std::get_if<Sound>(&it)) {
            if (s->kind == Sound::Kind::Pcm8) writeWav(dir / (base + ".wav"), s->data);
            else writeFile(dir / (base + (s->kind == Sound::Kind::Xmidi ? ".xmi" : ".bin")), s->data.data(), s->data.size());
        } else if (const Palette* p = std::get_if<Palette>(&it)) {
            Bytes idx(256);
            for (int k = 0; k < 256; ++k) idx[static_cast<std::size_t>(k)] = static_cast<u8>(k);
            writePng(dir / (base + "_palette.png"), 16, 16, indexedToRgba(idx, *p));
        } else {
            continue;
        }
        ++n;
    }
    return n;
}

// Rough terrain preview: one pixel per node, colored by terrain class, lit by altitude.
void exportMapPreview(const fs::path& p, const MapFile& m) {
    static const Rgb kTerrain[24] = {
        {0, 128, 0},     {200, 200, 200}, {240, 240, 255}, {60, 90, 60},  {20, 60, 200},  {210, 190, 100},
        {130, 130, 60},  {90, 140, 50},   {50, 160, 50},   {40, 150, 40}, {30, 140, 30},  {120, 110, 90},
        {140, 120, 100}, {150, 130, 110}, {100, 160, 60},  {80, 80, 80},  {60, 170, 60},  {70, 70, 70},
        {200, 40, 20},   {160, 160, 160}, {20, 60, 200},   {200, 200, 200}, {120, 120, 120}, {100, 100, 100},
    };
    std::vector<u8> rgba(static_cast<std::size_t>(m.width * m.height) * 4);
    for (int y = 0; y < m.height; ++y)
        for (int x = 0; x < m.width; ++x) {
            int t = m.at(MapFile::TerrainRsu, x, y) & 0x3F;
            Rgb c = kTerrain[t % 24];
            int alt = m.at(MapFile::Altitude, x, y);
            int light = 70 + alt * 6;
            auto shade = [&](u8 v) { return static_cast<u8>(std::min(255, v * light / 100)); };
            u8* o = &rgba[static_cast<std::size_t>((y * m.width + x) * 4)];
            o[0] = shade(c.r), o[1] = shade(c.g), o[2] = shade(c.b), o[3] = 255;
        }
    writePng(p, m.width, m.height, rgba);
}

void exportMap(const fs::path& dir, const std::string& base, const MapFile& m) {
    fs::create_directories(dir);
    exportMapPreview(dir / (base + "_preview.png"), m);
    std::ofstream info(dir / (base + "_info.txt"));
    info << "title: " << gameTextToUtf8(m.title) << "\nauthor: " << gameTextToUtf8(m.author) << "\nsize: " << m.width
         << "x" << m.height << "\nlandscape: " << m.landscape << "\nplayers: " << m.players << "\n";
    for (int i = 0; i < MapFile::kMaxPlayers; ++i)
        if (m.hqX[static_cast<std::size_t>(i)] != 0xFFFF)
            info << "hq" << i << ": " << m.hqX[static_cast<std::size_t>(i)] << "," << m.hqY[static_cast<std::size_t>(i)]
                 << " nation " << m.nation[static_cast<std::size_t>(i)] << "\n";
    info << "animals: " << m.animals.size() << "\n";
    for (int l = 0; l < MapFile::kLayers; ++l) {
        std::map<int, int> hist;
        for (u8 v : m.layers[static_cast<std::size_t>(l)]) ++hist[v];
        info << "layer " << l << ":";
        for (const auto& [v, c] : hist) info << " " << v << "x" << c;
        info << "\n";
    }
}

int exportOne(const Context& ctx, const std::string& rel, const fs::path& outDir, const Palette& pal) {
    Kind kind = classify(rel);
    std::string base = fs::path(rel).stem().string();
    switch (kind) {
        case Kind::Lst: {
            Bytes d = ctx.vfs.read(rel);
            if (!isLst(d)) return 0;
            return exportArchive(outDir / base, parseLst(d), pal);
        }
        case Kind::IdxDat:
            return exportArchive(outDir / base, parseIdxDat(ctx.vfs.read(rel), ctx.vfs.read(datPathFor(rel))), pal);
        case Kind::Bob: {
            BobSet b = parseBob(ctx.vfs.read(rel));
            fs::path dir = outDir / base;
            fs::create_directories(dir / "bodies");
            fs::create_directories(dir / "overlays");
            for (std::size_t i = 0; i < b.bodies.size(); ++i)
                exportBitmap(dir / "bodies" / (std::to_string(i) + ".png"), b.bodies[i], pal);
            for (std::size_t i = 0; i < b.overlays.size(); ++i)
                if (b.overlayUsed[i]) exportBitmap(dir / "overlays" / (std::to_string(i) + ".png"), b.overlays[i], pal);
            return static_cast<int>(b.bodies.size() + b.overlays.size());
        }
        case Kind::Iff: {
            IffImage img = parseIff(ctx.vfs.read(rel));
            fs::create_directories(outDir);
            writePng(outDir / (base + ".png"), img.width, img.height, indexedToRgba(img.pixels, img.palette ? *img.palette : pal));
            return 1;
        }
        case Kind::Map: exportMap(outDir, base, parseMap(ctx.vfs.read(rel))); return 1;
        case Kind::Text: {
            Bytes d = ctx.vfs.read(rel);
            fs::create_directories(outDir);
            std::ofstream out(outDir / (base + ".txt"));
            if (!isTextArchive(d)) {
                out << gameTextToUtf8(std::string(d.begin(), d.end()));
                return 1;
            }
            TextArchive t = parseTextArchive(d);
            for (std::size_t i = 0; i < t.strings.size(); ++i)
                if (t.strings[i]) out << i << "\t" << gameTextToUtf8(*t.strings[i]) << "\n";
            return 1;
        }
        case Kind::Font: {
            Item it = parseSingleItem(ctx.vfs.read(rel));
            fs::create_directories(outDir);
            if (const Font* f = std::get_if<Font>(&it)) exportFont(outDir, base, *f, pal);
            return 1;
        }
        case Kind::Skip: break;
    }
    return 0;
}

std::vector<std::string> allGameFiles(const fs::path& root) {
    std::vector<std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(root)) {
        if (!e.is_regular_file()) continue;
        out.push_back(fs::relative(e.path(), root).generic_string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

int cmdVerify(const Context& ctx) {
    int ok = 0, failed = 0, skipped = 0;
    for (const auto& rel : allGameFiles(ctx.vfs.root())) {
        Kind kind = classify(rel);
        if (kind == Kind::Skip) {
            ++skipped;
            continue;
        }
        try {
            std::string s = describe(ctx, rel, kind);
            std::printf("ok    %-36s %s\n", rel.c_str(), s.c_str());
            ++ok;
        } catch (const std::exception& e) {
            std::printf("FAIL  %-36s %s\n", rel.c_str(), e.what());
            ++failed;
        }
    }
    std::printf("\n%d parsed, %d failed, %d skipped (no parser)\n", ok, failed, skipped);
    return failed == 0 ? 0 : 1;
}

// The game folder to copy onto an iPad (or any device without the CD image):
// only what the port reads, and the CD's music already converted (music/).
int cmdIosFolder(const Context& ctx, const fs::path& out) {
    static const char* const kNeeded[] = {"s2.exe", "data", "gfx", "video", "worlds", "readme.txt"};
    fs::create_directories(out);
    int copied = 0;
    for (const auto& e : fs::directory_iterator(ctx.vfs.root())) {
        const std::string name = toLowerAscii(e.path().filename().string());
        if (std::find(std::begin(kNeeded), std::end(kNeeded), name) == std::end(kNeeded)) continue;
        fs::copy(e.path(), out / e.path().filename(),
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        std::printf("copied %s\n", e.path().filename().string().c_str());
        ++copied;
    }
    if (copied == 0) {
        std::fprintf(stderr, "nothing to copy\n");
        return 1;
    }
    std::printf("converting the CD's music (takes a minute)...\n");
    if (importCdMusic(ctx.vfs.root(), out / "music"))
        std::printf("music: %zu tracks\n", importedCdTracks(out / "music").size());
    else
        std::printf("no CD image in the game folder: the game plays its MIDI songs\n");
    std::printf("done: copy the contents of %s to the app's files\n", out.string().c_str());
    return 0;
}

// A whole game played by computer players only, its state hash every 1000
// steps: the same lines on two systems mean the game runs the same on both,
// as network play needs.
int cmdSimHash(Context& ctx, const std::string& mapPath, int steps, std::uint32_t seed) {
    MapFile m = parseMap(ctx.vfs.read(mapPath));
    Game g(m, seed);
    if (auto d = ctx.vfs.tryRead("DATA/ANIMDAT/ROM_ANIM.DAT")) {
        static Animations anims = parseAnimations(*d);
        g.setAnimations(&anims);
    }
    for (const auto& hq : g.headquarters()) g.startClassicAi(hq.player, 0);
    for (int t = 1; t <= steps; ++t) {
        g.tick();
        if (t % 1000 == 0 || t == steps) std::printf("%d %016" PRIx64 "\n", t, g.stateHash());
    }
    return 0;
}

int usage() {
    std::fprintf(stderr,
                 "usage: s2dump [--game-dir DIR] <command>\n"
                 "  verify                         parse every known asset file\n"
                 "  info <path>                    describe one file (game-relative path)\n"
                 "  export <path> <outdir>         export one file to PNG/WAV/TXT\n"
                 "  export-all <outdir>            export everything\n"
                 "  ios-folder <outdir>            the game's files and converted CD music, ready\n"
                 "                                 to copy onto an iPad\n"
                 "  sim-hash <map> <steps> [seed]  play the map with computer players only and\n"
                 "                                 print the game's state hash every 1000 steps\n"
                 "options: --palette <path>        palette for images without one (default %s)\n",
                 kDefaultPalette);
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    std::optional<fs::path> gameDir;
    std::string paletteRel = kDefaultPalette;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--game-dir" && i + 1 < argc) gameDir = argv[++i];
        else if (a == "--palette" && i + 1 < argc) paletteRel = argv[++i];
        else if (a == "-h" || a == "--help") return usage();
        else args.push_back(a);
    }
    if (args.empty()) return usage();

    auto dir = findGameDir(gameDir);
    if (!dir) {
        std::fprintf(stderr, "no game dir: use --game-dir, S2_GAME_DIR or %s\n", configFilePath().string().c_str());
        return 2;
    }
    GameDirCheck check = checkGameDir(*dir);
    if (!check.ok) {
        std::fprintf(stderr, "%s is not a Settlers II installation; missing:\n", dir->string().c_str());
        for (const auto& m : check.missing) std::fprintf(stderr, "  %s\n", m.c_str());
        return 2;
    }

    try {
        Context ctx{Vfs(*dir), {}};
        ctx.defaultPalette = loadPalette(ctx.vfs, paletteRel);
        const std::string& cmd = args[0];
        if (cmd == "verify") return cmdVerify(ctx);
        if (cmd == "info" && args.size() == 2) {
            std::printf("%s\n", describe(ctx, args[1], classify(args[1])).c_str());
            return 0;
        }
        if (cmd == "export" && args.size() == 3) {
            int n = exportOne(ctx, args[1], args[2], ctx.defaultPalette);
            std::printf("exported %d entries\n", n);
            return 0;
        }
        if (cmd == "ios-folder" && args.size() == 2) return cmdIosFolder(ctx, args[1]);
        if (cmd == "sim-hash" && (args.size() == 3 || args.size() == 4))
            return cmdSimHash(ctx, args[1], std::stoi(args[2]), args.size() == 4 ? static_cast<std::uint32_t>(std::stoul(args[3])) : 1);
        if (cmd == "export-all" && args.size() == 2) {
            int total = 0;
            for (const auto& rel : allGameFiles(ctx.vfs.root())) {
                if (classify(rel) == Kind::Skip) continue;
                fs::path sub = fs::path(args[1]) / fs::path(rel).parent_path();
                try {
                    total += exportOne(ctx, rel, sub, ctx.defaultPalette);
                } catch (const std::exception& e) {
                    std::fprintf(stderr, "FAIL %s: %s\n", rel.c_str(), e.what());
                }
            }
            std::printf("exported %d entries\n", total);
            return 0;
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return usage();
}
