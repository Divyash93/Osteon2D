// Rigging tools: rig templates (addRigTemplate), the art's extent and mirroring bones with their slots (mirrorBones).
#include "../Test.h"
#include "Document.h"
#include "Mirror.h"
#include "RigTemplates.h"
#include "Skeleton.h"
#include <cmath>
#include <string>
#include <vector>

using namespace osteon;

namespace {

void checkPoint(const char* file, int line, Vec2 got, Vec2 want, float eps, const std::string& what) {
    if (std::fabs(got.x - want.x) <= eps && std::fabs(got.y - want.y) <= eps) return;
    test::fail(file, line, what + ": (" + std::to_string(got.x) + ", " + std::to_string(got.y) + ") expected (" + std::to_string(want.x) + ", " +
                               std::to_string(want.y) + ")");
}
#define CHECK_POINT(got, want, eps, what) checkPoint(__FILE__, __LINE__, got, want, eps, what)

Vec2 boneStart(const Bone& b) { return {b.worldX, b.worldY}; }
Vec2 boneEnd(const SkeletonData& d, const Skeleton& s, int i) { return s.bones[i].localToWorld({d.bones[i].length, 0}); }

/** The setup pose of `d` with its constraints applied (the skeleton points at `d`: keep it alive while it is used). */
Skeleton setupPose(const SkeletonData& d) {
    Skeleton s(d);
    s.setToSetupPose();
    s.updateWorldTransform(Physics::None);
    return s;
}

SkeletonData withoutConstraints(SkeletonData d) {
    d.ik.clear(); d.transforms.clear(); d.paths.clear(); d.physics.clear();
    return d;
}

/** World positions of a vertex attachment's vertices (weighted or not) in pose `s`. */
std::vector<Vec2> worldVertices(const Skeleton& s, int slotBone, const Attachment& a) {
    std::vector<Vec2> out;
    if (!a.isWeighted()) {
        for (size_t v = 0; v + 1 < a.vertices.size(); v += 2) out.push_back(s.bones[slotBone].localToWorld({a.vertices[v], a.vertices[v + 1]}));
        return out;
    }
    size_t bi = 0, vi = 0;
    while (bi < a.bones.size()) {
        const int n = a.bones[bi++];
        Vec2 p{0, 0};
        for (int q = 0; q < n; q++, bi++, vi += 3) {
            const Vec2 w = s.bones[a.bones[bi]].localToWorld({a.vertices[vi], a.vertices[vi + 1]});
            p.x += w.x * a.vertices[vi + 2];
            p.y += w.y * a.vertices[vi + 2];
        }
        out.push_back(p);
    }
    return out;
}

std::vector<Vec2> regionWorldCorners(const Skeleton& s, int slotBone, const Attachment& a) {
    float c[8];
    a.regionCorners(c);
    std::vector<Vec2> out;
    for (int i = 0; i < 8; i += 2) out.push_back(s.bones[slotBone].localToWorld({c[i], c[i + 1]}));
    return out;
}

// ---- the hand-made rig for the mirror tests ----
// root; chest at x = 10 pointing up; arm_l from the chest going left and down; hand_l at its end; tail (no side) on the
// chest. Slots (draw order): body (chest), arm_l (unweighted mesh), shoulder_l (mesh weighted to arm_l and chest),
// hand_l (region), tail (region).
struct Rig {
    int chest = 1, arm = 2, hand = 3, tail = 4;
};

Rig makeRig(Document& doc) {
    doc.keepRecent = false;
    doc.newProject();
    Rig r;
    BoneData chest; chest.name = "chest"; chest.parent = 0; chest.x = 10; chest.rotation = 90; chest.length = 100;
    BoneData arm; arm.name = "arm_l"; arm.parent = r.chest; arm.x = 80; arm.y = 10; arm.rotation = 135; arm.length = 60; arm.scaleX = 1.1f;
    BoneData hand; hand.name = "hand_l"; hand.parent = r.arm; hand.x = 60; hand.rotation = -20; hand.length = 25; hand.scaleY = 0.7f;
    BoneData tail; tail.name = "tail"; tail.parent = r.chest; tail.x = 5; tail.y = -15; tail.rotation = 160; tail.length = 40;
    doc.data.bones.push_back(chest);
    doc.data.bones.push_back(arm);
    doc.data.bones.push_back(hand);
    doc.data.bones.push_back(tail);
    auto slot = [&](const char* name, int bone, const char* att) {
        SlotData s; s.name = name; s.bone = bone; s.attachment = att;
        doc.data.slots.push_back(s);
        return (int)doc.data.slots.size() - 1;
    };
    const int body = slot("body", r.chest, "body");
    const int armSlot = slot("arm_l", r.arm, "sleeve");
    const int shoulder = slot("shoulder_l", r.arm, "shoulder");
    const int handSlot = slot("hand_l", r.hand, "hand");
    const int tailSlot = slot("tail", r.tail, "tail");
    Skin& skin = doc.data.defaultSkin();
    Attachment bodyImg; bodyImg.name = "body"; bodyImg.x = 50; bodyImg.width = 100; bodyImg.height = 40;
    skin.set(body, bodyImg);
    Attachment sleeve; sleeve.name = "sleeve"; sleeve.type = AttachmentType::Mesh;
    sleeve.vertices = {0, -6, 60, -4, 62, 5, 2, 8};
    sleeve.uvs = {0, 1, 1, 1, 1, 0, 0, 0};
    sleeve.triangles = {0, 1, 2, 0, 2, 3};
    sleeve.hullLength = 4;
    sleeve.worldVerticesLength = 8;
    skin.set(armSlot, sleeve);
    Attachment handImg; handImg.name = "hand"; handImg.x = 12; handImg.y = 4; handImg.rotation = 30; handImg.scaleX = 1.5f; handImg.scaleY = 0.8f;
    handImg.width = 20; handImg.height = 10;
    skin.set(handSlot, handImg);
    Attachment tailImg; tailImg.name = "tail"; tailImg.x = 20; tailImg.y = 3; tailImg.rotation = -10; tailImg.width = 40; tailImg.height = 8;
    skin.set(tailSlot, tailImg);
    // The weighted mesh: three world points, each 70% on arm_l and 30% on the chest.
    {
        Skeleton s = setupPose(doc.data);
        const Vec2 pts[3] = {{-5, 85}, {-30, 60}, {-15, 95}};
        Attachment m; m.name = "shoulder"; m.type = AttachmentType::Mesh;
        for (const Vec2& p : pts) {
            m.bones.push_back(2);
            const Vec2 a = s.bones[r.arm].worldToLocal(p), c = s.bones[r.chest].worldToLocal(p);
            m.bones.push_back(r.arm);
            m.vertices.insert(m.vertices.end(), {a.x, a.y, 0.7f});
            m.bones.push_back(r.chest);
            m.vertices.insert(m.vertices.end(), {c.x, c.y, 0.3f});
        }
        m.uvs = {0, 0, 1, 0, 0, 1};
        m.triangles = {0, 1, 2};
        m.hullLength = 3;
        m.worldVerticesLength = 6;
        skin.set(shoulder, m);
    }
    doc.updatePose();
    return r;
}

Vec2 reflect(Vec2 v, float axis) { return {2 * axis - v.x, v.y}; }

/** Checks that `mirrored` (bone index) is the reflection of `orig` across x = axis: start and end points. */
void checkBoneMirror(const char* file, int line, const SkeletonData& d, const Skeleton& before, const Skeleton& after, int orig, int mirrored,
                     float axis) {
    if (orig < 0 || mirrored < 0) { test::fail(file, line, "missing bone"); return; }
    checkPoint(file, line, boneStart(after.bones[mirrored]), reflect(boneStart(before.bones[orig]), axis), 1e-3f, d.bones[mirrored].name + " start");
    checkPoint(file, line, boneEnd(d, after, mirrored), reflect(boneEnd(d, before, orig), axis), 1e-3f, d.bones[mirrored].name + " end");
}
#define CHECK_BONE_MIRROR(d, before, after, orig, mirrored, axis) checkBoneMirror(__FILE__, __LINE__, d, before, after, orig, mirrored, axis)

/** Checks the attachments of slot `mirrored` against those of slot `orig`, reflected across x = axis. */
void checkSlotMirror(const char* file, int line, const SkeletonData& d, const Skeleton& before, int origBone, const Skeleton& after, int orig,
                     int mirrored, float axis) {
    if (orig < 0 || mirrored < 0) { test::fail(file, line, "missing slot"); return; }
    const Skin& skin = d.skins[0];
    auto oi = skin.attachments.find(orig);
    auto mi = skin.attachments.find(mirrored);
    if (oi == skin.attachments.end() || mi == skin.attachments.end()) { test::fail(file, line, "missing attachments"); return; }
    if (oi->second.size() != mi->second.size()) test::fail(file, line, "attachment count differs");
    for (const auto& [name, a] : oi->second) {
        auto it = mi->second.find(name);
        if (it == mi->second.end()) { test::fail(file, line, "missing attachment " + name); continue; }
        const Attachment& m = it->second;
        std::vector<Vec2> want, got;
        if (a.type == AttachmentType::Region) {
            want = regionWorldCorners(before, origBone, a);
            got = regionWorldCorners(after, d.slots[mirrored].bone, m);
        } else {
            want = worldVertices(before, origBone, a);
            got = worldVertices(after, d.slots[mirrored].bone, m);
        }
        if (want.size() != got.size() || want.empty()) { test::fail(file, line, "vertex count differs for " + name); continue; }
        for (size_t i = 0; i < want.size(); i++)
            checkPoint(file, line, got[i], reflect(want[i], axis), 2e-3f, name + " vertex " + std::to_string(i));
    }
}
#define CHECK_SLOT_MIRROR(d, before, origBone, after, orig, mirrored, axis) \
    checkSlotMirror(__FILE__, __LINE__, d, before, origBone, after, orig, mirrored, axis)

} // namespace

