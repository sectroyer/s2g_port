// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <string>
#include <vector>

namespace s2 {

// Mission scripts (DATA/MISSIONS/MIS_nnnn.RTX): text, `[SECTION]` lines and
// `!COMMAND arg, arg ...` lines with integer arguments (commas or blanks).
// See docs/formats/rtx.md.
struct RtxCommand {
    std::string section;
    std::string name;
    std::vector<int> args;
    int arg(std::size_t i, int fallback = -1) const { return i < args.size() ? args[i] : fallback; }
};

std::vector<RtxCommand> parseRtx(ByteSpan data);

}  // namespace s2
