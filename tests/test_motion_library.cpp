#include "Test.h"
#include "Animation.h"
#include "MotionLibrary.h"
#include <cmath>

using namespace osteon;

// A side-view character with plain bone names (bone, bone2...) like a hand-made rig: one body bone pointing up, the head
// on top, two two-bone legs and a two-bone arm hanging down, a three-bone cape. The slot names say which part is which,
// and the eye sits on the right half of the head (the character faces right).
static SkeletonData sideCharacter(bool arm = true, bool legIk = false) {
    SkeletonData d;
    auto bone = [&](const char* name, int parent, float x, float y, float rot, float len) {
        BoneData b;
        b.name = name; b.parent = parent; b.x = x; b.y = y; b.rotation = rot; b.length = len;
        d.bones.push_back(b);
        return (int)d.bones.size() - 1;
    };
    auto slot = [&](const char* name, int b, float ax = 0, float ay = 0, float w = 40) {
        SlotData s;
        s.name = name; s.bone = b; s.attachment = name;
        d.slots.push_back(s);
        Attachment a;
        a.type = AttachmentType::Region;
        a.name = a.path = name; a.x = ax; a.y = ay; a.width = w; a.height = w;
        d.defaultSkin().set((int)d.slots.size() - 1, a);
    };
    bone("root", -1, 0, 0, 0, 0);
    int body = bone("bone", 0, 0, 200, 90, 150);
    int head = bone("bone2", body, 150, 0, 0, 100);
    int la = bone("bone3", body, 0, -20, 180, 100), la2 = bone("bone4", la, 100, 0, 0, 100);
    int lb = bone("bone5", body, 0, 20, 180, 100), lb2 = bone("bone6", lb, 100, 0, 0, 100);
    int arm1 = -1;
    if (arm) { arm1 = bone("bone7", body, 130, 0, 180, 70); bone("bone8", arm1, 70, 0, 0, 70); }
    int cape = bone("bone9", body, 140, 0, 150, 80);
    bone("bone11", bone("bone10", cape, 80, 0, 0, 80), 80, 0, 0, 80);
    if (legIk) {
        int t = bone("foot target", 0, 0, 0, 0, 0);
        IkConstraintData ik;
        ik.name = "leg ik"; ik.bones = {la, la2}; ik.target = t; ik.bendDirection = 1;
        d.ik.push_back(ik);
        // The target sits on the setup foot: x 0 (the leg hangs straight), y 200 - 200 = 0, shifted by the hip offset.
        d.bones[t].x = 20; d.bones[t].y = 0;
    }
    slot("cape", cape);
    slot("right leg", la);
    slot("body", body, 75, 0, 60);
    slot("head", head, 50, 0, 100);
    slot("eye", head, 55, -30, 10); // head local y points to world -x: -30 is toward +x
    slot("left leg", lb);
    if (arm) slot("arm", arm1);
    (void)lb2;
    return d;
}

static Vec2 tipOf(const SkeletonData& d, const Skeleton& s, int b) { return s.bones[b].localToWorld({d.bones[b].length, 0}); }

static Skeleton posed(const SkeletonData& d, const Animation& a, float t, bool ik = true) {
    Skeleton s(d);
    s.setToSetupPose();
    if (!ik) for (auto& c : s.ik) c.mix = 0;
    applyAnimation(a, s, t, t, true, nullptr, 1, MixBlend::Setup);
    s.updateWorldTransform(Physics::None);
    return s;
}

TEST(motion_roles_found_from_slot_names_and_shape) {
    SkeletonData d = sideCharacter();
    RigRoles r = detectRigRoles(d);
    CHECK(r.valid());
    CHECK(r.hips == 1 && r.torso == 1);
    CHECK(r.head == 2);
    CHECK(r.legs.size() == 2);
    CHECK(r.arms.size() == 1);
    CHECK(r.flowing.size() == 1);
    if (!r.flowing.empty()) CHECK(r.flowing[0].size() == 3);
    if (r.legs.size() == 2) {
        CHECK(r.legs[0].size() == 2 && r.legs[1].size() == 2);
        CHECK(d.bones[r.legs[0][0]].name == "bone5"); // "left leg" is drawn on top: the front leg
    }
    CHECK(r.facing == Facing::Right);
    CHECK_NEAR(r.legLength, 200, 0.5f);
}

