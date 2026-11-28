// SPDX-License-Identifier: GPL-3.0-or-later
// Integration tests against a real installation. Skipped unless S2_GAME_DIR is set.

#include "core/config.h"
#include <sstream>
#include <map>
#include "core/vfs.h"
#include "doctest/doctest.h"
#include "formats/archive.h"
#include "formats/bob.h"
#include "formats/iff.h"
#include "editor/edit_map.h"
#include "formats/map.h"
#include "formats/original_save.h"
#include "formats/text.h"
#include "sim/game.h"
#include "sim/build_quality.h"
#include "sim/classic_ai.h"
#include "sim/road_plan.h"
#include "sim/roads.h"

#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <set>
#include <optional>

using namespace s2;
namespace fs = s2::fs;

namespace {

std::optional<Vfs> gameVfs() {
    const char* dir = std::getenv("S2_GAME_DIR");
    if (!dir || !*dir) return std::nullopt;
    return Vfs(dir);
}

std::vector<std::string> filesWithExt(const Vfs& vfs, std::initializer_list<const char*> exts) {
    std::vector<std::string> out;
    for (const auto& e : fs::recursive_directory_iterator(vfs.root())) {
        if (!e.is_regular_file()) continue;
        std::string ext = toLowerAscii(e.path().extension().string());
        for (const char* x : exts)
            if (ext == x) out.push_back(fs::relative(e.path(), vfs.root()).generic_string());
    }
    return out;
}

}  // namespace

#define REQUIRE_GAME_DIR(vfs)                                   \
    auto vfs = gameVfs();                                       \
    if (!vfs) {                                                 \
        MESSAGE("S2_GAME_DIR not set, skipping");               \
        return;                                                 \
    }

TEST_CASE("game: installation passes the required-files check") {
    REQUIRE_GAME_DIR(vfs);
    GameDirCheck c = checkGameDir(vfs->root());
    for (const auto& m : c.missing) MESSAGE("missing: " << m);
    CHECK(c.ok);
}

TEST_CASE("game: every LST archive parses completely") {
    REQUIRE_GAME_DIR(vfs);
    int n = 0;
    for (const auto& rel : filesWithExt(*vfs, {".lst"})) {
        Bytes d = vfs->read(rel);
        if (!isLst(d)) continue;
        CAPTURE(rel);
        CHECK_NOTHROW(parseLst(d));
        ++n;
    }
    CHECK(n >= 50);
}

TEST_CASE("game: IDX/DAT archives") {
    REQUIRE_GAME_DIR(vfs);
    ItemArchive res = parseIdxDat(vfs->read("DATA/RESOURCE.IDX"), vfs->read("DATA/RESOURCE.DAT"));
    CHECK(res.size() == 57);
    auto f = res.find("font11");
    REQUIRE(f);
    REQUIRE(res.font(*f));
    CHECK(res.font(*f)->glyphs['A'].has_value());
    ItemArchive io = parseIdxDat(vfs->read("DATA/IO/IO.IDX"), vfs->read("DATA/IO/IO.DAT"));
    CHECK(io.size() == 264);
}

TEST_CASE("game: BOB figure sets") {
    REQUIRE_GAME_DIR(vfs);
    for (const char* f : {"DATA/BOBS/CARRIER.BOB", "DATA/BOBS/CARRIER2.BOB", "DATA/BOBS/JOBS.BOB"}) {
        CAPTURE(f);
        BobSet b = parseBob(vfs->read(f));
        CHECK(b.bodies.size() == 96);
        CHECK(b.links.size() % 96 == 0);
    }
}

TEST_CASE("game: every IFF image parses") {
    REQUIRE_GAME_DIR(vfs);
    for (const auto& rel : filesWithExt(*vfs, {".bbm", ".lbm"})) {
        CAPTURE(rel);
        IffImage img;
        CHECK_NOTHROW(img = parseIff(vfs->read(rel)));
        CHECK(img.pixels.size() == static_cast<std::size_t>(img.width * img.height));
    }
}

TEST_CASE("game: every map parses") {
    REQUIRE_GAME_DIR(vfs);
    int n = 0, own = 0;
    for (const auto& rel : filesWithExt(*vfs, {".wld", ".swd"})) {
        CAPTURE(rel);
        CHECK_NOTHROW(parseMap(vfs->read(rel)));
        ++n;
        own += toLowerAscii(rel).rfind("worlds/", 0) == 0;
    }
    // The game's 49 maps, and the 130 more in WORLDS that some editions have.
    CHECK(n - own == 49);
    CHECK((own == 0 || own == 130));
}

TEST_CASE("game: every map is written back as it was read") {
    REQUIRE_GAME_DIR(vfs);
    int same = 0, n = 0;
    for (const auto& rel : filesWithExt(*vfs, {".wld", ".swd"})) {
        CAPTURE(rel);
        const Bytes file = vfs->read(rel);
        const Bytes back = writeMap(parseMap(file));
        ++n;
        if (back == file) ++same;
        else {
            std::size_t i = 0;
            while (i < std::min(back.size(), file.size()) && back[i] == file[i]) ++i;
            MESSAGE(rel << ": first difference at " << i << " (sizes " << file.size() << ", " << back.size() << ")");
        }
    }
    CHECK(same == n);
}

TEST_CASE("game: the editor's computed layers match every map") {
    REQUIRE_GAME_DIR(vfs);
    // What the original editor computes before saving (building quality,
    // regions and their area records, resources) and on loading (shading).
    int maps = 0;
    std::array<int, MapFile::kLayers> bad{};
    int badAreas = 0;
    for (const auto& rel : filesWithExt(*vfs, {".wld", ".swd"})) {
        CAPTURE(rel);
        const MapFile stored = parseMap(vfs->read(rel));
        EditMap e(stored);
        e.computeShading();
        e.makeMap();
        ++maps;
        for (int l : {4, 5, 8, 11, 12, 13})
            if (e.file().layers[static_cast<std::size_t>(l)] != stored.layers[static_cast<std::size_t>(l)]) {
                ++bad[static_cast<std::size_t>(l)];
                std::size_t i = 0;
                const Bytes& a = e.file().layers[static_cast<std::size_t>(l)];
                const Bytes& b = stored.layers[static_cast<std::size_t>(l)];
                while (a[i] == b[i]) ++i;
                MESSAGE(rel << " layer " << l << " differs at (" << i % static_cast<std::size_t>(stored.width) << ", "
                            << i / static_cast<std::size_t>(stored.width) << "): " << int(a[i]) << " instead of " << int(b[i]));
            }
        bool areasSame = true;
        for (int i = 0; i < MapFile::kAreas; ++i) {
            const auto &a = e.file().areas[static_cast<std::size_t>(i)], &b = stored.areas[static_cast<std::size_t>(i)];
            areasSame &= a.kind == b.kind && a.x == b.x && a.y == b.y && a.size == b.size;
        }
        if (!areasSame) {
            ++badAreas;
            MESSAGE(rel << " area records differ");
        }
    }
    CHECK(maps == 179);
    for (int l : {4, 5, 8, 11, 12, 13}) {
        CAPTURE(l);
        CHECK(bad[static_cast<std::size_t>(l)] == 0);
    }
    CHECK(badAreas == 0);
}

TEST_CASE("game: text archives") {
    REQUIRE_GAME_DIR(vfs);
    for (const auto& rel : filesWithExt(*vfs, {".eng"})) {
        Bytes d = vfs->read(rel);
        if (!isTextArchive(d)) continue;
        CAPTURE(rel);
        CHECK_NOTHROW(parseTextArchive(d));
    }
    TextArchive names = parseTextArchive(vfs->read("DATA/TXT/NAMES.ENG"));
    CHECK(names.strings.size() == 300);
}

TEST_CASE("game: standalone font") {
    REQUIRE_GAME_DIR(vfs);
    Item it = parseSingleItem(vfs->read("DATA/IO/FONT14.FNT"));
    CHECK(std::holds_alternative<Font>(it));
}

#include "sim/animals.h"
#include "sim/game.h"

TEST_CASE("game: a map's animals are placed and wander") {
    REQUIRE_GAME_DIR(vfs);
    // The first of the game's maps with animals on it.
    MapFile m;
    int listed = 0;
    for (const auto& rel : filesWithExt(*vfs, {".wld", ".swd"})) {
        if (toLowerAscii(rel).rfind("worlds/", 0) == 0) continue;
        m = parseMap(vfs->read(rel));
        listed = 0;
        for (u8 v : m.layers[MapFile::Animals]) listed += v != 0;
        if (listed > 0) break;
    }
    REQUIRE(listed > 0);
    Game g(m, 3);
    std::vector<NodePos> start;
    for (const Figure& f : g.figures().all())
        if (f.used && f.job == FigureJob::Animal) start.push_back(f.pos);
    CHECK(static_cast<int>(start.size()) == listed);
    for (int t = 0; t < 400; ++t) g.tick();
    int moved = 0, i = 0;
    for (const Figure& f : g.figures().all())
        if (f.used && f.job == FigureJob::Animal && i < static_cast<int>(start.size())) moved += !(f.pos == start[static_cast<std::size_t>(i++)]);
    CHECK(moved > listed / 2);
}

#include "sim/ai.h"

TEST_CASE("game: the classic computer player builds up and expands, deterministically") {
    REQUIRE_GAME_DIR(vfs);
    MapFile m = parseMap(vfs->read("DATA/MAPS2/EUROPE.WLD"));
    auto run = [&](int ticks, int* total, int* finished, int* land) {
        Game g(m, 21);
        g.startClassicAi(0, 0);
        for (int t = 0; t < ticks; ++t) g.tick();
        *total = *finished = *land = 0;
        std::array<int, 32> types{};
        for (const Building& b : g.buildings()) {
            if (!b.used || b.player != 0) continue;
            ++*total;
            *finished += b.finished;
            ++types[static_cast<std::size_t>(b.type)];
        }
        std::string list;
        for (int t = 0; t < 32; ++t)
            if (types[static_cast<std::size_t>(t)]) list += " " + std::to_string(t) + "x" + std::to_string(types[static_cast<std::size_t>(t)]);
        MESSAGE("types:" << list << ", roads " << g.network().roadCount());
        for (int y = 0; y < g.world().height(); ++y)
            for (int x = 0; x < g.world().width(); ++x) *land += g.world().owner({x, y}) == 0;
        return g.stateHash();
    };
    int total = 0, finished = 0, land = 0;
    auto h1 = run(20000, &total, &finished, &land);
    MESSAGE("classic, after 20000 steps: " << total << " buildings (" << finished << " finished), land " << land);
    CHECK(finished >= 6);
    CHECK(land > 271);
    int t2, f2, l2;
    CHECK(run(20000, &t2, &f2, &l2) == h1);
}

TEST_CASE("game: a computer player builds up and expands, deterministically") {
    REQUIRE_GAME_DIR(vfs);
    MapFile m = parseMap(vfs->read("DATA/MAPS2/EUROPE.WLD"));
    auto run = [&](int ticks, int* finished, int* occupied, int* land) {
        // (The port's own computer player settles on a small or a large start
        // by the random sequence; this game gets the large one.)
        Game g(m, 2);
        ComputerPlayer ai(0);
        for (int t = 0; t < ticks; ++t) {
            ai.update(g);
            g.tick();
        }
        *finished = *occupied = *land = 0;
        for (const Building& b : g.buildings()) {
            if (!b.used || b.player != 0) continue;
            *finished += b.finished;
            *occupied += b.occupied;
        }
        for (int y = 0; y < g.world().height(); ++y)
            for (int x = 0; x < g.world().width(); ++x) *land += g.world().owner({x, y}) == 0;
        return g.stateHash();
    };
    int finished = 0, occupied = 0, land = 0;
    Game start(m, 2);
    int land0 = 0;
    for (int y = 0; y < start.world().height(); ++y)
        for (int x = 0; x < start.world().width(); ++x) land0 += start.world().owner({x, y}) == 0;
    auto h1 = run(20000, &finished, &occupied, &land);
    MESSAGE("after 20000 steps: " << finished << " buildings, " << occupied << " military occupied, land " << land0 << " -> " << land);
    CHECK(finished >= 6);
    CHECK(occupied >= 1);
    CHECK(land > land0);
    int f2, o2, l2;
    CHECK(run(20000, &f2, &o2, &l2) == h1);
}

