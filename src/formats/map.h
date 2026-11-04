// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <array>
#include <string>

namespace s2 {

// WLD / SWD map. See docs/formats/map.md.
struct MapFile {
    static constexpr int kMaxPlayers = 7;
    static constexpr int kLayers = 14;

    enum Layer : int {
        Altitude = 0,
        TerrainRsu = 1,  // triangle pointing up: node, bottom-left, bottom-right
        TerrainUsd = 2,  // triangle pointing down: node, right, bottom-right
        Roads = 3,
        ObjectIndex = 4,
        ObjectType = 5,
        Animals = 6,
        Unknown7 = 7,
        BuildQuality = 8,
        Unknown9 = 9,
        Unknown10 = 10,
        Resources = 11,
        Shading = 12,
        Unknown13 = 13,
    };

    struct Animal {
        u8 species = 0;
        u16 x = 0, y = 0;
    };

    std::string title;   // raw game text bytes
    std::string author;  // raw game text bytes
    int width = 0;
    int height = 0;
    int landscape = 0;  // 0 greenland, 1 wasteland, 2 winter
    int players = 0;
    std::array<int, kMaxPlayers> hqX{}, hqY{};  // 0xFFFF = none
    std::array<int, kMaxPlayers> nation{};
    std::array<Bytes, kLayers> layers;
    std::vector<Animal> animals;

    u8 at(Layer l, int x, int y) const {
        return layers[static_cast<std::size_t>(l)][static_cast<std::size_t>(y * width + x)];
    }
};

MapFile parseMap(ByteSpan data);

}  // namespace s2
