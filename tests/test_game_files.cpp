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
