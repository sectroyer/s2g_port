// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/share.h"

namespace s2 {

bool canShareFiles() { return false; }
bool shareFile(SDL_Window*, const std::string&, SDL_FRect) { return false; }
std::string launchedWithFile() { return {}; }

}  // namespace s2
