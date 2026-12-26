// Ragdoll: settings, the automatic setup, and how the simulation behaves.
#include "Test.h"
#include "Animation.h"
#include "Ragdoll.h"
#include "SkeletonJson.h"
#include <cmath>
#include <fstream>
#include <sstream>

using namespace osteon;

namespace {

SkeletonData load(const char* rel) {
    std::ifstream f(test::repoPath(rel), std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    SkeletonData d;
    readSkeletonJson(ss.str(), d);
    return d;
}

// Where a joint is: how far a part's bone is from where its parent carries it.
double worstGap(const Ragdoll& rag, const Skeleton& sk, const RagdollData& def) {
    double worst = 0;
    for (int i = 0; i < rag.bodyCount(); i++) {
        float x, y, deg;
        rag.bodyTransform(i, x, y, deg);
        const RagdollBodyData& b = def.bodies[def.find(sk.data->bones[rag.bodyBone(i)].name)];
        const Vec2 shown = sk.bones[rag.bodyBone(i)].localToWorld({b.x, b.y});
        worst = std::max(worst, (double)std::hypot(shown.x - x, shown.y - y));
    }
    return worst;
}

float lowest(const Ragdoll& rag) {
    float low = 1e9f;
    for (int i = 0; i < rag.bodyCount(); i++) { float x, y, a; rag.bodyTransform(i, x, y, a); low = std::min(low, y); }
    return low;
}

struct Show { // the showcase character with an automatic ragdoll
    SkeletonData d = load("samples/showcase/showcase.json");
    RagdollData def;
    Skeleton sk{d};
    Ragdoll rag;
    Show() {
        std::string err;
        CHECK(autoRagdoll(d, def, err));
        rag.configure(d, def);
        rag.colliders.push_back({});
        sk.updateWorldTransform();
    }
    void run(int frames, float dt = 1.0f / 60) { for (int i = 0; i < frames; i++) { sk.setToSetupPose(); rag.update(sk, dt); sk.updateWorldTransform(Physics::Update); } }
};

} // namespace

TEST(ragdoll_auto_finds_the_body) {
    Show s;
    CHECK(s.def.bodies.size() == 16);
    CHECK(s.def.find("hair_top") < 0 && s.def.find("root") < 0 && s.def.find("ik_foot_front") < 0);
    CHECK(s.def.find("chest") >= 0 && s.def.find("hand_front") >= 0 && s.def.find("foot_back") >= 0);
    CHECK(!s.def.bodies[s.def.find("hips")].limited);
    CHECK(s.def.bodies[s.def.find("head")].shape == RagdollShape::Circle);
    const RagdollBodyData& knee = s.def.bodies[s.def.find("shin_front")];
    const RagdollBodyData& elbow = s.def.bodies[s.def.find("arm_fore_front")];
    CHECK(knee.limited && std::fabs(knee.minAngle) > std::fabs(knee.maxAngle));  // knees bend one way
    CHECK(elbow.limited && std::fabs(elbow.maxAngle) > std::fabs(elbow.minAngle)); // elbows the other
    for (auto& b : s.def.bodies) CHECK(b.length > 0 && b.width > 0 && b.mass > 0 && b.minAngle <= 0 && b.maxAngle >= 0);
}

TEST(ragdoll_json_round_trip) {
    Show s;
    s.def.bodies[1].shape = RagdollShape::Box;
    s.def.bodies[1].strength = 0.25f;
    RagdollData r;
    std::string err;
    CHECK(readRagdoll(writeRagdoll(s.def), r, err));
    CHECK(r == s.def);
    CHECK(!readRagdoll("{\"osteonRagdoll\":2}", r, err));
    CHECK(!readRagdoll("[]", r, err) && !readRagdoll("{", r, err));
    CHECK(!readRagdoll("{\"osteonRagdoll\":1,\"bodies\":[{\"bone\":\"a\"},{\"bone\":\"a\"}]}", r, err));
    CHECK(!readRagdoll("{\"osteonRagdoll\":1,\"bodies\":[{\"bone\":\"a\",\"mass\":\"x\"}]}", r, err));
    CHECK(r == s.def); // refused data changes nothing
}

TEST(ragdoll_falls_and_rests) {
    Show s;
    s.rag.start(s.sk);
    CHECK(s.rag.full());
    float hx, hy, a;
    const int hips = s.rag.bodyFor("hips");
    s.rag.bodyTransform(hips, hx, hy, a);
    double gap = 0;
    int slept = -1;
    for (int f = 0; f < 600; f++) {
        s.run(1);
        gap = std::max(gap, worstGap(s.rag, s.sk, s.def));
        CHECK(lowest(s.rag) > -2);
        if (s.rag.resting() && slept < 0) slept = f;
    }
    float x, y;
    s.rag.bodyTransform(hips, x, y, a);
    CHECK(y < hy * 0.45f);        // lies on the ground
    CHECK(slept > 40 && slept < 500);
    CHECK(gap < 25);              // of 990 units of height, at the moment it hits the ground: the joints hold
    for (const Bone& b : s.sk.bones) CHECK(std::isfinite(b.a) && std::isfinite(b.worldX));
}

TEST(ragdoll_same_at_any_frame_rate) {
    Show a, b;
    a.rag.start(a.sk); b.rag.start(b.sk);
    a.run(120, 1.0f / 60); b.run(240, 1.0f / 120);
    for (int i = 0; i < a.rag.bodyCount(); i++) {
        float x, y, r, x2, y2, r2;
        a.rag.bodyTransform(i, x, y, r); b.rag.bodyTransform(i, x2, y2, r2);
        CHECK_NEAR(x, x2, 0.01); CHECK_NEAR(y, y2, 0.01);
    }
}

TEST(ragdoll_mirrored_character_falls_mirrored) {
    Show a, b;
    b.sk.scaleX = -1;
    b.sk.updateWorldTransform();
    a.rag.start(a.sk, 100, 0); b.rag.start(b.sk, -100, 0);
    a.run(90); b.run(90);
    for (size_t i = 0; i < a.sk.bones.size(); i++) {
        CHECK_NEAR(a.sk.bones[i].worldX, -b.sk.bones[i].worldX, 0.05);
        CHECK_NEAR(a.sk.bones[i].worldY, b.sk.bones[i].worldY, 0.05);
    }
}

TEST(ragdoll_limits_hold) {
    Show s;
    s.rag.start(s.sk, 900, 300);
    Skeleton setup(s.d);
    setup.updateWorldTransform();
    for (int f = 0; f < 240; f++) {
        s.run(1);
        for (const char* n : {"shin_front", "shin_back", "arm_fore_front", "head"}) {
            const int b = s.d.findBone(n), p = s.d.bones[b].parent;
            auto rel = [&](const Skeleton& k) { return k.bones[b].worldRotationX() - k.bones[p].worldRotationX(); };
            const float turn = wrapDeg(rel(s.sk) - rel(setup));
            const RagdollBodyData& d = s.def.bodies[s.def.find(n)];
            CHECK(turn > d.minAngle - 8 && turn < d.maxAngle + 8);
        }
    }
}

TEST(ragdoll_part_hit_and_get_up) {
    Show s;
    // One limp arm: the rest does not move.
    CHECK(s.rag.startPart(s.sk, "arm_upper_front"));
    CHECK(s.rag.active() && !s.rag.full());
    Skeleton still(s.d);
    still.updateWorldTransform();
    s.run(60);
    CHECK_NEAR(s.sk.bones[s.d.findBone("head")].worldX, still.bones[s.d.findBone("head")].worldX, 1e-3);
    s.rag.stop(0.2f);
    s.run(20);
    CHECK(!s.rag.active() && s.sk.overrides.empty());
    // A blow to the head bends the body and it comes back.
    const int head = s.d.findBone("head");
    CHECK(s.rag.hit(s.sk, "head", -1500, 0));
    float most = 0;
    for (int f = 0; f < 60; f++) { s.run(1); most = std::max(most, std::fabs(s.sk.bones[head].worldX - still.bones[head].worldX)); }
    CHECK(most > 15 && most < 400);
    CHECK(!s.rag.active());
    CHECK_NEAR(s.sk.bones[head].worldX, still.bones[head].worldX, 1e-2);
    CHECK_NEAR(s.sk.bones[s.d.findBone("foot_front")].worldY, still.bones[s.d.findBone("foot_front")].worldY, 1e-2);
    // Down and up again, without a jump.
    s.rag.start(s.sk);
    s.run(120);
    Vec2 was{s.sk.bones[head].worldX, s.sk.bones[head].worldY};
    s.rag.getUp(0.5f);
    float jump = 0;
    for (int f = 0; f < 40; f++) {
        s.run(1);
        const Vec2 now{s.sk.bones[head].worldX, s.sk.bones[head].worldY};
        jump = std::max(jump, (now - was).len());
        was = now;
    }
    CHECK(jump < 80);
    CHECK(!s.rag.active());
    CHECK_NEAR(was.x, still.bones[head].worldX, 1e-2);
}

TEST(ragdoll_grab_and_solid_things) {
    Show s;
    s.rag.start(s.sk);
    float x, y, a;
    const int head = s.rag.bodyFor("head");
    s.rag.bodyTransform(head, x, y, a);
    CHECK(s.rag.bodyAt(x, y) == head);
    CHECK(s.rag.bodyAt(x + 5000, y) < 0);
    s.rag.grab(head, x, y);
    s.rag.moveGrab(x, y + 200);
    s.run(180);
    float x2, y2;
    s.rag.bodyTransform(head, x2, y2, a);
    CHECK_NEAR(y2, y + 200, 25); // hangs from the hand
    s.rag.release();
    s.rag.colliders.clear();
    RagdollCollider box;
    box.type = RagdollCollider::Type::Box;
    box.y = -100; box.w = 6000; box.h = 200;
    s.rag.colliders.push_back(box);
    s.run(300);
    CHECK(lowest(s.rag) > 0);
    // The same ground, told by the game.
    s.rag.start(s.sk);
    s.rag.colliders.clear();
    s.rag.collide = [](int, double, double, double, double& nx, double& ny, double& d) { nx = 0; ny = 1; d = 0; return true; };
    s.run(200);
    CHECK(lowest(s.rag) > 0);
}

TEST(ragdoll_muscles_hold_the_pose) {
    auto bend = [](float strength) {
        Show s;
        s.rag.strength = strength;
        s.rag.start(s.sk);
        s.rag.grab(s.rag.bodyFor("head"), s.sk.bones[s.d.findBone("head")].worldX, s.sk.bones[s.d.findBone("head")].worldY);
        s.run(120);
        const int b = s.d.findBone("arm_fore_front"), p = s.d.bones[b].parent;
        Skeleton setup(s.d);
        setup.updateWorldTransform();
        auto rel = [&](const Skeleton& k) { return k.bones[b].worldRotationX() - k.bones[p].worldRotationX(); };
        return std::fabs(wrapDeg(rel(s.sk) - rel(setup)));
    };
    CHECK(bend(1) < 6);
}

TEST(ragdoll_settings_change_while_it_runs) {
    Show s;
    s.rag.start(s.sk);
    s.run(30);
    float x, y, a, x2, y2, a2;
    s.rag.bodyTransform(0, x, y, a);
    s.def.bodies[s.def.find("head")].width *= 1.5f;
    s.def.gravity *= 0.5f;
    s.rag.configure(s.d, s.def);
    CHECK(s.rag.active());
    s.rag.bodyTransform(0, x2, y2, a2);
    CHECK_NEAR(x, x2, 1); CHECK_NEAR(y, y2, 1); // what is drawn does not jump
    s.def.bodies.pop_back();
    s.rag.configure(s.d, s.def);
    CHECK(!s.rag.active());
    s.run(1);
    CHECK(s.sk.overrides.empty());
    Ragdoll none;
    none.start(s.sk);
    none.update(s.sk, 0.1f);
    CHECK(!none.active());
}

TEST(ragdoll_comes_to_rest_with_the_arms_down) {
    for (float vx : {-1500.0f, -591.0f, 0.0f, 450.0f, 600.0f, 800.0f, 1500.0f})
        for (float vy : {0.0f, 900.0f}) {
            Show s;
            for (float side : {-1.0f, 1.0f}) { // a room: a body leaning on a wall lets its arm hang
                RagdollCollider wall;
                wall.x = 700 * side; wall.nx = -side; wall.ny = 0;
                s.rag.colliders.push_back(wall);
            }
            applyAnimation(s.d.animations[2], s.sk, -1, 0.45f, true, nullptr, 1, MixBlend::Setup);
            s.sk.updateWorldTransform();
            s.rag.start(s.sk, vx, vy);
            s.run(8 * 60);
            CHECK(s.rag.resting());
            for (const char* hand : {"hand_front", "hand_back"}) CHECK(s.sk.bones[s.d.findBone(hand)].worldY < 300);
        }
}
