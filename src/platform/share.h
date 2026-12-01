// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL.h>

#include <string>

namespace s2 {

// Whether the system can share files with other apps and devices (on iOS:
// AirDrop, Messages, Mail, Files... through its share sheet).
bool canShareFiles();
// Offers the file to the system's share sheet; `from`: what it was asked from,
// in the window's points (on an iPad the sheet points there). False where
// there is no such sheet.
bool shareFile(SDL_Window* window, const std::string& path, SDL_FRect from);

}  // namespace s2
