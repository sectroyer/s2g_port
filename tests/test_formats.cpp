// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/text_encoding.h"
#include "doctest/doctest.h"
#include "formats/archive.h"
#include "formats/iff.h"
#include "formats/map.h"
#include "formats/original_save.h"
#include "formats/text.h"
#include "sim/world.h"
#include "test_util.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

using namespace s2;
using s2test::Buf;

TEST_CASE("text archive: offsets relative to byte 10") {
    Buf strings;
    strings.str("ab").u8(0).str("c").u8(0);
    Buf b;
    b.u16(0xFDE7).u16(3).u16(1);
    b.u32(static_cast<u32>(12 + strings.b.size()));
    b.u32(12).u32(0).u32(15).append(strings.b);
    TextArchive t = parseTextArchive(b.b);
    REQUIRE(t.strings.size() == 3);
    CHECK(*t.strings[0] == "ab");
    CHECK_FALSE(t.strings[1].has_value());
    CHECK(*t.strings[2] == "c");
}

TEST_CASE("game text to UTF-8: Polish and umlauts") {
    CHECK(gameTextToUtf8("M\xB9ka") == "M\xC4\x85ka");     // ą
    CHECK(gameTextToUtf8("\x8Cwinie") == "\xC5\x9Awinie");  // Ś
    CHECK(gameTextToUtf8("G\x81nther") == "G\xC3\xBCnther");  // ü
}

TEST_CASE("IFF PBM with ByteRun1 body") {
    Buf bmhd;
    bmhd.u16be(3).u16be(2).u16be(0).u16be(0).u8(8).u8(0).u8(1).u8(0).u16be(0).u8(1).u8(1).u16be(3).u16be(2);
    Buf cmap;
    for (int i = 0; i < 256; ++i) cmap.u8(i).u8(i).u8(i);
    // rows are padded to 4 bytes: row0 = 7 7 7 0 (run), row1 = 1 2 3 0 (literal)
    Buf body;
    body.u8(static_cast<u8>(-2)).u8(7).u8(0).u8(0).u8(3).bytes({1, 2, 3, 0});
    Buf form;
    form.str("PBM ").str("BMHD").u32be(20).append(bmhd.b).str("CMAP").u32be(768).append(cmap.b);
    form.str("BODY").u32be(static_cast<u32>(body.b.size())).append(body.b);
    if (body.b.size() & 1) form.u8(0);
    Buf file;
    file.str("FORM").u32be(static_cast<u32>(form.b.size())).append(form.b);
    IffImage img = parseIff(file.b);
    CHECK(img.width == 3);
    CHECK(img.height == 2);
    CHECK(img.pixels == Bytes{7, 7, 7, 1, 2, 3});
    REQUIRE(img.palette);
    CHECK(img.palette->colors[200] == Rgb{200, 200, 200});
}

static Bytes makeMap(int w, int h, const char* title, bool animals) {
    Buf b;
    b.str("WORLD_V1.0");
    Bytes t(20, 0);
    std::memcpy(t.data(), title, std::min<std::size_t>(20, std::strlen(title)));
    b.append(t).u16(w).u16(h).u8(1).u8(2);
    b.zeros(20);  // author
    for (int i = 0; i < 7; ++i) b.u16(i == 0 ? 5 : 0xFFFF);
    for (int i = 0; i < 7; ++i) b.u16(i == 0 ? 6 : 0xFFFF);
    b.u8(0);
    for (int i = 0; i < 7; ++i) b.u8(i);
    b.zeros(2342 - b.b.size());
    b.u16(0x2711).u32(0).u16(w).u16(h);
    for (int l = 0; l < 14; ++l) {
        b.u16(0x2710).u32(0).u16(w).u16(h).u16(1).u32(static_cast<u32>(w * h));
        for (int i = 0; i < w * h; ++i) b.u8(l * 10 + i);
    }
    if (animals) b.u8(3).u16(1).u16(2);
    b.u8(0xFF);
    return b.b;
}

TEST_CASE("map: layers, header fields and animals") {
    MapFile m = parseMap(makeMap(4, 2, "Test", true));
    CHECK(m.width == 4);
    CHECK(m.height == 2);
    CHECK(m.title == "Test");
    CHECK(m.landscape == 1);
    CHECK(m.players == 2);
    CHECK(m.hqX[0] == 5);
    CHECK(m.hqY[0] == 6);
    CHECK(m.hqX[1] == 0xFFFF);
    CHECK(m.at(MapFile::TerrainUsd, 3, 1) == 27);
    REQUIRE(m.animals.size() == 1);
    CHECK(m.animals[0].species == 3);
    CHECK(m.animals[0].y == 2);
}

TEST_CASE("map: dimensions come from the extended header") {
    Bytes d = makeMap(4, 2, "ABCDEFGHIJKLMNOPQRST", false);
    d[30] = 'X';  // a 21-char title clobbering the width field
    d[31] = 0;
    MapFile m = parseMap(d);
    CHECK(m.width == 4);
    CHECK(m.title == "ABCDEFGHIJKLMNOPQRSTX");
}

