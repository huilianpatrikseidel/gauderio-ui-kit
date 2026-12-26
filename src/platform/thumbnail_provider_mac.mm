#if defined(__APPLE__)

#include "thumbnail_provider_internal.hpp"

#import <AVFoundation/AVFoundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace gauderio::ui::thumb_detail {

namespace {

RgbaImage cgImageToRgba(CGImageRef cg_img, int32_t max_w, int32_t max_h) {
    if (!cg_img) return {};
    const size_t src_w = CGImageGetWidth(cg_img);
    const size_t src_h = CGImageGetHeight(cg_img);
    if (src_w == 0 || src_h == 0) return {};

    const double scale = std::min(1.0, std::min(static_cast<double>(max_w) / static_cast<double>(src_w),
                                                static_cast<double>(max_h) / static_cast<double>(src_h)));
    const int32_t dst_w = std::max(1, static_cast<int32_t>(std::lround(static_cast<double>(src_w) * scale)));
    const int32_t dst_h = std::max(1, static_cast<int32_t>(std::lround(static_cast<double>(src_h) * scale)));

    RgbaImage out;
    out.width = dst_w;
    out.height = dst_h;
    out.rgba.assign(static_cast<size_t>(dst_w) * static_cast<size_t>(dst_h) * 4u, 0u);

    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(
        out.rgba.data(),
        static_cast<size_t>(dst_w),
        static_cast<size_t>(dst_h),
        8,
        static_cast<size_t>(dst_w) * 4u,
        cs,
        static_cast<CGBitmapInfo>(kCGImageAlphaPremultipliedLast) | kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(cs);
    if (!ctx) return {};

    CGContextSetInterpolationQuality(ctx, kCGInterpolationHigh);
    CGContextDrawImage(ctx, CGRectMake(0, 0, dst_w, dst_h), cg_img);
    CGContextRelease(ctx);
    return out;
}

RgbaImage decodeImageIO(std::string_view path_utf8, int32_t max_w, int32_t max_h) {
    @autoreleasepool {
        NSString* ns_path = [[NSString alloc] initWithBytes:path_utf8.data()
                                                     length:path_utf8.size()
                                                   encoding:NSUTF8StringEncoding];
        if (!ns_path) return {};
        NSURL* url = [NSURL fileURLWithPath:ns_path];
        CGImageSourceRef src = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
        if (!src) return {};

        const int32_t max_dim = std::max(1, std::max(max_w, max_h));
        NSDictionary* opts = @{
            (__bridge NSString*)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
            (__bridge NSString*)kCGImageSourceCreateThumbnailWithTransform : @YES,
            (__bridge NSString*)kCGImageSourceThumbnailMaxPixelSize : @(max_dim),
            (__bridge NSString*)kCGImageSourceShouldCacheImmediately : @NO,
        };
        CGImageRef thumb = CGImageSourceCreateThumbnailAtIndex(src, 0, (__bridge CFDictionaryRef)opts);
        CFRelease(src);
        if (!thumb) return {};

        RgbaImage out = cgImageToRgba(thumb, max_w, max_h);
        CGImageRelease(thumb);
        return out;
    }
}

RgbaImage decodeAvFoundationVideo(std::string_view path_utf8, int32_t max_w, int32_t max_h) {
    @autoreleasepool {
        NSString* ns_path = [[NSString alloc] initWithBytes:path_utf8.data()
                                                     length:path_utf8.size()
                                                   encoding:NSUTF8StringEncoding];
        if (!ns_path) return {};
        NSURL* url = [NSURL fileURLWithPath:ns_path];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
        if (!asset) return {};

        AVAssetImageGenerator* gen = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
        gen.appliesPreferredTrackTransform = YES;
        gen.maximumSize = CGSizeMake(max_w, max_h);

        // Representative frame: min(1.0s, 10% duration), fallback to 0s.
        CMTime target = kCMTimeZero;
        const CMTime dur = asset.duration;
        if (CMTIME_IS_NUMERIC(dur) && dur.value > 0 && dur.timescale > 0) {
            const double dur_sec = CMTimeGetSeconds(dur);
            const double seek_sec = std::min(1.0, dur_sec * 0.10);
            if (seek_sec > 0.05) {
                target = CMTimeMakeWithSeconds(seek_sec, 600);
            }
        }

        NSError* err = nil;
        CGImageRef frame = [gen copyCGImageAtTime:target actualTime:nil error:&err];
        if (!frame && CMTIME_COMPARE_INLINE(target, >, kCMTimeZero)) {
            frame = [gen copyCGImageAtTime:kCMTimeZero actualTime:nil error:&err];
        }
        if (!frame) return {};

        RgbaImage out = cgImageToRgba(frame, max_w, max_h);
        CGImageRelease(frame);
        return out;
    }
}

} // namespace

bool platformVideoAvailable() noexcept {
    return true;
}

ThumbnailDecodeResult platformThumbnailForFile(std::string_view path_utf8,
                                               int32_t max_w, int32_t max_h) {
    ThumbnailDecodeResult res{};
    if (isVideoExtension(path_utf8)) {
        if (auto vf = decodeAvFoundationVideo(path_utf8, max_w, max_h); vf.valid()) {
            res.image = std::move(vf);
            res.source = ThumbnailSource::Decoded;
        }
        return res;
    }
    if (auto img = decodeImageIO(path_utf8, max_w, max_h); img.valid()) {
        res.image = std::move(img);
        res.source = ThumbnailSource::Decoded;
    }
    return res;
}

} // namespace gauderio::ui::thumb_detail

#endif // __APPLE__
