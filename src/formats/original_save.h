// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <array>

namespace s2 {

// Saved games of the original game: a slot NNN is a set of files in SAVE\
// (WORLDNNN.DAT, TRANSNNN.DAT, CONTINNN.DAT, ...). Each file holds one object
// as the game's object stream writes it: a u16 class id, then the object's
// fields. See docs/formats/original_save.md.

// WORLDNNN.DAT: the map layers.
struct OriginalWorld {
    static constexpr u16 kClassId = 10001;
    static constexpr int kLayers = 15;

    enum Layer : int {
        Altitude = 0,
        TerrainUp = 1,
        TerrainDown = 2,
        Roads = 3,
        ObjectIndex = 4,
        ObjectType = 5,
        FigureLow = 6,   // first figure on the node, low byte (0xFFFF = none)
        FigureHigh = 7,  // ... high byte
        BuildQuality = 8,
        Owner = 9,       // bits 0-2 owner, 4-7 what the human players have seen
        Influence = 10,
        Resources = 11,
        Shading = 12,
        Scratch = 13,    // not saved
        Sea = 14,        // the sea or land region of the node
    };

    int width = 0;
    int height = 0;
    std::array<Bytes, kLayers> layers;

    u8 at(Layer l, int x, int y) const {
        return layers[static_cast<std::size_t>(l)][static_cast<std::size_t>(y * width + x)];
    }
};

OriginalWorld parseOriginalWorld(ByteSpan data);

// CNTRLNNN.DAT: a 578-byte block of the game's control state.
struct OriginalControl {
    static constexpr std::size_t kSize = 578;
    u32 time = 0;       // the game clock
    int landscape = 0;  // 0 greenland, 1 wasteland, 2 winter
};

OriginalControl parseOriginalControl(ByteSpan data);

// The run-length packing of saved layers: the first byte is the escape; the
// escape followed by a count of 4 or more and a value is that many values,
// followed by a smaller count it is the escape byte itself; any other byte
// stands for itself.
Bytes unpackSaveLayer(ByteSpan packed);

}  // namespace s2
