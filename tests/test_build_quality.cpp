// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/vfs.h"
#include "doctest/doctest.h"
#include "formats/map.h"
#include "sim/build_quality.h"

#include <cstdlib>
#include <filesystem>

using namespace s2;
namespace fs = std::filesystem;

namespace {

// Flat meadow world.
World meadow(int w, int h) {
    World world(w, h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            world.setTerrain({x, y}, 0x08, 0x08);
            world.setAltitude({x, y}, 10);
        }
    updateBuildQualityAll(world);
    updateBuildQualityAll(world);
    return world;
}

}  // namespace

TEST_CASE("build quality: flat meadow allows castles") {
    World w = meadow(16, 16);
    CHECK(qualityOf(w.quality({8, 8})) == BuildQuality::Castle);
}

TEST_CASE("build quality: trees and flags nearby") {
    World w = meadow(16, 16);
    w.setObject({9, 8}, 0xC430);  // grown tree east of (8,8)
    updateBuildQuality(w, {8, 8});
    CHECK(qualityOf(w.quality({8, 8})) == BuildQuality::Hut);
    updateBuildQuality(w, {9, 8});
    CHECK(qualityOf(w.quality({9, 8})) == BuildQuality::Nothing);

    World f = meadow(16, 16);
    f.setObject({9, 8}, 0x8001);  // a flag east of (8,8): no second flag, buildings still fine
    updateBuildQuality(f, {8, 8});
    CHECK((f.quality({8, 8}) & kQualityNoFlag) != 0);
    CHECK(qualityOf(f.quality({8, 8})) == BuildQuality::Castle);
}

TEST_CASE("build quality: slopes") {
    World w = meadow(16, 16);
    w.setAltitude({8, 6}, 13);  // in the distance-2 ring, step of 3
    updateBuildQuality(w, {8, 8});
    CHECK(qualityOf(w.quality({8, 8})) == BuildQuality::Hut);
}

TEST_CASE("build quality: mountains give mines") {
    World w(16, 16, 0);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) w.setTerrain({x, y}, 0x01, 0x01), w.setAltitude({x, y}, 10);
    updateBuildQualityAll(w);
    updateBuildQualityAll(w);
    CHECK(qualityOf(w.quality({8, 8})) == BuildQuality::Mine);
}

TEST_CASE("game: build quality matches the stored layer of every map") {
    const char* dir = std::getenv("S2_GAME_DIR");
    if (!dir || !*dir) return;
    Vfs vfs(dir);
    long nodes = 0, mismatches = 0;
    int maps = 0;
    for (const auto& e : fs::recursive_directory_iterator(dir)) {
        std::string ext = toLowerAscii(e.path().extension().string());
        if (ext != ".wld" && ext != ".swd") continue;
        MapFile m = parseMap(vfs.read(fs::relative(e.path(), dir).generic_string()));
        World w(m);
        updateBuildQualityAll(w);
        long bad = 0;
        for (int y = 0; y < w.height(); ++y)
            for (int x = 0; x < w.width(); ++x)
                if (w.quality({x, y}) != m.at(MapFile::BuildQuality, x, y)) {
                    ++bad;
                    if (std::getenv("S2_BQ_DETAIL"))
                        MESSAGE(e.path().filename().string() << " (" << x << "," << y << ") stored=" << int(m.at(MapFile::BuildQuality, x, y))
                                << " computed=" << int(w.quality({x, y})) << " obj=" << std::hex << w.object({x, y})
                                << " mask=" << terrainMaskAround(w, {x, y}) << " up=" << int(w.terrainUp({x, y}))
                                << " down=" << int(w.terrainDown({x, y})) << std::dec);
                }
        if (bad) MESSAGE(e.path().filename().string() << ": " << bad << " of " << w.width() * w.height());
        nodes += w.width() * w.height();
        mismatches += bad;
        ++maps;
    }
    MESSAGE(maps << " maps, " << mismatches << " of " << nodes << " nodes differ");
    CHECK(mismatches == 0);
}
