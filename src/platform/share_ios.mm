// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/share.h"

#import <UIKit/UIKit.h>

namespace s2 {

bool canShareFiles() { return true; }

bool shareFile(SDL_Window* window, const std::string& path, SDL_FRect from) {
    @autoreleasepool {
        UIWindow* w = (__bridge UIWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
        UIViewController* vc = w.rootViewController;
        if (!vc) return false;
        while (vc.presentedViewController) vc = vc.presentedViewController;
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]];
        UIActivityViewController* sheet = [[UIActivityViewController alloc] initWithActivityItems:@[url] applicationActivities:nil];
        // On an iPad the sheet is a popover pointing at the button.
        if (UIPopoverPresentationController* pop = sheet.popoverPresentationController) {
            pop.sourceView = vc.view;
            pop.sourceRect = CGRectMake(from.x, from.y, from.w, from.h);
        }
        [vc presentViewController:sheet animated:YES completion:nil];
        return true;
    }
}

namespace {
std::string launchFile;
// Before main: the launch options name the file the app was started for.
__attribute__((constructor)) void watchLaunch() {
    @autoreleasepool {
        [[NSNotificationCenter defaultCenter] addObserverForName:UIApplicationDidFinishLaunchingNotification
                                                          object:nil
                                                           queue:nil
                                                      usingBlock:^(NSNotification* note) {
                                                          NSURL* url = note.userInfo[UIApplicationLaunchOptionsURLKey];
                                                          if (url.isFileURL && url.path) launchFile = url.path.UTF8String;
                                                      }];
    }
}
}  // namespace

std::string launchedWithFile() { return launchFile; }

}  // namespace s2
