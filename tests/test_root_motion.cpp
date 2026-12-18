// Root motion: travel of a bone, taking it out of an animation and putting it back.
#include "Test.h"
#include "Animation.h"
#include "Ease.h"
#include "RootMotion.h"
#include <cmath>

using namespace osteon;

namespace {

// A walk-like row: x moves forward 120 over a second with a surge, y bobs (down at the passing poses).
Timeline walkRow(int bone) {
    Timeline t;
    t.type = TimelineType::Translate;
    t.target = bone;
    const float xs[] = {0, 40, 60, 100, 120}, ys[] = {0, -8, 0, -8, 0};
    for (int i = 0; i < 5; i++) {
        Key k;
        k.time = i * 0.25f;
        k.v[0] = xs[i];
        k.v[1] = ys[i];
        t.keys.push_back(k);
    }
    for (int i = 0; i < 4; i++) applyEase(t, i, builtInEases()[4]); // Bezier curves, so the edits have to keep shapes
    return t;
}

Animation walk(int bone = 1) {
    Animation a;
    a.name = "walk";
    a.timelines.push_back(walkRow(bone));
    Timeline rot; rot.type = TimelineType::Rotate; rot.target = 2;
    Key k0, k1; k1.time = 1; k1.v[0] = 10;
    rot.keys = {k0, k1};
    a.timelines.push_back(rot);
    return a;
}

float value(const Animation& a, TimelineType type, int bone, int vi, float t) {
    for (auto& tl : a.timelines) if (tl.type == type && tl.target == bone) return timelineValue(tl, vi, t);
    return 0;
}

} // namespace

TEST(root_motion_travel_distance_speed) {
    Animation a = walk();
    float x, y;
    rootMotionTravel(a, 1, 0.5f, {true, true}, x, y);
    CHECK_NEAR(x, 60, 1e-3); CHECK_NEAR(y, 0, 1e-3);
    rootMotionTravel(a, 1, 0.25f, {true, false}, x, y);
    CHECK_NEAR(x, 40, 1e-3); CHECK(y == 0);
    rootMotionDistance(a, 1, 1, {true, false}, x, y);
    CHECK_NEAR(x, 120, 1e-3);
    CHECK_NEAR(rootMotionSpeed(a, 1, 1, {true, false}), 120, 1e-3);
    CHECK_NEAR(rootMotionSpeed(a, 1, 2, {true, false}), 60, 1e-3); // played over two seconds (it holds the end)
    CHECK(rootMotionSpeed(a, 3, 1, {true, true}) == 0); // a bone without keys does not move
    // Three and a half loops: three distances plus the travel half way.
    rootMotionPosition(a, 1, 3.5f, 1, {true, false}, RootMotionMode::All, x, y);
    CHECK_NEAR(x, 3 * 120 + 60, 1e-2);
    rootMotionPosition(a, 1, 3.25f, 1, {true, false}, RootMotionMode::Linear, x, y);
    CHECK_NEAR(x, 3.25f * 120, 1e-2);
}

TEST(root_motion_default_bone) {
    SkeletonData d;
    BoneData root; root.name = "root"; d.bones.push_back(root);
    BoneData ik; ik.name = "ik_target"; ik.parent = 0; d.bones.push_back(ik);
    BoneData hips; hips.name = "hips"; hips.parent = 0; d.bones.push_back(hips);
    Animation a = walk(2);
    // ik_target has keys that hold still: not a mover.
    Timeline still; still.type = TimelineType::Translate; still.target = 1;
    Key k0, k1; k0.v[0] = 5; k1.time = 1; k1.v[0] = 5;
    still.keys = {k0, k1};
    a.timelines.push_back(still);
    CHECK(defaultRootMotionBone(d, a) == 2);
    CHECK(hasTranslateKeys(a, 1) && hasTranslateKeys(a, 2) && !hasTranslateKeys(a, 0));
    Animation onlyRoot = walk(0);
    CHECK(defaultRootMotionBone(d, onlyRoot) == 0);
    CHECK(defaultRootMotionBone(d, Animation()) == -1);
}