// ---- rig templates ----

TEST(rig_template_bones_match_the_template_and_ik_keeps_the_setup_pose) {
    const auto& list = rigTemplates();
    CHECK(list.size() == 3);
    for (int which = 0; which < (int)list.size(); which++) {
        const RigTemplate& t = list[which];
        Document doc;
        doc.keepRecent = false;
        doc.newProject();
        const size_t bones0 = doc.data.bones.size();
        const Vec2 base{120, -40};
        const float height = 400;
        const int added = doc.addRigTemplate(which, base, height, true, true);
        CHECK(added == (int)t.bones.size());
        CHECK(doc.data.bones.size() == bones0 + t.bones.size() + t.ik.size());
        CHECK(doc.data.ik.size() == t.ik.size());
        CHECK(doc.selection.size() == t.bones.size() + t.ik.size());
        std::string why;
        CHECK(validateSkeletonData(doc.data, why));

        const std::vector<RigTemplateBone> placed = placeRigTemplate(t, base, height);
        const float eps = height * 1e-3f;
        // Without the constraints: the template exactly.
        const SkeletonData freeData = withoutConstraints(doc.data);
        const Skeleton free = setupPose(freeData);
        for (const RigTemplateBone& tb : placed) {
            const int b = doc.data.findBone(tb.name);
            CHECK(b > 0);
            if (b <= 0) continue;
            const int parent = doc.data.bones[b].parent;
            CHECK(parent >= 0 && doc.data.bones[parent].name == (tb.parent < 0 ? std::string("root") : placed[tb.parent].name));
            CHECK_POINT(boneStart(free.bones[b]), tb.start, eps, t.name + " " + tb.name + " start");
            CHECK_POINT(boneEnd(doc.data, free, b), tb.end, eps, t.name + " " + tb.name + " end");
        }
        // The IK constraints: the right bones, a target at the end of the chain.
        for (const RigTemplateIk& k : t.ik) {
            int ci = -1;
            for (int i = 0; i < (int)doc.data.ik.size(); i++) if (doc.data.ik[i].name == k.name) ci = i;
            CHECK(ci >= 0);
            if (ci < 0) continue;
            const IkConstraintData& c = doc.data.ik[ci];
            CHECK(c.bones.size() == 2);
            if (c.bones.size() != 2) continue;
            CHECK(doc.data.bones[c.bones[0]].name == placed[k.upper].name);
            CHECK(doc.data.bones[c.bones[1]].name == placed[k.lower].name);
            CHECK(c.target > 0 && doc.data.bones[c.target].name == k.name + "_target");
            CHECK(doc.data.bones[c.target].parent == 0);
            CHECK_POINT(boneStart(free.bones[c.target]), placed[k.lower].end, eps, t.name + " " + k.name + " target");
        }
        // Posing with the constraints applied moves nothing (the bend directions are right).
        doc.updatePose();
        for (const RigTemplateBone& tb : placed) {
            const int b = doc.data.findBone(tb.name);
            if (b <= 0) continue;
            CHECK_POINT(boneStart(doc.sk.bones[b]), tb.start, eps, t.name + " posed " + tb.name + " start");
            CHECK_POINT(boneEnd(doc.data, doc.sk, b), tb.end, eps, t.name + " posed " + tb.name + " end");
        }
        // Bending a chain by moving its target keeps the bend on the template's side: the elbow / knee moves less than the target.
        for (const RigTemplateIk& k : t.ik) {
            const int upper = doc.data.findBone(placed[k.upper].name), lower = doc.data.findBone(placed[k.lower].name);
            const int target = doc.data.findBone(k.name + "_target");
            if (upper < 0 || lower < 0 || target < 0) continue;
            const Vec2 root = placed[k.upper].start, tip = placed[k.lower].end, knee = placed[k.lower].start;
            // Pull the target 15% of the way towards the chain's start.
            SkeletonData pulled = doc.data;
            const SkeletonData pulledFree = withoutConstraints(pulled);
            const Skeleton s0 = setupPose(pulledFree);
            const Vec2 newTip{tip.x + (root.x - tip.x) * 0.15f, tip.y + (root.y - tip.y) * 0.15f};
            const Vec2 local = s0.bones[0].worldToLocal(newTip);
            pulled.bones[target].x = local.x;
            pulled.bones[target].y = local.y;
            const Skeleton s = setupPose(pulled);
            CHECK_POINT(boneEnd(pulled, s, lower), newTip, eps, t.name + " " + k.name + " reaches the target");
            // The knee goes further out on the side it was bent to (the cross product keeps its sign).
            const float before = (knee.x - root.x) * (tip.y - root.y) - (knee.y - root.y) * (tip.x - root.x);
            const Vec2 k2 = boneStart(s.bones[lower]);
            const float after = (k2.x - root.x) * (newTip.y - root.y) - (k2.y - root.y) * (newTip.x - root.x);
            if (std::fabs(before) > 1e-3f * height * height) CHECK((before > 0) == (after > 0));
        }
        doc.undo();
        CHECK(doc.data.bones.size() == bones0);
        CHECK(doc.data.ik.empty());
    }
}

