#include "MotionLibrary.h"
#include "Animation.h"
#include "AutoRig.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace osteon {

namespace {

std::string lower(const std::string& s) {
    std::string o;
    for (unsigned char c : s) o += (char)std::tolower(c);
    return o;
}

struct RigInfo {
    const SkeletonData& d;
    std::vector<std::vector<int>> kids;
    std::vector<int> subtree;
    std::vector<PartRole> role;
    Skeleton sk;

    explicit RigInfo(const SkeletonData& data) : d(data), sk(data) {
        const int n = (int)d.bones.size();
        kids.assign(n, {});
        for (int b = 0; b < n; b++)
            if (d.bones[b].parent >= 0) kids[d.bones[b].parent].push_back(b);
        subtree.assign(n, 1);
        for (int b = n - 1; b >= 0; b--) // bones are sorted parent first
            if (d.bones[b].parent >= 0) subtree[d.bones[b].parent] += subtree[b];
        role.assign(n, PartRole::None);
        for (int b = 0; b < n; b++) role[b] = roleOfBone(b);
        sk.setToSetupPose();
        sk.updateWorldTransform(Physics::None);
    }

    // A bone's role: from its name, else from the names of the slots on it.
    PartRole roleOfBone(int b) const {
        PartRole r = partRoleFromName(d.bones[b].name);
        if (r != PartRole::None) return r;
        std::vector<PartRole> found;
        for (const SlotData& s : d.slots)
            if (s.bone == b) found.push_back(partRoleFromName(s.name));
        for (PartRole p : {PartRole::Head, PartRole::Torso, PartRole::Leg, PartRole::Arm, PartRole::Cape, PartRole::HeadChild, PartRole::Detail})
            for (PartRole f : found)
                if (f == p) return p;
        return PartRole::None;
    }

    bool skip(int b) const { return role[b] == PartRole::Detail || (d.bones[b].length <= 0 && kids[b].empty()); }

    // Follows a bone's line of single children (at a fork: the biggest branch), leaving out details.
    std::vector<int> chainFrom(int c) const {
        std::vector<int> out;
        for (int cur = c; cur >= 0;) {
            out.push_back(cur);
            int next = -1;
            for (int k : kids[cur])
                if (!skip(k) && (next < 0 || subtree[k] > subtree[next])) next = k;
            cur = next;
        }
        return out;
    }

    Vec2 start(int b) const { return {sk.bones[b].worldX, sk.bones[b].worldY}; }
    Vec2 tip(const Skeleton& s, int b) const { return s.bones[b].localToWorld({std::max(d.bones[b].length, 1.0f), 0}); }
    Vec2 dir(int b) const {
        Vec2 v = tip(sk, b) - start(b);
        float l = v.len();
        return l > 1e-6f ? v * (1 / l) : Vec2{1, 0};
    }
    float worldLength(int b) const { return d.bones[b].length * sk.bones[b].worldScaleX(); }

    int frontmost(const std::vector<int>& bones) const { // highest draw position of a slot on these bones
        int best = -1;
        for (int si = 0; si < (int)d.slots.size(); si++)
            if (std::find(bones.begin(), bones.end(), d.slots[si].bone) != bones.end()) best = std::max(best, si);
        return best;
    }

    // Centre of a slot's setup attachment, in world space (regions and unweighted meshes).
    bool slotCenter(int si, Vec2& out, float* width = nullptr) const {
        const SlotData& slot = d.slots[si];
        if (slot.attachment.empty()) return false;
        const Attachment* a = nullptr;
        for (const Skin& skin : d.skins)
            if ((a = skin.get(si, slot.attachment))) break;
        if (!a) return false;
        const Bone& b = sk.bones[slot.bone];
        if (a->type == AttachmentType::Region) {
            out = b.localToWorld({a->x, a->y});
            if (width) *width = a->width * std::fabs(a->scaleX) * b.worldScaleX();
            return true;
        }
        if (a->type == AttachmentType::Mesh && !a->isWeighted() && a->vertices.size() >= 2) {
            float x0 = 1e30f, x1 = -1e30f, sx = 0, sy = 0;
            int n = 0;
            for (size_t i = 0; i + 1 < a->vertices.size(); i += 2, n++) {
                Vec2 w = b.localToWorld({a->vertices[i], a->vertices[i + 1]});
                sx += w.x; sy += w.y; x0 = std::min(x0, w.x); x1 = std::max(x1, w.x);
            }
            out = {sx / n, sy / n};
            if (width) *width = x1 - x0;
            return true;
        }
        return false;
    }
};

} // namespace

