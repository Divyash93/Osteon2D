// Ragdoll settings: reading and writing them, and making them from a rig (Ragdoll.h).
#include "MotionLibrary.h"
#include "Ragdoll.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace osteon {

namespace {

constexpr size_t kMaxBodies = 128;

float wrapDegrees(float a) { return a - 360 * std::floor((a + 180) / 360); }

// The points drawn on every bone in the setup pose, in the bone's own space. A vertex moved by several bones counts for
// the one that moves it most.
std::vector<std::vector<Vec2>> drawnPoints(const SkeletonData& d) {
    std::vector<std::vector<Vec2>> out(d.bones.size());
    for (int si = 0; si < (int)d.slots.size(); si++) {
        const SlotData& slot = d.slots[si];
        if (slot.attachment.empty() || slot.bone < 0 || slot.bone >= (int)d.bones.size()) continue;
        const Attachment* a = nullptr;
        for (const Skin& skin : d.skins) if ((a = skin.get(si, slot.attachment))) break;
        if (!a) continue;
        if (a->type == AttachmentType::Region) {
            float c[8];
            a->regionCorners(c);
            for (int i = 0; i < 8; i += 2) out[slot.bone].push_back({c[i], c[i + 1]});
        } else if (a->type == AttachmentType::Mesh && !a->isWeighted()) {
            for (size_t i = 0; i + 1 < a->vertices.size(); i += 2) out[slot.bone].push_back({a->vertices[i], a->vertices[i + 1]});
        } else if (a->type == AttachmentType::Mesh) {
            for (size_t i = 0, v = 0; i < a->bones.size();) {
                const int n = a->bones[i++];
                int best = -1;
                float most = 0;
                Vec2 at;
                for (int k = 0; k < n && i < a->bones.size() && v + 2 < a->vertices.size(); k++, i++, v += 3)
                    if (a->vertices[v + 2] > most) { most = a->vertices[v + 2]; best = a->bones[i]; at = {a->vertices[v], a->vertices[v + 1]}; }
                if (best >= 0 && best < (int)out.size()) out[best].push_back(at);
            }
        }
    }
    return out;
}

struct Extent { float lo = 0, hi = 0; float size() const { return hi - lo; } float middle() const { return (lo + hi) / 2; } };

Extent extent(const std::vector<Vec2>& pts, bool y) { // without the outermost tenth on both sides: loose strands do not count
    std::vector<float> v;
    for (const Vec2& p : pts) v.push_back(y ? p.y : p.x);
    std::sort(v.begin(), v.end());
    const float n = (float)(v.size() - 1);
    return {v[(size_t)std::floor(0.1f * n)], v[(size_t)std::ceil(0.9f * n)]};
}

RagdollBodyData fit(const SkeletonData& d, int bone, const std::vector<Vec2>& pts, bool head, float fallback) {
    RagdollBodyData b;
    b.bone = d.bones[bone].name;
    const float len = d.bones[bone].length;
    if (pts.size() < 3) {
        b.length = len > 0 ? len : fallback;
        b.width = head ? b.length : b.length * 0.3f;
        b.x = len > 0 ? len / 2 : 0;
        if (head) b.shape = RagdollShape::Circle;
        return b;
    }
    const Extent ex = extent(pts, false), ey = extent(pts, true);
    if (head) {
        b.shape = RagdollShape::Circle;
        b.x = ex.middle(); b.y = ey.middle();
        b.width = b.length = std::max(1.0f, (ex.size() + ey.size()) / 2 * 0.9f);
        return b;
    }
    if (len <= 0) {
        b.x = ex.middle(); b.y = ey.middle();
        b.length = std::max(1.0f, ex.size()); b.width = std::max(1.0f, ey.size() * 0.9f);
        return b;
    }
    const float x0 = std::clamp(ex.lo, -0.15f * len, 0.0f), x1 = std::clamp(ex.hi, len, 1.3f * len);
    b.length = x1 - x0;
    b.x = (x0 + x1) / 2;
    b.width = std::clamp(ey.size() * 0.9f, 0.12f * len, std::max(len, 1.0f));
    b.y = std::clamp(ey.middle(), -0.3f * len, 0.3f * len);
    return b;
}

float round2(float v) { return std::round(v * 100) / 100; }

} // namespace

