#include "RigTemplates.h"
#include <algorithm>
#include <cmath>

namespace osteon {

namespace {

struct Builder {
    RigTemplate t;
    int add(const std::string& name, int parent, Vec2 a, Vec2 b) {
        t.bones.push_back({name, parent, a, b});
        return (int)t.bones.size() - 1;
    }
    // A left / right pair: the right one mirrored across x = 0 (front view) or shifted (side view).
    int pairFrom(int left, int parentRight, float dx) {
        const RigTemplateBone& l = t.bones[left];
        std::string n = l.name;
        n[n.size() - 1] = 'r';
        Vec2 a = l.start, b = l.end;
        if (dx == 0) { a.x = -a.x; b.x = -b.x; } else { a.x += dx; b.x += dx; }
        return add(n, parentRight, a, b);
    }
};

RigTemplate biped() {
    Builder b;
    b.t.name = "Biped";
    b.t.description = "A person or humanoid seen from the front: hips, spine, chest, neck, head, two arms and two legs.";
    const int hips = b.add("hips", -1, {0, 0.50f}, {0, 0.56f});
    const int spine = b.add("spine", hips, {0, 0.56f}, {0, 0.68f});
    const int chest = b.add("chest", spine, {0, 0.68f}, {0, 0.80f});
    const int neck = b.add("neck", chest, {0, 0.80f}, {0, 0.86f});
    b.add("head", neck, {0, 0.86f}, {0, 1.0f});
    const int ual = b.add("upper_arm_l", chest, {-0.10f, 0.79f}, {-0.13f, 0.64f});
    const int fal = b.add("forearm_l", ual, {-0.13f, 0.64f}, {-0.15f, 0.50f});
    const int hl = b.add("hand_l", fal, {-0.15f, 0.50f}, {-0.155f, 0.43f});
    const int uar = b.pairFrom(ual, chest, 0);
    const int far = b.pairFrom(fal, uar, 0);
    b.pairFrom(hl, far, 0);
    const int tl = b.add("thigh_l", hips, {-0.06f, 0.50f}, {-0.065f, 0.27f});
    const int sl = b.add("shin_l", tl, {-0.065f, 0.27f}, {-0.07f, 0.05f});
    const int fl = b.add("foot_l", sl, {-0.07f, 0.05f}, {-0.08f, 0.0f});
    const int tr = b.pairFrom(tl, hips, 0);
    const int sr = b.pairFrom(sl, tr, 0);
    b.pairFrom(fl, sr, 0);
    b.t.ik = {{"leg_l", tl, sl, false, 1}, {"leg_r", tr, sr, false, -1}, {"arm_l", ual, fal, true, -1}, {"arm_r", uar, far, true, 1}};
    return b.t;
}

RigTemplate quadruped() {
    Builder b;
    b.t.name = "Quadruped";
    b.t.description = "A four-legged animal seen from the side, facing right: pelvis, spine, chest, neck, head, jaw, tail and four legs.";
    const int pelvis = b.add("pelvis", -1, {-0.40f, 0.60f}, {-0.12f, 0.62f});
    const int spine = b.add("spine", pelvis, {-0.12f, 0.62f}, {0.18f, 0.64f});
    const int chest = b.add("chest", spine, {0.18f, 0.64f}, {0.40f, 0.66f});
    const int neck = b.add("neck", chest, {0.40f, 0.66f}, {0.55f, 0.86f});
    const int head = b.add("head", neck, {0.55f, 0.86f}, {0.78f, 0.80f});
    b.add("jaw", head, {0.60f, 0.80f}, {0.76f, 0.74f});
    const int t1 = b.add("tail1", pelvis, {-0.40f, 0.62f}, {-0.55f, 0.58f});
    const int t2 = b.add("tail2", t1, {-0.55f, 0.58f}, {-0.68f, 0.50f});
    b.add("tail3", t2, {-0.68f, 0.50f}, {-0.78f, 0.40f});
    const int ful = b.add("front_upper_l", chest, {0.34f, 0.60f}, {0.36f, 0.33f});
    const int fll = b.add("front_lower_l", ful, {0.36f, 0.33f}, {0.35f, 0.06f});
    const int fpl = b.add("front_paw_l", fll, {0.35f, 0.06f}, {0.42f, 0.0f});
    const int bul = b.add("back_upper_l", pelvis, {-0.32f, 0.58f}, {-0.26f, 0.33f});
    const int bll = b.add("back_lower_l", bul, {-0.26f, 0.33f}, {-0.34f, 0.06f});
    const int bpl = b.add("back_paw_l", bll, {-0.34f, 0.06f}, {-0.27f, 0.0f});
    // The far legs sit a little behind (to the left of) the near ones.
    const float far = -0.04f;
    const int fur = b.pairFrom(ful, chest, far);
    const int flr = b.pairFrom(fll, fur, far);
    b.pairFrom(fpl, flr, far);
    const int bur = b.pairFrom(bul, pelvis, far);
    const int blr = b.pairFrom(bll, bur, far);
    b.pairFrom(bpl, blr, far);
    b.t.ik = {{"front_leg_l", ful, fll, false, 1}, {"front_leg_r", fur, flr, false, 1},
              {"back_leg_l", bul, bll, false, -1}, {"back_leg_r", bur, blr, false, -1}};
    return b.t;
}

RigTemplate bird() {
    Builder b;
    b.t.name = "Bird";
    b.t.description = "A bird seen from the side, facing right: body, neck, head, beak, tail, two three-part wings and two legs.";
    const int body = b.add("body", -1, {-0.12f, 0.45f}, {0.15f, 0.50f});
    const int neck = b.add("neck", body, {0.15f, 0.50f}, {0.24f, 0.70f});
    const int head = b.add("head", neck, {0.24f, 0.70f}, {0.38f, 0.76f});
    b.add("beak", head, {0.38f, 0.75f}, {0.50f, 0.72f});
    b.add("tail", body, {-0.12f, 0.45f}, {-0.38f, 0.40f});
    const int wul = b.add("wing_upper_l", body, {0.05f, 0.56f}, {-0.08f, 0.76f});
    const int wll = b.add("wing_lower_l", wul, {-0.08f, 0.76f}, {-0.28f, 0.88f});
    const int wtl = b.add("wing_tip_l", wll, {-0.28f, 0.88f}, {-0.46f, 0.94f});
    const int wur = b.pairFrom(wul, body, -0.04f);
    const int wlr = b.pairFrom(wll, wur, -0.04f);
    b.pairFrom(wtl, wlr, -0.04f);
    const int tl = b.add("thigh_l", body, {0.0f, 0.42f}, {0.04f, 0.25f});
    const int sl = b.add("shin_l", tl, {0.04f, 0.25f}, {0.0f, 0.06f});
    const int fl = b.add("foot_l", sl, {0.0f, 0.06f}, {0.09f, 0.0f});
    const int tr = b.pairFrom(tl, body, -0.05f);
    const int sr = b.pairFrom(sl, tr, -0.05f);
    b.pairFrom(fl, sr, -0.05f);
    b.t.ik = {{"leg_l", tl, sl, false, -1}, {"leg_r", tr, sr, false, -1}};
    return b.t;
}

} // namespace

const std::vector<RigTemplate>& rigTemplates() {
    static const std::vector<RigTemplate> list = {biped(), quadruped(), bird()};
    return list;
}

std::vector<RigTemplateBone> placeRigTemplate(const RigTemplate& t, Vec2 base, float height) {
    std::vector<RigTemplateBone> out = t.bones;
    for (auto& b : out) {
        b.start = {base.x + b.start.x * height, base.y + b.start.y * height};
        b.end = {base.x + b.end.x * height, base.y + b.end.y * height};
    }
    return out;
}

uint32_t weightHeatColor(float w, float alpha) {
    w = std::clamp(std::isfinite(w) ? w : 0.0f, 0.0f, 1.0f);
    // Five stops: blue, cyan, green, yellow, red.
    static const float stops[5][3] = {{0.10f, 0.20f, 0.85f}, {0.00f, 0.80f, 0.90f}, {0.15f, 0.85f, 0.20f}, {0.98f, 0.90f, 0.10f}, {0.95f, 0.15f, 0.10f}};
    const float f = w * 4;
    const int i = std::min(3, (int)f);
    const float u = f - i;
    float c[3];
    for (int k = 0; k < 3; k++) c[k] = stops[i][k] + (stops[i + 1][k] - stops[i][k]) * u;
    auto byte = [](float v) { return (uint32_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255); };
    return byte(c[0]) | byte(c[1]) << 8 | byte(c[2]) << 16 | byte(alpha) << 24;
}

std::vector<float> vertexWeightsFor(const Attachment& a, const std::vector<int>& bones, int slotBone) {
    const int n = a.vertexCount();
    std::vector<float> out(std::max(0, n), 0.0f);
    auto wanted = [&](int b) { return std::find(bones.begin(), bones.end(), b) != bones.end(); };
    if (!a.isWeighted()) {
        if (wanted(slotBone)) std::fill(out.begin(), out.end(), 1.0f);
        return out;
    }
    size_t bi = 0, vi = 0;
    for (int k = 0; k < n && bi < a.bones.size(); k++) {
        const int count = a.bones[bi++];
        for (int q = 0; q < count && bi < a.bones.size() && vi + 2 < a.vertices.size(); q++, vi += 3)
            if (wanted(a.bones[bi++])) out[k] += a.vertices[vi + 2];
    }
    for (float& w : out) w = std::clamp(w, 0.0f, 1.0f);
    return out;
}

} // namespace osteon
