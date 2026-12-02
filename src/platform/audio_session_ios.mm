// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/audio_session.h"

#import <AVFoundation/AVFoundation.h>

namespace s2 {

void setAudioSessionActive(bool active) {
    @autoreleasepool {
        AVAudioSession* session = [AVAudioSession sharedInstance];
        if (active) {
            // Not mixing: other apps' sound pauses (SDL_HINT_AUDIO_CATEGORY at
            // the start; set again as the app comes back).
            [session setCategory:AVAudioSessionCategorySoloAmbient error:nil];
            NSError* err = nil;
            const BOOL ok = [session setActive:YES error:&err];
            NSLog(@"S2G audio session taken: %@ %@", ok ? @"yes" : @"no", err ? err.localizedDescription : @"");
        } else {
            // Let go, telling others they may go on. The app's sound devices
            // must be closed before (iOS refuses while one runs); closing may
            // already have let the session go without telling, so take it and
            // let it go once more.
            [session setActive:YES error:nil];
            NSError* err = nil;
            const BOOL ok = [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:&err];
            NSLog(@"S2G audio session let go: %@ %@", ok ? @"yes" : @"no", err ? err.localizedDescription : @"");
        }
    }
}

}  // namespace s2
