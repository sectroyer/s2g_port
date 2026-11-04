// SPDX-License-Identifier: GPL-3.0-or-later
#include "platform/app_icon.h"

#import <AppKit/AppKit.h>

namespace s2 {

bool installAppIcon(SDL_Surface* icon) {
    if (!icon) return false;
    @autoreleasepool {
        NSString* bundle = [[NSBundle mainBundle] bundlePath];
        if (![[bundle pathExtension] isEqualToString:@"app"]) return false;  // the plain program
        // Finder keeps a custom icon of a folder in a file "Icon\r" inside it.
        if ([[NSFileManager defaultManager] fileExistsAtPath:[bundle stringByAppendingPathComponent:@"Icon\r"]]) return false;
        SDL_Surface* rgba = SDL_ConvertSurface(icon, SDL_PIXELFORMAT_ABGR8888);
        if (!rgba) return false;
        NSBitmapImageRep* rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
                                                                        pixelsWide:rgba->w
                                                                        pixelsHigh:rgba->h
                                                                     bitsPerSample:8
                                                                   samplesPerPixel:4
                                                                          hasAlpha:YES
                                                                          isPlanar:NO
                                                                    colorSpaceName:NSDeviceRGBColorSpace
                                                                      bitmapFormat:NSBitmapFormatAlphaNonpremultiplied
                                                                       bytesPerRow:rgba->w * 4
                                                                      bitsPerPixel:32];
        for (int y = 0; y < rgba->h; ++y)
            memcpy([rep bitmapData] + static_cast<size_t>(y) * static_cast<size_t>(rgba->w) * 4,
                   static_cast<const unsigned char*>(rgba->pixels) + static_cast<size_t>(y) * static_cast<size_t>(rgba->pitch),
                   static_cast<size_t>(rgba->w) * 4);
        SDL_DestroySurface(rgba);
        NSImage* image = [[NSImage alloc] initWithSize:NSMakeSize([rep pixelsWide], [rep pixelsHigh])];
        [image addRepresentation:rep];
        return [[NSWorkspace sharedWorkspace] setIcon:image forFile:bundle options:0];
    }
}

}  // namespace s2
