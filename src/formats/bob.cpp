// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/bob.h"

namespace s2 {

namespace {

constexpr u16 kBobMagic = 0x01F6;
constexpr u16 kBlobMarker = 0x01F5;
constexpr u16 kPicMarker = 0x01F4;

struct PicHeader {
    std::vector<u16> rowStart;
    int ny = 0;
};

ByteSpan readBlob(ByteReader& r) {
    if (r.u16le() != kBlobMarker) r.fail("BOB: expected data block marker");
    u16 size = r.u16le();
    return r.bytes(size);
}

PicHeader readPic(ByteReader& r) {
    if (r.u16le() != kPicMarker) r.fail("BOB: expected picture marker");
    PicHeader p;
    int height = r.u8_();
    p.rowStart.resize(static_cast<std::size_t>(height));
    for (auto& s : p.rowStart) s = r.u16le();
    p.ny = r.u8_();
    return p;
}

Bitmap decodePic(const PicHeader& p, ByteSpan blob) {
    Bitmap b;
    b.resize(BobSet::kWidth, static_cast<int>(p.rowStart.size()));
    b.nx = BobSet::kHotspotX;
    b.ny = p.ny;
    b.source = ItemType::BitmapPlayer;
    for (int y = 0; y < b.height; ++y) decodePlayerRow(blob, p.rowStart[static_cast<std::size_t>(y)], b.width, b, y);
    return b;
}

}  // namespace

BobSet parseBob(ByteSpan data) {
    ByteReader r(data);
    if (r.u16le() != kBobMagic) r.fail("not a BOB file");
    BobSet set;

    ByteSpan bodyBlob = readBlob(r);
    for (int i = 0; i < BobSet::kBodies; ++i) set.bodies.push_back(decodePic(readPic(r), bodyBlob));

    ByteSpan blobs[BobSet::kDirections];
    for (auto& b : blobs) b = readBlob(r);

    u16 overlayCount = r.u16le();
    std::vector<PicHeader> pics;
    pics.reserve(overlayCount);
    for (u16 i = 0; i < overlayCount; ++i) pics.push_back(readPic(r));

    u16 linkCount = r.u16le();
    set.links.resize(linkCount);
    for (auto& l : set.links) {
        l.overlay = r.u16le();
        l.flag = r.u16le();
    }
    if (!r.eof()) r.fail("BOB: trailing data");

    set.overlays.resize(overlayCount);
    set.overlayUsed.assign(overlayCount, false);
    for (std::size_t k = 0; k < set.links.size(); ++k) {
        u16 o = set.links[k].overlay;
        if (o >= overlayCount) r.fail("BOB: link references missing overlay");
        if (set.overlayUsed[o]) continue;
        set.overlays[o] = decodePic(pics[o], blobs[k % BobSet::kDirections]);
        set.overlayUsed[o] = true;
    }
    return set;
}

}  // namespace s2
