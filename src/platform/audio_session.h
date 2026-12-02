// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace s2 {

// On phones and tablets (iOS) the game's sound takes over from other apps'
// (music, videos), which pause; when the app goes away its sound is let go
// and they are told they may go on. `active`: the app in front. Elsewhere
// nothing (sound mixes as usual).
void setAudioSessionActive(bool active);

}  // namespace s2