TEST(rig_template_ik_options_and_a_second_copy) {
    Document doc;
    doc.keepRecent = false;
    doc.newProject();
    const RigTemplate& biped = rigTemplates()[0];
    size_t legs = 0;
    for (const RigTemplateIk& k : biped.ik) legs += k.arm ? 0 : 1;
    CHECK(doc.addRigTemplate(0, {0, 0}, 300, true, false) == (int)biped.bones.size());
    CHECK(doc.data.ik.size() == legs);
    CHECK(doc.data.bones.size() == 1 + biped.bones.size() + legs);
    for (const IkConstraintData& c : doc.data.ik) CHECK(c.name.rfind("leg", 0) == 0);
    // A second biped next to it: unique names, its own constraints, and the pose still does not move.
    CHECK(doc.addRigTemplate(0, {400, 0}, 300, true, true) == (int)biped.bones.size());
    CHECK(doc.data.ik.size() == legs + biped.ik.size());
    CHECK(doc.data.bones.size() == 1 + 2 * biped.bones.size() + legs + biped.ik.size());
    std::string why;
    CHECK(validateSkeletonData(doc.data, why));
    for (size_t i = 0; i < doc.data.bones.size(); i++)
        for (size_t j = i + 1; j < doc.data.bones.size(); j++) CHECK(doc.data.bones[i].name != doc.data.bones[j].name);
    for (size_t i = 0; i < doc.data.ik.size(); i++)
        for (size_t j = i + 1; j < doc.data.ik.size(); j++) CHECK(doc.data.ik[i].name != doc.data.ik[j].name);
    const SkeletonData freeData = withoutConstraints(doc.data);
    const Skeleton free = setupPose(freeData);
    doc.updatePose();
    for (size_t b = 0; b < doc.data.bones.size(); b++) {
        CHECK_POINT(boneStart(doc.sk.bones[b]), boneStart(free.bones[b]), 0.3f, doc.data.bones[b].name + " start");
        CHECK_POINT(boneEnd(doc.data, doc.sk, (int)b), boneEnd(doc.data, free, (int)b), 0.3f, doc.data.bones[b].name + " end");
    }
    // Bad input adds nothing.
    const size_t n = doc.data.bones.size();
    CHECK(doc.addRigTemplate(7, {0, 0}, 300, true, true) == 0);
    CHECK(doc.addRigTemplate(0, {0, 0}, 0, true, true) == 0);
    CHECK(doc.data.bones.size() == n);
}

