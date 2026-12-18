#include "LoopTools.h"
#include "Animation.h"
#include "KeyReduce.h"
#include <algorithm>
#include <cmath>

namespace osteon {

namespace {

bool isCurveRow(TimelineType t) {
    switch (t) {
    case TimelineType::Attachment: case TimelineType::Deform: case TimelineType::Sequence: case TimelineType::DrawOrder:
    case TimelineType::Event: case TimelineType::Inherit: case TimelineType::PhysicsReset: return false;
    default: return timelineValueCount(t) > 0;
    }
}

constexpr float kEps = 1e-4f;

// The slope of value vi just inside the segment starting at key i (at its start) or ending at key i+1 (at its end).
float segmentSlope(const Timeline& tl, int i, int vi, bool atEnd) {
    const float t0 = tl.keys[i].time, t1 = tl.keys[i + 1].time;
    const float h = std::max(1e-5f, (t1 - t0) * 1e-3f);
    if (atEnd) return (timelineValue(tl, vi, t1 - h * 0.5f) - timelineValue(tl, vi, t1 - h * 1.5f)) / h;
    return (timelineValue(tl, vi, t0 + h * 1.5f) - timelineValue(tl, vi, t0 + h * 0.5f)) / h;
}

// Makes the segment from key i a Bezier that keeps its shape, so its end tangents can be set.
void toBezier(Timeline& tl, int i, int n) {
    Key& k = tl.keys[i];
    if (k.curve == CurveType::Bezier && (int)k.bezier.size() >= n * 4) return;
    const Key& nx = tl.keys[i + 1];
    const float dt = nx.time - k.time;
    k.curve = CurveType::Bezier;
    k.bezier.assign((size_t)n * 4, 0);
    for (int v = 0; v < n; v++) {
        float* c = &k.bezier[(size_t)v * 4];
        c[0] = k.time + dt / 3; c[1] = k.v[v] + (nx.v[v] - k.v[v]) / 3;
        c[2] = nx.time - dt / 3; c[3] = nx.v[v] - (nx.v[v] - k.v[v]) / 3;
    }
}

} // namespace

std::vector<int> openLoopRows(const Animation& anim, float duration) {
    std::vector<int> rows;
    for (int i = 0; i < (int)anim.timelines.size(); i++) {
        const Timeline& tl = anim.timelines[i];
        if (!isCurveRow(tl.type) || tl.keys.empty()) continue;
        const int n = timelineValueCount(tl.type);
        const float tol = keyReduceBaseTolerance(tl.type);
        for (int v = 0; v < n; v++)
            if (std::fabs(timelineValue(tl, v, 0) - timelineValue(tl, v, duration)) > tol) { rows.push_back(i); break; }
    }
    return rows;
}

static bool closeRow(Timeline& tl, float duration, bool smooth) {
    if (!isCurveRow(tl.type) || tl.keys.empty() || duration <= kEps) return false;
    const int n = timelineValueCount(tl.type);
    bool changed = false;
    if (tl.keys.front().time > kEps) { // a key at 0 holding the first pose
        Key k = tl.keys.front();
        k.time = 0;
        k.curve = CurveType::Linear;
        k.bezier.clear();
        tl.keys.insert(tl.keys.begin(), k);
        changed = true;
    }
    std::vector<float> start(n);
    for (int v = 0; v < n; v++) start[v] = tl.keys.front().v[v];
    // Keys past the end are left alone; the end key is the last one at or before the end.
    int last = -1;
    for (int i = 0; i < (int)tl.keys.size(); i++) if (tl.keys[i].time <= duration + kEps) last = i;
    if (std::fabs(tl.keys[last].time - duration) <= kEps) {
        Key& e = tl.keys[last];
        for (int v = 0; v < n; v++) {
            const float d = start[v] - e.v[v];
            if (std::fabs(d) > 1e-7f) {
                changed = true;
                e.v[v] = start[v];
                // Keep the shape of the curve into it: move its incoming handle with it.
                if (last > 0 && tl.keys[last - 1].curve == CurveType::Bezier && tl.keys[last - 1].bezier.size() >= (size_t)v * 4 + 4) tl.keys[last - 1].bezier[v * 4 + 3] += d;
            }
        }
    } else {
        Key e = tl.keys[last];
        e.time = duration;
        for (int v = 0; v < n; v++) e.v[v] = start[v];
        e.curve = CurveType::Linear;
        e.bezier.clear();
        if (tl.keys[last].curve == CurveType::Stepped) tl.keys[last].curve = CurveType::Linear; // it now has a key to move to
        tl.keys.insert(tl.keys.begin() + last + 1, e);
        last++;
        changed = true;
    }
    if (smooth && last >= 1 && tl.keys[0].curve != CurveType::Stepped && tl.keys[last - 1].curve != CurveType::Stepped) {
        // One tangent for both sides of the join: the average of the slope leaving the start and the one arriving at the end.
        std::vector<float> slope(n);
        for (int v = 0; v < n; v++) slope[v] = (segmentSlope(tl, 0, v, false) + segmentSlope(tl, last - 1, v, true)) / 2;
        toBezier(tl, 0, n);
        toBezier(tl, last - 1, n);
        for (int v = 0; v < n; v++) {
            float* a = &tl.keys[0].bezier[(size_t)v * 4];
            a[1] = tl.keys[0].v[v] + slope[v] * (a[0] - tl.keys[0].time);
            float* b = &tl.keys[last - 1].bezier[(size_t)v * 4];
            b[3] = tl.keys[last].v[v] - slope[v] * (tl.keys[last].time - b[2]);
        }
        changed = true;
    }
    return changed;
}

int closeLoop(Animation& anim, float duration, bool smooth, const std::function<bool(int)>& include) {
    int rows = 0;
    for (int i = 0; i < (int)anim.timelines.size(); i++) {
        if (include && !include(i)) continue;
        rows += closeRow(anim.timelines[i], duration, smooth);
    }
    return rows;
}

namespace {

struct Pt { float x, y; };
Pt lerp(Pt a, Pt b, float u) { return {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u}; }

// Splits a cubic (time, value) curve where its time reaches tb. left/right get the 4 points of each half.
void splitCubic(const Pt p[4], float tb, Pt left[4], Pt right[4]) {
    float lo = 0, hi = 1;
    for (int it = 0; it < 60; it++) { // the time of a Spine curve grows with u: bisect for x(u) = tb
        const float u = (lo + hi) / 2, m = 1 - u;
        const float x = m * m * m * p[0].x + 3 * m * m * u * p[1].x + 3 * m * u * u * p[2].x + u * u * u * p[3].x;
        (x < tb ? lo : hi) = u;
    }
    const float u = (lo + hi) / 2;
    Pt a = lerp(p[0], p[1], u), b = lerp(p[1], p[2], u), c = lerp(p[2], p[3], u);
    Pt d = lerp(a, b, u), e = lerp(b, c, u), f = lerp(d, e, u);
    f.x = tb;
    left[0] = p[0]; left[1] = a; left[2] = d; left[3] = f;
    right[0] = f; right[1] = e; right[2] = c; right[3] = p[3];
}

} // namespace

bool offsetLoop(Timeline& tl, float shift, float duration) {
    if (!isCurveRow(tl.type) || tl.keys.empty() || duration <= kEps) return false;
    closeRow(tl, duration, false);
    shift = std::fmod(shift, duration);
    if (shift < 0) shift += duration;
    if (shift < kEps || duration - shift < kEps) return true;
    const int n = timelineValueCount(tl.type);
    // Keys past the end play no part in the loop.
    while (tl.keys.size() > 1 && tl.keys.back().time > duration + kEps) tl.keys.pop_back();
    // The segments of one cycle, from each key to the next (the last key, at the end, is the start key again).
    std::vector<Key> keys = tl.keys;
    keys.pop_back();
    const Key endKey = tl.keys.back();
    std::vector<Key> out;
    for (size_t i = 0; i < keys.size(); i++) {
        Key k = keys[i];
        const Key& next = i + 1 < keys.size() ? keys[i + 1] : endKey;
        const float t0 = k.time + shift, t1 = next.time + shift;
        auto moved = [&](Key key, float by) {
            key.time += by;
            for (size_t b = 0; b < key.bezier.size(); b += 2) key.bezier[b] += by;
            return key;
        };
        if (t1 <= duration + kEps || t0 >= duration - kEps) { // the whole segment lands on one side of the loop point
            const float by = t0 >= duration - kEps ? shift - duration : shift;
            out.push_back(moved(k, by));
            continue;
        }
        // This segment crosses the loop point: cut it in two at the end of the loop.
        const float tb = duration - shift; // in the original timing
        Key a = k, b = k;
        b.time = tb;
        for (int v = 0; v < n; v++) b.v[v] = timelineValue(tl, v, tb);
        if (k.curve == CurveType::Stepped) b.v[0] = k.v[0], b.v[1] = k.v[1];
        if (k.curve == CurveType::Bezier && (int)k.bezier.size() >= n * 4) {
            b.bezier.assign((size_t)n * 4, 0);
            for (int v = 0; v < n; v++) {
                const float* c = &k.bezier[(size_t)v * 4];
                Pt p[4] = {{k.time, k.v[v]}, {c[0], c[1]}, {c[2], c[3]}, {next.time, next.v[v]}}, L[4], R[4];
                splitCubic(p, tb, L, R);
                float* ca = &a.bezier[(size_t)v * 4];
                ca[0] = L[1].x; ca[1] = L[1].y; ca[2] = L[2].x; ca[3] = L[2].y;
                float* cb = &b.bezier[(size_t)v * 4];
                cb[0] = R[1].x; cb[1] = R[1].y; cb[2] = R[2].x; cb[3] = R[2].y;
                b.v[v] = L[3].y;
            }
        }
        out.push_back(moved(a, shift));
        out.push_back(moved(b, shift - duration)); // starts at 0
    }
    std::sort(out.begin(), out.end(), [](const Key& x, const Key& y) { return x.time < y.time; });
    Key end = out.front(); // the loop's end repeats its start
    end.time = duration;
    end.curve = CurveType::Linear;
    end.bezier.clear();
    out.push_back(end);
    tl.keys = std::move(out);
    return true;
}

} // namespace osteon