TEST(root_motion_linear_keeps_the_bob) {
    const Animation a = walk();
    RootMotionCurve m;
    Animation in = extractRootMotion(a, 1, 1, {true, false}, RootMotionMode::Linear, m);
    CHECK(!m.x.keys.empty() && m.y.keys.empty());
    float x, y;
    rootMotionDistance(in, 1, 1, {true, true}, x, y);
    CHECK_NEAR(x, 0, 1e-3); CHECK_NEAR(y, 0, 1e-3);
    for (float t = 0; t <= 1.0001f; t += 0.05f) {
        // What is left is the motion minus the steady travel (the surge stays), and y is untouched.
        CHECK_NEAR(value(in, TimelineType::Translate, 1, 0, t), value(a, TimelineType::Translate, 1, 0, t) - 120 * t, 2e-2);
        CHECK_NEAR(value(in, TimelineType::Translate, 1, 1, t), value(a, TimelineType::Translate, 1, 1, t), 1e-4);
        CHECK_NEAR(value(in, TimelineType::Rotate, 2, 0, t), value(a, TimelineType::Rotate, 2, 0, t), 1e-6);
        m.sample(t, x, y);
        CHECK_NEAR(x, 120 * t, 1e-3);
    }
    // Baking it back gives the original motion.
    Animation back = bakeRootMotion(in, m);
    for (float t = 0; t <= 1.0001f; t += 0.05f)
        CHECK_NEAR(value(back, TimelineType::Translate, 1, 0, t), value(a, TimelineType::Translate, 1, 0, t), 2e-2);
}

TEST(root_motion_all_holds_still_and_bakes_back_exactly) {
    const Animation a = walk();
    RootMotionCurve m;
    Animation in = extractRootMotion(a, 1, 1, {true, true}, RootMotionMode::All, m);
    CHECK(!m.x.keys.empty() && !m.y.keys.empty());
    for (float t = 0; t <= 1.0001f; t += 0.05f) {
        CHECK_NEAR(value(in, TimelineType::Translate, 1, 0, t), 0, 1e-5);
        CHECK_NEAR(value(in, TimelineType::Translate, 1, 1, t), 0, 1e-5);
        float x, y, tx, ty;
        m.sample(t, x, y);
        rootMotionTravel(a, 1, t, {true, true}, tx, ty);
        CHECK_NEAR(x, tx, 1e-4); CHECK_NEAR(y, ty, 1e-4);
    }
    Animation back = bakeRootMotion(in, m);
    for (float t = 0; t <= 1.0001f; t += 0.03f) {
        CHECK_NEAR(value(back, TimelineType::Translate, 1, 0, t), value(a, TimelineType::Translate, 1, 0, t), 1e-3);
        CHECK_NEAR(value(back, TimelineType::Translate, 1, 1, t), value(a, TimelineType::Translate, 1, 1, t), 1e-3);
    }
    float px, py;
    m.position(2.5f, px, py);
    CHECK_NEAR(px, 2 * 120 + 60, 1e-2);
}

TEST(root_motion_separate_rows_and_late_keys) {
    // translatex starting late, ending early: the travel holds before and after its keys.
    Animation a;
    Timeline tx; tx.type = TimelineType::TranslateX; tx.target = 1;
    Key k0, k1; k0.time = 0.2f; k0.v[0] = 10; k1.time = 0.8f; k1.v[0] = 70;
    tx.keys = {k0, k1};
    a.timelines.push_back(tx);
    Timeline other; other.type = TimelineType::Rotate; other.target = 0;
    Key r0, r1; r1.time = 1;
    other.keys = {r0, r1};
    a.timelines.push_back(other);
    float x, y;
    rootMotionDistance(a, 1, 1, {true, true}, x, y);
    CHECK_NEAR(x, 60, 1e-4); CHECK(y == 0);
    RootMotionCurve m;
    Animation in = extractRootMotion(a, 1, 1, {true, true}, RootMotionMode::Linear, m);
    CHECK(m.y.keys.empty()); // nothing on y to take out
    for (float t = 0; t <= 1.0001f; t += 0.1f)
        CHECK_NEAR(value(in, TimelineType::TranslateX, 1, 0, t), value(a, TimelineType::TranslateX, 1, 0, t) - 60 * t, 1e-3);
    Animation back = bakeRootMotion(in, m);
    for (float t = 0; t <= 1.0001f; t += 0.1f)
        CHECK_NEAR(value(back, TimelineType::TranslateX, 1, 0, t), value(a, TimelineType::TranslateX, 1, 0, t), 1e-3);
    // Nothing to do: no bone, no duration, no axis.
    CHECK(extractRootMotion(a, -1, 1, {}, RootMotionMode::Linear, m).timelines.size() == 2 && m.empty());
    extractRootMotion(a, 1, 1, {false, false}, RootMotionMode::All, m);
    CHECK(m.empty());
    // Baking onto a bone with no keys left adds a row.
    RootMotionCurve fresh = m;
    fresh.bone = 3;
    fresh.x.type = TimelineType::TranslateX;
    Key f0, f1; f1.time = 1; f1.v[0] = 50;
    fresh.x.keys = {f0, f1};
    Animation added = bakeRootMotion(a, fresh);
    CHECK(added.timelines.size() == 3);
    CHECK_NEAR(value(added, TimelineType::TranslateX, 3, 0, 0.5f), 25, 1e-4);
}
