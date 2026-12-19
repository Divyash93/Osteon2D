// Hitboxes / hurtboxes in the editor: Add Hitbox / Add Hurtbox (addBoxOnBone), Active frames (setBoxActiveFrames) with undo,
// and the exported JSON keeping the boxes' names and colours.
#include "../Test.h"
#include "Document.h"
#include "HitboxOps.h"
#include "Hitboxes.h"
#include "Util.h"
#include <algorithm>
#include <cmath>
#include <string>

using namespace osteon;

namespace {

// root; arm (x 20, pointing up, length 80) with a 40 x 20 image centred 30 along it; leg (no images, length 60).
// Animation "attack": 10 frames long (a rotate key on frame 10).
struct Fighter { int arm = 1, leg = 2; };

Fighter makeFighter(Document& doc) {
    doc.keepRecent = false;
    doc.newProject();
    Fighter f;
    BoneData arm; arm.name = "arm"; arm.parent = 0; arm.x = 20; arm.rotation = 90; arm.length = 80;
    f.arm = doc.data.addBone(arm);
    BoneData leg; leg.name = "leg"; leg.parent = 0; leg.rotation = -90; leg.length = 60;
    f.leg = doc.data.addBone(leg);
    SlotData s; s.name = "arm"; s.bone = f.arm; s.attachment = "arm";
    int si = doc.data.addSlot(s);
    Attachment img; img.type = AttachmentType::Region; img.name = "arm"; img.x = 30; img.width = 40; img.height = 20;
    doc.data.defaultSkin().set(si, img);
    Animation a; a.name = "attack";
    Timeline tl; tl.type = TimelineType::Rotate; tl.target = f.arm;
    tl.setKey(0); tl.setKey(10 / doc.data.fps);
    a.timelines.push_back(tl);
    doc.data.animations.push_back(a);
    doc.undoStack.clear();
    doc.updatePose();
    return f;
}

const Attachment* boxOf(Document& doc, int si) {
    return si < 0 ? nullptr : doc.data.findAttachment(doc.skin, si, doc.data.slots[si].attachment);
}

void bounds(const Attachment& a, float& x0, float& y0, float& x1, float& y1) {
    x0 = y0 = 1e30f; x1 = y1 = -1e30f;
    for (size_t i = 0; i + 1 < a.vertices.size(); i += 2) {
        x0 = std::min(x0, a.vertices[i]); x1 = std::max(x1, a.vertices[i]);
        y0 = std::min(y0, a.vertices[i + 1]); y1 = std::max(y1, a.vertices[i + 1]);
    }
}

} // namespace

// A weighted mesh on another bone's slot: the box covers the part that follows the bone, not a small square on the bone.
TEST(editor_add_box_fits_a_weighted_mesh) {
    Document doc;
    Fighter f = makeFighter(doc);
    SlotData s; s.name = "body"; s.bone = 0; s.attachment = "body";
    int si = doc.data.addSlot(s);
    Attachment m; m.type = AttachmentType::Mesh; m.name = "body";
    // Four points on the arm (x 0..70, y -15..15 in its space) and one far away on the root.
    const float pts[4][2] = {{0, -15}, {70, -15}, {70, 15}, {0, 15}};
    for (auto& q : pts) { m.bones.push_back(1); m.bones.push_back(f.arm); m.vertices.insert(m.vertices.end(), {q[0], q[1], 1.0f}); }
    m.bones.push_back(1); m.bones.push_back(0); m.vertices.insert(m.vertices.end(), {500.0f, 500.0f, 1.0f});
    m.worldVerticesLength = 10; m.hullLength = 5;
    m.uvs.assign(10, 0.0f); m.triangles = {0, 1, 2, 0, 2, 3, 2, 3, 4};
    doc.data.defaultSkin().set(si, m);
    doc.data.slots[0].attachment.clear(); // the arm's own image hidden
    const Attachment* a = boxOf(doc, addBoxOnBone(doc, f.arm, BoxKind::Hurt));
    CHECK(a != nullptr);
    if (!a) return;
    float x0, y0, x1, y1;
    bounds(*a, x0, y0, x1, y1);
    CHECK_NEAR(x0, 0, 0.01); CHECK_NEAR(x1, 70, 0.01); CHECK_NEAR(y0, -15, 0.01); CHECK_NEAR(y1, 15, 0.01);
}