RigRoles detectRigRoles(const SkeletonData& d) {
    RigRoles r;
    if (d.bones.empty()) return r;
    RigInfo rig(d);
    const int n = (int)d.bones.size();

    // The hips and torso: by name, else the hub (the bone with three or more parts hanging from it and the most below it).
    for (int b = 0; b < n; b++) {
        std::string nm = lower(d.bones[b].name);
        if (r.hips < 0 && (nm.find("hip") != std::string::npos || nm.find("pelvis") != std::string::npos)) r.hips = b;
    }
    if (r.hips >= 0) {
        for (int k : rig.kids[r.hips])
            if (rig.role[k] == PartRole::Torso || lower(d.bones[k].name).find("spine") != std::string::npos ||
                lower(d.bones[k].name).find("chest") != std::string::npos)
                r.torso = k;
        if (r.torso < 0)
            for (int k : rig.kids[r.hips])
                if (r.torso < 0 || rig.subtree[k] > rig.subtree[r.torso]) r.torso = k;
        if (r.torso < 0) r.torso = r.hips;
    } else {
        int hub = -1;
        for (int b = 0; b < n; b++) {
            int parts = 0;
            for (int k : rig.kids[b]) parts += !rig.skip(k);
            if (parts >= 3 && (hub < 0 || rig.subtree[b] > rig.subtree[hub])) hub = b;
        }
        if (hub < 0)
            for (int b = 0; b < n; b++)
                if (d.bones[b].parent >= 0 && (hub < 0 || rig.subtree[b] > rig.subtree[hub])) hub = b;
        if (hub < 0) hub = 0;
        r.hips = r.torso = hub;
        // A hub whose biggest child is itself a hub: hips and torso.
        for (int k : rig.kids[hub]) {
            int parts = 0;
            for (int g : rig.kids[k]) parts += !rig.skip(g);
            if (parts >= 3 && rig.subtree[k] * 2 >= rig.subtree[hub]) r.torso = k;
        }
    }

    // The parts hanging from the hips and the torso.
    const Vec2 ts = rig.start(r.torso);
    const Vec2 axis = rig.dir(r.torso);
    const float torsoLen = std::max(rig.worldLength(r.torso), 1.0f);
    std::vector<std::pair<int, int>> starts; // (bone, the body bone it hangs from)
    for (int k : rig.kids[r.hips])
        if (k != r.torso && !rig.skip(k)) starts.push_back({k, r.hips});
    if (r.torso != r.hips)
        for (int k : rig.kids[r.torso])
            if (!rig.skip(k)) starts.push_back({k, r.torso});
    // A spine of several bones (torso, chest): what hangs from each of them is a part of the body too. Such a bone is
    // named like one, or is one that carries two arms.
    for (size_t i = 0; i < starts.size();) {
        const int b = starts[i].first;
        int arms = 0, parts = 0;
        for (int k : rig.kids[b]) {
            parts += !rig.skip(k);
            arms += !rig.skip(k) && rig.role[k] == PartRole::Arm;
        }
        if (starts[i].second != r.torso || !(parts >= 2 && (rig.role[b] == PartRole::Torso || (rig.role[b] == PartRole::None && arms >= 2)))) { i++; continue; }
        starts.erase(starts.begin() + i);
        for (int k : rig.kids[b])
            if (!rig.skip(k)) starts.push_back({k, r.torso});
        // Start again at the same place: the ones just added are looked at later.
    }
    auto addHead = [&](const std::vector<int>& chain, size_t at) {
        r.head = chain[at];
        r.neck.assign(chain.begin(), chain.begin() + at);
        for (int k : rig.kids[r.head])
            if (!rig.skip(k)) r.flowing.push_back(rig.chainFrom(k)); // hair, ears, hats
    };
    for (auto [c, from] : starts) {
        std::vector<int> chain = rig.chainFrom(c);
        PartRole named = PartRole::None;
        size_t headAt = 0;
        for (size_t i = 0; i < chain.size() && named == PartRole::None; i++) {
            PartRole pr = rig.role[chain[i]];
            if (pr == PartRole::Head || pr == PartRole::Leg || pr == PartRole::Arm || pr == PartRole::Cape || pr == PartRole::HeadChild) {
                named = pr;
                headAt = i;
            }
        }
        if (named == PartRole::Head && r.head < 0) { addHead(chain, headAt); continue; }
        if (named == PartRole::Leg) { r.legs.push_back(chain); continue; }
        if (named == PartRole::Arm) { r.arms.push_back(chain); continue; }
        if (named == PartRole::Cape || named == PartRole::HeadChild || named == PartRole::Head) { r.flowing.push_back(chain); continue; }
        // No names: the direction and the place on the torso tell.
        const Vec2 dv = rig.dir(c);
        const float h = (rig.start(c) - ts).dot(axis) / torsoLen;
        if (from == r.hips && r.hips != r.torso) {
            if (dv.y < -0.3f) r.legs.push_back(chain);
            else r.flowing.push_back(chain);
        } else if (dv.y > 0.6f && h > 0.6f && r.head < 0) {
            size_t at = 0;
            if (chain.size() >= 2 && rig.worldLength(chain[0]) < 0.5f * rig.worldLength(chain[1])) at = 1; // a short neck first
            addHead(std::vector<int>(chain.begin(), chain.begin() + at + 1), at);
        } else if (h < 0.35f && dv.y < -0.5f) {
            r.legs.push_back(chain);
        } else if (chain.size() <= 3) {
            r.arms.push_back(chain);
        } else {
            r.flowing.push_back(chain);
        }
    }
    // Front (drawn on top) first.
    auto byFront = [&](const std::vector<int>& a, const std::vector<int>& b) { return rig.frontmost(a) > rig.frontmost(b); };
    std::stable_sort(r.legs.begin(), r.legs.end(), byFront);
    std::stable_sort(r.arms.begin(), r.arms.end(), byFront);

    auto ikOn = [&](const std::vector<int>& chain) {
        for (int c = 0; c < (int)d.ik.size(); c++)
            for (int b : d.ik[c].bones)
                if (std::find(chain.begin(), chain.end(), b) != chain.end()) return c;
        return -1;
    };
    for (auto& l : r.legs) r.legIk.push_back(ikOn(l));
    for (auto& a : r.arms) r.armIk.push_back(ikOn(a));

    if (!r.legs.empty()) {
        float len = 0;
        for (int b : r.legs[0]) len += rig.worldLength(b);
        if (len > 1) r.legLength = len;
    } else {
        r.legLength = std::max(torsoLen, 1.0f);
    }

    // Facing: where the eyes sit on the head; else which way capes and hair trail.
    r.facing = Facing::Front;
    Vec2 hc = r.head >= 0 ? (rig.start(r.head) + rig.tip(rig.sk, r.head)) * 0.5f : ts;
    float hw = r.head >= 0 ? std::max(rig.worldLength(r.head), 1.0f) : torsoLen;
    for (int si = 0; si < (int)d.slots.size(); si++) {
        if (r.head < 0 || d.slots[si].bone != r.head || rig.roleOfBone(r.head) == PartRole::None) continue;
        if (partRoleFromName(d.slots[si].name) != PartRole::Head) continue;
        float w = 0;
        if (rig.slotCenter(si, hc, &w) && w > 1) hw = w;
        break;
    }
    std::vector<float> eyes;
    for (int si = 0; si < (int)d.slots.size(); si++) {
        std::string nm = lower(d.slots[si].name);
        if (nm.find("eye") == std::string::npos || nm.find("brow") != std::string::npos || nm.find("lash") != std::string::npos) continue;
        Vec2 c;
        if (rig.slotCenter(si, c)) eyes.push_back(c.x);
    }
    if (!eyes.empty()) {
        float mean = 0;
        for (float x : eyes) mean += x;
        mean /= eyes.size();
        float off = (mean - hc.x) / hw;
        if (std::fabs(off) > (eyes.size() >= 2 ? 0.12f : 0.08f)) r.facing = off > 0 ? Facing::Right : Facing::Left;
    } else {
        float trail = 0;
        for (auto& ch : r.flowing) trail += rig.tip(rig.sk, ch.back()).x - rig.start(ch.front()).x;
        if (std::fabs(trail) > 0.3f * r.legLength) r.facing = trail < 0 ? Facing::Right : Facing::Left;
    }
    return r;
}

