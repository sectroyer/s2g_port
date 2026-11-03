// Integration tests against a real installation. Skipped unless S2_GAME_DIR is set.

#include "core/config.h"
#include "core/vfs.h"
#include "doctest/doctest.h"
#include "formats/archive.h"
#include "formats/bob.h"
#include "formats/iff.h"
#include "formats/map.h"
#include "formats/text.h"

#include <cstdlib>
#include <optional>

using namespace s2;
namespace fs = std::filesystem;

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
    int n = 0;
    for (const auto& rel : filesWithExt(*vfs, {".wld", ".swd"})) {
        CAPTURE(rel);
        CHECK_NOTHROW(parseMap(vfs->read(rel)));
        ++n;
    }
    CHECK(n == 179);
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
    MapFile m = parseMap(vfs->read("WORLDS/003.SWD"));
    int listed = 0;
    for (u8 v : m.layers[MapFile::Animals]) listed += v != 0;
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

TEST_CASE("game: a computer player builds up and expands, deterministically") {
    REQUIRE_GAME_DIR(vfs);
    MapFile m = parseMap(vfs->read("DATA/MAPS2/EUROPE.WLD"));
    auto run = [&](int ticks, int* finished, int* occupied, int* land) {
        Game g(m, 21);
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
    Game start(m, 21);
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