#include "formats/xmidi.h"

#include <fstream>
#include <iomanip>

#ifdef S2_HAVE_SYNTH
#include "platform/music.h"

#include <cmath>

// The port's software synthesizer plays the game's songs: sound, not
// silence, nothing out of range, and not harsh (the share of the energy in
// the highest frequencies, which noisy drums or aliasing waves push up).
// S2_SYNTH_WAV=file writes the first to listen to.
TEST_CASE("game: the software synthesizer plays the game's music") {
    REQUIRE_GAME_DIR(vfs);
    std::vector<std::string> files;
    for (const std::string& f : filesWithExt(*vfs, {".dat"}))
        if (toLowerAscii(f).find("sng_") != std::string::npos) files.push_back(f);
    std::sort(files.begin(), files.end());
    REQUIRE(files.size() >= 14);
    std::vector<float> pcm;
    for (const std::string& f : files) {
        auto smfs = xmidiToSmf(vfs->read(f));
        REQUIRE_FALSE(smfs.empty());
        std::vector<float> song = renderSynth(smfs.front(), kSynthRate * 20);
        double sum = 0, diff = 0;
        float peak = 0;
        bool finite = true;
        for (std::size_t i = 0; i < song.size(); ++i) {
            const float v = song[i];
            sum += static_cast<double>(v) * v, peak = std::max(peak, std::abs(v)), finite &= std::isfinite(v);
            if (i >= 2) diff += static_cast<double>(v - song[i - 2]) * (v - song[i - 2]);
        }
        const double rms = std::sqrt(sum / static_cast<double>(song.size())), harsh = std::sqrt(diff / std::max(sum, 1e-9));
        CAPTURE(f);
        MESSAGE(f << ": rms " << rms << ", harshness " << harsh << ", peak " << peak);
        CHECK(finite);
        CHECK(rms > 0.02);
        CHECK(peak <= 1.0f);
        CHECK(harsh < 0.35);
        if (pcm.empty()) pcm = std::move(song);
    }
    if (const char* out = std::getenv("S2_SYNTH_WAV")) {
        std::ofstream w(out, std::ios::binary);
        auto u32le = [&](u32 v) { w.put(static_cast<char>(v)), w.put(static_cast<char>(v >> 8)), w.put(static_cast<char>(v >> 16)), w.put(static_cast<char>(v >> 24)); };
        auto u16le = [&](u16 v) { w.put(static_cast<char>(v)), w.put(static_cast<char>(v >> 8)); };
        const u32 bytes = static_cast<u32>(pcm.size() * 2);
        w.write("RIFF", 4), u32le(36 + bytes), w.write("WAVEfmt ", 8), u32le(16), u16le(1), u16le(2), u32le(kSynthRate), u32le(kSynthRate * 4), u16le(4), u16le(16);
        w.write("data", 4), u32le(bytes);
        for (float v : pcm) u16le(static_cast<u16>(static_cast<std::int16_t>(std::clamp(v, -1.0f, 1.0f) * 32767)));
    }
}
#endif

TEST_CASE("game: music converts to standard MIDI") {
    REQUIRE_GAME_DIR(vfs);
    int songs = 0;
    for (const std::string& f : filesWithExt(*vfs, {".dat"})) {
        if (toLowerAscii(f).find("sng_") == std::string::npos) continue;
        auto smfs = xmidiToSmf(vfs->read(f));
        REQUIRE_FALSE(smfs.empty());
        for (const Bytes& smf : smfs) {
            REQUIRE(smf.size() > 22);
            CHECK(std::string(smf.begin(), smf.begin() + 4) == "MThd");
            // Walk the track: running status is not used, so every event is complete.
            std::size_t p = 22, ons = 0, offs = 0;
            u32 len = static_cast<u32>(smf[18]) << 24 | static_cast<u32>(smf[19]) << 16 | static_cast<u32>(smf[20]) << 8 | smf[21];
            CHECK(len == smf.size() - 22);
            while (p < smf.size()) {
                while (smf[p] & 0x80) ++p;  // delta
                ++p;
                u8 s = smf[p++];
                if (s == 0xFF) {
                    ++p;  // meta type
                    u32 l = 0;
                    while (smf[p] & 0x80) l = l << 7 | (smf[p++] & 0x7F);
                    l = l << 7 | smf[p++];
                    p += l;
                } else if (s == 0xF0 || s == 0xF7) {
                    u32 l = 0;
                    while (smf[p] & 0x80) l = l << 7 | (smf[p++] & 0x7F);
                    l = l << 7 | smf[p++];
                    p += l;
                } else {
                    u8 t = s & 0xF0;
                    if (t == 0x90) ++ons;
                    if (t == 0x80) ++offs;
                    p += (t == 0xC0 || t == 0xD0) ? 1 : 2;
                }
            }
            CHECK(p == smf.size());
            CHECK(ons == offs);
            CHECK(ons > 50);
        }
        if (songs == 0) {
            std::ofstream out("song1.mid", std::ios::binary);
            out.write(reinterpret_cast<const char*>(smfs[0].data()), static_cast<std::streamsize>(smfs[0].size()));
        }
        ++songs;
    }
    CHECK(songs >= 10);
    MESSAGE(songs << " songs converted");
}

#include "formats/anim.h"

TEST_CASE("game: the woodcutter's work animation") {
    REQUIRE_GAME_DIR(vfs);
    Animations a = parseAnimations(vfs->read("DATA/ANIMDAT/ROM_ANIM.DAT"));
    CHECK(a.records.size() == 6397 + kAnimHeaderRecords);  // (and the header's three)
    u16 index = 89 - 1, back = 0;
    int frames = 0, chops = 0, falling = 0;
    bool stump = false;
    for (;;) {
        AnimStep s = advanceAnimation(a, index, back);
        chops += s.sound == 3;
        if (s.object >= 0 && s.object < 4) ++falling;
        stump = stump || s.object == 4;
        if (s.ended) break;
        ++frames;
        REQUIRE(frames < 1000);
    }
    CHECK(chops == 9);     // nine blows of the axe
    CHECK(falling == 4);   // the tree's falling stages 0..3
    CHECK(stump);
    MESSAGE("felling takes " << frames << " steps");
}

TEST_CASE("game: a woodcutter fells with the game's animation") {
    REQUIRE_GAME_DIR(vfs);
    Animations anims = parseAnimations(vfs->read("DATA/ANIMDAT/ROM_ANIM.DAT"));
    MapFile m;
    m.width = m.height = 40;
    for (auto& l : m.layers) l.assign(1600, 0);
    for (auto& b : m.layers[MapFile::TerrainRsu]) b = 0x08;
    for (auto& b : m.layers[MapFile::TerrainUsd]) b = 0x08;
    for (auto& b : m.layers[MapFile::Altitude]) b = 10;
    m.layers[MapFile::ObjectType][20 * 40 + 20] = 0x80;  // headquarters of player 0
    NodePos tree{12, 22};
    m.layers[MapFile::ObjectType][static_cast<std::size_t>(tree.y * 40 + tree.x)] = 0xC4;
    m.layers[MapFile::ObjectIndex][static_cast<std::size_t>(tree.y * 40 + tree.x)] = 0x30;  // grown
    Game g(m, 3);
    g.setAnimations(&anims);
    NodePos site{16, 22};
    g.submit(cmd::PlaceBuilding{0, site, 0});
    g.submit(cmd::BuildRoad{0, g.world().neighbour({20, 20}, Dir::SouthEast), g.world().neighbour(site, Dir::SouthEast)}, 1);
    int blows = 0, t = 0;
    bool stump = false;
    for (; t < 20000 && !stump; ++t) {
        g.tick();
        for (const auto& e : g.takeSoundEvents()) blows += e.sound == 3;
        stump = g.world().object(tree) == 0xD79F;
    }
    CHECK(stump);
    CHECK(blows == 9);
    // the stump goes away in the world sweep
    for (int i = 0; i < 8 * 256 && g.world().object(tree) != 0; ++i) g.tick();
    CHECK(g.world().object(tree) == 0);
    MESSAGE("tree felled after " << t << " steps");
}

TEST_CASE("game: the hunter shoots and butchers with the game's animations") {
    REQUIRE_GAME_DIR(vfs);
    Animations anims = parseAnimations(vfs->read("DATA/ANIMDAT/ROM_ANIM.DAT"));
    u16 index = 2906 - 1, back = 0;
    int frames = 0;
    for (;; ++frames) {
        REQUIRE(frames < 1000);
        if (advanceAnimation(anims, index, back).ended) break;
    }
    MESSAGE("butchering takes " << frames << " steps");
    MapFile m;
    m.width = 40, m.height = 40;
    for (auto& l : m.layers) l.assign(40 * 40, 0);
    for (auto& b : m.layers[MapFile::TerrainRsu]) b = 0x08;
    for (auto& b : m.layers[MapFile::TerrainUsd]) b = 0x08;
    for (auto& b : m.layers[MapFile::Altitude]) b = 10;
    m.layers[MapFile::ObjectType][20 * 40 + 20] = 0x80;
    m.layers[MapFile::Animals][static_cast<std::size_t>(28 * 40 + 14)] = 3;  // a roe deer
    Game g(m, 7);
    g.setAnimations(&anims);
    const NodePos site{16, 22};
    g.submit(cmd::PlaceBuilding{0, site, 4});
    g.submit(cmd::BuildRoad{0, g.world().neighbour({20, 20}, Dir::SouthEast), g.world().neighbour(site, Dir::SouthEast)}, 1);
    const int meat = g.buildings()[0].stock.wares[7];
    int t = 0;
    for (; t < 20000 && g.buildings()[0].stock.wares[7] <= meat; ++t) g.tick();
    CHECK(g.buildings()[0].stock.wares[7] == meat + 1);
    MESSAGE("meat after " << t << " steps");
}

TEST_CASE("game: fights with the game's animations") {
    REQUIRE_GAME_DIR(vfs);
    Animations anims = parseAnimations(vfs->read("DATA/ANIMDAT/ROM_ANIM.DAT"));
    MapFile m;
    m.width = 64, m.height = 40;
    for (auto& l : m.layers) l.assign(64 * 40, 0);
    for (auto& b : m.layers[MapFile::TerrainRsu]) b = 0x08;
    for (auto& b : m.layers[MapFile::TerrainUsd]) b = 0x08;
    for (auto& b : m.layers[MapFile::Altitude]) b = 10;
    m.layers[MapFile::ObjectType][20 * 64 + 16] = 0x80;
    m.layers[MapFile::ObjectType][20 * 64 + 44] = 0x80;
    m.layers[MapFile::ObjectIndex][20 * 64 + 44] = 1;
    Game g(m, 11);
    g.setAnimations(&anims);
    for (int k : {kOccupyInland, kOccupyCentre, kOccupyBorder}) g.submit(cmd::SetMilitary{1, k, 100});
    g.submit(cmd::SetMilitary{1, kDefenseStrength, 0});
    NodePos guard{36, 20};
    g.submit(cmd::PlaceBuilding{1, guard, 26});
    g.submit(cmd::BuildRoad{1, g.world().neighbour({44, 20}, Dir::SouthEast), g.world().neighbour(guard, Dir::SouthEast)}, 1);
    g.tick();
    REQUIRE(g.buildings().size() == 3);
    for (int t = 0; t < 8000 && g.buildings()[2].soldiers[0] < 3; ++t) g.tick();
    REQUIRE(g.buildings()[2].soldiers[0] == 3);
    const Road* road = g.network().road(0);
    g.submit(cmd::RemoveRoad{1, road->nodes[road->nodes.size() / 2]});
    g.tick();
    // Player 0 attacks from a guardhouse of its own, manned with generals.
    NodePos guard0{0, 0};
    for (int x = 26; x > 18 && guard0.x == 0; --x)
        for (int y : {20, 22, 18})
            if (guard0.x == 0 && g.world().owner({x, y}) == 0 && g.buildingFits({x, y}, 26)) guard0 = {x, y};
    REQUIRE(guard0.x != 0);
    g.submit(cmd::PlaceBuilding{0, guard0, 26});
    g.submit(cmd::BuildRoad{0, g.world().neighbour({16, 20}, Dir::SouthEast), g.world().neighbour(guard0, Dir::SouthEast)}, g.currentTick() + 1);
    g.submit(cmd::SetMilitary{0, kAttackers, 100});
    g.tick();
    const u16 own = static_cast<u16>(g.buildings().size() - 1);
    for (int t = 0; t < 8000 && !g.buildings()[own].occupied; ++t) g.tick();
    REQUIRE(g.buildings()[own].occupied);
    g.buildingForTesting(own).soldiers = {0, 0, 0, 0, 3};
    g.submit(cmd::Attack{0, guard, 10});
    int blows = 0, hits = 0, t = 0;
    for (; t < 20000 && g.buildings()[2].player != 0; ++t) {
        g.tick();
        for (const auto& e : g.takeSoundEvents()) blows += e.sound == 53, hits += e.sound == 55;
    }
    CHECK(g.buildings()[2].player == 0);
    CHECK(blows > 6);
    CHECK(hits >= 9);  // at least three privates of 3 hit points each fell
    MESSAGE("taken after " << t << " steps, " << blows << " blows, " << hits << " hits");
}

