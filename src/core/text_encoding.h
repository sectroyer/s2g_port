// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>

namespace s2 {

// Converts game text bytes to UTF-8 (for tools and logs; the renderer draws
// bytes through the font directly). See docs/formats/text.md.
std::string gameTextToUtf8(std::string_view bytes);

}  // namespace s2
