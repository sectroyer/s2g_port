// SPDX-License-Identifier: GPL-3.0-or-later
#include "formats/anim.h"

#include <stdexcept>

namespace s2 {

Animations parseAnimations(ByteSpan d) {
    if (d.size() < 22 || d[0] != 0x77 || d[1] != 0x52) throw std::runtime_error("not an animation file");
    Animations a;
    // The game numbers the records from byte 4, so its numbers (start
    // records, jump targets) are 3 more than the records' places after the
    // 22-byte header: three placeholders (ends) make them the same here.
    a.records.resize(kAnimHeaderRecords, AnimRecord{0, 0xFFFF, 0, 0, AnimRecord::End});
    for (std::size_t p = 22; p + 6 <= d.size(); p += 6) {
        AnimRecord r;
        r.walking = d[p];
        r.value = static_cast<u16>(d[p + 1] | d[p + 2] << 8);
        r.dx = static_cast<s8>(d[p + 3]);
        r.dy = static_cast<s8>(d[p + 4]);
        r.command = d[p + 5];
        a.records.push_back(r);
    }
    return a;
}

AnimStep advanceAnimation(const Animations& a, u16& index, u16& back) {
    AnimStep s;
    for (int guard = 0; guard < 64; ++guard) {
        ++index;
        if (index >= a.records.size()) {
            s.ended = true;
            return s;
        }
        const AnimRecord& r = a.records[index];
        switch (r.command) {
            case AnimRecord::Jump:
                back = index;
                index = static_cast<u16>(r.value - 1);
                continue;
            case AnimRecord::End: s.ended = true; return s;
            case AnimRecord::Back: index = back; continue;
            case AnimRecord::Object: s.object = r.value - 1; continue;
            case AnimRecord::Sound: s.sound = r.value; continue;
            default: return s;  // a frame
        }
    }
    s.ended = true;
    return s;
}

}  // namespace s2