TEST(art_extent_is_the_setup_pose_bounds) {
    Document doc;
    doc.keepRecent = false;
    doc.newProject();
    Vec2 base;
    float height = 0;
    CHECK(!doc.artExtent(base, height));
    BoneData b; b.name = "b"; b.parent = 0; b.x = 30; b.y = 10;
    doc.data.bones.push_back(b);
    SlotData s; s.name = "s"; s.bone = 1; s.attachment = "img";
    doc.data.slots.push_back(s);
    Attachment a; a.name = "img"; a.x = 0; a.y = 100; a.width = 60; a.height = 200;
    doc.data.defaultSkin().set(0, a);
    doc.updatePose();
    CHECK(doc.artExtent(base, height));
    CHECK_NEAR(base.x, 30, 1e-3);
    CHECK_NEAR(base.y, 10, 1e-3);
    CHECK_NEAR(height, 200, 1e-3);
    // A template fitted to that art.
    CHECK(doc.addRigTemplate(0, base, height, true, true) > 0);
    const Skeleton sk = setupPose(doc.data);
    const int head = doc.data.findBone("head");
    CHECK(head > 0);
    if (head > 0) CHECK_NEAR(boneEnd(doc.data, sk, head).y, 210, 0.5);
}

// ---- mirror bones ----

