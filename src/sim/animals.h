// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <array>

namespace s2 {

// The game's animal species table (56 bytes per species). Sprites are in the
// map archive at 1600 + the values below.
struct AnimalSpecies {
    bool huntable;
    bool water;   // moves on water only
    bool snow;    // moves on snow only
    int base;     // walking: base + frames * dir + frame
    int frames;
    int dead;     // a dead animal
    int shadowBase;
    std::array<u8, 6> shadowPerDir;  // shadow = shadowBase + shadowPerDir[dir]
    int treeChances;  // extra chances for a step onto a grown tree's node
};

constexpr int kAnimalSpecies = 9;
constexpr int kAnimalSpriteBase = 1600;

inline const AnimalSpecies& animalSpecies(int s) {
    static constexpr AnimalSpecies kTable[kAnimalSpecies] = {
        {false, false, true, 0, 8, 48, 49, {0, 0, 0, 0, 0, 0}, 0},
        {true, false, false, 100, 6, 136, 137, {0, 0, 0, 0, 0, 0}, 0},
        {true, false, false, 140, 6, 176, 177, {0, 0, 0, 0, 0, 0}, 0},
        {true, false, false, 200, 6, 236, 240, {0, 1, 2, 3, 4, 5}, 1},
        {true, false, false, 250, 8, 298, 300, {0, 1, 2, 3, 4, 5}, 3},
        {true, false, false, 310, 8, 358, 360, {0, 1, 2, 3, 4, 5}, 3},
        {false, true, false, 370, 1, 370, 376, {0, 0, 0, 0, 0, 0}, 0},
        {false, false, false, 400, 8, 400, 448, {0, 1, 2, 0, 1, 2}, 0},
        {true, false, false, 460, 2, 472, 473, {0, 0, 0, 0, 0, 0}, 0},
    };
    return kTable[static_cast<unsigned>(s) % kAnimalSpecies];
}

// Map animal values (layer 6 and the list after the layers) to species; value 1
// becomes species 1 or 2 at random.
constexpr u8 kMapAnimalSpecies[7] = {0, 1, 3, 4, 5, 6, 8};

// Species the spawner picks from (index: random % 8).
constexpr u8 kSpawnSpecies[8] = {1, 1, 2, 2, 3, 4, 8, 8};

// Animal flags (Figure::task).
constexpr u8 kAnimalDead = 0x02;
constexpr u8 kAnimalStanding = 0x04;

}  // namespace s2
