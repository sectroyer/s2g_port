// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <vector>

namespace s2 {

// XMIDI music (FORM XDIR / CAT XMID / FORM XMID with TIMB and EVNT chunks),
// as in SNG_*.DAT and SOUND.LST. See docs/formats/sound.md.
//
// Converts every sequence to a Standard MIDI File (format 0, 60 ticks per
// quarter note at 120 bpm = the XMIDI 120 Hz clock): note durations become
// note-off events, XMIDI's own controllers are dropped.
std::vector<Bytes> xmidiToSmf(ByteSpan data);

}  // namespace s2
