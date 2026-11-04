// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <string>

namespace s2 {

// Data tables that the original game keeps only in its program (S2.EXE):
// S2G_Port carries none of their values. They are imported from the
// player's own S2.EXE (found by their size and two hashes of their bytes,
// wherever the program has them) and kept in a cache file next to the
// player's settings. See docs/formats/exe_tables.md.
enum class ExeTable : int {
    Buildings,        // 32 building records of 27 bytes
    ClassicProfiles,  // 4 x 179 u16: the computer player's difficulty profiles
    EdgeBlocked,      // 14 x 3 x 14 bytes: terrain edges walkers cannot cross
    FightAnims,       // 4 x 5 x 2 x 7 u16: fight animation records
    BuildingAnims,    // 4 x 32 u16: workshop animation records
    SoundEffects,     // 71 x (volume, variation, u16 rate)
    ShipWares,        // 31 bytes: what a ware weighs for ships
    ShipJobs,         // 30 bytes: what a person weighs for ships
    WalkSpeeds,       // 3 x 4 bytes: walking speed up, level, down
    BuildingSpots,    // 4 x 32 records of 36 bytes per nation and building: the builder's spots at 18..29
    Count
};

// The table's bytes as the program has them (empty before an import).
ByteSpan exeTable(ExeTable t);
inline u16 exeTableU16(ExeTable t, std::size_t i) {
    ByteSpan b = exeTable(t);
    return 2 * i + 1 < b.size() ? static_cast<u16>(b[2 * i] | b[2 * i + 1] << 8) : u16{0};
}
inline u8 exeTableU8(ExeTable t, std::size_t i) {
    ByteSpan b = exeTable(t);
    return i < b.size() ? b[i] : u8{0};
}
bool exeTablesLoaded();

// Finds every table in a program; false (with the missing ones named in
// `error`) if one is not there.
bool importExeTables(ByteSpan exe, std::string* error);
// The cache: the tables and the key (size and hash) of the program they came
// from. loadExeTablesCache() refuses a cache made from another program.
Bytes saveExeTablesCache(ByteSpan exe);
bool loadExeTablesCache(ByteSpan cache, ByteSpan exe);

// The import for a game folder: the cache at `cachePath` if it was made from
// this S2.EXE, else the program is read and the cache written.
bool loadGameTables(const std::string& gameDir, const std::string& cachePath, std::string* error);

}  // namespace s2
