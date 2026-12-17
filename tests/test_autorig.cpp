#include "Test.h"
#include "AutoRig.h"
#include <cmath>
#include <map>

using namespace osteon;

// A part from a PSD layer rectangle (pixels, y down) on a 2000 x 2000 canvas, placed like Import PSD (centre at 0, y up).
static AutoRigPart psdPart(const char* name, float l, float t, float r, float b) {
    return {name, l - 1000, 1000 - b, r - 1000, 1000 - t};
}

// The layers of a real hand-made character file, names as the artist typed them (T pose, arms out).
static std::vector<AutoRigPart> character() {
    return {
        psdPart("head", 891, 591, 1119, 819),           psdPart("left eye", 933, 684, 975, 726),
        psdPart("right eye", 1027, 684, 1069, 726),     psdPart("hair 1", 916, 487, 1129, 668),
        psdPart("hair 2", 909, 417, 1045, 663),         psdPart("hair 3", 923, 566, 1130, 672),
        psdPart("neck", 994, 819, 1017, 851),           psdPart("thai left", 930, 1193, 957, 1404),
        psdPart("left ankle leg", 932, 1384, 971, 1583), psdPart("right leg", 1049, 1193, 1076, 1404),
        psdPart("right ankle leg", 1051, 1384, 1090, 1583), psdPart("rightshoulder", 1034, 876, 1245, 935),
        psdPart("right hand", 1223, 911, 1422, 964),    psdPart("Gradient Fill 1 copy", 883, 832, 1127, 1200),
        psdPart("left shoulder", 750, 899, 959, 971),   psdPart("left hand", 578, 946, 771, 1028),
    };
}

static int partIndex(const std::vector<AutoRigPart>& parts, const std::string& name) {
    for (size_t i = 0; i < parts.size(); i++) if (parts[i].name == name) return (int)i;
    return -1;
}

static std::string parentPartName(const std::vector<AutoRigPart>& parts, const AutoRigPlan& plan, const std::string& name) {
    int p = plan.partParent[partIndex(parts, name)];
    return p < 0 ? "" : parts[p].name;
}

TEST(autorig_character_hierarchy) {
    auto parts = character();
    AutoRigPlan plan = planAutoRig(parts);
    CHECK(plan.error.empty());
    CHECK(plan.torso == partIndex(parts, "Gradient Fill 1 copy")); // unnamed torso: biggest part in the middle
    CHECK(parentPartName(parts, plan, "neck") == "Gradient Fill 1 copy");
    CHECK(parentPartName(parts, plan, "head") == "neck");
    CHECK(parentPartName(parts, plan, "hair 1") == "head");
    CHECK(parentPartName(parts, plan, "hair 2") == "head");
    CHECK(parentPartName(parts, plan, "hair 3") == "head");
    CHECK(parentPartName(parts, plan, "rightshoulder") == "Gradient Fill 1 copy");
    CHECK(parentPartName(parts, plan, "right hand") == "rightshoulder");
    CHECK(parentPartName(parts, plan, "left shoulder") == "Gradient Fill 1 copy");
    CHECK(parentPartName(parts, plan, "left hand") == "left shoulder");
    CHECK(parentPartName(parts, plan, "thai left") == "Gradient Fill 1 copy");
    CHECK(parentPartName(parts, plan, "left ankle leg") == "thai left");
    CHECK(parentPartName(parts, plan, "right ankle leg") == "right leg");
    // Eyes ride on the head's bone.
    const int headBone = plan.partBone[partIndex(parts, "head")];
    CHECK(plan.partBone[partIndex(parts, "left eye")] == headBone);
    CHECK(plan.partBone[partIndex(parts, "right eye")] == headBone);
    // hips, torso, then one bone per part with a bone: 16 parts - 2 eyes - the torso.
    CHECK(plan.bones.size() == 2 + 13);
    CHECK(plan.bones[0].name == "hips" && plan.bones[0].parent == -1);
    CHECK(plan.bones[1].name == "torso" && plan.bones[1].parent == 0);
    for (size_t i = 0; i < plan.bones.size(); i++) CHECK(plan.bones[i].parent < (int)i); // parents first
    // Legs hang from the hips, arms and neck from the torso.
    CHECK(plan.bones[plan.partBone[partIndex(parts, "thai left")]].parent == 0);
    CHECK(plan.bones[plan.partBone[partIndex(parts, "right leg")]].parent == 0);
    CHECK(plan.bones[plan.partBone[partIndex(parts, "left shoulder")]].parent == 1);
    CHECK(plan.bones[plan.partBone[partIndex(parts, "neck")]].parent == 1);
}

