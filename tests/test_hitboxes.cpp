// Hitboxes / hurtboxes: kinds from name prefixes, the boxes a pose shows in world space, polygon overlap, export of colour.
#include "Test.h"
#include "Animation.h"
#include "Hitboxes.h"
#include "SkeletonJson.h"
#include <cmath>

using namespace osteon;

namespace {
Attachment box(const std::string& name, float x0, float y0, float x1, float y1, BoxKind kind) {
    Attachment a;
    a.type = AttachmentType::BoundingBox;
    a.name = name;
    a.color = boxKindColor(kind);
    a.vertices = {x0, y0, x0, y1, x1, y1, x1, y0};
    a.worldVerticesLength = 8;
    return a;
}

// root at (100, 0) -> arm rotated 90 degrees (pointing up). Slots: fist (hit_fist on the arm), body (hurt_body on the root),
// plain (a bounding box without a prefix), and an animation "punch" that shows the fist on frames 2..3 only.
SkeletonData fighter() {
    SkeletonData d;
    BoneData root; root.name = "root"; root.x = 100; d.bones.push_back(root);
    BoneData arm; arm.name = "arm"; arm.parent = 0; arm.rotation = 90; arm.length = 50; d.bones.push_back(arm);
    SlotData fist; fist.name = "fist"; fist.bone = 1; fist.attachment = "hit_fist"; d.slots.push_back(fist);
    SlotData body; body.name = "hurt_body"; body.bone = 0; body.attachment = "body"; d.slots.push_back(body);
    SlotData plain; plain.name = "plain"; plain.bone = 0; plain.attachment = "plain"; d.slots.push_back(plain);
    Skin skin; skin.name = "default";
    skin.set(0, box("hit_fist", 40, -5, 60, 5, BoxKind::Hit));
    skin.set(1, box("body", -20, -20, 20, 60, BoxKind::Hurt)); // no prefix on the attachment: the slot's "hurt_" counts
    skin.set(2, box("plain", 0, 0, 1, 1, BoxKind::None));
    d.skins.push_back(skin);
    Animation punch; punch.name = "punch";
    Timeline tl; tl.type = TimelineType::Attachment; tl.target = 0;
    tl.setKey(0).str = "";
    tl.setKey(2 / 30.0f).str = "hit_fist";
    tl.setKey(4 / 30.0f).str = "";
    punch.timelines.push_back(tl);
    d.animations.push_back(punch);
    return d;
}
} // namespace

TEST(hitbox_kinds_from_names) {
    CHECK(boxKindFromName("hit_fist") == BoxKind::Hit && boxKindFromName("HIT_kick") == BoxKind::Hit);
    CHECK(boxKindFromName("hurt_head") == BoxKind::Hurt && boxKindFromName("Push_body") == BoxKind::Push);
    CHECK(boxKindFromName("hitbox") == BoxKind::None && boxKindFromName("boundingbox") == BoxKind::None && boxKindFromName("") == BoxKind::None);
    CHECK(boxKindOf("body", "hurt_body") == BoxKind::Hurt && boxKindOf("hit_a", "hurt_b") == BoxKind::Hit);
    CHECK(std::string(boxKindPrefix(BoxKind::Hit)) == "hit_" && std::string(boxKindPrefix(BoxKind::None)).empty());
    Color hit = boxKindColor(BoxKind::Hit), hurt = boxKindColor(BoxKind::Hurt);
    CHECK(hit.r > 0.9f && hit.g < 0.3f && hurt.b > 0.9f && hurt.r < 0.3f);
}