#include "formats/rtx.h"
#include "sim/ai.h"

TEST_CASE("game: the first mission is set up and its first goals are reached") {
    REQUIRE_GAME_DIR(vfs);
    auto script = parseRtx(vfs->read("DATA/MISSIONS/MIS_0000.RTX"));
    int map = -1;
    for (const auto& c : script)
        if (c.name == "GLOBAL_SET_MAP") map = c.arg(0);
    REQUIRE(map == 200);
    MapFile m = parseMap(vfs->read("DATA/MAPS/MISS200.WLD"));
    Game g(m, 4);
    g.startMission(script);
    CHECK(g.mission().textFile == 1);
    CHECK(g.buildingAllowed(0, 0));       // woodcutter
    CHECK(g.buildingAllowed(0, 5));       // sawmill
    CHECK_FALSE(g.buildingAllowed(0, 1)); // forester: later
    const Building& hq = g.buildings()[0];
    CHECK(hq.stock.wares[1] == 15);  // the mission's boards, not the usual start stock
    CHECK(hq.stock.people[0] == 40);
    // A computer player plays it for a while.
    ComputerPlayer ai(0);
    std::vector<MissionMessage> messages;
    for (int t = 0; t < 30000 && !g.buildingAllowed(0, 1); ++t) {
        ai.update(g);
        g.tick();
        for (auto& msg : g.takeMissionMessages()) messages.push_back(msg);
    }
    REQUIRE(messages.size() >= 2);
    CHECK(messages[0].textA == 0);  // the opening diary entry
    bool forester = false;  // woodcutter, sawmill and quarry built: on to the forester
    for (const auto& msg : messages) forester = forester || msg.textA == 2;
    CHECK(forester);
    CHECK(g.buildingAllowed(0, 1));
}

#include "formats/smacker.h"

#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <fstream>
#include <iomanip>

TEST_CASE("game: the introduction video decodes") {
    REQUIRE_GAME_DIR(vfs);
    auto data = vfs->tryRead("VIDEO/INTRO.SMK");
    if (!data) return;
    SmackerVideo v(std::move(*data));
    CHECK(v.width() == 320);
    CHECK(v.height() == 200);
    std::size_t audio = 0;
    int n = 0;
    const char* dump = std::getenv("S2_SMK_DUMP");  // frame number: written to s2g_test/smk.ppm
    std::vector<u8> pcm;
    while (v.next()) {
        audio += v.audio().size();
        if (std::getenv("S2_SMK_WAV")) pcm.insert(pcm.end(), v.audio().begin(), v.audio().end());
        if (dump && v.current() == std::atoi(dump)) {
            std::ofstream f("../s2g_test/smk.ppm", std::ios::binary);
            f << "P6 " << v.width() << " " << v.height() << " 255\n";
            for (u8 i : v.pixels()) f.put(static_cast<char>(v.palette().colors[i].r)), f.put(static_cast<char>(v.palette().colors[i].g)), f.put(static_cast<char>(v.palette().colors[i].b));
        }
        ++n;
    }
    if (const char* wav = std::getenv("S2_SMK_WAV")) {
        std::ofstream f(wav, std::ios::binary);
        f.write(reinterpret_cast<const char*>(pcm.data()), static_cast<std::streamsize>(pcm.size()));
    }
    CHECK(n == v.frames());
    MESSAGE(n << " frames, " << audio << " audio bytes (" << v.audioRate() << " Hz, " << v.audioChannels() << " ch, " << v.audioBits() << " bit)");
}

TEST_CASE("game: a water way between two landing flags") {
    REQUIRE_GAME_DIR(vfs);
    MapFile m = parseMap(vfs->read("DATA/MAPS/MISS203.WLD"));
    Game g(m, 5);
    const World& w = g.world();
    // A harbour at its site (8,36), on the coast: land by the water.
    REQUIRE(g.addBuildingForTesting(0, {8, 36}, 23, true));
    g.tick();
    // Two shore nodes of the player's land (water next to them, a flag may
    // stand) that a water way joins, laid out as the app does.
    auto shoreFlag = [&](NodePos p) {
        return w.owner(p) == 0 && !w.borderNode(p) && flagAllowed(w, p) && !g.network().flagAt(p) && waterNextTo(w, p);
    };
    std::vector<NodePos> shore;
    int wet = 0, own = 0;
    for (int y = 0; y < w.height(); ++y)
        for (int x = 0; x < w.width(); ++x) {
            wet += waterNextTo(w, {x, y}), own += w.owner({x, y}) == 0;
            if (shoreFlag({x, y})) shore.push_back({x, y});
        }
    MESSAGE(wet << " nodes with water next to them, " << own << " of the player's, " << shore.size() << " shore flag places");
    REQUIRE(shore.size() >= 2);
    std::optional<std::pair<NodePos, NodePos>> pair;
    for (std::size_t i = 0; i < shore.size() && !pair; ++i)
        for (std::size_t j = 0; j < shore.size() && !pair; ++j) {
            if (w.distance(shore[i], shore[j]) < 4) continue;
            auto route = findRoadRoute(w, shore[i], shore[j], RoadType::Sea);
            if (!route) continue;
            bool own = true, water = false;
            NodePos p = shore[i];
            for (Dir d : *route) {
                p = w.neighbour(p, d);
                own &= w.owner(p) == 0 && !w.borderNode(p);
                water |= (terrainMaskAround(w, p) & terrain_mask::kAllWater) != 0;
            }
            if (own && water) pair = std::pair{shore[i], shore[j]};
        }
    REQUIRE(pair);
    g.submit(cmd::PlaceFlag{0, pair->first});
    g.submit(cmd::PlaceFlag{0, pair->second});
    g.tick();
    REQUIRE(g.network().flagAt(pair->first));
    REQUIRE(g.network().flagAt(pair->second));
    RoadPlan plan(w, g.network(), 0, pair->first, RoadType::Sea);
    REQUIRE(plan.extendTo(pair->second));
    REQUIRE(plan.endsOnFlag());
    g.submit(cmd::BuildRoad{0, plan.start(), plan.end(), plan.type(), plan.steps()});
    g.tick();
    bool sea = false;
    for (std::size_t r = 0; r < g.network().roadCount(); ++r)
        if (const Road* rd = g.network().road(static_cast<u16>(r))) sea |= rd->type == RoadType::Sea;
    MESSAGE("water way from " << pair->first.x << "," << pair->first.y << " to " << pair->second.x << "," << pair->second.y << ", " << plan.steps().size() << " steps");
    CHECK(sea);
}

TEST_CASE("game: a ship brings a builder and materials to another island") {
    REQUIRE_GAME_DIR(vfs);
    MapFile m = parseMap(vfs->read("DATA/MAPS/MISS203.WLD"));
    Game g(m, 5);
    const World& w = g.world();
    const NodePos hq = g.headquarters()[1].pos;  // player 0's headquarters
    const NodePos a{8, 36}, b{33, 67};           // harbour sites on two islands of one sea
    REQUIRE(g.addBuildingForTesting(0, a, 23, true));
    REQUIRE(g.addBuildingForTesting(0, b, 23, true));
    g.submit(cmd::BuildRoad{0, w.neighbour(a, Dir::SouthEast), w.neighbour(hq, Dir::SouthEast)});
    g.tick();
    // A woodcutter's site on the far island, by road to its harbour.
    std::optional<NodePos> site;
    for (int dy = -6; dy <= 6 && !site; ++dy)
        for (int dx = -6; dx <= 6 && !site; ++dx) {
            NodePos p = w.wrap(b.x + dx, b.y + dy);
            if (w.distance(p, b) < 2 || w.owner(p) != 0 || !g.buildingFits(p, 0)) continue;
            if (findRoadRoute(w, w.neighbour(p, Dir::SouthEast), w.neighbour(b, Dir::SouthEast), RoadType::Normal)) site = p;
        }
    REQUIRE(site);
    g.submit(cmd::PlaceBuilding{0, *site, 0});
    g.submit(cmd::BuildRoad{0, w.neighbour(*site, Dir::SouthEast), w.neighbour(b, Dir::SouthEast)});
    // A ship on the shore by harbour A.
    std::optional<NodePos> shore;
    for (int dy = -4; dy <= 4 && !shore; ++dy)
        for (int dx = -4; dx <= 4 && !shore; ++dx) {
            NodePos p = w.wrap(a.x + dx, a.y + dy);
            if (g.seaAt(p) != 0xFF) shore = p;
        }
    REQUIRE(shore);
    g.addShipForTesting(0, *shore);
    bool sailed = false, finished = false;
    int t = 0;
    for (; t < 30000 && !finished; ++t) {
        g.tick();
        for (const Ship& s : g.ships()) sailed |= s.used && s.load() > 0;
        for (const Building& bd : g.buildings())
            if (bd.used && bd.type == 0 && bd.finished) finished = true;
    }
    MESSAGE("site at " << site->x << "," << site->y << " finished after " << t << " steps");
    CHECK(sailed);
    CHECK(finished);
}

