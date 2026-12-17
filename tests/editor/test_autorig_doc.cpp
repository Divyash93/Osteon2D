// Auto rig in a Document: bones are made for the images on the root bone, the images do not move, one undo step.
#include "../Test.h"
#include "Document.h"
#include "MotionLibrary.h"
#include <cmath>

using namespace osteon;

// A region on the root bone, from a PSD layer rectangle (pixels, y down) on a 2000 x 2000 canvas, as Import PSD places it.
static void addPart(Document& doc, const char* name, float l, float t, float r, float b) {
    int si = doc.createSlot(0, name);
    Attachment a;
    a.type = AttachmentType::Region;
    a.name = a.path = name;
    a.width = r - l;
    a.height = b - t;
    a.x = (l + r) / 2 - 1000;
    a.y = 1000 - (t + b) / 2;
    doc.data.defaultSkin().set(si, a);
    doc.data.slots[si].attachment = a.name;
}

static void makeCharacter(Document& doc) {
    doc.newProject();
    addPart(doc, "Gradient Fill 1 copy", 883, 832, 1127, 1200);
    addPart(doc, "head", 891, 591, 1119, 819);
    addPart(doc, "left eye", 933, 684, 975, 726);
    addPart(doc, "right eye", 1027, 684, 1069, 726);
    addPart(doc, "hair 1", 916, 487, 1129, 668);
    addPart(doc, "neck", 994, 819, 1017, 851);
    addPart(doc, "thai left", 930, 1193, 957, 1404);
    addPart(doc, "left ankle leg", 932, 1384, 971, 1583);
    addPart(doc, "right leg", 1049, 1193, 1076, 1404);
    addPart(doc, "right ankle leg", 1051, 1384, 1090, 1583);
    addPart(doc, "rightshoulder", 1034, 876, 1245, 935);
    addPart(doc, "right hand", 1223, 911, 1422, 964);
    addPart(doc, "left shoulder", 750, 899, 959, 971);
    addPart(doc, "left hand", 578, 946, 771, 1028);
    doc.updatePose();
}

// World corners of each slot's image in the setup pose.
static std::vector<float> imageCorners(Document& doc) {
    Skeleton s(doc.data);
    s.updateWorldTransform(Physics::None);
    std::vector<float> out;
    for (int si = 0; si < (int)doc.data.slots.size(); si++) {
        const Attachment* a = doc.data.defaultSkin().get(si, doc.data.slots[si].attachment);
        const Bone& b = s.bones[doc.data.slots[si].bone];
        for (int k = 0; k < 4; k++) {
            float lx = (k == 1 || k == 2 ? 0.5f : -0.5f) * a->width, ly = (k >= 2 ? 0.5f : -0.5f) * a->height;
            float c = cosDeg(a->rotation), sn = sinDeg(a->rotation);
            Vec2 w = b.localToWorld({a->x + lx * c - ly * sn, a->y + lx * sn + ly * c});
            out.push_back(w.x);
            out.push_back(w.y);
        }
    }
    return out;
}

TEST(autorig_doc_rigs_the_imported_character) {
    Document doc;
    makeCharacter(doc);
    CHECK(doc.autoRigParts().size() == 14);
    const std::vector<float> before = imageCorners(doc);
    const size_t undoBefore = doc.undoStack.size();
    std::string err;
    int made = doc.autoRig({}, err);
    CHECK(err.empty());
    CHECK(made == 2 + 11); // hips, torso, and the 11 parts with a bone of their own (not the eyes, not the torso)
    CHECK(doc.data.bones.size() == 1 + 13 + 2); // root, the rig, two IK target bones
    CHECK(doc.data.ik.size() == 2);
    CHECK(doc.undoStack.size() == undoBefore + 1);
    CHECK(doc.undoLabel() == "Auto rig");
    // Nothing is left on the root bone, the eyes ride on the head, the images did not move.
    for (auto& s : doc.data.slots) CHECK(s.bone != 0);
    CHECK(doc.data.slots[doc.data.findSlot("left eye")].bone == doc.data.findBone("head"));
    CHECK(doc.data.slots[doc.data.findSlot("thai left")].bone == doc.data.findBone("thai left"));
    CHECK(doc.data.bones[doc.data.findBone("head")].parent == doc.data.findBone("neck"));
    CHECK(doc.data.bones[doc.data.findBone("thai left")].parent == doc.data.findBone("hips"));
    const std::vector<float> after = imageCorners(doc);
    CHECK(after.size() == before.size());
    for (size_t i = 0; i < before.size() && i < after.size(); i++) CHECK_NEAR(after[i], before[i], 0.05f);
    // Running it again finds nothing left to rig.
    CHECK(doc.autoRig({}, err) == -1);
    CHECK(!err.empty());
    // One undo puts everything back.
    doc.undo();
    CHECK(doc.data.bones.size() == 1);
    CHECK(doc.data.ik.empty());
    for (auto& s : doc.data.slots) CHECK(s.bone == 0);
}

TEST(autorig_doc_ik_moves_the_leg) {
    Document doc;
    makeCharacter(doc);
    std::string err;
    doc.autoRig({}, err);
    // Raising the left leg's IK target bends the knee: the shin's tip follows the target.
    int target = doc.data.findBone("left ankle leg target");
    CHECK(target >= 0);
    if (target < 0) return;
    doc.data.bones[target].x += 40;
    doc.data.bones[target].y += 80;
    Skeleton s(doc.data);
    s.updateWorldTransform(Physics::None);
    const Bone& shin = s.bones[doc.data.findBone("left ankle leg")];
    const Bone& t = s.bones[target];
    Vec2 tip = shin.localToWorld({doc.data.bones[doc.data.findBone("left ankle leg")].length, 0});
    CHECK_NEAR(tip.x, t.worldX, 0.5f);
    CHECK_NEAR(tip.y, t.worldY, 0.5f);
}

TEST(autorig_doc_then_motion_library) {
    Document doc;
    makeCharacter(doc);
    std::string err;
    doc.autoRig({}, err);
    // The auto rig's bones are found by name: hips, torso, neck + head, two legs with IK, two arms, the hair.
    RigRoles r = detectRigRoles(doc.data);
    CHECK(r.hips == doc.data.findBone("hips"));
    CHECK(r.head == doc.data.findBone("head"));
    CHECK(r.neck.size() == 1);
    CHECK(r.legs.size() == 2 && r.arms.size() == 2);
    CHECK(r.legIk.size() == 2 && r.legIk[0] >= 0 && r.legIk[1] >= 0);
    CHECK(r.flowing.size() == 1); // the hair
    CHECK(r.facing == Facing::Front);
    const size_t undo = doc.undoStack.size();
    CHECK(doc.addMotions({"idle", "walk"}, {}, err) == 2);
    CHECK(doc.data.animations.size() == 2);
    CHECK(doc.data.animations[0].name == "Idle" && doc.data.animations[1].name == "Walk");
    CHECK(doc.animation == 0);
    CHECK(doc.undoStack.size() == undo + 1);
    CHECK(doc.addMotions({"walk"}, {}, err) == 1);
    CHECK(doc.data.animations.back().name != "Walk"); // a unique name
    CHECK(doc.addMotions({"walk", "nonsense"}, {}, err) == -1);
    CHECK(doc.data.animations.size() == 3); // nothing added
    doc.undo();
    doc.undo();
    CHECK(doc.data.animations.empty());
}