TEST(autorig_character_bone_geometry) {
    auto parts = character();
    AutoRigPlan plan = planAutoRig(parts);
    auto bone = [&](const char* part) { return plan.bones[plan.partBone[partIndex(parts, part)]]; };
    // The thigh starts at the bottom of the torso (hip) and points down to the knee.
    AutoRigBone thigh = bone("thai left");
    CHECK_NEAR(thigh.start.y, 1000 - 1200 + 0, 25);
    CHECK_NEAR(thigh.end.y, 1000 - 1404, 1);
    CHECK(std::fabs(thigh.end.x - thigh.start.x) < 1);
    // The right arm points right, the forearm starts where the upper arm ends.
    AutoRigBone upper = bone("rightshoulder"), fore = bone("right hand");
    CHECK(upper.end.x > upper.start.x + 100);
    CHECK_NEAR(upper.end.x, 1245 - 1000, 1);
    CHECK(fore.start.x > 1223 - 1000 - 1 && fore.start.x < 1245 - 1000 + 1);
    CHECK_NEAR(fore.end.x, 1422 - 1000, 1);
    // The left arm points left. The head points up from the neck.
    CHECK(bone("left hand").end.x < bone("left hand").start.x - 100);
    AutoRigBone head = bone("head");
    CHECK_NEAR(head.start.y, 1000 - 819, 25);
    CHECK_NEAR(head.end.y, 1000 - 591, 1);
}

TEST(autorig_leg_and_arm_ik) {
    auto parts = character();
    AutoRigPlan legs = planAutoRig(parts);
    CHECK(legs.ik.size() == 2);
    for (auto& k : legs.ik) {
        CHECK(legs.bones[k.lower].parent == k.upper);
        CHECK(legs.bones[k.upper].parent == 0); // hips
        CHECK_NEAR(k.target.y, legs.bones[k.lower].end.y, 1e-3);
    }
    AutoRigOptions o;
    o.legIk = false;
    o.armIk = true;
    AutoRigPlan arms = planAutoRig(parts, o);
    CHECK(arms.ik.size() == 2); // the neck + head chain is not an arm
    for (auto& k : arms.ik) CHECK(arms.bones[k.upper].parent == 1);
}

TEST(autorig_named_torso_and_details) {
    // A named body wins over a bigger unnamed part, a face detail rides on the part under it, and a part with no
    // contact still joins (to the nearest part).
    std::vector<AutoRigPart> parts = {
        {"cape", -80, -60, 80, 90}, {"Body", -40, -50, 40, 60}, {"Head", -30, 60, 30, 120},
        {"mouth", -10, 70, 10, 80}, {"floating orb", 200, 200, 220, 220},
    };
    AutoRigPlan plan = planAutoRig(parts);
    CHECK(plan.torso == 1);
    CHECK(plan.bones[1].name == "Body");
    CHECK(plan.partBone[3] == plan.partBone[2]);
    CHECK(plan.partParent[4] >= 0);
    CHECK(plan.partBone[4] >= 2);
}

TEST(autorig_single_part_and_empty) {
    AutoRigPlan none = planAutoRig({});
    CHECK(!none.error.empty());
    AutoRigPlan one = planAutoRig({{"blob", 0, 0, 10, 10}});
    CHECK(one.error.empty());
    CHECK(one.torso == 0);
    CHECK(one.bones.size() == 2);
    CHECK(one.partBone[0] == 1);
}

// A side-view character drawn in overlapping layers (a cape behind and in front, arms hanging over the body, legs side by
// side), names as the artist typed them.
static std::vector<AutoRigPart> sideView() {
    return {
        psdPart("right hand back", 1044, 836, 1140, 1174), psdPart("cloth back", 751, 805, 1211, 1355),
        psdPart("right leg", 1042, 1028, 1141, 1532),     psdPart("left leg", 877, 1019, 1084, 1532),
        psdPart("head", 782, 512, 1180, 808),             psdPart("eyes", 1105, 632, 1131, 689),
        psdPart("front", 1002, 778, 1211, 1150),          psdPart("left hand", 954, 824, 1050, 1163),
        psdPart("top cloth", 591, 756, 1105, 1306),
    };
}

TEST(autorig_side_view_layered_character) {
    auto parts = sideView();
    AutoRigPlan plan = planAutoRig(parts);
    CHECK(plan.torso == partIndex(parts, "front")); // not the big cape
    const char* fromTorso[] = {"right hand back", "left hand", "head", "cloth back", "top cloth", "right leg", "left leg"};
    for (const char* p : fromTorso) CHECK(parentPartName(parts, plan, p) == "front");
    auto bone = [&](const char* part) { return plan.bones[plan.partBone[partIndex(parts, part)]]; };
    CHECK(bone("right leg").parent == 0 && bone("left leg").parent == 0); // legs on the hips
    CHECK(bone("left hand").parent == 1 && bone("head").parent == 1 && bone("top cloth").parent == 1);
    CHECK(plan.partBone[partIndex(parts, "eyes")] == plan.partBone[partIndex(parts, "head")]);
    // Arms and legs hang down from their top ends; the head stands up from the neck end; the cape pivots at the top.
    CHECK_NEAR(bone("left hand").start.y, 1000 - 824, 1);
    CHECK(bone("left hand").end.y < bone("left hand").start.y - 300);
    CHECK_NEAR(bone("left leg").start.y, 1000 - 1019, 1);
    CHECK(bone("head").end.y > bone("head").start.y + 250);
    CHECK(std::fabs(bone("head").end.x - bone("head").start.x) < 1);
    CHECK_NEAR(bone("top cloth").start.y, 1000 - 756, 1);
    CHECK(bone("top cloth").end.x < bone("top cloth").start.x - 300); // trails behind
    CHECK(plan.bones.size() == 2 + 7);
    CHECK(plan.ik.empty()); // one-part legs
}