TEST_CASE("game: a shipyard builds a ship, and an expedition founds a colony") {
    REQUIRE_GAME_DIR(vfs);
    MapFile m = parseMap(vfs->read("DATA/MAPS/MISS203.WLD"));
    Game g(m, 7);
    const World& w = g.world();
    const NodePos a{8, 36};
    auto hid = g.addBuildingForTesting(0, a, 23, true);
    REQUIRE(hid);
    // A shipyard (medium) near the shore, its shipwright at home with 13 boards.
    std::optional<u16> yard;
    for (int dy = -7; dy <= 7 && !yard; ++dy)
        for (int dx = -7; dx <= 7 && !yard; ++dx) {
            NodePos p = w.wrap(a.x + dx, a.y + dy);
            if (w.distance(p, a) >= 2 && w.distance(p, a) <= 7 && w.owner(p) == 0 && g.buildingFits(p, 16)) yard = g.addBuildingForTesting(0, p, 16, true);
        }
    REQUIRE(yard);
    Building& y = g.buildingForTesting(*yard);
    y.workerHome = true;
    y.inputs[0] = 13;
    g.submit(cmd::SetShipyardMode{0, {y.pos[0], y.pos[1]}, true});
    int t = 0;
    for (; t < 20000 && g.ships().empty(); ++t) g.tick();
    MESSAGE("ship built after " << t << " steps");
    REQUIRE(g.ships().size() == 1);
    CHECK(g.buildings()[*yard].inputs[0] == 0);
    // The expedition: materials and a builder at the harbour.
    Building& h = g.buildingForTesting(*hid);
    h.stock.wares[1] = 4, h.stock.wares[2] = 6, h.stock.people[19] = 1;
    g.submit(cmd::PrepareExpedition{0, a});
    for (t = 0; t < 3000 && g.ships()[0].mode != Ship::Mode::Expedition; ++t) g.tick();
    REQUIRE(g.ships()[0].mode == Ship::Mode::Expedition);
    // Sail the first way with a harbour site until one can be founded.
    bool founded = false;
    for (int leg = 0; leg < 8 && !founded; ++leg) {
        const Ship& s = g.ships()[0];
        if (s.canFound) {
            g.submit(cmd::ShipCommand{0, 0, cmd::ShipCommand::kFound});
            g.tick();
            founded = true;
            break;
        }
        int way = -1;
        for (int k = 0; k < 6 && way < 0; ++k)
            if (s.sectors[static_cast<std::size_t>(k)]) way = k;
        REQUIRE(way >= 0);
        g.submit(cmd::ShipCommand{0, 0, way});
        for (t = 0; t < 4000; ++t) {
            g.tick();
            if (!g.ships()[0].sailing && t > 2) break;
        }
    }
    CHECK(founded);
    int colonies = 0;
    for (const Building& b : g.buildings()) colonies += b.used && b.type == 23 && !b.finished && b.player == 0;
    CHECK(colonies == 1);
    for (int k = 0; k < 6000; ++k) g.tick();
    int harbours = 0;
    for (const Building& b : g.buildings()) harbours += b.used && b.type == 23 && b.finished && b.player == 0;
    MESSAGE("finished harbours " << harbours);
    CHECK(harbours == 2);
}

TEST_CASE("game: ships and harbours of an original save sail on" * doctest::test_suite("game_tables")) {
    const char* dir = std::getenv("S2_SEA_SAVES");
    if (!dir) return;  // folders of an original game's saves on a sea map (sea-early-904, sea-905-1143)
    auto load = [&](const std::string& folder, const char* slot) {
        auto read = [&](const char* kind) {
            std::ifstream f(std::string(dir) + "/" + folder + "/" + kind + slot + ".DAT", std::ios::binary);
            REQUIRE(f);
            return s2::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        };
        return s2::parseOriginalSave(read("WORLD"), read("CNTRL"), read("TRANS"));
    };
    REQUIRE_GAME_DIR(vfs);
    const s2::Animations anims = s2::parseAnimations(vfs->read("DATA/ANIMDAT/ROM_ANIM.DAT"));
    auto run = [&](s2::Game& g, int steps, auto done) {
        for (int i = 0; i < steps && !done(); ++i) g.tick();
    };
    SUBCASE("an expedition at sea") {
        s2::Game g(load("sea-early-904", "904"), 1);
        g.setAnimations(&anims);
        REQUIRE(g.ships().size() == 1);
        const s2::Ship& s = g.ships()[0];
        CHECK(s.used);
        CHECK(s.mode == s2::Ship::Mode::Expedition);
        CHECK(s.sailing);
        CHECK(s.wares[s2::kWareBoards] == 4);
        CHECK(s.wares[s2::kWareStones] == 6);
        CHECK(s.people[s2::kJobBuilder] == 1);
        CHECK(s.number == 1);
        CHECK(s.target == s2::NodePos{14, 100});
        CHECK(s.sea != 0xFF);
        REQUIRE(g.harbours().size() == 1);
        CHECK(g.harbours()[0].used);
        run(g, 4000, [&] { return !g.ships()[0].sailing; });
        MESSAGE("expedition at " << g.ships()[0].pos.x << "," << g.ships()[0].pos.y << ", colony possible " << g.ships()[0].canFound);
        CHECK(!g.ships()[0].sailing);
        CHECK(g.ships()[0].pos == s2::NodePos{14, 100});
        CHECK(g.ships()[0].canFound);
    }
    SUBCASE("an expedition's ways are the game's") {
        // Expedition ships lying still, waiting for orders: the ways the game
        // found (saved) and the port's search there.
        for (auto [folder, slot] : {std::pair{"sea-early-903", "903"}, {"sea-904", "904"}, {"sea-905", "905"}}) {
            s2::Game g(load(folder, slot), 1);
            REQUIRE(!g.ships().empty());
            const s2::Ship& s = g.ships()[0];
            REQUIRE(s.mode == s2::Ship::Mode::Expedition);
            REQUIRE(!s.sailing);
            const auto sites = g.expeditionSites(s);
            std::ostringstream o;
            for (std::size_t k = 0; k < 6; ++k) o << s.sectors[k] << sites[k].has_value() << " ";
            MESSAGE(std::string(folder) << " ways saved/port: " << o.str());
            for (std::size_t k = 0; k < 6; ++k) CHECK(s.sectors[k] == sites[k].has_value());
            // From the harbour (903) the expedition sailed to 14,100 (904): one of the ways.
            if (std::string(slot) == "903") CHECK(std::any_of(sites.begin(), sites.end(), [](const auto& t) { return t && *t == s2::NodePos{14, 100}; }));
        }
    }
    SUBCASE("two harbours, two ships") {
        s2::Game g(load("sea-905-1143", "905"), 1);
        g.setAnimations(&anims);
        REQUIRE(g.harbours().size() == 2);
        CHECK(g.harbours()[0].used);
        CHECK(g.harbours()[1].used);
        CHECK(g.harbours()[0].player == 0);
        REQUIRE(g.ships().size() == 2);
        CHECK(g.ships()[0].mode == s2::Ship::Mode::Trade);
        CHECK(!g.ships()[0].sailing);
        CHECK(g.ships()[0].harbour == 0);
        CHECK(g.ships()[1].sailing);
        CHECK(g.ships()[1].harbour == 1);
        CHECK(g.ships()[1].wares[s2::kWareBoards] == 1);
        CHECK(g.ships()[1].number == 2);
        const s2::Building& to = g.buildings()[g.harbours()[1].building];
        const int boards = to.stock.wares[s2::kWareBoards];
        run(g, 4000, [&] { return !g.ships()[1].sailing; });
        CHECK(!g.ships()[1].sailing);
        CHECK(g.ships()[1].wares[s2::kWareBoards] == 0);
        MESSAGE("harbour 1 boards " << boards << " -> " << to.stock.wares[s2::kWareBoards]);
    }
}