TEST(hitbox_active_boxes_world_space) {
    SkeletonData d = fighter();
    Skeleton sk(d);
    sk.setToSetupPose();
    sk.updateWorldTransform(Physics::None);
    std::vector<WorldBox> all = activeBoxes(sk);
    CHECK(all.size() == 3);
    std::vector<WorldBox> hits = activeBoxes(sk, "hit_");
    CHECK(hits.size() == 1);
    if (hits.size() == 1) {
        CHECK(hits[0].name == "hit_fist" && hits[0].slot == 0 && hits[0].kind == BoxKind::Hit && hits[0].polygon.size() == 8);
        // The arm points up from (100, 0): bone-local (40, -5) is world (105, 40); (60, 5) is (95, 60).
        CHECK_NEAR(hits[0].polygon[0], 105, 1e-3);
        CHECK_NEAR(hits[0].polygon[1], 40, 1e-3);
        CHECK_NEAR(hits[0].polygon[4], 95, 1e-3);
        CHECK_NEAR(hits[0].polygon[5], 60, 1e-3);
    }
    std::vector<WorldBox> hurts = activeBoxes(sk, "HURT_");
    CHECK(hurts.size() == 1 && hurts[0].kind == BoxKind::Hurt && hurts[0].name == "body");

    // The punch: no fist on frame 1, the fist on frames 2 and 3, none on frame 4.
    auto fistAt = [&](int frame) {
        sk.setToSetupPose();
        applyAnimation(d.animations[0], sk, -1, frame / 30.0f, false, nullptr, 1, MixBlend::Setup);
        sk.updateWorldTransform(Physics::None);
        return activeBoxes(sk, "hit_").size();
    };
    CHECK(fistAt(1) == 0 && fistAt(2) == 1 && fistAt(3) == 1 && fistAt(4) == 0);
}

TEST(hitbox_polygon_overlap) {
    std::vector<float> a = {0, 0, 0, 10, 10, 10, 10, 0};
    std::vector<float> b = {5, 5, 5, 15, 15, 15, 15, 5};
    std::vector<float> c = {11, 0, 11, 10, 20, 10, 20, 0};
    std::vector<float> touch = {10, 0, 10, 10, 20, 10, 20, 0};
    std::vector<float> diamond = {15, 5, 20, 10, 25, 5, 20, 0}; // the right of c, apart from a
    std::vector<float> tri = {12, -1, 30, -1, 12, 17};
    CHECK(polygonsOverlap(a, b) && polygonsOverlap(b, a));
    CHECK(!polygonsOverlap(a, c) && !polygonsOverlap(c, a));
    CHECK(polygonsOverlap(a, touch));
    CHECK(!polygonsOverlap(a, diamond) && polygonsOverlap(c, diamond));
    CHECK(!polygonsOverlap(a, tri));
    // Separated only along a diagonal (the x and y axes alone would miss it).
    std::vector<float> nearDiag = {0, 12, 12, 0, 12, 12}; // the triangle above the diagonal x + y = 12
    std::vector<float> below = {0, 0, 5.9f, 0, 0, 5.9f};  // below x + y = 5.9
    CHECK(!polygonsOverlap(nearDiag, below));
    CHECK(!polygonsOverlap(a, {}) && !polygonsOverlap({1, 2}, a));
}

TEST(hitbox_export_keeps_names_and_colors) {
    SkeletonData d = fighter();
    JsonWriteOptions o;
    o.nonessential = true;
    std::string json = writeSkeletonJson(d, o);
    CHECK(json.find("\"hit_fist\"") != std::string::npos && json.find("\"hurt_body\"") != std::string::npos);
    CHECK(json.find("ff3333ff") != std::string::npos && json.find("3399ffff") != std::string::npos);
    SkeletonData back;
    JsonResult r = readSkeletonJson(json, back);
    CHECK(r.ok);
    const Attachment* fist = back.findAttachment(0, 0, "hit_fist");
    CHECK(fist && fist->type == AttachmentType::BoundingBox);
    if (fist) {
        Color c = fist->color, want = boxKindColor(BoxKind::Hit);
        CHECK_NEAR(c.r, want.r, 0.003);
        CHECK_NEAR(c.g, want.g, 0.003);
        CHECK_NEAR(c.b, want.b, 0.003);
    }
}