TEST(editor_add_hitbox_and_hurtbox) {
    Document doc;
    Fighter f = makeFighter(doc);
    const size_t slots = doc.data.slots.size();

    int hit = addBoxOnBone(doc, f.arm, BoxKind::Hit);
    CHECK(hit >= 0 && doc.data.slots.size() == slots + 1);
    CHECK(doc.data.slots[hit].name == "hit_arm" && doc.data.slots[hit].bone == f.arm && doc.data.slots[hit].attachment == "hit_arm");
    const Attachment* a = boxOf(doc, hit);
    CHECK(a && a->type == AttachmentType::BoundingBox && a->vertexCount() == 4);
    if (a) {
        CHECK(boxKindOf(a->name, doc.data.slots[hit].name) == BoxKind::Hit);
        CHECK_NEAR(a->color.r, 1, 1e-4);
        CHECK_NEAR(a->color.g, 0.2, 1e-4);
        // Sized to the arm's image: x 10..50, y -10..10 in the bone's space.
        float x0, y0, x1, y1;
        bounds(*a, x0, y0, x1, y1);
        CHECK_NEAR(x0, 10, 0.01); CHECK_NEAR(x1, 50, 0.01); CHECK_NEAR(y0, -10, 0.01); CHECK_NEAR(y1, 10, 0.01);
    }
    CHECK(doc.selection.size() == 1 && doc.selection[0].type == SelType::Attachment && doc.selection[0].index == hit && doc.selection[0].name == "hit_arm");
    CHECK(doc.undoStack.size() == 1);

    // A bone without images: the box runs along the bone. A second box on the same bone gets a new name.
    int hurt = addBoxOnBone(doc, f.leg, BoxKind::Hurt);
    const Attachment* h = boxOf(doc, hurt);
    CHECK(h && h->name == "hurt_leg" && boxKindFromName(h->name) == BoxKind::Hurt);
    if (h) {
        CHECK_NEAR(h->color.b, 1, 1e-4);
        float x0, y0, x1, y1;
        bounds(*h, x0, y0, x1, y1);
        CHECK_NEAR(x0, 0, 0.01); CHECK_NEAR(x1, 60, 0.01); CHECK(y1 > 0 && y0 < 0);
    }
    int hurt2 = addBoxOnBone(doc, f.leg, BoxKind::Hurt);
    CHECK(hurt2 >= 0 && doc.data.slots[hurt2].name != "hurt_leg" && doc.data.slots[hurt2].name.rfind("hurt_leg", 0) == 0);
    CHECK(addBoxOnBone(doc, 99, BoxKind::Hit) == -1);

    // Each Add is one undo step.
    doc.undo();
    doc.undo();
    CHECK(doc.data.slots.size() == slots + 1 && doc.data.findSlot("hurt_leg") < 0 && doc.data.findSlot("hit_arm") >= 0);
    doc.undo();
    CHECK(doc.data.slots.size() == slots && doc.data.findSlot("hit_arm") < 0);

    // The boxes the pose shows.
    doc.redo();
    doc.updatePose();
    std::vector<WorldBox> boxes = activeBoxes(doc.sk, "hit_");
    CHECK(boxes.size() == 1 && boxes[0].kind == BoxKind::Hit && boxes[0].polygon.size() == 8);
}

