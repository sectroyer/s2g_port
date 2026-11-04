// SPDX-License-Identifier: GPL-3.0-or-later
#include "core/exe_tables.h"

#include "core/vfs.h"

#include <array>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>

namespace s2 {

namespace {

constexpr u64 kPrime = 0x100000001B3ull;

// Where to find a table: its size and two hashes of its bytes (a polynomial
// one for the rolling search, FNV-1a to confirm). The values are not here.
struct Recipe {
    const char* name;
    std::size_t size;
    u64 poly, fnv;
};
constexpr std::array<Recipe, static_cast<std::size_t>(ExeTable::Count)> kRecipes = {{
    {"buildings", 864, 0x439bd5ac86bd1687ull, 0x49e87036b108a4fcull},
    {"computer player profiles", 1432, 0xef54e36776f2f431ull, 0xae4c9ce15cb06abaull},
    {"terrain edges", 588, 0x20d72ac8d619c47aull, 0x329acf40ab02a7b7ull},
    {"fight animations", 560, 0x301681b3d3559279ull, 0x70e47c7fa3c74c66ull},
    {"building animations", 256, 0x7173731aaf8c4651ull, 0xa592659a5c9962deull},
    {"sound effects", 284, 0x8f66107dcca21673ull, 0x62adc0fa1af7f42aull},
    {"ship wares", 31, 0xd7b5cc668ce239f4ull, 0x3bd8f56cbd74b325ull},
    {"ship people", 30, 0xe538b52a5df381e1ull, 0x7d466492817854deull},
    {"walking speeds", 12, 0xbeeabc60523f2a0aull, 0x10e337186a757a39ull},
    {"building places", 4608, 0x03540f05f4c3b4bbull, 0xda470f91b7df62e0ull},
}};

std::array<Bytes, static_cast<std::size_t>(ExeTable::Count)> gTables;

u64 fnv(ByteSpan b) {
    u64 h = 0xcbf29ce484222325ull;
    for (u8 x : b) h = (h ^ x) * kPrime;
    return h;
}

// The first place in `data` whose `size` bytes hash to the recipe's values.
std::optional<std::size_t> find(ByteSpan data, const Recipe& r) {
    if (data.size() < r.size || r.size == 0) return std::nullopt;
    u64 top = 1;  // kPrime^(size - 1)
    for (std::size_t i = 1; i < r.size; ++i) top *= kPrime;
    u64 h = 0;
    for (std::size_t i = 0; i < r.size; ++i) h = h * kPrime + data[i];
    for (std::size_t at = 0;; ++at) {
        if (h == r.poly && fnv(data.subspan(at, r.size)) == r.fnv) return at;
        if (at + r.size >= data.size()) return std::nullopt;
        h = (h - data[at] * top) * kPrime + data[at + r.size];
    }
}

constexpr u32 kCacheMagic = 0x54473253;  // "S2GT"
constexpr u32 kCacheVersion = 2;

void put32(Bytes& b, u32 v) {
    for (int k = 0; k < 4; ++k) b.push_back(static_cast<u8>(v >> (8 * k)));
}
void put64(Bytes& b, u64 v) {
    for (int k = 0; k < 8; ++k) b.push_back(static_cast<u8>(v >> (8 * k)));
}
u64 get(ByteSpan b, std::size_t at, int n) {
    u64 v = 0;
    for (int k = 0; k < n; ++k) v |= static_cast<u64>(b[at + static_cast<std::size_t>(k)]) << (8 * k);
    return v;
}

}  // namespace

ByteSpan exeTable(ExeTable t) { return gTables[static_cast<std::size_t>(t)]; }

bool exeTablesLoaded() {
    for (std::size_t i = 0; i < gTables.size(); ++i)
        if (gTables[i].size() != kRecipes[i].size) return false;
    return true;
}

bool importExeTables(ByteSpan exe, std::string* error) {
    std::array<Bytes, static_cast<std::size_t>(ExeTable::Count)> found;
    std::string missing;
    for (std::size_t i = 0; i < kRecipes.size(); ++i) {
        auto at = find(exe, kRecipes[i]);
        if (!at) {
            missing += missing.empty() ? kRecipes[i].name : std::string(", ") + kRecipes[i].name;
            continue;
        }
        found[i].assign(exe.begin() + static_cast<std::ptrdiff_t>(*at), exe.begin() + static_cast<std::ptrdiff_t>(*at + kRecipes[i].size));
    }
    if (!missing.empty()) {
        if (error) *error = "S2.EXE does not have these tables: " + missing;
        return false;
    }
    gTables = std::move(found);
    return true;
}

Bytes saveExeTablesCache(ByteSpan exe) {
    Bytes out;
    put32(out, kCacheMagic), put32(out, kCacheVersion);
    put64(out, exe.size()), put64(out, fnv(exe));
    for (const Bytes& t : gTables) {
        put32(out, static_cast<u32>(t.size()));
        out.insert(out.end(), t.begin(), t.end());
    }
    return out;
}

bool loadExeTablesCache(ByteSpan cache, ByteSpan exe) {
    if (cache.size() < 24 || get(cache, 0, 4) != kCacheMagic || get(cache, 4, 4) != kCacheVersion) return false;
    if (get(cache, 8, 8) != exe.size() || get(cache, 16, 8) != fnv(exe)) return false;
    std::array<Bytes, static_cast<std::size_t>(ExeTable::Count)> t;
    std::size_t at = 24;
    for (std::size_t i = 0; i < t.size(); ++i) {
        if (at + 4 > cache.size()) return false;
        const std::size_t n = static_cast<std::size_t>(get(cache, at, 4));
        at += 4;
        if (n != kRecipes[i].size || at + n > cache.size()) return false;
        t[i].assign(cache.begin() + static_cast<std::ptrdiff_t>(at), cache.begin() + static_cast<std::ptrdiff_t>(at + n));
        if (fnv(t[i]) != kRecipes[i].fnv) return false;
        at += n;
    }
    gTables = std::move(t);
    return true;
}

bool loadGameTables(const std::string& gameDir, const std::string& cachePath, std::string* error) {
    Bytes exe;
    try {
        exe = Vfs(gameDir).read("S2.EXE");
    } catch (const std::exception&) {
        if (error) *error = "S2.EXE was not found in the game folder";
        return false;
    }
    if (!cachePath.empty()) {
        std::ifstream in(cachePath, std::ios::binary);
        Bytes cache((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (loadExeTablesCache(cache, exe)) return true;
    }
    if (!importExeTables(exe, error)) return false;
    if (!cachePath.empty()) {
        Bytes cache = saveExeTablesCache(exe);
        std::ofstream(cachePath, std::ios::binary).write(reinterpret_cast<const char*>(cache.data()), static_cast<std::streamsize>(cache.size()));
    }
    return true;
}

}  // namespace s2
