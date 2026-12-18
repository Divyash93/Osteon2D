// Mirror: names paired by side, swapped and flipped animations, the mirror of a pose.
#include "Test.h"
#include "Animation.h"
#include "Mirror.h"
#include "Skeleton.h"
#include <cmath>

using namespace osteon;

TEST(mirror_names) {
    CHECK(mirrorName("arm_l") == "arm_r" && mirrorName("arm_R") == "arm_L" && mirrorName("hand.L") == "hand.R");
    CHECK(mirrorName("l_leg") == "r_leg" && mirrorName("R-leg") == "L-leg" && mirrorName("hand_l_open") == "hand_r_open");
    CHECK(mirrorName("left arm") == "right arm" && mirrorName("upperArmRight") == "upperArmLeft" && mirrorName("LEFT_FOOT") == "RIGHT_FOOT");
    CHECK(mirrorName("thigh_front") == "thigh_back" && mirrorName("ik_foot_back") == "ik_foot_front");
    CHECK(mirrorName("backpack").empty() && mirrorName("torso").empty() && mirrorName("hips").empty() && mirrorName("al").empty());
}

namespace {
// root -> hips (pointing up) -> arm_l (pointing left), arm_r (pointing right): a symmetric front-view rig.
SkeletonData frontRig() {
    SkeletonData d;
    auto bone = [&](const char* n, int parent, float x, float y, float rot) {
        BoneData b; b.name = n; b.parent = parent; b.x = x; b.y = y; b.rotation = rot; b.length = 50;
        d.bones.push_back(b);
    };
    bone("root", -1, 0, 0, 0);
    bone("hips", 0, 0, 100, 90);
    bone("arm_l", 1, 50, 20, 90);   // world 180: points left, starts at (-20, 150)
    bone("arm_r", 1, 50, -20, -90); // world 0: points right, starts at (20, 150)
    SlotData s; s.name = "hand_l"; s.bone = 2; d.slots.push_back(s);
    s.name = "hand_r"; s.bone = 3; d.slots.push_back(s);
    return d;
}
Timeline rotateKeys(int bone, float a, float b) {
    Timeline t; t.type = TimelineType::Rotate; t.target = bone;
    Key k0; k0.time = 0; k0.v[0] = a; Key k1; k1.time = 1; k1.v[0] = b;
    t.keys = {k0, k1};
    return t;
}
// World position of a bone's tip after posing the animation at time t.
Vec2 tip(const SkeletonData& d, const Animation& a, int bone, float t) {
    Skeleton sk(d);
    sk.setToSetupPose();
    applyAnimation(a, sk, t, t, false, nullptr, 1, MixBlend::Setup);
    sk.updateWorldTransform(Physics::None);
    return sk.bones[bone].localToWorld({50, 0});
}
} // namespace

TEST(mirror_map_finds_pairs) {
    SkeletonData d = frontRig();
    MirrorMap m = mirrorMap(d);
    CHECK(m.pairs == 1 && m.bones[2] == 3 && m.bones[3] == 2 && m.bones[1] == 1);
    CHECK(m.slots[0] == 1 && m.slots[1] == 0);
}

TEST(mirror_swap_moves_keys_to_the_partner) {
    SkeletonData d = frontRig();
    Animation a;
    a.timelines.push_back(rotateKeys(2, 0, 30));
    Timeline att; att.type = TimelineType::Attachment; att.target = 0;
    Key k; k.time = 0; k.str = "hand_l_open"; att.keys.push_back(k);
    a.timelines.push_back(att);
    MirrorOptions o; // swap only
    CHECK(mirrorAnimation(d, a, o) == 2);
    CHECK(a.timelines[0].target == 3 && a.timelines[0].keys[1].v[0] == 30);
    CHECK(a.timelines[1].target == 1 && a.timelines[1].keys[0].str == "hand_r_open");
}

TEST(mirror_flip_is_the_mirror_image_in_the_world) {
    SkeletonData d = frontRig();
    Animation a;
    a.timelines.push_back(rotateKeys(3, 0, 40)); // the right arm swings up
    Timeline move; move.type = TimelineType::Translate; move.target = 1;   // the hips move right and up (local x is up)
    Key k0; k0.time = 0; Key k1; k1.time = 1; k1.v[0] = 10; k1.v[1] = -15;  // local (10, -15) = world (15, 10)
    move.keys = {k0, k1};
    a.timelines.push_back(move);
    Animation m = a;
    MirrorOptions o; o.flip = true;
    mirrorAnimation(d, m, o);
    for (float t : {0.0f, 0.5f, 1.0f}) {
        const Vec2 r = tip(d, a, 3, t), l = tip(d, m, 2, t); // the mirrored left arm's tip mirrors the right one's
        CHECK_NEAR(l.x, -r.x, 1e-3);
        CHECK_NEAR(l.y, r.y, 1e-3);
        const Vec2 h = tip(d, a, 1, t), hm = tip(d, m, 1, t); // the hips mirror themselves
        CHECK_NEAR(hm.x, -h.x, 1e-3);
        CHECK_NEAR(hm.y, h.y, 1e-3);
    }
}

TEST(mirror_pose_keys_the_opposite_pose_at_one_frame) {
    SkeletonData d = frontRig();
    Animation a;
    a.timelines.push_back(rotateKeys(2, 10, 10));
    a.timelines.push_back(rotateKeys(3, -25, -25));
    MirrorOptions o; // swap
    CHECK(mirrorPose(d, a, 0.5f, o) == 2);
    CHECK_NEAR(timelineValue(*a.find(TimelineType::Rotate, 2), 0, 0.5f), -25, 1e-4);
    CHECK_NEAR(timelineValue(*a.find(TimelineType::Rotate, 3), 0, 0.5f), 10, 1e-4);
    // Only the bones asked for.
    Animation b;
    b.timelines.push_back(rotateKeys(2, 10, 10));
    CHECK(mirrorPose(d, b, 0, o, [](int bone) { return bone == 3; }) == 1);
    CHECK_NEAR(timelineValue(*b.find(TimelineType::Rotate, 3), 0, 0), 10, 1e-4);
    CHECK_NEAR(timelineValue(*b.find(TimelineType::Rotate, 2), 0, 0), 10, 1e-4);
}
