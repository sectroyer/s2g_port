// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "core/types.h"

#include <vector>

namespace s2 {

// Work and fight animations (DATA/ANIMDAT/ROM_ANIM.DAT): a 22-byte header,
// then 6-byte records. See docs/formats/anim.md.
struct AnimRecord {
    enum Command : u8 { Jump = 0, End = 1, Back = 2, Object = 3, Sound = 4, Frame = 0xFF };
    u8 walking = 0;   // frames: 1 = the figure's own walking picture (direction in value's high byte)
    u16 value = 0;    // frame: picture (0xFFFF none); jump: target; object: change + 1; sound: sound id
    s8 dx = 0, dy = 0;
    u8 command = Frame;
};

// records[n] is the game's record n: the first kAnimHeaderRecords are
// placeholders for the header (the game counts records from byte 4).
constexpr std::size_t kAnimHeaderRecords = 3;
struct Animations {
    std::vector<AnimRecord> records;
};

Animations parseAnimations(ByteSpan data);

// What one animation step did.
struct AnimStep {
    bool ended = false;
    int object = -1;  // object change (0..), or -1
    int sound = 0;    // sound id, or 0
};

// Advances an animation by one step, the game's way: the position moves to
// the next record; jumps (saving where they came from), backs, object changes
// and sounds are taken on the way, until a frame is reached or it ends.
AnimStep advanceAnimation(const Animations& a, u16& index, u16& back);

}  // namespace s2
