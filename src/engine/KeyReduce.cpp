#include "KeyReduce.h"
#include "Animation.h"
#include <algorithm>
#include <cmath>

namespace osteon {

float keyReduceBaseTolerance(TimelineType type) {
    switch (type) {
    case TimelineType::Rotate: case TimelineType::Shear: case TimelineType::ShearX: case TimelineType::ShearY: return 0.5f; // degrees
    case TimelineType::Translate: case TimelineType::TranslateX: case TimelineType::TranslateY: return 0.5f;                // pixels
    case TimelineType::Path: return 0.5f;
    case TimelineType::Scale: case TimelineType::ScaleX: case TimelineType::ScaleY: return 0.005f;
    case TimelineType::RGBA: case TimelineType::RGB: case TimelineType::Alpha: case TimelineType::RGBA2: case TimelineType::RGB2: return 1 / 255.0f;
    default: return 0.005f; // mixes, softness, physics settings, slider time
    }
}

namespace {

bool isCurveTimeline(TimelineType t) {
    switch (t) {
    case TimelineType::Attachment: case TimelineType::Deform: case TimelineType::Sequence: case TimelineType::DrawOrder:
    case TimelineType::Event: case TimelineType::Inherit: case TimelineType::PhysicsReset: return false;
    default: return timelineValueCount(t) > 0;
    }
}

// The curve of the original timeline, value vi at time t, clamped to [lo, hi] so a slope never looks across a kept key.
struct Curve {
    const Timeline& tl;
    float value(int vi, float t) const { return timelineValue(tl, vi, t); }
    // Slope at t, looking only inside [lo, hi]: one-sided at the ends of the span, centred inside it.
    float slope(int vi, float t, float lo, float hi) const {
        const float h = std::max(1e-4f, std::min(1 / 240.0f, (hi - lo) / 8));
        float a = std::max(lo, t - h), b = std::min(hi, t + h);
        if (b - a < 1e-6f) return 0;
        return (value(vi, b) - value(vi, a)) / (b - a);
    }
};

// Fills `out` with keys at `times` (sorted) on [lo, hi], each with the original value there and a smooth Bezier to the
// next one. `slopes` gives the tangent per key and value. `like` supplies the fields that are not curve values.
void buildKeys(const Timeline& orig, int n, const std::vector<float>& times, const std::vector<std::vector<float>>& slopes,
               const Curve& curve, std::vector<Key>& out) {
    out.clear();
    for (size_t i = 0; i < times.size(); i++) {
        const int at = std::max(0, keyBefore(orig, times[i] + 1e-6f));
        Key k = orig.keys[at];
        k.time = times[i];
        for (int v = 0; v < n; v++) k.v[v] = curve.value(v, times[i]);
        out.push_back(k);
    }
    for (size_t i = 0; i + 1 < out.size(); i++) {
        Key& k0 = out[i];
        const Key& k1 = out[i + 1];
        const float dt = k1.time - k0.time;
        k0.curve = CurveType::Bezier;
        k0.bezier.assign((size_t)n * 4, 0);
        for (int v = 0; v < n; v++) {
            float* c = &k0.bezier[(size_t)v * 4];
            c[0] = k0.time + dt / 3;
            c[1] = k0.v[v] + slopes[i][v] * dt / 3;
            c[2] = k1.time - dt / 3;
            c[3] = k1.v[v] - slopes[i + 1][v] * dt / 3;
        }
    }
}

// Simplifies the keys first..last (inclusive) of orig, none of them stepped before `last`. Appends the keys to `out`
// without the last one (the next run starts with it). `loopSlope` (when set) is the tangent to use at both ends.
void reduceRun(const Timeline& orig, int first, int last, int n, const std::vector<float>& tol, const KeyReduceOptions& o,
               const std::vector<float>* startSlope, const std::vector<float>* endSlope, std::vector<Key>& out) {
    const Curve curve{orig};
    const float lo = orig.keys[first].time, hi = orig.keys[last].time;
    const int originalCount = last - first + 1;
    if (originalCount <= 2 || hi - lo < 1e-6f) {
        for (int i = first; i < last; i++) out.push_back(orig.keys[i]);
        return;
    }
    // Sample times: a fixed rate plus every original key, so a sharp key is never stepped over.
    std::vector<float> samples;
    const float step = 1 / std::max(1.0f, o.sampleRate);
    for (float t = lo; t < hi; t += step) samples.push_back(t);
    for (int i = first; i <= last; i++) samples.push_back(orig.keys[i].time);
    std::sort(samples.begin(), samples.end());
    samples.erase(std::unique(samples.begin(), samples.end(), [](float a, float b) { return std::fabs(a - b) < 1e-5f; }), samples.end());
    std::vector<std::vector<float>> want(samples.size(), std::vector<float>(n));
    for (size_t s = 0; s < samples.size(); s++)
        for (int v = 0; v < n; v++) want[s][v] = curve.value(v, samples[s]);

    std::vector<float> times = {lo, hi};
    std::vector<Key> keys;
    for (;;) {
        std::vector<std::vector<float>> slopes(times.size(), std::vector<float>(n));
        for (size_t i = 0; i < times.size(); i++)
            for (int v = 0; v < n; v++) slopes[i][v] = curve.slope(v, times[i], lo, hi);
        if (startSlope) slopes.front() = *startSlope;
        if (endSlope) slopes.back() = *endSlope;
        buildKeys(orig, n, times, slopes, curve, keys);
        Timeline trial = orig;
        trial.keys = keys;
        float worst = 0;
        size_t worstAt = 0;
        for (size_t s = 0; s < samples.size(); s++)
            for (int v = 0; v < n; v++) {
                const float e = std::fabs(timelineValue(trial, v, samples[s]) - want[s][v]) / tol[v];
                if (e > worst) { worst = e; worstAt = s; }
            }
        if (worst <= 1) break;
        if ((int)times.size() + 1 >= originalCount) { // no saving left: keep the original keys
            for (int i = first; i < last; i++) out.push_back(orig.keys[i]);
            return;
        }
        times.insert(std::upper_bound(times.begin(), times.end(), samples[worstAt]), samples[worstAt]);
    }
    keys.pop_back();
    out.insert(out.end(), keys.begin(), keys.end());
}

} // namespace

KeyReduceResult reduceKeys(Timeline& tl, const KeyReduceOptions& o) {
    KeyReduceResult r;
    if (!isCurveTimeline(tl.type)) return r;
    r.timelines = 1;
    r.keysBefore = r.keysAfter = (int)tl.keys.size();
    if (tl.keys.size() < 3) return r;
    const int n = timelineValueCount(tl.type);
    std::vector<float> tol(n, std::max(1e-6f, keyReduceBaseTolerance(tl.type) * std::max(0.01f, o.tolerance)));
    const Timeline orig = tl;
    const int count = (int)orig.keys.size();

    // Keys that stay: the first and last, stepped keys and the key after each, and keys that change a non-curve setting.
    std::vector<bool> keep(count, false);
    keep[0] = keep[count - 1] = true;
    for (int i = 0; i < count; i++) {
        const Key& k = orig.keys[i];
        if (k.curve == CurveType::Stepped) { keep[i] = true; if (i + 1 < count) keep[i + 1] = true; }
        if (i > 0) {
            const Key& p = orig.keys[i - 1];
            if (k.flag1 != p.flag1 || k.flag2 != p.flag2 || k.flag3 != p.flag3) keep[i] = true;
        }
    }

    // A loop whose ends hold the same values: one tangent for both ends (the average of the slopes leaving the start and
    // arriving at the end), so the join is smooth.
    std::vector<float> loopSlope;
    const float duration = o.duration > 0 ? o.duration : orig.keys.back().time;
    if (o.loop && orig.keys.front().time < 1e-4f && std::fabs(orig.keys.back().time - duration) < 1e-3f && !keep[1] && !keep[count - 2]) {
        bool same = true;
        for (int v = 0; v < n; v++) same &= std::fabs(orig.keys.front().v[v] - orig.keys.back().v[v]) <= tol[v];
        if (same) {
            const Curve c{orig};
            const float t0 = orig.keys.front().time, t1 = orig.keys.back().time;
            for (int v = 0; v < n; v++) loopSlope.push_back((c.slope(v, t0, t0, t1) + c.slope(v, t1, t0, t1)) / 2);
        }
    }

    std::vector<Key> out;
    int runStart = 0;
    for (int i = 1; i < count; i++) {
        if (!keep[i]) continue;
        if (orig.keys[runStart].curve == CurveType::Stepped) {
            out.push_back(orig.keys[runStart]); // a stepped key holds its value until the next one: nothing to fit
        } else {
            const std::vector<float>* s = !loopSlope.empty() && runStart == 0 ? &loopSlope : nullptr;
            const std::vector<float>* e = !loopSlope.empty() && i == count - 1 ? &loopSlope : nullptr;
            reduceRun(orig, runStart, i, n, tol, o, s, e, out);
        }
        runStart = i;
    }
    out.push_back(orig.keys[count - 1]);
    if (out.size() < orig.keys.size()) {
        tl.keys = std::move(out);
        r.changed = 1;
    }
    r.keysAfter = (int)tl.keys.size();
    return r;
}

KeyReduceResult reduceKeys(Animation& anim, const KeyReduceOptions& o, const std::function<bool(int)>& include) {
    KeyReduceResult total;
    KeyReduceOptions opt = o;
    if (opt.duration <= 0) opt.duration = anim.duration();
    for (int i = 0; i < (int)anim.timelines.size(); i++) {
        if (include && !include(i)) continue;
        KeyReduceResult r = reduceKeys(anim.timelines[i], opt);
        total.timelines += r.timelines;
        total.changed += r.changed;
        total.keysBefore += r.keysBefore;
        total.keysAfter += r.keysAfter;
    }
    return total;
}

} // namespace osteon