std::string describeRigRoles(const SkeletonData& d, const RigRoles& r) {
    auto nm = [&](int b) { return b >= 0 ? d.bones[b].name : std::string("-"); };
    auto chains = [&](const std::vector<std::vector<int>>& cs) {
        std::string s = std::to_string(cs.size());
        if (!cs.empty()) {
            s += " (";
            for (size_t i = 0; i < cs.size(); i++) s += (i ? ", " : "") + nm(cs[i].front());
            s += ")";
        }
        return s;
    };
    std::string s = "Hips: " + nm(r.hips) + "   Torso: " + nm(r.torso) + "   Head: " + nm(r.head) + "\n";
    s += "Legs: " + chains(r.legs) + "   Arms: " + chains(r.arms) + "\n";
    s += "Flowing: " + chains(r.flowing) + "   Facing: " +
         std::string(r.facing == Facing::Right ? "right" : r.facing == Facing::Left ? "left" : "front");
    return s;
}

const std::vector<MotionInfo>& motionLibrary() {
    static const std::vector<MotionInfo> list = {
        {"idle", "Idle", "Breathing on the spot: a slow rise and fall, the head and arms following.", 2.0f, true},
        {"walk", "Walk", "A walk cycle on the spot, arms swinging against the legs.", 1.0f, true},
        {"run", "Run", "A run cycle on the spot: leaning forward, knees and elbows bent.", 0.6f, true},
        {"jump", "Jump", "Crouch, take off, tuck in the air, land and recover.", 1.2f, false},
        {"wave", "Wave", "Raises the front arm and waves.", 1.6f, true},
        {"nod", "Nod", "Nods the head, the body following a little.", 1.2f, true},
        {"hit", "Hit", "Knocked back by a hit, then recovers.", 0.7f, false},
    };
    return list;
}