TEST(mirror_bones_reflects_bones_and_slots_across_the_parent) {
    Document doc;
    const Rig r = makeRig(doc);
    const Skeleton before = setupPose(doc.data);
    const size_t bones0 = doc.data.bones.size(), slots0 = doc.data.slots.size();
    const SkeletonData original = doc.data;
    Document::MirrorBonesOptions o;
    const auto res = doc.mirrorBones({r.arm}, o);
    CHECK(res.created == 2);
    CHECK(res.updated == 0);
    CHECK(res.slots == 3);
    CHECK(doc.data.bones.size() == bones0 + 2);
    CHECK(doc.data.slots.size() == slots0 + 3);
    std::string why;
    CHECK(validateSkeletonData(doc.data, why));
    const int armR = doc.data.findBone("arm_r"), handR = doc.data.findBone("hand_r");
    CHECK(armR > 0 && handR > 0);
    if (armR <= 0 || handR <= 0) return;
    CHECK(doc.data.bones[armR].parent == r.chest);
    CHECK(doc.data.bones[handR].parent == armR);
    CHECK_NEAR(doc.data.bones[armR].length, 60, 1e-3);
    CHECK_NEAR(doc.data.bones[handR].length, 25, 1e-3);
    CHECK(doc.selection.size() == 2);
    const float axis = 10;
    const Skeleton after = setupPose(doc.data);
    CHECK_BONE_MIRROR(doc.data, before, after, r.arm, armR, axis);
    CHECK_BONE_MIRROR(doc.data, before, after, r.hand, handR, axis);
    // The original bones did not move.
    for (int b : {r.chest, r.arm, r.hand, r.tail}) CHECK_POINT(boneStart(after.bones[b]), boneStart(before.bones[b]), 1e-4f, original.bones[b].name);
    // Slots: named for the other side, right above the originals, attachments reflected.
    const int armSlot = doc.data.findSlot("arm_l"), armSlotR = doc.data.findSlot("arm_r");
    const int shoulder = doc.data.findSlot("shoulder_l"), shoulderR = doc.data.findSlot("shoulder_r");
    const int hand = doc.data.findSlot("hand_l"), handSlotR = doc.data.findSlot("hand_r");
    CHECK(armSlotR >= 0 && shoulderR >= 0 && handSlotR >= 0);
    CHECK(doc.data.findSlot("body") == 0);
    CHECK(armSlotR == armSlot + 1);
    CHECK(shoulderR == shoulder + 1);
    CHECK(handSlotR == hand + 1);
    CHECK(doc.data.findSlot("tail_mirror") < 0);
    if (armSlotR >= 0) {
        CHECK(doc.data.slots[armSlotR].bone == armR);
        CHECK(doc.data.slots[armSlotR].attachment == "sleeve");
        CHECK_SLOT_MIRROR(doc.data, before, r.arm, after, armSlot, armSlotR, axis);
    }
    if (shoulderR >= 0) {
        CHECK(doc.data.slots[shoulderR].bone == armR);
        const Attachment* m = doc.data.skins[0].get(shoulderR, "shoulder");
        CHECK(m && m->isWeighted());
        // Weighted to the mirrored arm and (still) the chest.
        if (m && m->bones.size() >= 3) { CHECK(m->bones[1] == armR); CHECK(m->bones[2] == r.chest); }
        CHECK_SLOT_MIRROR(doc.data, before, r.arm, after, shoulder, shoulderR, axis);
    }
    if (handSlotR >= 0) {
        CHECK(doc.data.slots[handSlotR].bone == handR);
        const Attachment* m = doc.data.skins[0].get(handSlotR, "hand");
        CHECK(m != nullptr);
        if (m) { CHECK_NEAR(m->rotation, -30, 1e-4); CHECK_NEAR(m->scaleY, -0.8, 1e-5); CHECK_NEAR(m->scaleX, 1.5, 1e-5); }
        CHECK_SLOT_MIRROR(doc.data, before, r.hand, after, hand, handSlotR, axis);
    }
    // The originals' attachments are untouched.
    if (const Attachment* h = doc.data.skins[0].get(hand, "hand")) {
        CHECK_NEAR(h->rotation, 30, 1e-6);
        CHECK_NEAR(h->scaleY, 0.8, 1e-6);
        CHECK(doc.data.slots[hand].bone == r.hand);
    } else {
        CHECK(!"the original hand attachment is gone");
    }
    // One undo step.
    doc.undo();
    CHECK(doc.data.bones.size() == bones0);
    CHECK(doc.data.slots.size() == slots0);
}