TEST(motion_walk_steps_evenly_when_the_legs_stand_apart) {
    SkeletonData d = sideCharacter();
    const RigRoles before = detectRigRoles(d);
    d.bones[before.legs[0][0]].rotation += 15;
    d.bones[before.legs[1][0]].rotation -= 15;
    const RigRoles r = detectRigRoles(d);
    Animation walk;
    std::string err;
    CHECK(makeMotion(d, r, "walk", {}, walk, err));
    auto gap = [&](float t) {
        const Skeleton s = posed(d, walk, t);
        return (tipOf(d, s, r.legs[0][1]) - tipOf(d, s, r.legs[1][1])).x;
    };
    CHECK(gap(0) > 60);
    CHECK_NEAR(-gap(0.5f) - gap(0), 80, 5); // only the hip joints, 40 apart, make them differ
}

TEST(motion_roles_follow_a_spine_of_several_bones) {
    SkeletonData d;
    auto bone = [&](const char* name, int parent, float x, float y, float rot, float len) {
        BoneData b;
        b.name = name; b.parent = parent; b.x = x; b.y = y; b.rotation = rot; b.length = len;
        d.bones.push_back(b);
        return (int)d.bones.size() - 1;
    };
    bone("root", -1, 0, 0, 0, 0);
    const int hips = bone("hips", 0, 0, 200, 90, 40), torso = bone("torso", hips, 0, 0, 0, 60), chest = bone("chest", torso, 60, 0, 0, 60);
    const int head = bone("head", chest, 70, 0, 0, 80);
    bone("hair", head, 60, 0, 120, 30);
    for (const char* side : {"_back", "_front"}) {
        const int arm = bone((std::string("arm_upper") + side).c_str(), chest, 50, 0, 180, 60);
        bone((std::string("arm_fore") + side).c_str(), arm, 60, 0, 0, 60);
        const int leg = bone((std::string("thigh") + side).c_str(), hips, 0, 0, 180, 90);
        bone((std::string("shin") + side).c_str(), leg, 90, 0, 0, 90);
    }
    const RigRoles r = detectRigRoles(d);
    CHECK(r.hips == hips && r.torso == torso && r.head == head);
    CHECK(r.arms.size() == 2 && r.legs.size() == 2 && r.flowing.size() == 1);
    Animation a;
    std::string err;
    CHECK(makeMotion(d, r, "wave", {}, a, err));
    CHECK(makeMotion(d, r, "walk", {}, a, err));
    for (const auto& arm : r.arms) CHECK(a.find(TimelineType::Rotate, arm[0]) != nullptr);
}