TEST(editor_box_active_frames) {
    Document doc;
    Fighter f = makeFighter(doc);
    int hit = addBoxOnBone(doc, f.arm, BoxKind::Hit);
    const std::string name = doc.data.slots[hit].name;
    doc.setMode(Mode::Animate);
    doc.animation = 0;
    const size_t undoBefore = doc.undoStack.size();

    CHECK(setBoxActiveFrames(doc, hit, name, 3, 5));
    CHECK(doc.undoStack.size() == undoBefore + 1);
    const float fps = doc.data.fps;
    const Timeline* tl = doc.data.animations[0].find(TimelineType::Attachment, hit);
    CHECK(tl && tl->keys.size() == 3);
    if (tl && tl->keys.size() == 3) {
        CHECK(std::lround(tl->keys[0].time * fps) == 0 && tl->keys[0].str.empty());
        CHECK(std::lround(tl->keys[1].time * fps) == 3 && tl->keys[1].str == name);
        CHECK(std::lround(tl->keys[2].time * fps) == 6 && tl->keys[2].str.empty());
    }
    int first = -1, last = -1;
    CHECK(boxActiveFrames(doc, hit, name, first, last) && first == 3 && last == 5);

    // The pose: active on frames 3..5 only.
    auto activeAt = [&](int frame) {
        doc.setTime(frame / fps);
        doc.updatePose();
        return activeBoxes(doc.sk, "hit_").size();
    };
    CHECK(activeAt(0) == 0 && activeAt(2) == 0 && activeAt(3) == 1 && activeAt(5) == 1 && activeAt(6) == 0 && activeAt(9) == 0);

    // A second range later on keeps the first; setting a range again replaces the keys inside it.
    CHECK(setBoxActiveFrames(doc, hit, name, 7, 8));
    tl = doc.data.animations[0].find(TimelineType::Attachment, hit);
    CHECK(tl && tl->keys.size() == 5);
    CHECK(activeAt(4) == 1 && activeAt(6) == 0 && activeAt(7) == 1 && activeAt(8) == 1 && activeAt(9) == 0);
    CHECK(setBoxActiveFrames(doc, hit, name, 2, 4));
    CHECK(activeAt(1) == 0 && activeAt(2) == 1 && activeAt(4) == 1 && activeAt(5) == 0 && activeAt(7) == 1);

    // Up to the last frame: no key after the animation's end (it stays 10 frames long).
    CHECK(setBoxActiveFrames(doc, hit, name, 9, 10));
    CHECK(std::lround(doc.data.animations[0].duration() * fps) == 10);
    CHECK(activeAt(10) == 1);

    // Undo takes each range back in one step.
    doc.undo();
    doc.undo();
    doc.undo();
    tl = doc.data.animations[0].find(TimelineType::Attachment, hit);
    CHECK(tl && tl->keys.size() == 3);
    doc.undo();
    tl = doc.data.animations[0].find(TimelineType::Attachment, hit);
    CHECK(!tl || tl->keys.empty());
    CHECK(doc.undoStack.size() == undoBefore);

    // No animation: nothing happens.
    doc.animation = -1;
    CHECK(!setBoxActiveFrames(doc, hit, name, 1, 2));
}

TEST(editor_box_export_json) {
    Document doc;
    Fighter f = makeFighter(doc);
    addBoxOnBone(doc, f.arm, BoxKind::Hit);
    addBoxOnBone(doc, f.leg, BoxKind::Hurt);
    addBoxOnBone(doc, f.leg, BoxKind::Push);
    std::string err, path = test::tempPath("hitboxes_export.json");
    CHECK(doc.exportJson(path, true, true, err));
    std::string json;
    CHECK(readTextFile(path, json));
    CHECK(json.find("\"hit_arm\"") != std::string::npos && json.find("\"hurt_leg\"") != std::string::npos && json.find("\"push_leg\"") != std::string::npos);
    CHECK(json.find("\"boundingbox\"") != std::string::npos);
    CHECK(json.find("ff3333ff") != std::string::npos && json.find("3399ffff") != std::string::npos && json.find("ffcc33ff") != std::string::npos);
    // Read back, the kinds come from the names alone.
    SkeletonData back;
    CHECK(readSkeletonJson(json, back).ok);
    Skeleton sk(back);
    sk.setToSetupPose();
    sk.updateWorldTransform(Physics::None);
    std::vector<WorldBox> all = activeBoxes(sk);
    int hits = 0, hurts = 0, pushes = 0;
    for (auto& b : all) { hits += b.kind == BoxKind::Hit; hurts += b.kind == BoxKind::Hurt; pushes += b.kind == BoxKind::Push; }
    CHECK(all.size() == 3 && hits == 1 && hurts == 1 && pushes == 1);
}
