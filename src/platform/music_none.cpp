// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/music.h"

namespace s2 {

// No system synthesizer: the port's own.
std::unique_ptr<MusicPlayer> createMusicPlayer() { return createSynthMusicPlayer(); }

}  // namespace s2
