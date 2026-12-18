#include "Ease.h"
#include "MathUtil.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>

namespace osteon {

const std::vector<EasePreset>& builtInEases() {
    // The common cubic-Bezier approximations of the classic easing functions.
    static const std::vector<EasePreset> list = {
        {"Linear", 1.0f / 3, 1.0f / 3, 2.0f / 3, 2.0f / 3},
        {"Smooth", 1.0f / 3, 0, 2.0f / 3, 1},
        {"Sine In", 0.12f, 0, 0.39f, 0},
        {"Sine Out", 0.61f, 1, 0.88f, 1},
        {"Sine In-Out", 0.37f, 0, 0.63f, 1},
        {"Quad In", 0.11f, 0, 0.5f, 0},
        {"Quad Out", 0.5f, 1, 0.89f, 1},
        {"Quad In-Out", 0.45f, 0, 0.55f, 1},
        {"Cubic In", 0.32f, 0, 0.67f, 0},
        {"Cubic Out", 0.33f, 1, 0.68f, 1},
        {"Cubic In-Out", 0.65f, 0, 0.35f, 1},
        {"Expo In", 0.7f, 0, 0.84f, 0},
        {"Expo Out", 0.16f, 1, 0.3f, 1},
        {"Expo In-Out", 0.87f, 0, 0.13f, 1},
        {"Back In", 0.36f, 0, 0.66f, -0.56f},
        {"Back Out", 0.34f, 1.56f, 0.64f, 1},
        {"Back In-Out", 0.68f, -0.6f, 0.32f, 1.6f},
    };
    return list;
}

float easeValue(const EasePreset& e, float t) { return bezierValue(t, 0, 0, e.x1, e.y1, e.x2, e.y2, 1, 1); }

static bool hasCurves(TimelineType t) {
    switch (t) {
    case TimelineType::Attachment: case TimelineType::DrawOrder: case TimelineType::Event: case TimelineType::Inherit:
    case TimelineType::Sequence: case TimelineType::PhysicsReset: return false;
    default: return true;
    }
}

bool applyEase(Timeline& tl, int ki, const EasePreset& e) {
    if (!hasCurves(tl.type) || ki < 0 || ki + 1 >= (int)tl.keys.size()) return false;
    Key& k = tl.keys[ki];
    const Key& n = tl.keys[ki + 1];
    const bool deform = tl.type == TimelineType::Deform; // its curve values are a 0..1 percent
    const int vc = deform ? 1 : std::max(1, timelineValueCount(tl.type));
    const float dt = n.time - k.time;
    k.curve = CurveType::Bezier;
    k.bezier.clear();
    for (int v = 0; v < vc; v++) {
        const float v0 = deform ? 0 : k.v[v], v1 = deform ? 1 : n.v[v];
        k.bezier.push_back(k.time + dt * clampf(e.x1, 0, 1));
        k.bezier.push_back(v0 + (v1 - v0) * e.y1);
        k.bezier.push_back(k.time + dt * clampf(e.x2, 0, 1));
        k.bezier.push_back(v0 + (v1 - v0) * e.y2);
    }
    return true;
}

bool easeOfKey(const Timeline& tl, int ki, EasePreset& out) {
    if (ki < 0 || ki + 1 >= (int)tl.keys.size()) return false;
    const Key& k = tl.keys[ki];
    const Key& n = tl.keys[ki + 1];
    if (k.curve != CurveType::Bezier || k.bezier.size() < 4) return false;
    const float dt = n.time - k.time;
    if (dt <= 0) return false;
    const bool deform = tl.type == TimelineType::Deform;
    const int vc = deform ? 1 : std::max(1, timelineValueCount(tl.type));
    int best = -1;
    float change = 0;
    for (int v = 0; v < vc && (size_t)v * 4 + 3 < k.bezier.size(); v++) {
        const float c = deform ? 1 : std::fabs(n.v[v] - k.v[v]);
        if (c > change) { change = c; best = v; }
    }
    if (best < 0 || change < 1e-6f) return false;
    const float v0 = deform ? 0 : k.v[best], v1 = deform ? 1 : n.v[best];
    const float* c = &k.bezier[(size_t)best * 4];
    out.x1 = (c[0] - k.time) / dt;
    out.y1 = (c[1] - v0) / (v1 - v0);
    out.x2 = (c[2] - k.time) / dt;
    out.y2 = (c[3] - v0) / (v1 - v0);
    return true;
}

namespace {

// One segment's Bezier handles relative to its two keys, so they can be put back after a key changed.
struct SegmentShape {
    struct Value { float x1, y1, x2, y2; bool absolute; };
    std::vector<Value> values; // empty: not a curved segment
};

SegmentShape shapeOf(const Timeline& tl, int ki) {
    SegmentShape s;
    if (!hasCurves(tl.type) || ki < 0 || ki + 1 >= (int)tl.keys.size()) return s;
    const Key &k = tl.keys[ki], &n = tl.keys[ki + 1];
    const bool deform = tl.type == TimelineType::Deform;
    const int vc = deform ? 1 : std::max(1, timelineValueCount(tl.type));
    const float dt = n.time - k.time;
    if (k.curve != CurveType::Bezier || dt <= 0 || (int)k.bezier.size() < vc * 4) return s;
    for (int v = 0; v < vc; v++) {
        const float* c = &k.bezier[(size_t)v * 4];
        const float v0 = deform ? 0 : k.v[v], v1 = deform ? 1 : n.v[v], dv = v1 - v0;
        SegmentShape::Value q{(c[0] - k.time) / dt, 0, (c[2] - k.time) / dt, 1, false};
        if (std::fabs(dv) > 1e-4f) { q.y1 = (c[1] - v0) / dv; q.y2 = (c[3] - v0) / dv; }
        else if (std::fabs(c[1] - v0) > 1e-3f || std::fabs(c[3] - v1) > 1e-3f) { q.y1 = c[1] - v0; q.y2 = c[3] - v1; q.absolute = true; } // a bump between equal keys
        s.values.push_back(q);
    }
    return s;
}

void setShape(Timeline& tl, int ki, const SegmentShape& s) {
    if (s.values.empty() || ki < 0 || ki + 1 >= (int)tl.keys.size()) return;
    Key& k = tl.keys[ki];
    const Key& n = tl.keys[ki + 1];
    const bool deform = tl.type == TimelineType::Deform;
    const float dt = n.time - k.time;
    k.curve = CurveType::Bezier;
    k.bezier.clear();
    for (size_t v = 0; v < s.values.size(); v++) {
        const SegmentShape::Value& q = s.values[v];
        const float v0 = deform ? 0 : k.v[v], v1 = deform ? 1 : n.v[v];
        k.bezier.push_back(k.time + dt * q.x1);
        k.bezier.push_back(q.absolute ? v0 + q.y1 : v0 + (v1 - v0) * q.y1);
        k.bezier.push_back(k.time + dt * q.x2);
        k.bezier.push_back(q.absolute ? v1 + q.y2 : v0 + (v1 - v0) * q.y2);
    }
}

} // namespace

void writeKey(Timeline& tl, float time, CurveType curve, const std::function<void(Key&)>& write) {
    int i = tl.findKey(time);
    if (i >= 0) {
        const SegmentShape in = shapeOf(tl, i - 1), out = shapeOf(tl, i);
        write(tl.keys[i]);
        setShape(tl, i - 1, in);
        setShape(tl, i, out);
        return;
    }
    int before = -1;
    for (int k = 0; k < (int)tl.keys.size() && tl.keys[k].time < time; k++) before = k;
    const SegmentShape split = shapeOf(tl, before);
    const bool last = before >= 0 && before + 1 == (int)tl.keys.size();
    write(tl.setKey(time));
    if (!hasCurves(tl.type)) return;
    i = before + 1;
    auto give = [&](int k) {
        if (curve == CurveType::Bezier) applyEase(tl, k, {"", 1.0f / 3, 0, 2.0f / 3, 1});
        else tl.keys[k].curve = curve;
    };
    setShape(tl, before, split);
    if (last && tl.keys[before].curve == CurveType::Linear) give(before);
    give(i);
}

std::string easePresetsToJson(const std::vector<EasePreset>& presets) {
    nlohmann::json j = nlohmann::json::array();
    for (auto& e : presets) j.push_back({{"name", e.name}, {"curve", {e.x1, e.y1, e.x2, e.y2}}});
    return j.dump(1);
}

std::vector<EasePreset> easePresetsFromJson(const std::string& text) {
    std::vector<EasePreset> out;
    try {
        auto j = nlohmann::json::parse(text);
        if (!j.is_array()) return out;
        for (auto& e : j) {
            if (!e.is_object() || !e.contains("name") || !e["name"].is_string() || !e.contains("curve") || !e["curve"].is_array() || e["curve"].size() != 4) continue;
            EasePreset p;
            p.name = e["name"];
            float* f[4] = {&p.x1, &p.y1, &p.x2, &p.y2};
            bool ok = true;
            for (int i = 0; i < 4; i++) { if (!e["curve"][i].is_number()) { ok = false; break; } *f[i] = e["curve"][i]; }
            if (ok && std::isfinite(p.x1) && std::isfinite(p.y1) && std::isfinite(p.x2) && std::isfinite(p.y2)) out.push_back(p);
        }
    } catch (...) {}
    return out;
}

} // namespace osteon