namespace {

// One key pose of a motion. Angles in degrees: positive limb angles swing the tip toward where the character faces
// (a hanging leg forward); knee positive bends the lower leg back, elbow positive bends the forearm forward; torso and
// head positive lean forward. hipsX / hipsY are fractions of the leg length (x forward). flowDrag lifts capes and hair
// back (negative: flings them forward); flowWave is the size of their ripple.
struct Pose {
    float hipsX = 0, hipsY = 0, torso = 0, head = 0;
    float legUp[2] = {0, 0}, knee[2] = {0, 0}, foot[2] = {0, 0};
    float armUp[2] = {0, 0}, elbow[2] = {0, 0};
    float flowDrag = 0, flowWave = 0;
};

struct MotionKeys {
    std::vector<float> times; // fractions of the duration; loops: evenly spaced, without the closing 1
    std::vector<Pose> poses;
};

// A cycle of 8 evenly spaced poses: leg pattern A, leg B half a cycle later, arms against the legs.
MotionKeys cycle8(const float (&legUp)[8], const float (&knee)[8], const float (&foot)[8], float armScale, float elbowBase,
                  float elbowGain, const float (&hipsY)[8], const float (&torso)[8], const float (&head)[8], float drag, float wave) {
    MotionKeys m;
    for (int k = 0; k < 8; k++) {
        Pose p;
        const int b = (k + 4) % 8;
        p.legUp[0] = legUp[k]; p.knee[0] = knee[k]; p.foot[0] = foot[k];
        p.legUp[1] = legUp[b]; p.knee[1] = knee[b]; p.foot[1] = foot[b];
        p.armUp[0] = -legUp[k] * armScale; p.armUp[1] = -legUp[b] * armScale;
        p.elbow[0] = elbowBase + std::max(0.0f, p.armUp[0]) * elbowGain;
        p.elbow[1] = elbowBase + std::max(0.0f, p.armUp[1]) * elbowGain;
        p.hipsY = hipsY[k]; p.torso = torso[k]; p.head = head[k];
        p.flowDrag = drag; p.flowWave = wave;
        m.times.push_back(k / 8.0f);
        m.poses.push_back(p);
    }
    return m;
}

MotionKeys motionKeys(const std::string& id, Facing facing) {
    const float PI2f = 6.2831853f;
    if (id == "walk") {
        const float up[8] = {25, 18, 0, -18, -25, -18, 0, 18}, knee[8] = {5, 15, 8, 5, 12, 35, 45, 20}, foot[8] = {-10, 0, 0, 5, 15, 5, 0, -5};
        const float hy[8] = {-0.01f, -0.035f, 0, 0.02f, -0.01f, -0.035f, 0, 0.02f};
        const float torso[8] = {3, 4, 3, 2, 3, 4, 3, 2}, head[8] = {-1, -2, -1, 0, -1, -2, -1, 0};
        return cycle8(up, knee, foot, 0.7f, 12, 0.5f, hy, torso, head, 6, 5);
    }
    if (id == "run") {
        const float up[8] = {40, 20, -5, -30, -40, -10, 25, 40}, knee[8] = {20, 45, 25, 15, 40, 90, 100, 50}, foot[8] = {-5, 5, 10, 20, 25, 10, 0, -5};
        const float hy[8] = {-0.03f, -0.07f, 0, 0.06f, -0.03f, -0.07f, 0, 0.06f};
        const float torso[8] = {12, 13, 12, 11, 12, 13, 12, 11}, head[8] = {-6, -7, -6, -5, -6, -7, -6, -5};
        return cycle8(up, knee, foot, 0.9f, 75, 0.3f, hy, torso, head, 25, 10);
    }
    MotionKeys m;
    if (id == "idle" || id == "wave" || id == "nod") {
        for (int k = 0; k < 8; k++) {
            const float ph = k / 8.0f, b = (1 - std::cos(PI2f * ph)) / 2, lag = (1 - std::cos(PI2f * (ph - 0.125f))) / 2;
            Pose p;
            p.hipsY = -0.012f * b;
            p.torso = 1.5f * b;
            p.head = -1.5f * lag;
            p.armUp[0] = p.armUp[1] = 2 * lag;
            p.elbow[0] = p.elbow[1] = 3 * lag;
            p.knee[0] = p.knee[1] = 3 * b;
            p.flowDrag = 2;
            p.flowWave = 3;
            if (id == "wave") {
                const float s2 = std::sin(2 * PI2f * ph);
                p.armUp[0] = (facing == Facing::Front ? 70 : 115) + 4 * std::sin(PI2f * ph);
                p.elbow[0] = 35 + 25 * s2;
                p.torso = -2 + b;
                p.head = 3 * std::sin(PI2f * ph);
            } else if (id == "nod") {
                const float nod[8] = {0, 10, 15, 5, 0, 8, 12, 3};
                p.head = nod[k];
                p.torso = 0.15f * nod[k];
            }
            m.times.push_back(ph);
            m.poses.push_back(p);
        }
        return m;
    }
    if (id == "jump") {
        m.times = {0, 0.12f, 0.25f, 0.42f, 0.6f, 0.75f, 0.85f, 1};
        const float hy[8] = {0, -0.12f, 0.08f, 0.5f, 0.35f, -0.1f, -0.03f, 0}, up[8] = {0, 30, -5, 30, 15, 30, 10, 0};
        const float knee[8] = {0, 60, 0, 70, 20, 60, 20, 0}, foot[8] = {0, -10, 20, 10, 0, -10, 0, 0};
        const float torso[8] = {0, 18, -4, 4, 6, 16, 5, 0}, head[8] = {0, -8, 4, 0, 0, -6, -2, 0};
        const float arm[8] = {0, -35, 70, 40, 20, -25, -5, 0}, elbow[8] = {0, 10, 15, 35, 25, 10, 5, 0};
        const float drag[8] = {4, 10, -12, -6, 12, 20, 8, 4};
        for (int k = 0; k < 8; k++) {
            Pose p;
            p.hipsY = hy[k]; p.torso = torso[k]; p.head = head[k];
            for (int s = 0; s < 2; s++) { p.legUp[s] = up[k]; p.knee[s] = knee[k]; p.foot[s] = foot[k]; p.armUp[s] = arm[k]; p.elbow[s] = elbow[k]; }
            p.flowDrag = drag[k];
            m.poses.push_back(p);
        }
        return m;
    }
    if (id == "hit") {
        m.times = {0, 0.1f, 0.25f, 0.45f, 0.7f, 1};
        const float torso[6] = {0, -15, -12, -6, -1, 0}, head[6] = {0, -12, -8, -3, 0, 0}, hx[6] = {0, -0.08f, -0.1f, -0.06f, -0.02f, 0};
        const float hy[6] = {0, 0.01f, -0.02f, -0.01f, 0, 0}, arm[6] = {0, 35, 25, 10, 3, 0}, elbow[6] = {0, 30, 20, 10, 0, 0};
        const float up[6] = {0, -8, -6, -3, 0, 0}, knee[6] = {0, 10, 15, 8, 2, 0}, drag[6] = {0, -6, 4, 8, 3, 0};
        for (int k = 0; k < 6; k++) {
            Pose p;
            p.hipsX = hx[k]; p.hipsY = hy[k]; p.torso = torso[k]; p.head = head[k];
            for (int s = 0; s < 2; s++) { p.legUp[s] = up[k]; p.knee[s] = knee[k]; p.armUp[s] = arm[k]; p.elbow[s] = elbow[k]; }
            p.flowDrag = drag[k];
            m.poses.push_back(p);
        }
        return m;
    }
    return m;
}

// Smooth keys through samples (time in seconds): Bezier handles from Catmull-Rom slopes, flat at turning points.
void bakeKeys(Timeline& tl, const std::vector<float>& t, const std::vector<std::vector<float>>& values, bool loop, float duration) {
    const int n = (int)t.size(), nv = (int)values.size();
    std::vector<float> tt = t;
    std::vector<std::vector<float>> vv = values;
    if (loop) { // close the loop with a copy of the first key
        tt.push_back(duration);
        for (auto& v : vv) v.push_back(v[0]);
    }
    const int m = (int)tt.size();
    auto slope = [&](const std::vector<float>& v, int k) -> float {
        int a = k - 1, b = k + 1;
        float ta, tb, va, vb;
        if (loop) {
            const int last = m - 1; // tt[last] == duration, same value as key 0
            int kk = k == last ? 0 : k;
            a = kk - 1; b = kk + 1;
            if (a < 0) { ta = tt[last - 1] - duration; va = v[last - 1]; } else { ta = tt[a]; va = v[a]; }
            tb = tt[b]; vb = v[b];
            const float vk = v[kk], tk = tt[kk];
            if ((vk >= va && vk >= vb) || (vk <= va && vk <= vb)) return 0;
            (void)tk;
            return (vb - va) / std::max(tb - ta, 1e-6f);
        }
        if (a < 0 || b >= m) return 0;
        ta = tt[a]; tb = tt[b]; va = v[a]; vb = v[b];
        if ((v[k] >= va && v[k] >= vb) || (v[k] <= va && v[k] <= vb)) return 0;
        return (vb - va) / std::max(tb - ta, 1e-6f);
    };
    (void)n;
    tl.keys.clear();
    for (int k = 0; k < m; k++) {
        Key key;
        key.time = tt[k];
        for (int i = 0; i < nv; i++) key.v[i] = vv[i][k];
        if (k + 1 < m) {
            const float dt = tt[k + 1] - tt[k];
            key.curve = CurveType::Bezier;
            for (int i = 0; i < nv; i++) {
                key.bezier.push_back(tt[k] + dt / 3);
                key.bezier.push_back(vv[i][k] + slope(vv[i], k) * dt / 3);
                key.bezier.push_back(tt[k + 1] - dt / 3);
                key.bezier.push_back(vv[i][k + 1] - slope(vv[i], k + 1) * dt / 3);
            }
        }
        tl.keys.push_back(key);
    }
}

bool allZero(const std::vector<float>& v) {
    for (float x : v)
        if (std::fabs(x) > 1e-3f) return false;
    return true;
}

} // namespace

