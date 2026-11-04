// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <optional>
#include <string>

namespace s2 {

// ENG text archive (magic 0xFDE7). Strings are raw game bytes. See docs/formats/text.md.
struct TextArchive {
    std::vector<std::optional<std::string>> strings;
};

bool isTextArchive(ByteSpan data);
TextArchive parseTextArchive(ByteSpan data);

}  // namespace s2
