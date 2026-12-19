// The geometry of the transform box of a reference layer: which part is under the mouse and what a drag does.
#pragma once
#include "Document.h"
#include <algorithm>
#include <cmath>

namespace osteon {

/** A part of the transform box. A handle is named by its side: -1 left / bottom, 0 middle, 1 right / top. */
struct RefHandle {
    enum class Kind { None, Move, Resize, Rotate } kind = Kind::None;
    int sx = 0, sy = 0;
};

struct RefDragKeys { bool shift = false, alt = false; };

/** A picture of w x h pixels: the world position of the point (sx, sy) of its box, each -1..1. */
inline Vec2 refPoint(const Document::ReferenceLayer& r, float w, float h, float sx, float sy) {
    const float a = r.rotation * 3.14159265f / 180, c = std::cos(a), s = std::sin(a);
    const float x = sx * w * r.scale / 2, y = sy * h * r.scale * r.stretch / 2;
    return {r.x + x * c - y * s, r.y + x * s + y * c};
}

/**
 * The layer after dragging `part` from `from` to `to` (world units); `start` is the layer as it was at the press.
 * Corners keep the proportions (Shift: free), sides stretch one way, Alt resizes about the centre, Shift moves along
 * one axis and turns in steps of 15 degrees. The box never gets smaller than `minSize` world units.
 */
inline Document::ReferenceLayer dragReference(const Document::ReferenceLayer& start, float w, float h, RefHandle part, Vec2 from, Vec2 to, RefDragKeys keys, float minSize) {
    Document::ReferenceLayer r = start;
    const float dx = to.x - from.x, dy = to.y - from.y;
    if (part.kind == RefHandle::Kind::Move) {
        const bool onlyX = keys.shift && std::fabs(dx) >= std::fabs(dy), onlyY = keys.shift && !onlyX;
        r.x += onlyY ? 0 : dx;
        r.y += onlyX ? 0 : dy;
    } else if (part.kind == RefHandle::Kind::Rotate) {
        const float turn = std::atan2(to.y - start.y, to.x - start.x) - std::atan2(from.y - start.y, from.x - start.x);
        float deg = start.rotation + turn * 180 / 3.14159265f;
        if (keys.shift) deg = std::round(deg / 15) * 15;
        r.rotation = std::remainder(deg, 360.0f);
    } else if (part.kind == RefHandle::Kind::Resize && w > 0 && h > 0) {
        const float fullW = w * start.scale, fullH = h * start.scale * start.stretch;
        if (fullW <= 0 || fullH <= 0) return r;
        const Vec2 grabbed = refPoint(start, w, h, (float)part.sx, (float)part.sy);
        const Vec2 anchor = keys.alt ? Vec2{start.x, start.y} : refPoint(start, w, h, (float)-part.sx, (float)-part.sy);
        const float a = start.rotation * 3.14159265f / 180, c = std::cos(a), s = std::sin(a);
        const float ex = grabbed.x + dx - anchor.x, ey = grabbed.y + dy - anchor.y;
        const float reach = keys.alt ? 2.0f : 1.0f; // from the centre, the other half follows
        const float lx = (ex * c + ey * s) * part.sx * reach, ly = (-ex * s + ey * c) * part.sy * reach; // the new width and height
        float nw = fullW, nh = fullH;
        if (part.sx && part.sy && !keys.shift) {
            const float k = (lx * fullW + ly * fullH) / (fullW * fullW + fullH * fullH);
            const float least = std::min(1.0f, minSize / std::min(fullW, fullH));
            nw = fullW * std::max(least, k);
            nh = fullH * std::max(least, k);
        } else {
            if (part.sx) nw = std::max(std::min(minSize, fullW), lx);
            if (part.sy) nh = std::max(std::min(minSize, fullH), ly);
        }
        r.scale = nw / w;
        r.stretch = (nh / h) / r.scale;
        if (part.sx && part.sy && !keys.shift) r.stretch = start.stretch; // exactly, without rounding
        if (!keys.alt) {
            const float ox = part.sx * nw / 2, oy = part.sy * nh / 2;
            r.x = anchor.x + ox * c - oy * s;
            r.y = anchor.y + ox * s + oy * c;
        }
    }
    return r;
}

} // namespace osteon
