#include "Mirror.h"
#include "Animation.h"
#include "Skeleton.h"
#include <cctype>
#include <cstring>
#include <cmath>
#include <map>

namespace osteon {

namespace {

bool isLetter(char c) { return std::isalpha((unsigned char)c) != 0; }

// Replaces `from` with `to` where it stands as a name part: not inside a longer lowercase word ("backpack" stays).
bool swapWord(const std::string& s, const std::string& from, const std::string& to, std::string& out) {
    for (size_t i = s.find(from); i != std::string::npos; i = s.find(from, i + 1)) {
        const size_t e = i + from.size();
        const bool startOk = i == 0 || !isLetter(s[i - 1]) || (std::islower((unsigned char)s[i - 1]) && std::isupper((unsigned char)from[0]));
        const bool endOk = e == s.size() || !isLetter(s[e]) || (std::isupper((unsigned char)s[e]) && std::islower((unsigned char)from.back()));
        if (startOk && endOk) { out = s.substr(0, i) + to + s.substr(e); return true; }
    }
    return false;
}

} // namespace

std::string mirrorName(const std::string& name) {
    static const char* words[][2] = {{"left", "right"}, {"Left", "Right"}, {"LEFT", "RIGHT"}, {"front", "back"}, {"Front", "Back"}, {"FRONT", "BACK"}};
    std::string out;
    for (auto& w : words) {
        if (swapWord(name, w[0], w[1], out)) return out;
        if (swapWord(name, w[1], w[0], out)) return out;
    }
    // A single side letter as a name part: arm_l, arm.L, l_arm, hand_l_open (separators _ . - and space).
    auto sep = [](char c) { return c == '_' || c == '.' || c == '-' || c == ' '; };
    for (size_t i = 0; i < name.size() && name.size() >= 3; i++) {
        const char c = name[i];
        if (!std::strchr("lLrR", c)) continue;
        if ((i == 0 || sep(name[i - 1])) && (i + 1 == name.size() || sep(name[i + 1])) && (i > 0 || i + 1 < name.size())) {
            std::string out = name;
            out[i] = c == 'l' ? 'r' : c == 'r' ? 'l' : c == 'L' ? 'R' : 'L';
            return out;
        }
    }
    return "";
}

template <class T>
static std::vector<int> pairList(const std::vector<T>& items, int* pairs = nullptr, std::vector<std::pair<int, int>>* list = nullptr) {
    std::map<std::string, int> byName;
    for (int i = 0; i < (int)items.size(); i++) byName[items[i].name] = i;
    std::vector<int> partner(items.size());
    for (int i = 0; i < (int)items.size(); i++) {
        partner[i] = i;
        const std::string other = mirrorName(items[i].name);
        auto it = other.empty() ? byName.end() : byName.find(other);
        if (it != byName.end() && it->second != i) {
            partner[i] = it->second;
            if (i < it->second) {
                if (pairs) (*pairs)++;
                if (list) list->push_back({i, it->second});
            }
        }
    }
    return partner;
}

MirrorMap mirrorMap(const SkeletonData& d) {
    MirrorMap m;
    m.bones = pairList(d.bones, &m.pairs, &m.bonePairs);
    m.slots = pairList(d.slots);
    m.ik = pairList(d.ik);
    m.transforms = pairList(d.transforms);
    m.paths = pairList(d.paths);
    m.physics = pairList(d.physics);
    return m;
}

namespace {

// How a move in one bone's parent space maps to its partner's parent space when mirrored across world x = 0.
struct Reflect { float m00 = 1, m01 = 0, m10 = 0, m11 = 1; };

std::vector<Reflect> boneReflections(const SkeletonData& d, const MirrorMap& map) {
    Skeleton setup(d);
    setup.setToSetupPose();
    setup.updateWorldTransform(Physics::None);
    auto parentRot = [&](int b) { const int p = d.bones[b].parent; return p < 0 ? 0.0f : setup.bones[p].worldRotationX(); };
    std::vector<Reflect> r(d.bones.size());
    for (int b = 0; b < (int)d.bones.size(); b++) {
        // R(-q) * diag(-1, 1) * R(p): the move in this bone's parent frame, mirrored, seen in the partner's parent frame.
        const float p = parentRot(b) * 3.14159265f / 180, q = parentRot(map.bones[b]) * 3.14159265f / 180;
        const float cp = std::cos(p), sp = std::sin(p), cq = std::cos(q), sq = std::sin(q);
        // M * R(p) = [-cp, sp; sp, cp]
        const float a = -cp, bb = sp, c = sp, dd = cp;
        Reflect& o = r[b];
        o.m00 = cq * a + sq * c;  o.m01 = cq * bb + sq * dd;
        o.m10 = -sq * a + cq * c; o.m11 = -sq * bb + cq * dd;
        auto snap = [](float& v) { if (std::fabs(v) < 1e-4f) v = 0; if (std::fabs(std::fabs(v) - 1) < 1e-4f) v = v > 0 ? 1.0f : -1.0f; };
        snap(o.m00); snap(o.m01); snap(o.m10); snap(o.m11);
    }
    return r;
}

// Applies a linear map to values (vx, vy) of each key and to their Bezier handle values.
void mapPair(Timeline& tl, int ix, int iy, float m00, float m01, float m10, float m11) {
    for (auto& k : tl.keys) {
        const float x = k.v[ix], y = k.v[iy];
        k.v[ix] = m00 * x + m01 * y;
        k.v[iy] = m10 * x + m11 * y;
        if (k.bezier.size() >= (size_t)std::max(ix, iy) * 4 + 4) {
            for (int h : {1, 3}) {
                const float hx = k.bezier[ix * 4 + h], hy = k.bezier[iy * 4 + h];
                k.bezier[ix * 4 + h] = m00 * hx + m01 * hy;
                k.bezier[iy * 4 + h] = m10 * hx + m11 * hy;
            }
        }
    }
}

void scaleValue(Timeline& tl, int vi, float s) {
    for (auto& k : tl.keys) {
        k.v[vi] *= s;
        if (k.bezier.size() >= (size_t)vi * 4 + 4) { k.bezier[vi * 4 + 1] *= s; k.bezier[vi * 4 + 3] *= s; }
    }
}

// Flips the values of a bone timeline already moved to bone `to` (it came from bone `from`).
void flipBoneTimeline(Timeline& tl, const Reflect& r) {
    switch (tl.type) {
    case TimelineType::Rotate: scaleValue(tl, 0, -1); break;
    case TimelineType::Shear: scaleValue(tl, 0, -1); scaleValue(tl, 1, -1); break;
    case TimelineType::ShearX: case TimelineType::ShearY: scaleValue(tl, 0, -1); break;
    case TimelineType::Translate: mapPair(tl, 0, 1, r.m00, r.m01, r.m10, r.m11); break;
    // Separate x and y rows can only follow the diagonal of the map (exact for the usual axis-aligned rigs).
    case TimelineType::TranslateX: scaleValue(tl, 0, std::fabs(r.m00) >= std::fabs(r.m10) ? r.m00 : 1); break;
    case TimelineType::TranslateY: scaleValue(tl, 0, std::fabs(r.m11) >= std::fabs(r.m01) ? r.m11 : 1); break;
    default: break;
    }
}

} // namespace

int mirrorAnimation(const SkeletonData& d, Animation& anim, const MirrorOptions& o, const std::function<bool(int)>& include) {
    const MirrorMap map = mirrorMap(d);
    const std::vector<Reflect> refl = o.flip ? boneReflections(d, map) : std::vector<Reflect>();
    int changed = 0;
    for (int i = 0; i < (int)anim.timelines.size(); i++) {
        if (include && !include(i)) continue;
        Timeline& tl = anim.timelines[i];
        const int before = tl.target;
        bool did = false;
        if (isBoneTimeline(tl.type)) {
            if (tl.target < 0 || tl.target >= (int)d.bones.size()) continue;
            if (o.swap) tl.target = map.bones[tl.target];
            if (o.flip) { flipBoneTimeline(tl, refl[before]); did = true; }
        } else if (tl.type == TimelineType::Attachment || tl.type == TimelineType::RGBA || tl.type == TimelineType::RGB || tl.type == TimelineType::Alpha ||
                   tl.type == TimelineType::RGBA2 || tl.type == TimelineType::RGB2 || tl.type == TimelineType::Sequence) {
            if (tl.target < 0 || tl.target >= (int)d.slots.size() || !o.swap) continue;
            tl.target = map.slots[tl.target];
            if (tl.type == TimelineType::Attachment && tl.target != before) // "hand_l" shown on the left becomes "hand_r" on the right
                for (auto& k : tl.keys) { std::string n = mirrorName(k.str); if (!n.empty()) k.str = n; }
            if (tl.type == TimelineType::Sequence) { std::string n = mirrorName(tl.attachment); if (!n.empty()) tl.attachment = n; }
        } else if (tl.type == TimelineType::Ik) {
            if (tl.target < 0 || tl.target >= (int)d.ik.size()) continue;
            if (o.swap) tl.target = map.ik[tl.target];
            if (o.flip) { for (auto& k : tl.keys) k.flag1 = !k.flag1; did = true; } // the knee bends the other way
        } else if (tl.type == TimelineType::Transform) {
            if (o.swap && tl.target >= 0 && tl.target < (int)d.transforms.size()) tl.target = map.transforms[tl.target];
        } else if (tl.type == TimelineType::Path || tl.type == TimelineType::PathMix) {
            if (o.swap && tl.target >= 0 && tl.target < (int)d.paths.size()) tl.target = map.paths[tl.target];
        } else if (isPhysicsTimeline(tl.type)) {
            if (o.swap && tl.target >= 0 && tl.target < (int)d.physics.size()) tl.target = map.physics[tl.target];
        }
        if (did || tl.target != before) changed++;
    }
    return changed;
}

int mirrorPose(const SkeletonData& d, Animation& anim, float time, const MirrorOptions& o, const std::function<bool(int)>& include) {
    // Mirror a copy, then key what the copy shows at `time` for every bone property either version animates.
    Animation mirrored = anim;
    mirrorAnimation(d, mirrored, o);
    struct Row { TimelineType type; int bone; };
    std::vector<Row> rows;
    auto addRow = [&](TimelineType t, int b) {
        for (auto& r : rows) if (r.type == t && r.bone == b) return;
        rows.push_back({t, b});
    };
    for (const Animation* a : {&anim, &mirrored})
        for (auto& tl : a->timelines)
            if (isBoneTimeline(tl.type) && tl.type != TimelineType::Inherit && tl.target >= 0 && tl.target < (int)d.bones.size()) addRow(tl.type, tl.target);
    std::vector<bool> keyed(d.bones.size(), false);
    for (const Row& r : rows) {
        if (include && !include(r.bone)) continue;
        const Timeline* src = nullptr;
        for (auto& tl : mirrored.timelines) if (tl.type == r.type && tl.target == r.bone) { src = &tl; break; }
        const int n = timelineValueCount(r.type);
        float v[2] = {0, 0};
        const bool scale = r.type == TimelineType::Scale || r.type == TimelineType::ScaleX || r.type == TimelineType::ScaleY;
        for (int i = 0; i < n && i < 2; i++) v[i] = src && !src->keys.empty() ? timelineValue(*src, i, time) : (scale ? 1.0f : 0.0f);
        Timeline& dst = anim.get(r.type, r.bone);
        const bool fresh = dst.findKey(time) < 0;
        Key& k = dst.setKey(time);
        if (fresh) { k.curve = CurveType::Linear; k.bezier.clear(); }
        for (int i = 0; i < n && i < 2; i++) k.v[i] = v[i];
        keyed[r.bone] = true;
    }
    int count = 0;
    for (bool b : keyed) count += b;
    return count;
}

} // namespace osteon