bool makeMotion(const SkeletonData& d, const RigRoles& roles, const std::string& id, const MotionOptions& o, Animation& out, std::string& error) {
    const MotionInfo* info = nullptr;
    for (const MotionInfo& m : motionLibrary())
        if (id == m.id) info = &m;
    if (!info) { error = "Unknown motion: " + id; return false; }
    if (!roles.valid()) { error = "Could not find the body of this rig (a hips or torso bone with parts hanging from it)"; return false; }
    if ((id == "walk" || id == "run" || id == "jump") && roles.legs.empty()) { error = std::string(info->name) + " needs legs, and none were found"; return false; }
    if (id == "wave" && roles.arms.empty()) { error = "Wave needs an arm, and none was found"; return false; }
    if (id == "nod" && roles.head < 0) { error = "Nod needs a head, and none was found"; return false; }

    const Facing facing = o.facing == Facing::Auto ? roles.facing : o.facing;
    const float F = facing == Facing::Right ? 1.0f : facing == Facing::Left ? -1.0f : 0.0f;
    const float duration = info->duration / std::max(o.speed, 0.05f);
    const float S = o.strength;
    MotionKeys mk = motionKeys(id, facing);
    const int n = (int)mk.poses.size();
    std::vector<float> times;
    for (float f : mk.times) times.push_back(f * duration);

    RigInfo rig(d);
    const float torsoCx = rig.start(roles.torso).x;
    // How a +1 degree local rotation moves a bone: its tip's world motion, and whether the bone turns counter-clockwise.
    auto response = [&](int b, Vec2& dTip, float& hand) {
        Skeleton s(d);
        s.setToSetupPose();
        for (auto& c : s.ik) c.mix = 0;
        s.updateWorldTransform(Physics::None);
        Vec2 a0 = rig.start(b), t0 = rig.tip(s, b);
        s.bones[b].rotation += 1;
        s.updateWorldTransform(Physics::None);
        Vec2 t1 = rig.tip(s, b);
        dTip = t1 - t0;
        Vec2 r0 = t0 - a0;
        hand = (r0.x * dTip.y - r0.y * dTip.x) >= 0 ? 1.0f : -1.0f;
    };
    // The local rotation sign that swings a bone "forward" (see Pose).
    auto forward = [&](int b, bool body) {
        Vec2 dt;
        float hand;
        response(b, dt, hand);
        const float len = std::max(dt.len(), 1e-6f);
        if (F != 0) return std::fabs(dt.x) >= 0.3f * len ? (dt.x > 0 ? F : -F) : hand * F;
        if (body) return dt.x >= 0 ? 1.0f : -1.0f;                   // front view: the body tilts
        if (std::fabs(dt.y) >= 0.3f * len) return dt.y > 0 ? 1.0f : -1.0f; // front view: limbs lift
        const float out = rig.tip(rig.sk, b).x - torsoCx;            // or swing outward
        return dt.x * out >= 0 ? 1.0f : -1.0f;
    };
    auto handOf = [&](int b) { Vec2 dt; float h; response(b, dt, h); return h; };

    // Rotation samples per bone.
    std::vector<std::vector<float>> rot(d.bones.size());
    auto addRot = [&](int b, int k, float deg) {
        if (b < 0) return;
        if (rot[b].empty()) rot[b].assign(n, 0);
        rot[b][k] += deg;
    };
    const float sTorso = forward(roles.torso, true);
    const float sHead = roles.head >= 0 ? forward(roles.head, true) : 0;
    std::vector<float> sNeck;
    for (int b : roles.neck) sNeck.push_back(forward(b, true));
    struct LimbSigns { std::vector<float> s; float comp = 0; };
    auto limbSigns = [&](const std::vector<int>& chain) {
        LimbSigns l;
        for (int b : chain) l.s.push_back(forward(b, false));
        // A chain hanging from the bone that leans keeps its world angle (legs on a one-bone body stay put).
        if (d.bones[chain[0]].parent == roles.torso) l.comp = -handOf(roles.torso) * handOf(chain[0]);
        return l;
    };
    std::vector<LimbSigns> legS, armS;
    for (auto& c : roles.legs) legS.push_back(limbSigns(c));
    for (auto& c : roles.arms) armS.push_back(limbSigns(c));
    const bool legsOnTorso = roles.hips == roles.torso;

    // Seen from the side, a character often stands with its legs and arms apart. A walk or run swings each pair around
    // its shared middle instead, or one step would be far longer than the other.
    const bool cycle = F != 0 && (id == "walk" || id == "run");
    auto centrePair = [&](const std::vector<std::vector<int>>& chains, float* lift) {
        std::vector<float> turn(chains.size(), 0.0f);
        if (!cycle || chains.size() != 2) return turn;
        float angle[2], length[2];
        for (int i = 0; i < 2; i++) {
            const Vec2 v = rig.tip(rig.sk, chains[i][std::min<size_t>(1, chains[i].size() - 1)]) - rig.start(chains[i][0]);
            angle[i] = std::atan2(v.y, v.x);
            length[i] = v.len();
        }
        const float half = std::remainder(angle[1] - angle[0], 6.2831853f) / 2;
        for (int i = 0; i < 2; i++) {
            const float by = i == 0 ? half : -half;
            turn[i] = handOf(chains[i][0]) * by * 57.2957795f;
            if (lift) *lift += length[i] * (std::sin(angle[i]) - std::sin(angle[i] + by)) / 2; // straighter legs reach lower
        }
        return turn;
    };
    float stanceLift = 0;
    const std::vector<float> legCentre = centrePair(roles.legs, &stanceLift), armCentre = centrePair(roles.arms, nullptr);

    for (int k = 0; k < n; k++) {
        const Pose& p = mk.poses[k];
        const float torsoLocal = sTorso * p.torso * S;
        addRot(roles.torso, k, torsoLocal);
        if (roles.head >= 0) {
            const float neckShare = roles.neck.empty() ? 0 : 0.35f;
            for (size_t i = 0; i < roles.neck.size(); i++) addRot(roles.neck[i], k, sNeck[i] * p.head * S * neckShare);
            addRot(roles.head, k, sHead * p.head * S * (1 - neckShare * (roles.neck.empty() ? 0 : 1)));
        }
        for (size_t i = 0; i < roles.legs.size(); i++) {
            const auto& c = roles.legs[i];
            const auto& sg = legS[i];
            const int side = (int)(i % 2);
            float up = sg.s[0] * p.legUp[side] * S + legCentre[i];
            if (legsOnTorso || d.bones[c[0]].parent == roles.torso) up += sg.comp * torsoLocal;
            addRot(c[0], k, up);
            if (c.size() > 1) addRot(c[1], k, -sg.s[1] * p.knee[side] * S);
            if (c.size() > 2) addRot(c[2], k, sg.s[2] * p.foot[side] * S);
        }
        for (size_t i = 0; i < roles.arms.size(); i++) {
            const auto& c = roles.arms[i];
            const auto& sg = armS[i];
            const int side = (int)(i % 2);
            addRot(c[0], k, sg.s[0] * p.armUp[side] * S + armCentre[i]);
            if (c.size() > 1) addRot(c[1], k, sg.s[1] * p.elbow[side] * S);
        }
    }
    // Capes, hair and tails: lifted back by the drag, rippling with a delay that grows down the chain.
    if (o.followThrough) {
        for (const auto& c : roles.flowing) {
            for (size_t j = 0; j < c.size(); j++) {
                const float s = forward(c[j], false);
                const float w = 0.6f + 0.4f * (float)j / std::max<size_t>(1, c.size() - 1);
                for (int k = 0; k < n; k++) {
                    const Pose& p = mk.poses[k];
                    // The drag a little later down the chain: the previous key's drag for deeper bones.
                    const int lagK = info->loop ? ((k - (int)j) % n + n) % n : std::max(0, k - (int)j);
                    const float drag = mk.poses[lagK].flowDrag;
                    const float wave = p.flowWave * std::sin(6.2831853f * (mk.times[k] - 0.12f * (float)j));
                    addRot(c[j], k, -s * (drag * w + wave) * S);
                }
            }
        }
    }

    out = Animation();
    out.name = info->name;
    for (int b = 0; b < (int)d.bones.size(); b++) {
        if (rot[b].empty() || allZero(rot[b])) continue;
        bakeKeys(out.get(TimelineType::Rotate, b), times, {rot[b]}, info->loop, duration);
    }
    // The hips move in world space (up and forward), converted to the hips bone's parent space.
    {
        std::vector<float> hx(n), hy(n);
        for (int k = 0; k < n; k++) {
            const Pose& p = mk.poses[k];
            Vec2 w{(F != 0 ? F : 1) * p.hipsX * roles.legLength * S, p.hipsY * roles.legLength * S + stanceLift};
            const Bone& hb = rig.sk.bones[roles.hips];
            Vec2 base = {hb.worldX, hb.worldY};
            Vec2 a = hb.worldToParent(rig.sk, base), b = hb.worldToParent(rig.sk, base + w);
            hx[k] = b.x - a.x;
            hy[k] = b.y - a.y;
        }
        if (!allZero(hx) || !allZero(hy)) bakeKeys(out.get(TimelineType::Translate, roles.hips), times, {hx, hy}, info->loop, duration);
    }

    // IK targets go where the generated pose puts the end of the limb.
    auto keyIkTargets = [&](const std::vector<std::vector<int>>& chains, const std::vector<int>& iks) {
        for (size_t i = 0; i < chains.size() && i < iks.size(); i++) {
            const int c = iks[i];
            if (c < 0) continue;
            const IkConstraintData& ik = d.ik[c];
            const int target = ik.target, end = ik.bones.back();
            if (target < 0 || std::find(chains[i].begin(), chains[i].end(), end) == chains[i].end()) continue;
            auto place = [&](float t, Vec2& local) {
                Skeleton s(d);
                s.setToSetupPose();
                for (auto& k : s.ik) k.mix = 0;
                s.updateWorldTransform(Physics::None);
                const Vec2 setupOffset = Vec2{s.bones[target].worldX, s.bones[target].worldY} - rig.tip(s, end);
                applyAnimation(out, s, t, t, info->loop, nullptr, 1, MixBlend::Setup);
                s.updateWorldTransform(Physics::None);
                Vec2 want = rig.tip(s, end) + setupOffset;
                Vec2 p = s.bones[target].worldToParent(s, want);
                local = {p.x - d.bones[target].x, p.y - d.bones[target].y};
            };
            std::vector<float> tx(n), ty(n);
            for (int k = 0; k < n; k++) {
                Vec2 l;
                place(times[k], l);
                tx[k] = l.x;
                ty[k] = l.y;
            }
            if (!allZero(tx) || !allZero(ty)) bakeKeys(out.get(TimelineType::Translate, target), times, {tx, ty}, info->loop, duration);
        }
    };
    keyIkTargets(roles.legs, roles.legIk);
    keyIkTargets(roles.arms, roles.armIk);
    if (out.timelines.empty()) { error = "This rig has nothing the motion could move"; return false; }
    return true;
}

} // namespace osteon
