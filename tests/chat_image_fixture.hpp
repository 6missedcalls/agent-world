#pragma once

#import <AppKit/AppKit.h>

#include <cstring>
#include <filesystem>
#include <stdexcept>

namespace agent_world::chat::fixtures {

// A solid rectangle compresses well while still exercising thumbnail scaling.
inline void write_png(const std::filesystem::path& path, NSInteger width = 384, NSInteger height = 216) {
    auto bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:width pixelsHigh:height
        bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
        bytesPerRow:0 bitsPerPixel:0];
    if (!bitmap.bitmapData) throw std::runtime_error("Could not allocate test image");
    std::memset(bitmap.bitmapData, 255, bitmap.bytesPerPlane);
    auto png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    auto url = [NSURL fileURLWithFileSystemRepresentation:path.c_str() isDirectory:NO relativeToURL:nil];
    if (![png writeToURL:url atomically:YES]) throw std::runtime_error("Could not write test PNG");
}

} // namespace agent_world::chat::fixtures
