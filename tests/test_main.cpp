// SPDX-License-Identifier: GPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include "core/exe_tables.h"

#include <cstdio>
#include <cstdlib>
#include <string>

// The game's tables come from the player's S2.EXE (S2_GAME_DIR); without it
// the tests that need them are left out.
int main(int argc, char** argv) {
    doctest::Context context;
    const char* dir = std::getenv("S2_GAME_DIR");
    std::string error;
    if (!dir || !*dir || !s2::loadGameTables(dir, "", &error)) {
        std::fprintf(stderr, "game tables not loaded (%s): tests of the game rules are skipped\n",
                     dir && *dir ? error.c_str() : "S2_GAME_DIR not set");
        context.addFilter("test-suite-exclude", "game_tables");
    }
    context.applyCommandLine(argc, argv);
    return context.run();
}