const char* ragdollShapeName(RagdollShape s) { return s == RagdollShape::Box ? "box" : s == RagdollShape::Circle ? "circle" : "capsule"; }

RagdollBodyData ragdollBodyFor(const SkeletonData& d, int bone) {
    float longest = 1;
    for (const BoneData& b : d.bones) longest = std::max(longest, b.length);
    return fit(d, bone, drawnPoints(d)[bone], false, longest / 3);
}

bool autoRagdoll(const SkeletonData& d, RagdollData& out, std::string& error) {
    const int nb = (int)d.bones.size();
    std::set<int> control; // bones that only steer constraints
    for (auto& c : d.ik) control.insert(c.target);
    for (auto& c : d.transforms) control.insert(c.target);
    float longest = 0;
    for (int b = 0; b < nb; b++) if (!control.count(b)) longest = std::max(longest, d.bones[b].length);
    if (longest <= 0) { error = "This rig has no bones with a length. Draw bones along the body first."; return false; }

    Skeleton sk(d);
    sk.updateWorldTransform(Physics::None);
    auto turn = [&](int b) { return sk.bones[b].worldRotationX(); };
    const auto drawn = drawnPoints(d);
    const RigRoles roles = detectRigRoles(d);
    const bool body = roles.valid() && (!roles.legs.empty() || (!roles.arms.empty() && roles.head >= 0));
    float face = roles.facing == Facing::Right ? 1.0f : roles.facing == Facing::Left ? -1.0f : 0.0f;
    if (face == 0) {
        // Feet that all point to one side: seen from the side.
        int right = 0, left = 0;
        for (auto& l : roles.legs) {
            float x = 0;
            for (size_t i = 2; i < l.size(); i++) if (std::fabs(cosDeg(turn(l[i]))) > std::fabs(x)) x = cosDeg(turn(l[i]));
            right += x > 0.35f; left += x < -0.35f;
        }
        if (right && right == (int)roles.legs.size()) face = 1;
        if (left && left == (int)roles.legs.size()) face = -1;
    }

    // Limits are found in the world (degrees to turn from the setup pose, counter-clockwise), and stored in the joint's own
    // direction: a mirrored limb counts the other way round.
    struct Part { bool head = false, limited = true; float lo = -45, hi = 45; };
    std::map<int, Part> parts;
    auto range = [&](int b, float rest, float back, float forward) { // rest: the turn that makes the joint straight
        Part& p = parts[b];
        const float s = face != 0 ? face : 1;
        p.lo = std::min(rest + back * s, rest + forward * s);
        p.hi = std::max(rest + back * s, rest + forward * s);
    };
    if (body) {
        parts[roles.hips].limited = false;
        auto spine = [&](int b) { // a bone of the body, and what lies between it and the hips
            for (; b >= 0 && b != roles.hips; b = d.bones[b].parent)
                if (d.bones[b].length > 0 && !parts.count(b)) range(b, 0, face != 0 ? 25.0f : -30.0f, face != 0 ? -50.0f : 30.0f);
        };
        spine(roles.torso);
        if (roles.head >= 0) {
            spine(roles.head);
            range(roles.head, 0, face != 0 ? 40.0f : -40.0f, face != 0 ? -50.0f : 40.0f);
            parts[roles.head].head = true;
        }
        const float torsoTurn = turn(roles.torso);
        auto limb = [&](const std::vector<int>& chain, bool leg) {
            float most = 0; // of the upper part of the limb: a sword in the hand is not a measure
            for (size_t i = 0; i < chain.size() && i < 3; i++) most = std::max(most, d.bones[chain[i]].length);
            std::vector<int> use;
            for (int b : chain) if (d.bones[b].length > 0.12f * most && (int)use.size() < (leg ? 4 : 3)) use.push_back(b);
            if (use.empty()) return;
            spine(d.bones[use[0]].parent); // a chest that carries the arms
            const float hang = wrapDegrees(torsoTurn + 180 - turn(use[0]));
            if (leg) range(use[0], hang, face != 0 ? -40.0f : -60.0f, face != 0 ? 125.0f : 60.0f);
            else range(use[0], hang, face != 0 ? -50.0f : -170.0f, 170);
            if (use.size() > 1) {
                const float straight = wrapDegrees(turn(use[0]) - turn(use[1]));
                if (face == 0) range(use[1], straight, leg ? -70.0f : -135.0f, leg ? 70.0f : 135.0f);
                else if (leg) range(use[1], straight, -140, 4);
                else range(use[1], straight, -4, 140);
            }
            for (size_t i = 2; i < use.size(); i++) range(use[i], 0, leg ? -35.0f : -50.0f, leg ? 35.0f : 50.0f);
        };
        for (auto& l : roles.legs) limb(l, true);
        // A single bone on the chest is an arm only when there is no better one (else a collar, a sheath).
        bool realArms = false;
        for (auto& a : roles.arms) realArms = realArms || a.size() >= 2;
        for (auto& a : roles.arms) if (a.size() >= 2 || !realArms) limb(a, false);
    } else {
        // No body was recognised: the bigger bones, with room to turn.
        std::vector<int> order;
        for (int b = 0; b < nb; b++) if (d.bones[b].length >= 0.1f * longest && !control.count(b)) order.push_back(b);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return d.bones[a].length > d.bones[b].length; });
        if (order.size() > 24) order.resize(24);
        for (int b : order) { parts[b].lo = -60; parts[b].hi = 60; }
    }

    RagdollData r;
    float low = 1e30f, high = -1e30f, total = 0;
    for (auto& [b, p] : parts) {
        RagdollBodyData bd = fit(d, b, drawn[b], p.head, longest / 3);
        bool top = true;
        for (int q = d.bones[b].parent; q >= 0; q = d.bones[q].parent) top = top && !parts.count(q);
        bd.limited = p.limited && !top;
        float lo = std::min(p.lo, 0.0f), hi = std::max(p.hi, 0.0f); // the setup pose is always possible
        const int q = sk.bones[b].parent;
        if (q >= 0 && sk.bones[q].a * sk.bones[q].d - sk.bones[q].b * sk.bones[q].c < 0) { std::swap(lo, hi); lo = -lo; hi = -hi; }
        bd.minAngle = std::round(std::max(lo, -179.0f)); bd.maxAngle = std::round(std::min(hi, 179.0f));
        const Bone& bone = sk.bones[b];
        const float scale = std::sqrt(std::fabs(bone.a * bone.d - bone.b * bone.c));
        bd.mass = bd.length * bd.width * scale * scale * (p.head ? 0.6f : 1.0f);
        total += bd.mass;
        for (float end : {-0.5f, 0.5f}) {
            const Vec2 w = bone.localToWorld({bd.x + end * bd.length, bd.y});
            low = std::min(low, w.y - bd.width * scale / 2); high = std::max(high, w.y + bd.width * scale / 2);
        }
        r.bodies.push_back(bd);
    }
    for (RagdollBodyData& b : r.bodies) b.mass = b.mass / std::max(total, 1e-6f) * 70; // about 70 for the whole body
    // A light part between heavy ones (small hips) would shake: it weighs at least a third of what hangs from it.
    for (size_t i = r.bodies.size(); i-- > 0;)
        for (int q = d.bones[d.findBone(r.bodies[i].bone)].parent; q >= 0; q = d.bones[q].parent)
            if (const int up = r.find(d.bones[q].name); up >= 0) { r.bodies[up].mass = std::max(r.bodies[up].mass, r.bodies[i].mass / 3); break; }
    for (RagdollBodyData& b : r.bodies) {
        b.mass = std::max(0.5f, std::round(b.mass * 10) / 10);
        for (float* v : {&b.x, &b.y, &b.length, &b.width}) *v = round2(*v);
    }
    // As if the character were 1.75 m tall.
    r.gravity = std::round(std::max(1.0f, 9.81f / 1.75f * (high - low)));
    out = r;
    return true;
}

