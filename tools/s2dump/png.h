// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "assets/rgba.h"

#include "core/fs.h"

namespace s2dump {

using s2::bitmapToRgba;
using s2::indexedToRgba;

bool writePng(const s2::fs::path& path, int w, int h, const std::vector<s2::u8>& rgba);

}  // namespace s2dump
