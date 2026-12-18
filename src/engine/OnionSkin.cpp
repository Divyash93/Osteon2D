#include "OnionSkin.h"
#include <algorithm>
#include <cmath>

namespace osteon {

std::vector<OnionGhost> onionGhosts(const Animation& anim, float time, const OnionOptions& o) {
    std::vector<OnionGhost> out;
    const float duration = anim.duration();
    const float eps = 1e-4f;
    if (o.count <= 0) return out;
    auto wrap = [&](float t, bool& ok) {
        ok = true;
        if (t >= -eps && t <= duration + eps) return std::clamp(t, 0.0f, duration);
        if (!o.loop || duration <= eps) { ok = false; return t; }
        t = std::fmod(t, duration);
        if (t < 0) t += duration;
        return t;
    };
    if (!o.atKeys) {
        const float fps = std::max(1.0f, o.fps);
        for (int dir : {-1, 1}) {
            if ((dir < 0 && !o.before) || (dir > 0 && !o.after)) continue;
            for (int i = 1; i <= o.count; i++) {
                bool ok;
                float t = wrap(time + dir * i * std::max(1, o.step) / fps, ok);
                if (ok && std::fabs(t - time) > eps) out.push_back({t, i, dir});
            }
        }
        return out;
    }
    // Key mode: the distinct key times of the whole animation.
    std::vector<float> keys;
    for (auto& tl : anim.timelines)
        for (auto& k : tl.keys) keys.push_back(k.time);
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end(), [&](float a, float b) { return std::fabs(a - b) < eps; }), keys.end());
    if (keys.empty()) return out;
    const int n = (int)keys.size();
    // In a loop the last key and the first one are the same pose: use only one of them when walking around.
    const bool joined = o.loop && n > 1 && keys.front() < eps && std::fabs(keys.back() - duration) < eps;
    const int ring = joined ? n - 1 : n;
    if (o.before) {
        int at = -1; // last key before time
        for (int i = 0; i < n; i++) if (keys[i] < time - eps) at = i;
        for (int i = 1; i <= o.count; i++) {
            int idx = at - (i - 1);
            if (idx < 0) {
                if (!o.loop) break;
                idx = ((idx % ring) + ring) % ring;
                if (joined && idx == 0) idx = ring; // the end of the loop
            }
            if (std::fabs(keys[idx] - time) < eps || (joined && time < eps && idx == ring)) break;
            out.push_back({keys[idx], i, -1});
            if ((int)out.size() >= ring) break;
        }
    }
    if (o.after) {
        int at = n; // first key after time
        for (int i = n - 1; i >= 0; i--) if (keys[i] > time + eps) at = i;
        size_t start = out.size();
        for (int i = 1; i <= o.count; i++) {
            int idx = at + (i - 1);
            if (idx >= n || (joined && idx >= ring)) {
                if (!o.loop) break;
                idx = idx % ring;
            }
            if (std::fabs(keys[idx] - time) < eps || (joined && std::fabs(time - duration) < eps && idx == 0)) break;
            out.push_back({keys[idx], i, 1});
            if ((int)(out.size() - start) >= ring) break;
        }
    }
    return out;
}

} // namespace osteon