TEST(motion_walk_swings_the_front_leg_forward_then_back_and_loops) {
    SkeletonData d = sideCharacter();
    RigRoles r = detectRigRoles(d);
    Animation walk;
    std::string err;
    CHECK(makeMotion(d, r, "walk", {}, walk, err));
    CHECK(walk.name == "Walk");
    CHECK_NEAR(walk.duration(), 1.0f, 1e-4f);
    Skeleton setup(d);
    setup.updateWorldTransform(Physics::None);
    const int foot = r.legs[0][1];
    const float x0 = tipOf(d, setup, foot).x;
    CHECK(tipOf(d, posed(d, walk, 0), foot).x > x0 + 30);   // forward is +x for a character facing right
    CHECK(tipOf(d, posed(d, walk, 0.5f), foot).x < x0 - 30); // half a cycle later it is behind
    // The other leg does the opposite; the arm swings against the front leg.
    CHECK(tipOf(d, posed(d, walk, 0), r.legs[1][1]).x < x0 - 30);
    // A loop: the last frame is the first.
    Skeleton a = posed(d, walk, 0), b = posed(d, walk, walk.duration());
    for (size_t i = 0; i < a.bones.size(); i++) {
        CHECK_NEAR(a.bones[i].worldX, b.bones[i].worldX, 0.01f);
        CHECK_NEAR(a.bones[i].worldY, b.bones[i].worldY, 0.01f);
    }
    // Facing left mirrors the swing; speed 2 halves the duration.
    MotionOptions o;
    o.facing = Facing::Left;
    o.speed = 2;
    CHECK(makeMotion(d, r, "walk", o, walk, err));
    CHECK_NEAR(walk.duration(), 0.5f, 1e-4f);
    CHECK(tipOf(d, posed(d, walk, 0), foot).x < x0 - 30);
}

TEST(motion_jump_lifts_the_hips_and_the_cape_follows) {
    SkeletonData d = sideCharacter();
    RigRoles r = detectRigRoles(d);
    Animation jump;
    std::string err;
    CHECK(makeMotion(d, r, "jump", {}, jump, err));
    Skeleton setup(d);
    setup.updateWorldTransform(Physics::None);
    const float t = 0.42f * jump.duration();
    CHECK(posed(d, jump, t).bones[r.hips].worldY > setup.bones[r.hips].worldY + 0.4f * r.legLength); // in the air
    CHECK(posed(d, jump, 0.12f * jump.duration()).bones[r.hips].worldY < setup.bones[r.hips].worldY);  // the crouch
    CHECK(jump.find(TimelineType::Rotate, r.flowing[0][2]) != nullptr);
    // Without follow-through the cape is left alone.
    MotionOptions o;
    o.followThrough = false;
    CHECK(makeMotion(d, r, "jump", o, jump, err));
    CHECK(jump.find(TimelineType::Rotate, r.flowing[0][2]) == nullptr);
}

TEST(motion_ik_targets_follow_the_generated_legs) {
    SkeletonData d = sideCharacter(true, true);
    RigRoles r = detectRigRoles(d);
    CHECK(r.legIk.size() == 2);
    int legWithIk = -1;
    for (size_t i = 0; i < r.legIk.size(); i++)
        if (r.legIk[i] >= 0) legWithIk = (int)i;
    CHECK(legWithIk >= 0);
    if (legWithIk < 0) return;
    Animation walk;
    std::string err;
    CHECK(makeMotion(d, r, "walk", {}, walk, err));
    CHECK(walk.find(TimelineType::Translate, d.ik[0].target) != nullptr);
    // With the IK on, the foot lands where the leg rotations alone put it (at the keys).
    const int foot = r.legs[legWithIk].back();
    for (float t : {0.0f, 0.25f, 0.5f}) {
        Vec2 fk = tipOf(d, posed(d, walk, t, false), foot), ik = tipOf(d, posed(d, walk, t, true), foot);
        CHECK_NEAR(ik.x, fk.x, 2);
        CHECK_NEAR(ik.y, fk.y, 2);
    }
}

TEST(motion_reports_what_the_rig_lacks) {
    SkeletonData d = sideCharacter(false);
    RigRoles r = detectRigRoles(d);
    Animation a;
    std::string err;
    CHECK(!makeMotion(d, r, "wave", {}, a, err));
    CHECK(err.find("arm") != std::string::npos);
    CHECK(!makeMotion(d, r, "moonwalk", {}, a, err));
    CHECK(makeMotion(d, r, "idle", {}, a, err)); // idle needs only a body
    SkeletonData empty;
    CHECK(!makeMotion(empty, detectRigRoles(empty), "idle", {}, a, err));
    for (const MotionInfo& m : motionLibrary()) CHECK(m.duration > 0);
}
