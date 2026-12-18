#include "RootMotion.h"
#include "Animation.h"
#include <algorithm>
#include <cmath>

namespace osteon {

namespace {

constexpr float kEps = 1e-4f;

bool isTranslate(TimelineType t) { return t == TimelineType::Translate || t == TimelineType::TranslateX || t == TimelineType::TranslateY; }

// The value index of `axis` (0 = x, 1 = y) in a translate timeline, or -1 when the timeline does not hold that axis.
int axisValue(TimelineType t, int axis) {
    switch (t) {
    case TimelineType::Translate: return axis;
    case TimelineType::TranslateX: return axis == 0 ? 0 : -1;
    case TimelineType::TranslateY: return axis == 1 ? 0 : -1;
    default: return -1;
    }
}

// The timeline that decides the bone's value on an axis: the last one applied (later timelines replace earlier ones).
const Timeline* axisSource(const Animation& anim, int bone, int axis, int& vi) {
    const Timeline* src = nullptr;
    for (const Timeline& tl : anim.timelines) {
        if (tl.target != bone || tl.keys.empty()) continue;
        const int v = axisValue(tl.type, axis);
        if (v >= 0) { src = &tl; vi = v; }
    }
    return src;
}

float axisTravel(const Animation& anim, int bone, int axis, float t) {
    int vi = 0;
    const Timeline* src = axisSource(anim, bone, axis, vi);
    return src ? timelineValue(*src, vi, t) - timelineValue(*src, vi, 0) : 0.0f;
}

struct Pt { float x, y; };
Pt lerp(Pt a, Pt b, float u) { return {a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u}; }

// Splits a cubic (time, value) curve where its time reaches tb.
void splitCubic(const Pt p[4], float tb, Pt left[4], Pt right[4]) {
    float lo = 0, hi = 1;
    for (int it = 0; it < 60; it++) {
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

// Makes the segment from key i a Bezier for every value (missing values get straight-line handles).
void toBezier(Timeline& tl, int i) {
    const int n = timelineValueCount(tl.type);
    Key& k = tl.keys[i];
    const Key& nx = tl.keys[i + 1];
    const bool wasBezier = k.curve == CurveType::Bezier;
    const size_t have = wasBezier ? std::min(k.bezier.size() / 4, (size_t)n) : 0;
    k.curve = CurveType::Bezier;
    k.bezier.resize((size_t)n * 4);
    const float dt = nx.time - k.time;
    for (size_t v = have; v < (size_t)n; v++) {
        float* c = &k.bezier[v * 4];
        c[0] = k.time + dt / 3; c[1] = k.v[v] + (nx.v[v] - k.v[v]) / 3;
        c[2] = nx.time - dt / 3; c[3] = nx.v[v] - (nx.v[v] - k.v[v]) / 3;
    }
}

int findKeyNear(const Timeline& tl, float t) {
    for (int i = 0; i < (int)tl.keys.size(); i++)
        if (std::fabs(tl.keys[i].time - t) <= kEps) return i;
    return -1;
}

// A key at `t` that keeps the curve's shape (Bezier segments are split exactly). Returns its index.
int insertKey(Timeline& tl, float t) {
    if (int i = findKeyNear(tl, t); i >= 0) return i;
    auto& keys = tl.keys;
    if (keys.empty()) { Key k; k.time = t; keys.push_back(k); return 0; }
    if (t < keys.front().time) { // holds the first pose, as before the first key
        Key k = keys.front();
        k.time = t; k.curve = CurveType::Linear; k.bezier.clear();
        keys.insert(keys.begin(), k);
        return 0;
    }
    if (t > keys.back().time) { // holds the last pose
        if (keys.back().curve == CurveType::Bezier) { keys.back().curve = CurveType::Linear; keys.back().bezier.clear(); }
        Key k = keys.back();
        k.time = t; k.curve = CurveType::Linear; k.bezier.clear();
        keys.push_back(k);
        return (int)keys.size() - 1;
    }
    int i = 0;
    while (i + 1 < (int)keys.size() && keys[i + 1].time < t) i++;
    const int n = timelineValueCount(tl.type);
    Key m = keys[i];
    m.time = t;
    if (keys[i].curve == CurveType::Stepped) {
        // holds the values of key i, still stepped
    } else if (keys[i].curve == CurveType::Linear) {
        for (int v = 0; v < n; v++) m.v[v] = timelineValue(tl, v, t);
    } else {
        toBezier(tl, i);
        Key& a = keys[i];
        const Key& b = keys[i + 1];
        m.bezier.assign((size_t)n * 4, 0);
        for (int v = 0; v < n; v++) {
            float* c = &a.bezier[(size_t)v * 4];
            const Pt p[4] = {{a.time, a.v[v]}, {c[0], c[1]}, {c[2], c[3]}, {b.time, b.v[v]}};
            Pt l[4], r[4];
            splitCubic(p, t, l, r);
            c[0] = l[1].x; c[1] = l[1].y; c[2] = l[2].x; c[3] = l[2].y;
            m.v[v] = l[3].y;
            float* mc = &m.bezier[(size_t)v * 4];
            mc[0] = r[1].x; mc[1] = r[1].y; mc[2] = r[2].x; mc[3] = r[2].y;
        }
        m.curve = CurveType::Bezier;
    }
    keys.insert(keys.begin() + i + 1, m);
    return i + 1;
}

// Adds the single-value curve `c` (value 0) to value `vi` of `tl`. Both get keys at each other's key times first, so
// each segment of `tl` meets one segment of `c`.
void addCurve(Timeline& tl, int vi, Timeline c) {
    if (c.keys.empty()) return;
    for (const Key& k : c.keys) insertKey(tl, k.time);
    std::vector<float> times;
    for (const Key& k : tl.keys) times.push_back(k.time);
    for (float t : times) insertKey(c, t);
    const int count = (int)tl.keys.size();
    for (int i = 0; i < count; i++) {
        Key& k = tl.keys[i];
        const int j = std::max(0, findKeyNear(c, k.time));
        const Key& ck = c.keys[j];
        if (i + 1 < count && k.curve != CurveType::Stepped) {
            const Key& kn = tl.keys[i + 1];
            const bool cBezier = ck.curve == CurveType::Bezier && ck.bezier.size() >= 4 && j + 1 < (int)c.keys.size();
            const bool hasOwn = k.curve == CurveType::Bezier && (int)k.bezier.size() >= vi * 4 + 4;
            bool flat = std::fabs(k.v[vi] - kn.v[vi]) <= 1e-6f;
            if (flat && hasOwn) flat = std::fabs(k.bezier[vi * 4 + 1] - k.v[vi]) <= 1e-6f && std::fabs(k.bezier[vi * 4 + 3] - k.v[vi]) <= 1e-6f;
            if (cBezier && flat) { // a flat segment plus a curve is that curve, raised
                const float base = k.v[vi];
                toBezier(tl, i);
                float* b = &tl.keys[i].bezier[(size_t)vi * 4];
                b[0] = ck.bezier[0]; b[1] = ck.bezier[1] + base; b[2] = ck.bezier[2]; b[3] = ck.bezier[3] + base;
            } else if (cBezier && !hasOwn) { // a straight segment plus a curve: the curve's handles on the line
                toBezier(tl, i);
                float* b = &tl.keys[i].bezier[(size_t)vi * 4];
                const float dt = kn.time - k.time;
                auto line = [&](float t) { return dt > 0 ? k.v[vi] + (kn.v[vi] - k.v[vi]) * (t - k.time) / dt : k.v[vi]; };
                b[0] = ck.bezier[0]; b[1] = ck.bezier[1] + line(ck.bezier[0]);
                b[2] = ck.bezier[2]; b[3] = ck.bezier[3] + line(ck.bezier[2]);
            } else if (hasOwn) { // exact when c is straight here, close when both curve
                float* b = &k.bezier[(size_t)vi * 4];
                b[1] += timelineValue(c, 0, b[0]);
                b[3] += timelineValue(c, 0, b[2]);
            }
        }
        tl.keys[i].v[vi] += ck.v[0];
    }
}

// Makes value `vi` of `tl` hold `value` everywhere.
void flatten(Timeline& tl, int vi, float value) {
    for (Key& k : tl.keys) {
        k.v[vi] = value;
        if (k.curve == CurveType::Bezier && (int)k.bezier.size() >= vi * 4 + 4) k.bezier[vi * 4 + 1] = k.bezier[vi * 4 + 3] = value;
    }
}

// Value `vi` of `src` as a single-value curve starting at 0.
Timeline singleCurve(const Timeline& src, int vi, TimelineType type) {
    Timeline out;
    out.type = type;
    const float v0 = timelineValue(src, vi, 0);
    for (const Key& k : src.keys) {
        Key nk;
        nk.time = k.time;
        nk.v[0] = k.v[vi] - v0;
        nk.curve = k.curve;
        if (k.curve == CurveType::Bezier) {
            if ((int)k.bezier.size() >= vi * 4 + 4) nk.bezier = {k.bezier[vi * 4], k.bezier[vi * 4 + 1] - v0, k.bezier[vi * 4 + 2], k.bezier[vi * 4 + 3] - v0};
            else nk.curve = CurveType::Linear;
        }
        out.keys.push_back(nk);
    }
    return out;
}

Timeline lineCurve(TimelineType type, float duration, float distance) {
    Timeline out;
    out.type = type;
    Key a, b;
    b.time = duration;
    b.v[0] = distance;
    out.keys = {a, b};
    return out;
}

bool curveMoves(const Timeline& c) {
    for (const Key& k : c.keys) {
        if (std::fabs(k.v[0]) > 1e-6f) return true;
        if (k.curve == CurveType::Bezier && k.bezier.size() >= 4 && (std::fabs(k.bezier[1]) > 1e-6f || std::fabs(k.bezier[3]) > 1e-6f)) return true;
    }
    return false;
}

} // namespace

bool hasTranslateKeys(const Animation& anim, int bone) {
    for (const Timeline& tl : anim.timelines)
        if (tl.target == bone && isTranslate(tl.type) && !tl.keys.empty()) return true;
    return false;
}

int defaultRootMotionBone(const SkeletonData& d, const Animation& anim) {
    auto moves = [&](int bone) {
        for (const Timeline& tl : anim.timelines) {
            if (tl.target != bone || !isTranslate(tl.type) || tl.keys.empty()) continue;
            const int n = timelineValueCount(tl.type);
            for (const Key& k : tl.keys)
                for (int v = 0; v < n; v++)
                    if (std::fabs(k.v[v] - tl.keys.front().v[v]) > 1e-3f) return true;
        }
        return false;
    };
    if (d.bones.empty()) return -1;
    for (int c : d.childrenOf(0))
        if (moves(c)) return c;
    return moves(0) ? 0 : -1;
}

void rootMotionTravel(const Animation& anim, int bone, float t, RootMotionAxes axes, float& x, float& y) {
    x = axes.x ? axisTravel(anim, bone, 0, t) : 0.0f;
    y = axes.y ? axisTravel(anim, bone, 1, t) : 0.0f;
}

void rootMotionDistance(const Animation& anim, int bone, float duration, RootMotionAxes axes, float& dx, float& dy) {
    rootMotionTravel(anim, bone, duration, axes, dx, dy);
}

float rootMotionSpeed(const Animation& anim, int bone, float duration, RootMotionAxes axes) {
    if (duration <= 0) return 0;
    float dx, dy;
    rootMotionDistance(anim, bone, duration, axes, dx, dy);
    return std::sqrt(dx * dx + dy * dy) / duration;
}

void rootMotionPosition(const Animation& anim, int bone, float t, float duration, RootMotionAxes axes, RootMotionMode mode,
                        float& x, float& y) {
    if (duration <= 0) { rootMotionTravel(anim, bone, t, axes, x, y); return; }
    float dx, dy;
    rootMotionDistance(anim, bone, duration, axes, dx, dy);
    if (mode == RootMotionMode::Linear) { x = dx * t / duration; y = dy * t / duration; return; }
    const float loops = std::floor(t / duration);
    float tx, ty;
    rootMotionTravel(anim, bone, t - loops * duration, axes, tx, ty);
    x = loops * dx + tx;
    y = loops * dy + ty;
}

void RootMotionCurve::sample(float t, float& outX, float& outY) const {
    outX = x.keys.empty() ? 0.0f : timelineValue(x, 0, t);
    outY = y.keys.empty() ? 0.0f : timelineValue(y, 0, t);
}

void RootMotionCurve::position(float t, float& outX, float& outY) const {
    if (duration <= 0) { sample(t, outX, outY); return; }
    const float loops = std::floor(t / duration);
    float dx, dy, tx, ty;
    sample(duration, dx, dy);
    sample(t - loops * duration, tx, ty);
    outX = loops * dx + tx;
    outY = loops * dy + ty;
}

Animation extractRootMotion(const Animation& anim, int bone, float duration, RootMotionAxes axes, RootMotionMode mode,
                            RootMotionCurve& motion) {
    Animation out = anim;
    motion = RootMotionCurve();
    motion.bone = bone;
    motion.axes = axes;
    motion.mode = mode;
    motion.duration = duration;
    if (bone < 0 || duration <= kEps) return out;
    for (int axis = 0; axis < 2; axis++) {
        if (!(axis == 0 ? axes.x : axes.y)) continue;
        int srcValue = 0;
        const Timeline* src = axisSource(anim, bone, axis, srcValue);
        if (!src) continue;
        const TimelineType type = axis == 0 ? TimelineType::TranslateX : TimelineType::TranslateY;
        Timeline removed;
        if (mode == RootMotionMode::Linear) {
            const float dist = axisTravel(anim, bone, axis, duration);
            if (std::fabs(dist) <= 1e-6f) continue;
            removed = lineCurve(type, duration, dist);
            const Timeline minus = lineCurve(type, duration, -dist);
            for (Timeline& tl : out.timelines) {
                const int vi = tl.target == bone ? axisValue(tl.type, axis) : -1;
                if (vi >= 0 && !tl.keys.empty()) addCurve(tl, vi, minus);
            }
        } else {
            removed = singleCurve(*src, srcValue, type);
            if (!curveMoves(removed)) continue;
            for (Timeline& tl : out.timelines) {
                const int vi = tl.target == bone ? axisValue(tl.type, axis) : -1;
                if (vi >= 0 && !tl.keys.empty()) flatten(tl, vi, timelineValue(tl, vi, 0));
            }
        }
        (axis == 0 ? motion.x : motion.y) = std::move(removed);
    }
    return out;
}

Animation bakeRootMotion(const Animation& anim, const RootMotionCurve& motion) {
    Animation out = anim;
    if (motion.bone < 0 || motion.empty()) return out;
    for (int axis = 0; axis < 2; axis++) {
        const Timeline& c = axis == 0 ? motion.x : motion.y;
        if (c.keys.empty()) continue;
        bool any = false;
        for (Timeline& tl : out.timelines) {
            const int vi = tl.target == motion.bone ? axisValue(tl.type, axis) : -1;
            if (vi >= 0 && !tl.keys.empty()) { addCurve(tl, vi, c); any = true; }
        }
        if (!any) { // the bone has no keys on this axis any more: a new row carries the motion
            Timeline tl = c;
            tl.target = motion.bone;
            out.timelines.push_back(tl);
        }
    }
    return out;
}

} // namespace osteon
