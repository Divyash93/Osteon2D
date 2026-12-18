// Where a background picture goes in an exported frame (the Export dialog's Image background).
#pragma once
#include <algorithm>

namespace osteon {

enum class BackgroundFit { Fit, Fill, Stretch, Centre };

/** A rectangle in pixels, top-left origin. */
struct PixelRect {
    float x = 0, y = 0, w = 0, h = 0;
};

/**
 * The rectangle an imgW x imgH picture covers in an outW x outH frame. Fit: the whole picture, as large as fits, centred (bars
 * where the shapes differ). Fill: covers the whole frame, centred, the overflow cut off. Stretch: exactly the frame.
 * Centre: actual size, centred. Empty when either size is empty.
 */
inline PixelRect placeBackground(int imgW, int imgH, int outW, int outH, BackgroundFit fit) {
    PixelRect r;
    if (imgW <= 0 || imgH <= 0 || outW <= 0 || outH <= 0) return r;
    if (fit == BackgroundFit::Stretch) {
        r.w = (float)outW;
        r.h = (float)outH;
        return r;
    }
    const float sx = (float)outW / imgW, sy = (float)outH / imgH;
    const float s = fit == BackgroundFit::Fit ? std::min(sx, sy) : fit == BackgroundFit::Fill ? std::max(sx, sy) : 1.0f;
    r.w = imgW * s;
    r.h = imgH * s;
    r.x = (outW - r.w) / 2;
    r.y = (outH - r.h) / 2;
    return r;
}

} // namespace osteon
