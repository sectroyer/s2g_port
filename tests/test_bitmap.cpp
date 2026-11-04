// SPDX-License-Identifier: GPL-3.0-or-later
#include "doctest/doctest.h"
#include "formats/archive.h"
#include "test_util.h"

using namespace s2;
using s2test::bitmapPayload;
using s2test::Buf;

TEST_CASE("raw bitmap: pixels precede dimensions") {
    Buf b;
    b.u16(1).u32(6).bytes({1, 2, 3, 4, 5, 6}).u16(-1 & 0xFFFF).u16(2).u16(3).u16(2).zeros(8);
    ByteReader r(b.b);
    Bitmap bm = readBitmapRaw(r);
    CHECK(r.eof());
    CHECK(bm.width == 3);
    CHECK(bm.height == 2);
    CHECK(bm.nx == -1);
    CHECK(bm.ny == 2);
    CHECK(bm.indexAt(2, 1) == 6);
    CHECK(bm.kindAt(0, 0) == PixelKind::Opaque);
}

TEST_CASE("RLE bitmap: opaque/transparent pairs with terminator") {
    // width 5: 2 opaque, 1 transparent, 2 opaque, 0 transparent, FF
    auto payload = bitmapPayload(1, 2, 5, 1, {{2, 10, 11, 1, 2, 12, 13, 0, 0xFF}});
    ByteReader r(payload);
    Bitmap bm = readBitmapRle(r);
    CHECK(r.eof());
    CHECK(bm.nx == 1);
    CHECK(bm.kindAt(2, 0) == PixelKind::Transparent);
    CHECK(bm.indexAt(4, 0) == 13);
    CHECK(bm.source == ItemType::BitmapRle);
}

TEST_CASE("RLE bitmap: missing terminator is an error") {
    auto payload = bitmapPayload(0, 0, 2, 1, {{2, 1, 1, 0, 0x00}});
    ByteReader r(payload);
    CHECK_THROWS_AS(readBitmapRle(r), FormatError);
}

TEST_CASE("player bitmap: all four command classes") {
    // 2 transparent, 2 literal (5,6), 3 player shade 1, 2x repeat 9 => width 9
    auto payload = bitmapPayload(0, 0, 9, 1, {{0x02, 0x42, 5, 6, 0x83, 1, 0xC2, 9}});
    ByteReader r(payload);
    Bitmap bm = readBitmapPlayer(r);
    CHECK(bm.kindAt(1, 0) == PixelKind::Transparent);
    CHECK(bm.indexAt(3, 0) == 6);
    CHECK(bm.kindAt(4, 0) == PixelKind::Player);
    CHECK(bm.indexAt(6, 0) == 1);
    CHECK(bm.kindAt(8, 0) == PixelKind::Opaque);
    CHECK(bm.indexAt(8, 0) == 9);
}

TEST_CASE("player bitmap: overflow is an error") {
    auto payload = bitmapPayload(0, 0, 2, 1, {{0xC3, 1}});
    ByteReader r(payload);
    CHECK_THROWS_AS(readBitmapPlayer(r), FormatError);
}

TEST_CASE("shadow bitmap: shadow/transparent pairs") {
    auto payload = bitmapPayload(0, 0, 7, 1, {{0, 4, 3, 0, 0xFF}});
    ByteReader r(payload);
    Bitmap bm = readBitmapShadow(r);
    CHECK(bm.kindAt(3, 0) == PixelKind::Transparent);
    CHECK(bm.kindAt(4, 0) == PixelKind::Shadow);
    CHECK(bm.kindAt(6, 0) == PixelKind::Shadow);
}

TEST_CASE("LST: empty and used slots") {
    Buf b;
    b.u16(0x4E20).u32(3);
    b.u16(0);  // empty
    b.u16(1).u16(5).u16(0x100);
    for (int i = 0; i < 256; ++i) b.u8(i).u8(0).u8(255 - i);
    b.u16(1).u16(2).append(bitmapPayload(0, 0, 1, 1, {{1, 42, 0, 0xFF}}));
    ItemArchive a = parseLst(b.b);
    REQUIRE(a.size() == 3);
    CHECK(std::holds_alternative<std::monostate>(a.items[0]));
    REQUIRE(a.palette(1));
    CHECK(a.palette(1)->colors[10] == Rgb{10, 0, 245});
    REQUIRE(a.bitmap(2));
    CHECK(a.bitmap(2)->indexAt(0, 0) == 42);
}

TEST_CASE("LST: trailing garbage is rejected") {
    Buf b;
    b.u16(0x4E20).u32(1).u16(0).u8(7);
    CHECK_THROWS_AS(parseLst(b.b), FormatError);
}

TEST_CASE("font: glyphs 32..254, zero type = missing") {
    Buf b;
    b.u16(3).u8(4).u8(5);
    for (int c = 32; c <= 254; ++c) {
        if (c == 'A') b.u16(4).append(bitmapPayload(0, 0, 2, 1, {{0x82, 0}}));
        else b.u16(0);
    }
    Item it = parseSingleItem(b.b);
    const Font* f = std::get_if<Font>(&it);
    REQUIRE(f);
    CHECK(f->dx == 4);
    CHECK(f->glyphs['A'].has_value());
    CHECK_FALSE(f->glyphs['B'].has_value());
    CHECK(f->glyphs['A']->width == 2);
}