TEST(mirror_bones_updates_an_existing_partner) {
    Document doc;
    const Rig r = makeRig(doc);
    const Skeleton before = setupPose(doc.data);
    Document::MirrorBonesOptions o;
    doc.mirrorBones({r.arm}, o);
    const int armR = doc.data.findBone("arm_r"), handR = doc.data.findBone("hand_r");
    CHECK(armR > 0 && handR > 0);
    if (armR <= 0 || handR <= 0) return;
    // Move the right arm away, then mirror again: the partner is put back instead of a new arm being made.
    doc.data.bones[armR].rotation += 40;
    doc.data.bones[armR].x += 7;
    doc.data.bones[handR].rotation -= 25;
    doc.updatePose();
    const size_t bones = doc.data.bones.size(), slots = doc.data.slots.size();
    const auto res = doc.mirrorBones({r.arm}, o);
    CHECK(res.created == 0);
    CHECK(res.updated == 2);
    CHECK(res.slots == 0); // the slots of the other side are there already
    CHECK(doc.data.bones.size() == bones);
    CHECK(doc.data.slots.size() == slots);
    const Skeleton after = setupPose(doc.data);
    CHECK_BONE_MIRROR(doc.data, before, after, r.arm, armR, 10);
    CHECK_BONE_MIRROR(doc.data, before, after, r.hand, handR, 10);
    // Without updating: new bones with unique names.
    o.updateExisting = false;
    o.slots = false;
    const auto res2 = doc.mirrorBones({r.arm}, o);
    CHECK(res2.created == 2);
    CHECK(res2.updated == 0);
    CHECK(res2.slots == 0);
    CHECK(doc.data.bones.size() == bones + 2);
    CHECK(doc.data.slots.size() == slots);
    std::string why;
    CHECK(validateSkeletonData(doc.data, why));
}

