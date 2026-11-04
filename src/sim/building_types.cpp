// SPDX-License-Identifier: GPL-3.0-or-later
#include "sim/building_types.h"

#include "core/exe_tables.h"

#include <algorithm>

namespace s2 {


const std::vector<StockEntry>& headquartersStartStock() {
    static const std::vector<StockEntry> kStock = {
        {0, 0, 12}, {0, 1, 22}, {0, 2, 34}, {0, 6, 2},  {0, 7, 3},  {0, 8, 4},  {0, 10, 3}, {0, 11, 8},
        {0, 12, 8}, {0, 16, 0}, {0, 17, 3}, {0, 18, 1}, {0, 19, 1}, {0, 20, 8}, {0, 21, 2}, {0, 22, 2},
        {0, 23, 3}, {0, 24, 4}, {0, 25, 1}, {0, 26, 1}, {0, 27, 1}, {0, 28, 3}, {0, 29, 3}, {0, 30, 6},
        {1, 0, 26}, {1, 1, 4},  {1, 3, 2},  {1, 4, 2},  {1, 5, 2},  {1, 6, 1},  {1, 11, 5}, {1, 17, 1},
        {1, 18, 2}, {1, 19, 5}, {1, 20, 3}, {1, 21, 3}, {1, 27, 1}, {1, 29, 4}, {1, 22, 23},
    };
    return kStock;
}

// The game's building records (27 bytes each), imported from the player's S2.EXE.
const BuildingTypeInfo& buildingType(int type) {
    static std::array<BuildingTypeInfo, kBuildingTypes> table{};
    static const u8* from = nullptr;
    ByteSpan raw = exeTable(ExeTable::Buildings);
    if (raw.size() == table.size() * 27 && raw.data() != from) {
        for (std::size_t t = 0; t < table.size(); ++t) std::copy_n(raw.begin() + static_cast<std::ptrdiff_t>(27 * t), 27, table[t].raw.begin());
        from = raw.data();
    }
    return table[static_cast<std::size_t>(type) % kBuildingTypes];
}

}  // namespace s2
