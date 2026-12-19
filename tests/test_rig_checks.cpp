// Circular constraints and features the game runtimes leave out (RigChecks.h).
#include "RigChecks.h"
#include "Test.h"

using namespace osteon;

namespace {

SkeletonData chain() { // root > a > b > hand, and target next to them
    SkeletonData d;
    const char* names[] = {"root", "a", "b", "hand", "target", "other"};
    const int parents[] = {-1, 0, 1, 2, 0, 0};
    for (int i = 0; i < 6; i++) { BoneData b; b.name = names[i]; b.parent = parents[i]; d.bones.push_back(b); }
    return d;
}

IkConstraintData ik(const char* name, std::vector<int> bones, int target) {
    IkConstraintData c;
    c.name = name; c.bones = std::move(bones); c.target = target;
    return c;
}

} // namespace

TEST(rig_checks_constraint_loops) {
    SkeletonData d = chain();
    d.ik.push_back(ik("arm", {1, 2}, 4));
    CHECK(findConstraintLoops(d).empty());
    // A target below the bones it pulls on follows them: a circle of one.
    d.ik.push_back(ik("self", {1, 2}, 3));
    auto loops = findConstraintLoops(d);
    CHECK(loops.size() == 1 && loops[0].size() == 1 && loops[0][0] == "self");
    // Two constraints that follow each other.
    d.ik.pop_back();
    TransformConstraintData t;
    t.name = "back"; t.bones = {4}; t.target = 3;
    d.transforms.push_back(t);
    loops = findConstraintLoops(d);
    CHECK(loops.size() == 1 && loops[0].size() == 2 && loops[0][0] == "arm" && loops[0][1] == "back");
    // One after the other is fine.
    d.transforms[0].bones = {5};
    CHECK(findConstraintLoops(d).empty());
    // A slider whose animation moves the bone that drives it.
    Animation an;
    an.name = "open";
    Timeline tl;
    tl.type = TimelineType::TranslateX; tl.target = 5;
    an.timelines.push_back(tl);
    d.animations.push_back(an);
    SliderConstraintData s;
    s.name = "slide"; s.animation = "open"; s.bone = 5;
    d.sliders.push_back(s);
    loops = findConstraintLoops(d);
    CHECK(loops.size() == 1 && loops[0][0] == "slide");
    d.sliders[0].bone = -1; // driven by its own time keys
    CHECK(findConstraintLoops(d).empty());
}

TEST(rig_checks_missing_in_games) {
    SkeletonData d = chain();
    d.ik.push_back(ik("arm", {1, 2}, 4));
    PhysicsConstraintData p;
    p.name = "hair"; p.bone = 3;
    d.physics.push_back(p);
    CHECK(missingInGameRuntimes(d).empty()); // IK and physics play in games
    for (const char* n : {"p1", "p2", "p3", "p4"}) { PathConstraintData c; c.name = n; d.paths.push_back(c); }
    TransformConstraintData t;
    t.name = "copy"; t.bones = {1}; t.target = 4;
    d.transforms.push_back(t);
    auto missing = missingInGameRuntimes(d);
    CHECK(missing.size() == 1);
    CHECK(missing[0].find("(p1, p2, p3, ...)") != std::string::npos);
    d.transforms[0].mapped = true;
    missing = missingInGameRuntimes(d);
    CHECK(missing.size() == 2 && missing[1].find("copy") != std::string::npos);
}