TEST_CASE("game: a game saved by the original game carries on" * doctest::test_suite("game_tables")) {
    const char* dir = std::getenv("S2_ORIGINAL_SAVES");
    if (!dir) return;  // a folder with an original game's SAVE files (slot 909)
    auto read = [&](const char* name) {
        std::ifstream f(std::string(dir) + "/" + name, std::ios::binary);
        REQUIRE(f);
        return s2::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    const s2::Bytes world = read("WORLD909.DAT"), cntrl = read("CNTRL909.DAT"), trans = read("TRANS909.DAT");
    const s2::OriginalSave save = s2::parseOriginalSave(world, cntrl, trans);
    CHECK(save.transport.flags.size() == 589);
    CHECK(save.transport.roads.size() == 691);
    CHECK(save.transport.buildings.size() == 356);
    s2::Game g(save, 1);
    int flags = 0, roads = 0, buildings = 0, soldiers = 0;
    for (std::size_t i = 0; i < g.network().flagCount(); ++i) flags += g.network().flag(static_cast<s2::u16>(i)) != nullptr;
    for (std::size_t i = 0; i < g.network().roadCount(); ++i) roads += g.network().road(static_cast<s2::u16>(i)) != nullptr;
    for (const s2::Building& b : g.buildings())
        if (b.used) {
            ++buildings;
            for (int s : b.soldiers) soldiers += s;
        }
    MESSAGE("imported " << flags << " flags, " << roads << " roads, " << buildings << " buildings, " << soldiers << " soldiers");
    CHECK(flags == 589);
    CHECK(roads >= 680);
    CHECK(buildings == 356);
    int wares = 0, built = 0;
    for (const s2::Ware& w : g.wares()) wares += w.used;
    for (const s2::Building& b : g.buildings())
        if (b.used && !b.finished) built += b.builtIn[0] + b.builtIn[1];
    MESSAGE(wares << " wares at flags, " << built << " materials built into sites");
    CHECK(wares >= 160);  // 75 at flags, the carried ones put down
    CHECK(built > 0);
    CHECK(g.settings(0).military[s2::kOccupyCentre] == 70);  // the save's, not the default 30
    CHECK(g.settings(1).tools[3] == 100);
    // The human player's land offers places to build (the building-site icons).
    int free = 0, owned = 0;
    for (int y = 0; y < g.world().height(); ++y)
        for (int x = 0; x < g.world().width(); ++x) {
            const s2::NodePos n{x, y};
            if (g.world().owner(n) != 0) continue;
            ++owned;
            const int q = g.world().quality(n) & 7;
            free += q >= 1 && q <= 5;
        }
    MESSAGE(owned << " nodes of player 0's land, " << free << " with a building quality");
    CHECK(owned > 3000);  // the save's own land: 3697 nodes
    for (int i = 0; i < 3000; ++i) g.tick();
    int after = 0;
    for (const s2::Building& b : g.buildings()) after += b.used;
    MESSAGE("after 3000 steps: " << after << " buildings");
    CHECK(after > 300);
}

TEST_CASE("game: in the first mission a hut can go wherever the action window offers one" * doctest::test_suite("game_tables")) {
    REQUIRE_GAME_DIR(vfs);
    auto script = parseRtx(vfs->read("DATA/MISSIONS/MIS_0000.RTX"));
    int mapNo = -1;
    for (const auto& c : script)
        if (c.name == "GLOBAL_SET_MAP") mapNo = c.arg(0);
    char path[40];
    std::snprintf(path, sizeof path, "DATA/MAPS/MISS%03d.WLD", mapNo);
    MapFile m = parseMap(vfs->read(path));
    int refused = 0, offered = 0;
    for (int y = 0; y < m.height; ++y)
        for (int x = 0; x < m.width; ++x) {
            Game g(m, 4);
            g.startMission(script);
            g.tick();
            REQUIRE(g.buildingAllowed(0, 0));  // a woodcutter: a hut, like the forester
            const NodePos p{x, y};
            if (g.world().owner(p) != 0 || !g.buildingFits(p, 0)) continue;
            ++offered;
            const std::size_t before = g.buildings().size();
            g.submit(cmd::PlaceBuilding{0, p, 0});
            g.tick();
            if (g.buildings().size() == before) {
                if (refused < 5) MESSAGE("refused at " << x << "," << y);
                ++refused;
            }
        }
    MESSAGE(offered << " offered, " << refused << " refused");
    CHECK(refused == 0);
}

TEST_CASE("game: after flags and buildings are placed, every spot offered for a hut can take its flag" * doctest::test_suite("game_tables")) {
    REQUIRE_GAME_DIR(vfs);
    auto script = parseRtx(vfs->read("DATA/MISSIONS/MIS_0000.RTX"));
    int mapNo = -1;
    for (const auto& c : script)
        if (c.name == "GLOBAL_SET_MAP") mapNo = c.arg(0);
    char path[40];
    std::snprintf(path, sizeof path, "DATA/MAPS/MISS%03d.WLD", mapNo);
    MapFile m = parseMap(vfs->read(path));
    Game g(m, 4);
    g.startMission(script);
    g.tick();
    int stale = 0, flags = 0;
    for (int y = 0; y < m.height; y += 1)
        for (int x = (y * 3) % 4; x < m.width; x += 4) {
            if (g.world().owner({x, y}) != 0 || !flagAllowed(g.world(), {x, y})) continue;
            if ((x + y) % 3 == 0) {
                // Now and then a building instead (its flag included).
                if (!g.buildingFits({x, y}, 0) || !g.addBuildingForTesting(0, {x, y}, 0, false)) continue;
            } else if (!g.networkForTesting().addFlag({x, y}, 0)) {
                continue;
            }
            ++flags;
            for (int qy = 0; qy < m.height; ++qy)
                for (int qx = 0; qx < m.width; ++qx) {
                    const NodePos p{qx, qy};
                    if (g.world().owner(p) != 0 || !g.buildingFits(p, 0)) continue;
                    const NodePos se = g.world().neighbour(p, Dir::SouthEast);
                    if (!g.network().flagAt(se) && !flagAllowed(g.world(), se)) {
                        if (stale < 5) MESSAGE("hut offered at " << qx << "," << qy << " but no flag can go at its south-east, after a flag at " << x << "," << y);
                        ++stale;
                    }
                }
        }
    MESSAGE(flags << " flags placed, " << stale << " stale spots");
    CHECK(stale == 0);
}

// Compares the port with the original game: a save from the original
// (S2_COMPARE_A, the WORLD file) is carried on to the time of a later save of
// the same game (S2_COMPARE_B) and both are summed up side by side.
TEST_CASE("game: carrying on an original save, over many seeds" * doctest::test_suite("compare_seeds")) {
    const char* a = std::getenv("S2_COMPARE_A");
    const char* b = std::getenv("S2_COMPARE_B");
    if (!a || !b) return;
    auto read = [](const std::string& p) {
        std::ifstream f(p, std::ios::binary);
        REQUIRE(f);
        return s2::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    auto load = [&](std::string world) {
        auto sib = [&](const char* kind) { std::string s = world; return s.replace(s.rfind("WORLD"), 5, kind); };
        return s2::parseOriginalSave(read(world), read(sib("CNTRL")), read(sib("TRANS")));
    };
    const s2::OriginalSave sa = load(a), sb = load(b);
    std::ostringstream o;
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        s2::Game g(sa, seed);
        while (g.currentTick() < sb.control.time) g.tick();
        int boards = 0, stones = 0, donkeys = 0, done = 0, donkeyRoads = 0;
        for (const s2::Building& bl : g.buildings())
            if (bl.used && bl.player == 0) done += bl.finished, boards += bl.stock.wares[1], stones += bl.stock.wares[2], donkeys += bl.stock.people[29];
        for (const s2::Ware& w : g.wares())
            if (w.used && w.player == 0) boards += w.type == 1, stones += w.type == 2;
        for (std::size_t i = 0; i < g.network().roadCount(); ++i)
            if (const s2::Road* rd = g.network().road(static_cast<s2::u16>(i))) donkeyRoads += rd->type == s2::RoadType::Donkey;
        o << "\nseed " << seed << ": done " << done << " boards " << boards << " stones " << stones << " donkeys " << donkeys << " donkey roads " << donkeyRoads;
    }
    MESSAGE(o.str());
}

TEST_CASE("game: carrying on an original save matches the original's later save" * doctest::test_suite("compare")) {
    const char* a = std::getenv("S2_COMPARE_A");
    const char* b = std::getenv("S2_COMPARE_B");
    if (!a || !b) return;
    auto load = [](std::string world) {
        auto read = [](const std::string& p) {
            std::ifstream f(p, std::ios::binary);
            REQUIRE(f);
            return s2::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        };
        auto sibling = [&](const char* kind) {
            std::string s = world;
            const auto at = s.rfind("WORLD");
            return s.replace(at, 5, kind);
        };
        s2::OriginalSave sv = s2::parseOriginalSave(read(world), read(sibling("CNTRL")), read(sibling("TRANS")));
        sv.computers = s2::parseOriginalComputers(read(sibling("COMPY")), sv.control);
        return sv;
    };
    const s2::OriginalSave sa = load(a), sb = load(b);
    const char* seedEnv = std::getenv("S2_COMPARE_SEED");
    s2::Game ga(sa, seedEnv ? static_cast<std::uint32_t>(std::atoi(seedEnv)) : 1), gb(sb, 1);
    // The work takes as long as the game's animations, as in the app.
    REQUIRE_GAME_DIR(vfs);
    const s2::Animations anims = s2::parseAnimations(vfs->read("DATA/ANIMDAT/ROM_ANIM.DAT"));
    ga.setAnimations(&anims);
    // Saved during a chapter of the campaign: the mission goes on.
    int chapter = -1;
    for (int n = 0; n < 10 && chapter < 0 && !sa.transport.events.records.empty(); ++n) {
        char path[64];
        std::snprintf(path, sizeof path, "DATA/MISSIONS/MIS_%04d.RTX", n);
        if (auto d = vfs->tryRead(path); d && ga.continueMission(s2::parseRtx(*d), sa)) chapter = n;
    }
    if (chapter >= 0) MESSAGE("carrying on chapter " << chapter + 1 << " with " << ga.mission().events.size() << " events to come");
    // The computer players play on, as in the game.
    for (const auto& hq : ga.headquarters())
        if (hq.player != 0) ga.startClassicAi(hq.player, s2::leaderDifficulty(ga.missionLeader(hq.player)));
    const std::uint64_t until = sb.control.time;
    MESSAGE("carrying on from step " << sa.control.time << " to " << until);
    auto sites = [&](const char* when) {
        std::ostringstream o;
        o << when << ":";
        for (const s2::Building& bl : ga.buildings())
            if (bl.used && !bl.finished)
                o << " [t" << bl.type << " del " << bl.delivered[0] << "/" << bl.delivered[1] << " in " << bl.builtIn[0] << "/" << bl.builtIn[1] << " ord " << bl.ordered[0] << "/" << bl.ordered[1] << " c" << bl.counter << " b" << bl.builder << (bl.builderPresent ? "+" : "") << "]";
        MESSAGE(o.str());
    };
    auto donkeyRoads = [](const s2::Game& g) {
        int n = 0;
        for (std::size_t i = 0; i < g.network().roadCount(); ++i)
            if (const s2::Road* rd = g.network().road(static_cast<s2::u16>(i))) n += rd->type == s2::RoadType::Donkey;
        return n;
    };
    auto saveDonkeyRoads = [](const s2::OriginalSave& sv) {
        int n = 0;
        for (const auto& rd : sv.transport.roads) n += (rd.state & 3) == 2;  // the game's donkey roads
        return n;
    };
    {
        int flags = 0, roads = 0;
        for (std::size_t i = 0; i < ga.network().flagCount(); ++i) flags += ga.network().flag(static_cast<s2::u16>(i)) != nullptr;
        for (std::size_t i = 0; i < ga.network().roadCount(); ++i) roads += ga.network().road(static_cast<s2::u16>(i)) != nullptr;
        MESSAGE("import: flags " << flags << " of " << sa.transport.flags.size() << ", roads " << roads << " of " << sa.transport.roads.size() << ", donkey roads "
                                 << donkeyRoads(ga) << " of " << saveDonkeyRoads(sa));
    }
    auto ranks = [](const s2::Game& g, int p) {
        std::array<int, 5> r{};
        for (const s2::Building& bl : g.buildings())
            if (bl.used && bl.player == p)
                for (std::size_t k = 0; k < 5; ++k) r[k] += bl.soldiers[k] + bl.stock.people[22 + k];
        std::ostringstream o;
        for (int v : r) o << " " << v;
        return o.str();
    };
    for (int pl = 0; pl < 3; ++pl) MESSAGE("player " << pl << " soldiers by rank at the start:" << ranks(ga, pl));
    auto zones = [](const s2::Game& g, int p) {
        std::array<int, 3> z{};
        for (const s2::Building& bl : g.buildings())
            if (bl.used && bl.player == p && bl.finished && s2::buildingType(bl.type).military()) ++z[static_cast<std::size_t>(std::clamp(int(bl.zone), 0, 2))];
        return std::to_string(z[0]) + " inland " + std::to_string(z[1]) + " centre " + std::to_string(z[2]) + " border";
    };
    s2::Game g0(sa, 1);
    if (std::getenv("S2_COMPARE_LAND")) {
        // The land as the port works it out on loading, against the save's own.
        std::map<std::string, int> diff;
        std::ostringstream ex;
        int shown = 0;
        for (int y = 0; y < g0.world().height(); ++y)
            for (int x = 0; x < g0.world().width(); ++x) {
                const int a = sa.world.at(s2::OriginalWorld::Owner, x, y) & 7, b = g0.world().owner({x, y});
                if (a == b) continue;
                ++diff["save " + std::to_string(a) + " port " + std::to_string(b)];
                if (shown++ < 25) ex << " " << x << "," << y << "(" << a << "/" << b << " infl " << int(sa.world.at(s2::OriginalWorld::Influence, x, y)) << ")";
            }
        std::ostringstream m;
        for (const auto& [k, v] : diff) m << " [" << k << ": " << v << "]";
        MESSAGE("land differences on loading:" << m.str() << "\n" << ex.str());
    }
    if (std::getenv("S2_COMPARE_BQ")) {
        // The building-quality layer as the original saved it against the port's.
        std::map<std::string, int> diff;
        int shown = 0;
        std::ostringstream ex;
        for (int y = 0; y < g0.world().height(); ++y)
            for (int x = 0; x < g0.world().width(); ++x) {
                const int a = sa.world.at(s2::OriginalWorld::BuildQuality, x, y), b = g0.world().quality({x, y});
                if (a == b) continue;
                const s2::u16 o = g0.world().object({x, y});
                std::ostringstream k;
                k << "save " << std::hex << a << " port " << b << " obj " << (o >> 8);
                ++diff[k.str()];
                if (shown < 15) ex << " [" << std::dec << x << "," << y << " " << k.str() << "]", ++shown;
            }
        std::ostringstream m;
        for (const auto& [k, v] : diff) m << " [" << k << ": " << v << "]";
        MESSAGE("quality differences:" << m.str() << "\n examples:" << ex.str());
        // Nodes next to a field: is bit 0x08 clear (could be sown)?
        int saveClear = 0, portClear = 0, total = 0;
        for (int y = 0; y < g0.world().height(); ++y)
            for (int x = 0; x < g0.world().width(); ++x) {
                bool nearField = false;
                for (int d = 0; d < 6; ++d)
                    nearField |= (g0.world().object(g0.world().neighbour({x, y}, static_cast<s2::Dir>(d))) & 0xFC00) == 0xD000;
                if (!nearField || g0.world().object({x, y}) != 0) continue;
                ++total;
                saveClear += (sa.world.at(s2::OriginalWorld::BuildQuality, x, y) & 8) == 0;
                portClear += (g0.world().quality({x, y}) & 8) == 0;
            }
        MESSAGE("empty nodes next to a field: " << total << ", sowable in the save " << saveClear << ", in the port " << portClear);
    }
    if (std::getenv("S2_COMPARE_ZONES")) {
        s2::Game gz(sa, 1);
        for (int k = 0; k < 40; ++k) gz.tick();
        std::ostringstream m;
        for (std::size_t i = 0; i < g0.buildings().size() && i < gz.buildings().size(); ++i) {
            const s2::Building& x = g0.buildings()[i];
            if (x.used && x.finished && s2::buildingType(x.type).military() && x.zone != gz.buildings()[i].zone)
                m << " [p" << x.player << " t" << x.type << " at " << x.pos[0] << "," << x.pos[1] << " save " << int(x.zone) << " port " << int(gz.buildings()[i].zone) << "]";
        }
        MESSAGE("zones differing:" << m.str());
    }
    sites("start");
    std::vector<std::pair<s2::NodePos, int>> trackedFields;
    if (std::getenv("S2_COMPARE_GROWTH"))
        for (int y = 0; y < ga.world().height(); ++y)
            for (int x = 0; x < ga.world().width(); ++x)
                if (const s2::u16 o = ga.world().object({x, y}); (o & 0xFC00) == 0xD000 && ga.world().owner({x, y}) == 0) trackedFields.push_back({{x, y}, o & 7});
    std::map<std::string, int> noticeCount;
    long farmStarts = 0, farmIdle = 0, farmOut = 0, farmWait = 0, farmFlagFull = 0;
    std::vector<bool> wasWaiting(ga.buildings().size() + 1000, false);
    const std::uint64_t startTick = ga.currentTick();
    const char* sitesAt = std::getenv("S2_SITES_AT");
    while (ga.currentTick() < until) {
        ga.tick();
        if (sitesAt && ga.currentTick() - startTick == static_cast<std::uint64_t>(std::atoi(sitesAt))) {
            sites("mid");
            std::ostringstream w;
            for (const s2::Building& bl : ga.buildings())
                if (bl.used && bl.type == 0) w << " [" << bl.pos[0] << "," << bl.pos[1] << (bl.finished ? "" : " site") << (bl.workerHome ? " home" : "") << (bl.workerRequested ? " req" : "") << "]";
            MESSAGE("woodcutters mid:" << w.str());
            std::ostringstream q;
            for (auto [bld, job, prio] : ga.requestList()) q << " (" << bld << " j" << job << " p" << prio << ")";
            int builders = 0, hammers = 0, helpers = 0;
            for (const s2::Building& bl : ga.buildings())
                if (bl.used && bl.player == 0) builders += bl.stock.people[19], hammers += bl.stock.wares[20], helpers += bl.stock.people[0];
            MESSAGE("requests mid:" << q.str() << "\n builders " << builders << " hammers " << hammers << " helpers " << helpers);
        }
        if (!trackedFields.empty() && (ga.currentTick() - startTick == 800 || ga.currentTick() - startTick == 1600)) {
            std::ostringstream m;
            for (const auto& [p, st] : trackedFields) {
                const s2::u16 o = ga.world().object(p);
                m << " " << st << "->" << ((o & 0xFC00) == 0xD000 ? std::to_string(o & 7) : (o & 0xFF00) == 0xD600 ? std::string("stubble") : std::string("x") + std::to_string(o >> 8));
            }
            MESSAGE("after " << ga.currentTick() - startTick << " steps:" << m.str());
            for (const auto& [p, st] : trackedFields)
                if (st == 3 && (ga.world().object(p) & 7) == 3) {
                    std::ostringstream q;
                    q << "ripe at " << p.x << "," << p.y << ":";
                    for (const s2::Building& bl : ga.buildings())
                        if (bl.used && bl.type == 6 && std::abs(bl.pos[0] - p.x) <= 4 && std::abs(bl.pos[1] - p.y) <= 4)
                            q << " farm " << bl.pos[0] << "," << bl.pos[1] << " p" << bl.player << (bl.finished ? "" : " site") << (bl.workerHome ? " home" : "") << (bl.waiting ? " waiting" : "") << (bl.workerRequested ? " requested" : "");
                    MESSAGE(q.str());
                }
        }
        if (std::getenv("S2_COMPARE_CARRIERS") && ga.currentTick() % 500 == 0) {
            int lost = 0, total = 0;
            for (std::size_t r = 0; r < ga.network().roadCount(); ++r)
                if (const s2::Road* rd = ga.network().road(static_cast<s2::u16>(r)); rd && rd->type != s2::RoadType::Sea) {
                    ++total;
                    lost += rd->carrierArrived && rd->carrier == s2::kNone;
                }
            MESSAGE("tick " << ga.currentTick() << ": roads served but without a carrier " << lost << " of " << total);
        }
        if (std::getenv("S2_COMPARE_FARM1") && ga.currentTick() % 48 == 46)
            for (const s2::Building& bl : ga.buildings())
                if (bl.used && bl.type == 6 && bl.pos[0] == 45 && bl.pos[1] == 33) {
                    int sowable = 0, ripe = 0;
                    const s2::World& w = ga.world();
                    s2::NodePos n{45, 33};
                    for (int r = 1; r <= 2; ++r) {
                        n = w.neighbour(n, s2::Dir::NorthWest);
                        for (int d = 0; d < 6; ++d)
                            for (int k = 0; k < r; ++k) {
                                n = w.neighbour(n, static_cast<s2::Dir>(d));
                                sowable += (w.quality(n) & 8) == 0;
                                ripe += (w.object(n) & 0xFC07) == 0xD003;
                            }
                    }
                    if (ga.currentTick() < 90000)
                        MESSAGE("t" << ga.currentTick() << " farm 45,33 home " << bl.workerHome << " waiting " << bl.waiting << " count " << bl.waitCount << " sowable " << sowable << " ripe " << ripe
                                    << " out " << int(bl.outputs[0]) << " stopped " << bl.stopped);
                }
        if (std::getenv("S2_COMPARE_FARMS"))
            for (std::size_t i = 0; i < ga.buildings().size() && i < wasWaiting.size(); ++i) {
                const s2::Building& bl = ga.buildings()[i];
                if (!bl.used || bl.player != 0 || bl.type != 6 || !bl.finished) continue;
                if (bl.waiting && !wasWaiting[i]) ++farmStarts;
                wasWaiting[i] = bl.waiting;
                if (bl.workerHome && !bl.waiting) {
                    ++farmIdle;
                    if (ga.currentTick() % 480 == 0) {
                        // What is around it (radius 2).
                        std::map<std::string, int> around;
                        const s2::World& w = ga.world();
                        s2::NodePos c{bl.pos[0], bl.pos[1]};
                        for (int r = 1; r <= 2; ++r) {
                            c = w.neighbour(c, s2::Dir::NorthWest);
                            for (int d = 0; d < 6; ++d)
                                for (int k = 0; k < r; ++k) {
                                    c = w.neighbour(c, static_cast<s2::Dir>(d));
                                    const s2::u16 o = w.object(c);
                                    std::ostringstream key;
                                    if ((o & 0xFC00) == 0xD000) key << "field" << (o & 7);
                                    else if (o == 0) key << "empty q" << std::hex << int(w.quality(c));
                                    else key << "obj" << std::hex << (o >> 8) << " q" << int(w.quality(c));
                                    ++around[key.str()];
                                }
                        }
                        std::ostringstream m;
                        for (const auto& [k, v] : around) m << " " << k << ":" << v;
                        MESSAGE("idle farm " << bl.pos[0] << "," << bl.pos[1] << m.str());
                    }
                    const s2::Flag* fl = ga.network().flag(bl.flag);
                    int n = 0;
                    if (fl) for (const s2::Ware& w : ga.wares()) n += w.used && w.flag == bl.flag && w.carrier == s2::kNone;
                    if (n >= 8) ++farmFlagFull;
                } else if (!bl.workerHome) ++farmOut;
                else ++farmWait;
            }
        for (const auto& n : ga.takeNotices())
            if (n.kind == s2::Game::Notice::LandLost || n.kind == s2::Game::Notice::UnderAttack || n.kind == s2::Game::Notice::BuildingLost || n.kind == s2::Game::Notice::BuildingTaken)
                ++noticeCount["p" + std::to_string(n.player) + " kind " + std::to_string(int(n.kind)) + " at " + std::to_string(n.pos.x) + "," + std::to_string(n.pos.y)];
    }
    if (std::getenv("S2_COMPARE_FARMS")) MESSAGE("player 0 farms: starts " << farmStarts << ", farm-steps idle " << farmIdle << " (flag full " << farmFlagFull << "), out " << farmOut << ", waiting home " << farmWait);
    {
        std::ostringstream m;
        for (const auto& [k, v] : noticeCount) m << " [" << k << ": " << v << "]";
        MESSAGE("port's war notices:" << m.str());
    }
    sites("end");
    MESSAGE("player 0 zones, port: " << zones(ga, 0) << " | original: " << zones(gb, 0));
    for (int pl = 0; pl < 3; ++pl) MESSAGE("player " << pl << " soldiers by rank, port:" << ranks(ga, pl) << " | original:" << ranks(gb, pl));
    auto where = [](const s2::Game& g, int p) {
        std::array<int, 5> in{}, store{};
        int room = 0;
        for (const s2::Building& bl : g.buildings())
            if (bl.used && bl.player == p)
                for (std::size_t k = 0; k < 5; ++k) in[k] += bl.soldiers[k], store[k] += bl.stock.people[22 + k];
        for (const s2::Building& bl : g.buildings())
            if (bl.used && bl.player == p && bl.finished && s2::buildingType(bl.type).military()) {
                int n = 0;
                for (int v : bl.soldiers) n += v;
                room += s2::buildingType(bl.type).soldierCapacity() - n;
            }
        std::ostringstream o;
        o << " in buildings";
        for (int v : in) o << " " << v;
        o << ", in storehouses";
        for (int v : store) o << " " << v;
        o << ", room " << room;
        return o.str();
    };
    for (int pl = 0; pl < 3; ++pl) {
        auto mil = [&](const s2::Game& g) { std::ostringstream m; for (int v : g.settings(pl).military) m << " " << v; return m.str(); };
        MESSAGE("player " << pl << " port:" << where(ga, pl) << "\n         original:" << where(gb, pl) << "\n         start:" << where(g0, pl)
                          << "\n         military settings start" << mil(g0) << ", port" << mil(ga) << ", original" << mil(gb));
    }
    {
        // Gold coins: in storehouses, in military buildings, on their way; buildings with coins stopped.
        auto coins = [](const s2::Game& g, int p) {
            const int coin = s2::buildingType(26).input(0);  // a guardhouse's input
            int store = 0, in = 0, coming = 0, stopped = 0, mil = 0;
            for (const s2::Building& bl : g.buildings()) {
                if (!bl.used || bl.player != p) continue;
                store += bl.stock.wares[static_cast<std::size_t>(coin)];
                if (!bl.finished || !s2::buildingType(bl.type).military()) continue;
                ++mil;
                for (int k = 0; k < 4; ++k)
                    if (s2::buildingType(bl.type).input(k) == coin) in += bl.inputs[static_cast<std::size_t>(k)], coming += bl.inputsOrdered[static_cast<std::size_t>(k)];
                stopped += bl.stopped;
            }
            std::ostringstream o;
            o << store << " stored, " << in << " in, " << coming << " coming, " << stopped << " of " << mil << " stopped";
            return o.str();
        };
        std::ostringstream o;
        for (int p = 0; p < 3; ++p) o << "player " << p << " coins, port " << coins(ga, p) << " | original " << coins(gb, p) << " | start " << coins(g0, p) << "\n";
        MESSAGE(o.str());
    }
    if (std::getenv("S2_COMPARE_MIL")) {
        std::ostringstream m;
        for (std::size_t i = 0; i < gb.buildings().size(); ++i) {
            const s2::Building& ob = gb.buildings()[i];
            if (!ob.used || ob.player != 0 || !ob.finished || !s2::buildingType(ob.type).military()) continue;
            for (const s2::Building& pb : ga.buildings())
                if (pb.used && pb.flag == ob.flag && pb.type == ob.type) {
                    m << "t" << ob.type << " z" << int(pb.zone) << "/" << int(ob.zone) << " coins " << pb.inputs[0] + pb.inputs[1] << "/" << ob.inputs[0] + ob.inputs[1] << " soldiers";
                    for (int v : pb.soldiers) m << " " << v;
                    m << " /";
                    for (int v : ob.soldiers) m << " " << v;
                    m << (pb.stopped ? " stopped" : "") << (ob.stopped ? " ostopped" : "") << "\n";
                }
        }
        MESSAGE(m.str());
    }
    {
        // The world's objects: fields by stage, stubble, trees by stage.
        auto census = [](const s2::Game& g) {
            std::map<std::string, int> c;
            for (int y = 0; y < g.world().height(); ++y)
                for (int x = 0; x < g.world().width(); ++x) {
                    const s2::u16 o = g.world().object({x, y});
                    if ((o & 0xFC00) == 0xD000 && g.world().owner({x, y}) == 0) ++c["p0 field " + std::to_string(o & 7)];
                    if ((o & 0xFC00) == 0xD000) ++c["field " + std::to_string(o & 7)];
                    else if ((o & 0xFF00) == 0xD600) ++c["stubble"];
                    else if ((o & 0xFC00) == 0xC400) ++c["tree " + std::to_string((o >> 4) & 3)];
                }
            return c;
        };
        const auto ca = census(ga), cb = census(gb), c0 = census(g0);
        std::ostringstream m;
        std::set<std::string> keys;
        for (const auto& [k, v] : ca) keys.insert(k);
        for (const auto& [k, v] : cb) keys.insert(k);
        for (const auto& k : keys) m << " [" << k << ": " << (ca.count(k) ? ca.at(k) : 0) << " | " << (cb.count(k) ? cb.at(k) : 0) << " (" << (c0.count(k) ? c0.at(k) : 0) << ")]";
        MESSAGE("objects port | original (start):" << m.str());
        if (std::getenv("S2_COMPARE_FIELDS")) {
            std::ostringstream f;
            for (int y = 0; y < ga.world().height(); ++y)
                for (int x = 0; x < ga.world().width(); ++x) {
                    const s2::u16 o = ga.world().object({x, y});
                    if ((o & 0xFC00) != 0xD000 || (o & 7) != 3) continue;
                    f << " [" << x << "," << y << " owner " << int(ga.world().owner({x, y}));
                    for (const s2::Building& bl : ga.buildings())
                        if (bl.used && bl.type == 6 && std::abs(bl.pos[0] - x) <= 3 && std::abs(bl.pos[1] - y) <= 3)
                            f << " farm " << bl.pos[0] << "," << bl.pos[1] << " p" << bl.player << (bl.finished ? "" : " site") << (bl.workerHome ? " home" : "") << (bl.waiting ? " waiting" : "")
                              << " prod " << bl.productivity;
                    f << "]";
                }
            MESSAGE("ripe fields:" << f.str());
        }
    }
    for (int pl = 1; pl < 3; ++pl) {
        auto dist = [&](const s2::Game& g) {
            std::ostringstream m;
            for (const auto& grp : g.settings(pl).distribution) {
                m << " |";
                for (int v : grp) m << " " << v;
            }
            m << " | grain weights mill " << int(g.settings(pl).weight[10][4]) << " pigs " << int(g.settings(pl).weight[7][4]) << " donkeys " << int(g.settings(pl).weight[8][4]) << " brewery " << int(g.settings(pl).weight[17][4]);
            return m.str();
        };
        MESSAGE("player " << pl << " distribution port" << dist(ga) << "\n  original" << dist(gb) << "\n  start" << dist(g0));
    }
    if (std::getenv("S2_COMPARE_MILLS")) {
        std::ostringstream m;
        for (std::size_t i = 0; i < ga.buildings().size(); ++i) {
            const s2::Building& bl = ga.buildings()[i];
            if (!bl.used || bl.player != 1 || (bl.type != 10 && bl.type != 11 && bl.type != 6)) continue;
            m << "\n t" << bl.type << " at " << bl.pos[0] << "," << bl.pos[1] << " in " << bl.inputs[0] << "/" << bl.inputs[1] << " ordered " << bl.inputsOrdered[0] << "/" << bl.inputsOrdered[1]
              << " prod " << bl.productivity << (bl.workerHome ? " home" : "") << (bl.waiting ? " waiting" : "") << (bl.workerRequested ? " requested" : "") << (bl.finished ? "" : " site");
        }
        for (const s2::Ware& w : ga.wares())
            if (w.used && w.player == 1 && w.type == 4) {
                m << "\n grain at flag " << w.flag << " dest " << w.destination << " carrier " << w.carrier;
                if (w.destination < ga.buildings().size()) m << " (t" << ga.buildings()[w.destination].type << ")";
            }
        for (s2::u16 fid : {s2::u16(74), s2::u16(65), s2::u16(1), s2::u16(45), s2::u16(22), s2::u16(10), s2::u16(251)}) {
            const s2::Flag* fl = ga.network().flag(fid);
            if (!fl) continue;
            int n = 0;
            for (s2::u16 w : fl->wares) n += w != s2::kNone;
            m << "\n flag " << fid << " at " << fl->pos.x << "," << fl->pos.y << " wares " << n << ":";
            for (s2::u16 wi : fl->wares)
                if (wi != s2::kNone) {
                    const s2::Ware& w = ga.wares()[wi];
                    m << " (w" << w.type << " dest " << w.destination << " next " << w.nextRoad << ")";
                }
            for (int d = 0; d < 6; ++d)
                if (fl->road[d] != s2::kNone) {
                    const s2::Road* rd = ga.network().road(fl->road[d]);
                    int carriers = 0;
                    std::string states;
                    for (const s2::Figure& fg : ga.figures().all())
                        if (fg.used && fg.road == fl->road[d]) ++carriers, states += " " + std::to_string(int(fg.state)) + "@" + std::to_string(fg.pos.x) + "," + std::to_string(fg.pos.y);
                    m << " [dir " << d << " road " << fl->road[d] << " type " << int(rd->type) << " figures " << carriers << states << " carrier " << rd->carrier << (rd->carrierArrived ? " arrived" : "") << " donkey " << rd->donkey << " to flag "
                      << fl->neighbourFlag[d] << "]";
                }
        }
        MESSAGE("player 1 grain:" << m.str());
        std::ostringstream q;
        for (std::size_t i = 0; i < ga.buildings().size() && i < g0.buildings().size(); ++i) {
            const s2::Building& bl = ga.buildings()[i];
            if (!bl.used || bl.player != 2 || (bl.type != 12 && bl.type != 14 && bl.type != 20)) continue;
            q << "\n t" << bl.type << " at " << bl.pos[0] << "," << bl.pos[1] << " prod " << bl.productivity << " (start " << g0.buildings()[i].productivity << ")" << (bl.exhausted ? " exhausted" : "") << (bl.workerHome ? " home" : "")
              << (bl.workerRequested ? " requested" : "") << (bl.waiting ? " waiting" : "") << " in " << bl.inputs[0] << "/" << bl.inputs[1] << "/" << bl.inputs[2] << " ord " << bl.inputsOrdered[0] << "/" << bl.inputsOrdered[1] << "/" << bl.inputsOrdered[2];
        }
        MESSAGE("player 2 fishers and coal mines:" << q.str());
        std::ostringstream fz;
        for (const s2::Building& ob : gb.buildings())
            if (ob.used && ob.player == 2 && ob.type == 3) {
                fz << "\n fishery " << ob.pos[0] << "," << ob.pos[1] << " original prod " << ob.productivity << (ob.workerHome ? " home" : "") << (ob.finished ? "" : " site");
                for (const s2::Building& pb : ga.buildings())
                    if (pb.used && pb.pos[0] == ob.pos[0] && pb.pos[1] == ob.pos[1]) fz << " | port prod " << pb.productivity << (pb.workerHome ? " home" : "") << (pb.workerRequested ? " requested" : "") << (pb.exhausted ? " exhausted" : "") << (pb.finished ? "" : " site");
                for (const s2::Building& sb : g0.buildings())
                    if (sb.used && sb.pos[0] == ob.pos[0] && sb.pos[1] == ob.pos[1]) fz << " | start prod " << sb.productivity << (sb.workerHome ? " home" : "") << (sb.finished ? "" : " site");
            }
        MESSAGE("player 2 fisheries:" << fz.str());
        auto fish = [](const s2::Game& g, s2::NodePos c) {
            int units = 0, nodes = 0;
            for (int dy = -9; dy <= 9; ++dy)
                for (int dx = -9; dx <= 9; ++dx) {
                    const s2::u8 r = g.world().resources(g.world().wrap(c.x + dx, c.y + dy));
                    if ((r & 0xE0) == 0x80 && (r & 0x18) == 0 && (r & 7)) units += r & 7, ++nodes;
                }
            return std::to_string(units) + " in " + std::to_string(nodes) + " nodes";
        };
        {
            std::ostringstream r8;
            const s2::World& w = ga.world();
            s2::NodePos c{113, 45};
            for (int r = 1; r <= 9; ++r) {
                c = w.neighbour(c, s2::Dir::NorthWest);
                for (int d = 0; d < 6; ++d)
                    for (int k = 0; k < r; ++k) {
                        c = w.neighbour(c, static_cast<s2::Dir>(d));
                        const s2::u8 res = w.resources(c);
                        if ((res & 0xE0) == 0x80 && (res & 7))
                            r8 << " [" << c.x << "," << c.y << " ring " << r << " amount " << (res & 7) << " water " << ((s2::terrainMaskAround(w, c) & s2::terrain_mask::kAllWater) ? 1 : 0) << "]";
                    }
            }
            MESSAGE("fish nodes by ring around 113,45:" << r8.str());
        }
        for (s2::NodePos c : {s2::NodePos{113, 45}, s2::NodePos{99, 50}, s2::NodePos{110, 53}})
            MESSAGE("fish around " << c.x << "," << c.y << ": port " << fish(ga, c) << " | original " << fish(gb, c) << " | start " << fish(g0, c));
    }
    {
        auto fullFlags = [](const s2::Game& g, int pl) {
            int full = 0, wares = 0;
            for (std::size_t i = 0; i < g.network().flagCount(); ++i)
                if (const s2::Flag* fl = g.network().flag(static_cast<s2::u16>(i)); fl && fl->player == pl) {
                    int n = 0;
                    for (s2::u16 w : fl->wares) n += w != s2::kNone;
                    full += n == 8, wares += n;
                }
            return std::to_string(full) + " full, " + std::to_string(wares) + " wares";
        };
        for (int pl = 0; pl < 3; ++pl) MESSAGE("player " << pl << " flags: port " << fullFlags(ga, pl) << " | original " << fullFlags(gb, pl) << " (start " << fullFlags(g0, pl) << ")");
    }
    if (chapter >= 0) {
        // The events being watched, and each end event's count, port | original.
        std::set<int> wa, wb;
        std::map<int, int> idOf, ca, cb;
        for (const auto& [index, r] : sb.transport.events.records) {
            idOf[index] = r[0];
            if (r[1] == s2::MissionEvent::End) cb[r[0]] = r[25];
        }
        for (s2::u8 id : ga.mission().current)
            if (id != 0xFF) wa.insert(id);
        for (s2::u8 i : sb.transport.activeEvents)
            if (i != 0xFF && idOf.count(i)) wb.insert(idOf[i]);
        for (const auto& e : ga.mission().events)
            if (e.type == s2::MissionEvent::End && cb.count(e.id)) ca[e.id] = e.counter;
        auto list = [](const std::set<int>& v) { std::ostringstream o; for (int x : v) o << " " << x; return o.str(); };
        auto counts = [](const std::map<int, int>& v) { std::ostringstream o; for (auto [k, x] : v) o << " " << k << ":" << x; return o.str(); };
        MESSAGE("watched events, port:" << list(wa) << "\n  original:" << list(wb) << "\nend events' counts, port:" << counts(ca) << "\n  original:" << counts(cb));
    }
    {
        // The newest statistics samples (scale 0 and 1), player 0: land,
        // buildings, inhabitants, merchandise, military, gold, productivity, kills.
        auto sample = [](const s2::Game& g, int sc, int i) {
            std::ostringstream o;
            for (auto v : g.statistics(0).history[static_cast<std::size_t>(sc)][static_cast<std::size_t>(i)].value) o << " " << v;
            return o.str();
        };
        for (int sc = 0; sc < 2; ++sc)
            for (int i = 0; i < 2; ++i) MESSAGE("statistics scale " << sc << " sample " << i << ", port:" << sample(ga, sc, i) << " | original:" << sample(gb, sc, i));
        // Every player's gold (coins ever had) and enemies defeated.
        const s2::Game g0(sa, 1);
        std::ostringstream o;
        for (int p = 0; p < 3; ++p)
            o << "player " << p << " gold/kills, port " << ga.statistics(p).gold << "/" << ga.statistics(p).kills << " | original " << gb.statistics(p).gold << "/"
              << gb.statistics(p).kills << " (start " << g0.statistics(p).gold << "/" << g0.statistics(p).kills << ")\n";
        MESSAGE(o.str());
    }
    if (std::getenv("S2_COMPARE_FARMLAND")) {
        // Each farm of player 0: what lies within 2 (fields, stubble, trees,
        // other objects, empty nodes that could be sown), port | original save.
        auto around = [&](NodePos c, auto objectAt, auto qualityAt) {
            int fields = 0, stubble = 0, trees = 0, other = 0, sowable = 0, empty = 0;
            const s2::World& w = ga.world();
            NodePos n = c;
            for (int r = 1; r <= 2; ++r) {
                n = w.neighbour(n, s2::Dir::NorthWest);
                for (int d = 0; d < 6; ++d)
                    for (int k = 0; k < r; ++k) {
                        n = w.neighbour(n, static_cast<s2::Dir>(d));
                        const int o = objectAt(n);
                        if ((o & 0xFC00) == 0xD000) ++fields;
                        else if ((o & 0xFC00) == 0xD400) ++stubble;
                        else if ((o & 0xFC00) == 0xC400) ++trees;
                        else if (o) ++other;
                        else ++empty;
                        if ((qualityAt(n) & 8) == 0) ++sowable;
                    }
            }
            std::ostringstream o;
            o << fields << "f " << stubble << "s " << trees << "t " << other << "o " << empty << "e " << sowable << "sow";
            return o.str();
        };
        std::ostringstream m;
        for (const s2::Building& bl : gb.buildings())
            if (bl.used && bl.player == 0 && bl.type == 6 && bl.finished) {
                const NodePos c{bl.pos[0], bl.pos[1]};
                m << "\n farm " << c.x << "," << c.y << "  port "
                  << around(c, [&](NodePos n) { return int(ga.world().object(n)); }, [&](NodePos n) { return int(ga.world().quality(n)); }) << "  | original "
                  << around(c, [&](NodePos n) { return sb.world.at(s2::OriginalWorld::ObjectType, n.x, n.y) << 8 | sb.world.at(s2::OriginalWorld::ObjectIndex, n.x, n.y); },
                            [&](NodePos n) { return int(sb.world.at(s2::OriginalWorld::BuildQuality, n.x, n.y)); });
            }
        for (const s2::Building& bl : ga.buildings())
            if (bl.used && bl.player == 0 && bl.type == 6)
            {
                int orig = -1;
                for (const s2::Building& ob : gb.buildings())
                    if (ob.used && ob.pos[0] == bl.pos[0] && ob.pos[1] == bl.pos[1]) orig = ob.productivity;
                m << "\n port farm " << bl.pos[0] << "," << bl.pos[1] << (bl.workerHome ? " home" : "") << (bl.waiting ? " waiting" : "")
                  << " prod " << bl.productivity << " | original " << orig;
            }
        int farmers = 0;
        for (const s2::Figure& f : ga.figures().all())
            if (f.used && f.player == 0 && (int(f.job) == 7 || int(f.job) == 30)) ++farmers, m << "\n farmer job " << int(f.job) << " state " << int(f.state) << " at " << f.pos.x << "," << f.pos.y << " building " << f.building;
        MESSAGE("player 0 farms' surroundings:" << m.str());
    }
    MESSAGE("donkey roads port " << donkeyRoads(ga) << " | original " << saveDonkeyRoads(sb));
    struct Sum {
        std::array<int, 32> done{}, sites{}, prodSum{}, prodN{};
        std::array<int, s2::kWareTypes> wares{}, inputs{};
        std::array<int, s2::kJobTypes> people{};
        int land = 0, flags = 0, roads = 0;
    };
    auto sum = [](const s2::Game& g, int p) {
        Sum s;
        for (const s2::Building& bl : g.buildings()) {
            if (!bl.used || bl.player != p) continue;
            (bl.finished ? s.done : s.sites)[static_cast<std::size_t>(bl.type)]++;
            if (bl.finished && !s2::buildingType(bl.type).military() && bl.type < 22) s.prodSum[static_cast<std::size_t>(bl.type)] += bl.productivity, s.prodN[static_cast<std::size_t>(bl.type)]++;
            for (int r = 0; r < 5; ++r) s.people[static_cast<std::size_t>(22 + r)] += bl.soldiers[static_cast<std::size_t>(r)];
            for (int k = 0; k < s2::kWareTypes; ++k) s.wares[static_cast<std::size_t>(k)] += bl.stock.wares[static_cast<std::size_t>(k)];
            for (int k = 0; k < s2::kJobTypes; ++k) s.people[static_cast<std::size_t>(k)] += bl.stock.people[static_cast<std::size_t>(k)];
            if (bl.finished)
                for (int k = 0; k < 4; ++k)
                    if (int w = s2::buildingType(bl.type).input(k); w >= 0 && w < s2::kWareTypes) s.inputs[static_cast<std::size_t>(w)] += bl.inputs[static_cast<std::size_t>(k)];
        }
        for (const s2::Ware& w : g.wares())
            if (w.used && w.player == p) ++s.wares[static_cast<std::size_t>(w.type)];
        for (int y = 0; y < g.world().height(); ++y)
            for (int x = 0; x < g.world().width(); ++x) s.land += g.world().owner({x, y}) == p;
        for (std::size_t i = 0; i < g.network().flagCount(); ++i)
            if (const s2::Flag* f = g.network().flag(static_cast<s2::u16>(i)); f && f->player == p) ++s.flags;
        for (std::size_t i = 0; i < g.network().roadCount(); ++i) s.roads += g.network().road(static_cast<s2::u16>(i)) != nullptr;
        return s;
    };
    if (std::getenv("S2_COMPARE_MINES")) {
        // Each player's mines: food in store and on its way, stopped, exhausted, productivity.
        std::ostringstream m;
        for (const s2::Game* g : {&g0, &ga, &gb}) {
            m << (g == &g0 ? "start" : g == &ga ? "port" : "original") << " p2 tools:";
            for (int t : g->settings(2).tools) m << " " << t;
            m << " | metalworks:";
            for (const s2::Building& bl : g->buildings())
                if (bl.used && bl.player == 2 && bl.type == 13)
                    m << " [" << bl.pos[0] << "," << bl.pos[1] << (bl.finished ? "" : " site") << " in " << bl.inputs[0] << "/" << bl.inputs[1] << " ord " << bl.inputsOrdered[0] << "/"
                      << bl.inputsOrdered[1] << (bl.workerHome ? " home" : "") << (bl.stopped ? " STOP" : "") << " p" << bl.productivity << "]";
            m << "\n" << (g == &g0 ? "start" : g == &ga ? "port" : "original") << " mines:";
            for (const s2::Building& bl : g->buildings())
                if (bl.used && bl.finished && bl.type >= 18 && bl.type <= 21)
                    m << " [p" << bl.player << " t" << bl.type << " " << bl.pos[0] << "," << bl.pos[1] << " in " << bl.inputs[0] << "/" << bl.inputs[1] << "/"
                      << bl.inputs[2] << " ord " << bl.inputsOrdered[0] << "/" << bl.inputsOrdered[1] << "/" << bl.inputsOrdered[2] << (bl.stopped ? " STOP" : "")
                      << (bl.exhausted ? " EXH" : "") << (bl.workerRequested ? " wreq" : "") << (bl.workerHome ? " home" : "") << (bl.waiting ? " wait" : "")
                      << " wc" << bl.waitCount << " p" << bl.productivity << "]";
            m << "\n";
        }
        MESSAGE(m.str());
    }
    std::ostringstream o;
    for (int pl = 0; pl < 3; ++pl) {
    const Sum p0 = sum(g0, pl), pa = sum(ga, pl), pb = sum(gb, pl);
    if (pa.land == 0 && pb.land == 0) continue;
    o << "player " << pl << ", port | original (start):\n";
    o << "land " << pa.land << " | " << pb.land << ", flags " << pa.flags << " | " << pb.flags << ", roads " << pa.roads << " | " << pb.roads << "\n";
    for (int t = 0; t < 32; ++t)
        if (pa.done[static_cast<std::size_t>(t)] || pb.done[static_cast<std::size_t>(t)] || pa.sites[static_cast<std::size_t>(t)] || pb.sites[static_cast<std::size_t>(t)])
            o << "building " << t << ": " << pa.done[static_cast<std::size_t>(t)] << "+" << pa.sites[static_cast<std::size_t>(t)] << " sites | " << pb.done[static_cast<std::size_t>(t)] << "+"
              << pb.sites[static_cast<std::size_t>(t)] << " sites"
              << (pa.prodN[static_cast<std::size_t>(t)] && pb.prodN[static_cast<std::size_t>(t)]
                      ? ", productivity " + std::to_string(pa.prodSum[static_cast<std::size_t>(t)] / pa.prodN[static_cast<std::size_t>(t)]) + " | " +
                            std::to_string(pb.prodSum[static_cast<std::size_t>(t)] / pb.prodN[static_cast<std::size_t>(t)]) +
                            (p0.prodN[static_cast<std::size_t>(t)] ? " (" + std::to_string(p0.prodSum[static_cast<std::size_t>(t)] / p0.prodN[static_cast<std::size_t>(t)]) + ")" : std::string())
                      : std::string())
              << "\n";
    for (int k = 0; k < s2::kWareTypes; ++k)
        if (pa.wares[static_cast<std::size_t>(k)] != pb.wares[static_cast<std::size_t>(k)]) o << "ware " << k << ": " << pa.wares[static_cast<std::size_t>(k)] << " | " << pb.wares[static_cast<std::size_t>(k)] << " (" << p0.wares[static_cast<std::size_t>(k)] << ")\n";
    for (int k = 0; k < s2::kWareTypes; ++k)
        if (pa.inputs[static_cast<std::size_t>(k)] != pb.inputs[static_cast<std::size_t>(k)]) o << "input " << k << ": " << pa.inputs[static_cast<std::size_t>(k)] << " | " << pb.inputs[static_cast<std::size_t>(k)] << " (" << p0.inputs[static_cast<std::size_t>(k)] << ")\n";
    for (int k = 0; k < s2::kJobTypes; ++k)
        if (pa.people[static_cast<std::size_t>(k)] != pb.people[static_cast<std::size_t>(k)]) o << "job " << k << ": " << pa.people[static_cast<std::size_t>(k)] << " | " << pb.people[static_cast<std::size_t>(k)] << " (" << p0.people[static_cast<std::size_t>(k)] << ")\n";
    }
    MESSAGE(o.str());
}

// A save's harbour, sea route, fight and ship records as they are
// (S2_DUMP_SEA=<WORLDnnn.DAT>), to work out their fields.
TEST_CASE("game: an original save's sea tables" * doctest::test_suite("dump")) {
    const char* w = std::getenv("S2_DUMP_SEA");
    if (!w) return;
    auto read = [](const std::string& p) {
        std::ifstream f(p, std::ios::binary);
        REQUIRE(f);
        return s2::Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    };
    std::string world = w;
    auto sib = [&](const char* kind) { std::string s = world; return s.replace(s.rfind("WORLD"), 5, kind); };
    const s2::OriginalSave sv = s2::parseOriginalSave(read(world), read(sib("CNTRL")), read(sib("TRANS")));
    std::ostringstream o;
    o << "time " << sv.control.time << "\n";
    auto dump = [&](const char* name, const s2::OriginalTransport::Table& t) {
        o << name << " (" << t.recordSize << " bytes):\n";
        for (const auto& [i, r] : t.records) {
            if (r.size() >= 2 && r[0] == 0xFF && r[1] == 0xFF) continue;  // unused
            o << "  #" << i << ":";
            for (std::size_t k = 0; k < r.size(); ++k)
                if (r[k]) o << " +" << k << "=" << std::hex << int(r[k]) << std::dec;
            o << "\n";
        }
    };
    dump("harbours", sv.transport.harbours);
    dump("routes", sv.transport.routes);
    dump("fights", sv.transport.fights);
    dump("ships", sv.transport.ships);
    // The ships' figures (ship +2).
    for (const auto& [i, r] : sv.transport.ships.records) {
        if ((r[0] & 7) == 1) continue;
        const unsigned fig = r[2] | r[3] << 8;
        for (const auto& [j, f] : sv.transport.figures.records)
            if (j == fig) {
                o << "ship " << i << " figure " << fig << ":";
                for (std::size_t k = 0; k < f.size(); ++k) o << " " << std::hex << int(f[k]) << std::dec;
                o << "\n";
            }
    }
    MESSAGE(o.str());
}