TEST(mirror_bones_across_x_zero_and_names_without_a_side) {
    Document doc;
    const Rig r = makeRig(doc);
    const Skeleton before = setupPose(doc.data);
    Document::MirrorBonesOptions o;
    o.axis = 1;
    const auto res = doc.mirrorBones({r.arm, r.tail}, o);
    CHECK(res.created == 3);
    CHECK(res.slots == 4);
    const int armR = doc.data.findBone("arm_r"), handR = doc.data.findBone("hand_r"), tailM = doc.data.findBone("tail_mirror");
    CHECK(armR > 0 && handR > 0 && tailM > 0);
    if (armR <= 0 || handR <= 0 || tailM <= 0) return;
    CHECK(doc.data.bones[tailM].parent == r.chest);
    const Skeleton after = setupPose(doc.data);
    CHECK_BONE_MIRROR(doc.data, before, after, r.arm, armR, 0);
    CHECK_BONE_MIRROR(doc.data, before, after, r.hand, handR, 0);
    CHECK_BONE_MIRROR(doc.data, before, after, r.tail, tailM, 0);
    const int tailSlot = doc.data.findSlot("tail"), tailSlotM = doc.data.findSlot("tail_mirror");
    CHECK(tailSlotM >= 0 && tailSlotM == tailSlot + 1);
    if (tailSlotM >= 0) CHECK_SLOT_MIRROR(doc.data, before, r.tail, after, tailSlot, tailSlotM, 0);
    const int hand = doc.data.findSlot("hand_l"), handSlotR = doc.data.findSlot("hand_r");
    if (handSlotR >= 0) CHECK_SLOT_MIRROR(doc.data, before, r.hand, after, hand, handSlotR, 0);
    // Without slots: only bones.
    Document doc2;
    const Rig r2 = makeRig(doc2);
    const size_t slots = doc2.data.slots.size();
    o.slots = false;
    const auto res2 = doc2.mirrorBones({r2.hand}, o);
    CHECK(res2.created == 1);
    CHECK(res2.slots == 0);
    CHECK(doc2.data.slots.size() == slots);
    // Nothing to mirror (only the root): no change, no undo step.
    const size_t steps = doc2.undoStack.size();
    const auto none = doc2.mirrorBones({0}, o);
    CHECK(none.created == 0 && none.updated == 0 && none.slots == 0);
    CHECK(doc2.undoStack.size() == steps);
}

TEST(mirror_bones_on_the_sample) {
    Document doc;
    doc.keepRecent = false;
    std::string err;
    if (!doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err)) { test::fail(__FILE__, __LINE__, "cannot open the sample: " + err); return; }
    doc.setMode(Mode::Setup);
    const int front = doc.data.findBone("arm_upper_front");
    CHECK(front > 0);
    if (front <= 0) return;
    int subtree = 0;
    for (size_t b = 0; b < doc.data.bones.size(); b++)
        for (int p = (int)b; p >= 0; p = doc.data.bones[p].parent)
            if (p == front) { subtree++; break; }
    const size_t bones = doc.data.bones.size(), slots = doc.data.slots.size();
    Document::MirrorBonesOptions o;
    const auto res = doc.mirrorBones({front}, o);
    CHECK(res.created + res.updated == subtree);
    CHECK(res.updated >= 1); // arm_upper_back is there already
    CHECK(doc.data.bones.size() == bones + res.created);
    CHECK(doc.data.slots.size() == slots + res.slots);
    std::string why;
    CHECK(validateSkeletonData(doc.data, why));
    doc.updatePose();
    doc.undo();
    CHECK(doc.data.bones.size() == bones);
    CHECK(doc.data.slots.size() == slots);
    // A bone with no side on the sample: a _mirror copy.
    const int head = doc.data.findBone("head");
    if (head > 0) {
        const auto r2 = doc.mirrorBones({head}, o);
        CHECK(r2.created >= 1);
        CHECK(doc.data.findBone("head_mirror") > 0);
        CHECK(validateSkeletonData(doc.data, why));
    }
}