TEST_CASE("palette cycling advances ranges with a rate") {
    Palette base;
    for (int i = 0; i < 256; ++i) base.colors[static_cast<std::size_t>(i)] = {static_cast<u8>(i), 0, 0};
    std::vector<ColorRange> ranges = {{10, 13, 16384, 0}, {20, 23, 0, 0}};  // 60 steps/s; static
    Palette p0 = cyclePalette(base, ranges, 0);
    CHECK(p0.colors[10].r == 10);
    Palette p1 = cyclePalette(base, ranges, 1000 / 60 + 1);  // one step
    CHECK(p1.colors[11].r == 10);
    CHECK(p1.colors[10].r == 13);
    CHECK(p1.colors[21].r == 21);
}

TEST_CASE("original save: layer packing") {
    // escape 0x00: a run of 5 x 7, a literal 3, the escape itself, 9
    const s2::Bytes packed{0x00, 0x00, 5, 7, 3, 0x00, 0, 9};
    CHECK(s2::unpackSaveLayer(packed) == s2::Bytes{7, 7, 7, 7, 7, 3, 0, 9});
}

TEST_CASE("original save: a saved world with packed and plain layers") {
    s2test::Buf b;
    b.u16(10001).u32(0xFFFFFFFFu).u16(0).u16(0).u16(3).u16(2);
    for (int i = 0; i < s2::OriginalWorld::kLayers; ++i) {
        if (i == s2::OriginalWorld::Scratch) continue;
        if (i % 2) b.u32(6).bytes({i, i, i, i, i, i});  // plain: as many bytes as nodes
        else b.u32(4).bytes({0xFF, 0xFF, 6, i});        // packed: 6 x i
    }
    s2::OriginalWorld w = s2::parseOriginalWorld(b.b);
    CHECK(w.width == 3);
    CHECK(w.at(s2::OriginalWorld::Owner, 2, 1) == 9);
    CHECK(w.at(s2::OriginalWorld::Sea, 0, 1) == 14);
    CHECK(w.layers[s2::OriginalWorld::Scratch].size() == 6);
}

TEST_CASE("original save: the world of a real saved game") {
    const char* dir = std::getenv("S2_ORIGINAL_SAVES");
    if (!dir) return;  // a folder with an original game's SAVE files (slot 909)
    std::ifstream f(std::string(dir) + "/WORLD909.DAT", std::ios::binary);
    REQUIRE(f);
    const s2::Bytes data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    s2::OriginalWorld w = s2::parseOriginalWorld(data);
    CHECK(w.width == 144);
    CHECK(w.height == 144);
    std::ifstream fc(std::string(dir) + "/CNTRL909.DAT", std::ios::binary);
    const s2::Bytes cntrl((std::istreambuf_iterator<char>(fc)), std::istreambuf_iterator<char>());
    const s2::OriginalControl c = s2::parseOriginalControl(cntrl);
    CHECK(c.landscape == 0);
    const s2::World world(w, c.landscape);
    int owned = 0;
    for (int y = 0; y < 144; ++y)
        for (int x = 0; x < 144; ++x) owned += world.owner({x, y}) != 7;
    MESSAGE("owned nodes in the saved game: " << owned);
    CHECK(owned > 0);
}

TEST_CASE("original save: the post's letters") {
    s2::Bytes d = {0x4C, 0, 0, 0};                 // the counter
    d.push_back(1);                                // player 0 has a post
    for (u8 b : {2, 0, 0, 0}) d.push_back(b);      // two letters
    auto letter = [&](u8 kind, u32 time, u16 x, u16 y, u16 type, u8 extra) {
        s2::Bytes l(28, 0);
        l[0] = 1, l[1] = kind;
        for (int i = 0; i < 4; ++i) l[static_cast<std::size_t>(3 + i)] = static_cast<u8>(time >> (8 * i));
        l[11] = static_cast<u8>(x), l[12] = static_cast<u8>(x >> 8), l[13] = static_cast<u8>(y), l[14] = static_cast<u8>(y >> 8);
        l[18] = static_cast<u8>(type), l[19] = static_cast<u8>(type >> 8);
        l[20] = extra;
        d.insert(d.end(), l.begin(), l.end());
    };
    letter(1, 1234, 40, 50, 0xFFFF, 3);   // a geologist's find
    letter(15, 99999, 0xFFFF, 0xFFFF, 26, 0);  // a building lost, nowhere
    d.push_back(0);                       // player 1: none
    d.push_back(1);                       // player 2: one letter
    for (u8 b : {1, 0, 0, 0}) d.push_back(b);
    letter(24, 7, 3, 4, 28, 0);
    const auto ls = s2::parseOriginalMails(d);
    REQUIRE(ls.size() == 3);
    CHECK(ls[0].player == 0);
    CHECK(ls[0].kind == 1);
    CHECK(ls[0].time == 1234);
    CHECK(ls[0].x == 40);
    CHECK(ls[0].y == 50);
    CHECK(ls[0].buildingType == -1);
    CHECK(ls[0].extra == 3);
    CHECK(ls[1].x == -1);
    CHECK(ls[1].buildingType == 26);
    CHECK(ls[2].player == 2);
    CHECK(ls[2].kind == 24);
}