void scaleRagdoll(RagdollData& r, float s) {
    r.gravity *= s;
    for (RagdollBodyData& b : r.bodies) { b.x *= s; b.y *= s; b.length *= s; b.width *= s; }
}

std::string writeRagdoll(const RagdollData& r, bool pretty) {
    nlohmann::ordered_json j;
    j["osteonRagdoll"] = 1;
    j["gravity"] = r.gravity; j["airDrag"] = r.airDrag; j["jointDamping"] = r.jointDamping; j["substeps"] = r.substeps;
    j["bodies"] = nlohmann::ordered_json::array();
    for (const RagdollBodyData& b : r.bodies)
        j["bodies"].push_back({{"bone", b.bone}, {"shape", ragdollShapeName(b.shape)}, {"x", b.x}, {"y", b.y}, {"rotation", b.rotation}, {"length", b.length},
                               {"width", b.width}, {"mass", b.mass}, {"friction", b.friction}, {"bounce", b.bounce}, {"strength", b.strength},
                               {"limited", b.limited}, {"min", b.minAngle}, {"max", b.maxAngle}});
    return j.dump(pretty ? 2 : -1);
}

bool readRagdoll(const std::string& text, RagdollData& out, std::string& error) {
    using nlohmann::json;
    try {
        const json j = json::parse(text);
        auto bad = [](const std::string& what) { throw std::runtime_error(what); };
        if (!j.is_object() || !j.contains("osteonRagdoll") || !j["osteonRagdoll"].is_number_integer()) bad("Not a ragdoll");
        if (j["osteonRagdoll"].get<int>() > 1) bad("Made by a newer Osteon");
        auto num = [&](const json& o, const char* k, float def, float lo, float hi) {
            if (!o.contains(k)) return def;
            if (!o[k].is_number()) bad(std::string("\"") + k + "\" must be a number");
            const double v = o[k].get<double>();
            if (!std::isfinite(v)) bad(std::string("\"") + k + "\" is not a number");
            return (float)std::clamp(v, (double)lo, (double)hi);
        };
        RagdollData r;
        r.gravity = num(j, "gravity", r.gravity, -1e6f, 1e6f);
        r.airDrag = num(j, "airDrag", r.airDrag, 0, 100);
        r.jointDamping = num(j, "jointDamping", r.jointDamping, 0, 1000);
        r.substeps = (int)num(j, "substeps", (float)r.substeps, 1, 32);
        if (j.contains("bodies") && !j["bodies"].is_array()) bad("\"bodies\" must be a list");
        for (const json& jb : j.contains("bodies") ? j["bodies"] : json::array()) {
            if (!jb.is_object() || !jb.contains("bone") || !jb["bone"].is_string() || jb["bone"].get<std::string>().empty()) bad("A body part has no bone");
            RagdollBodyData b;
            b.bone = jb["bone"].get<std::string>();
            if (r.find(b.bone) >= 0) bad("Two body parts on the bone \"" + b.bone + "\"");
            const std::string shape = jb.contains("shape") && jb["shape"].is_string() ? jb["shape"].get<std::string>() : "capsule";
            b.shape = shape == "box" ? RagdollShape::Box : shape == "circle" ? RagdollShape::Circle : RagdollShape::Capsule;
            b.x = num(jb, "x", 0, -1e6f, 1e6f); b.y = num(jb, "y", 0, -1e6f, 1e6f);
            b.rotation = num(jb, "rotation", 0, -3600, 3600);
            b.length = num(jb, "length", b.length, 0.001f, 1e6f); b.width = num(jb, "width", b.width, 0.001f, 1e6f);
            b.mass = num(jb, "mass", 1, 0.001f, 1e6f);
            b.friction = num(jb, "friction", b.friction, 0, 10); b.bounce = num(jb, "bounce", b.bounce, 0, 1); b.strength = num(jb, "strength", 0, 0, 1);
            if (jb.contains("limited") && jb["limited"].is_boolean()) b.limited = jb["limited"];
            b.minAngle = num(jb, "min", b.minAngle, -360, 360); b.maxAngle = num(jb, "max", b.maxAngle, -360, 360);
            if (b.minAngle > b.maxAngle) std::swap(b.minAngle, b.maxAngle);
            r.bodies.push_back(b);
            if (r.bodies.size() > kMaxBodies) bad("Too many body parts");
        }
        out = std::move(r);
        return true;
    } catch (const std::exception& e) { error = e.what(); return false; }
}

} // namespace osteon
