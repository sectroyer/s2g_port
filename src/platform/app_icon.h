// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <SDL3/SDL.h>

namespace s2 {

// The application's own icon in the system's file browser, made from the
// player's game (S2G_Port ships none): on macOS the Finder icon of
// S2G_Port.app, set once (when the bundle has none yet). Elsewhere, and when
// not started from an application bundle, nothing. True if it was set now.
bool installAppIcon(SDL_Surface* icon);

}  // namespace s2
