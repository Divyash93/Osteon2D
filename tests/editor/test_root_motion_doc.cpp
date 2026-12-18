// Root motion in the editor: Make In Place on the showcase walk, undo, Restore Travel, and the saved settings.
#include "../Test.h"
#include "Animation.h"
#include "Document.h"
#include "RootMotion.h"
#include <cmath>
#include <string>

using namespace osteon;

namespace {

float hipsValue(const Document& doc, int anim, int bone, int vi, float t) {
    for (const Timeline& tl : doc.data.animations[anim].timelines)
        if (tl.target == bone && tl.type == TimelineType::Translate) return timelineValue(tl, vi, t);
    return 0;
}

float travelX(const Document& doc, int anim, int bone) {
    float x, y;
    const Animation& a = doc.data.animations[anim];
    rootMotionDistance(a, bone, a.duration(), {true, false}, x, y);
    return x;
}

} // namespace

TEST(root_motion_make_in_place_with_undo) {
    Document doc;
    doc.keepRecent = false;
    std::string err;
    CHECK(doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err));
    const int walk = doc.data.findAnimation("walk");
    const int hips = doc.data.findBone("hips");
    CHECK(walk >= 0 && hips >= 0);
    if (walk < 0 || hips < 0) return;
    CHECK(doc.rootMotionBone(walk) == hips); // the first child of the root that moves
    // The showcase walk plays in place: give it a forward travel of 300 per loop first.
    const float duration = doc.data.animations[walk].duration();
    RootMotionCurve travel;
    travel.bone = hips;
    travel.duration = duration;
    travel.x.type = TimelineType::TranslateX;
    Key k0, k1;
    k1.time = duration;
    k1.v[0] = 300;
    travel.x.keys = {k0, k1};
    doc.data.animations[walk] = bakeRootMotion(doc.data.animations[walk], travel);
    CHECK_NEAR(travelX(doc, walk, hips), 300, 1e-2);
    std::vector<float> bob;
    for (int i = 0; i <= 20; i++) bob.push_back(hipsValue(doc, walk, hips, 1, duration * i / 20));

    doc.rootMotion["walk"].x = true;
    doc.rootMotion["walk"].y = false;
    const size_t undoBefore = doc.undoStack.size();
    CHECK(doc.makeRootMotionInPlace({walk}) == 1);
    CHECK(doc.undoStack.size() == undoBefore + 1); // one undo step
    CHECK_NEAR(travelX(doc, walk, hips), 0, 1e-2);
    for (int i = 0; i <= 20; i++) CHECK_NEAR(hipsValue(doc, walk, hips, 1, duration * i / 20), bob[i], 1e-3); // the bob stays
    const Document::RootMotionSetting& s = doc.rootMotion["walk"];
    CHECK(s.bone == "hips");
    float rx, ry;
    s.removed.sample(duration, rx, ry);
    CHECK_NEAR(rx, 300, 1e-2);
    CHECK(doc.makeRootMotionInPlace({walk}) == 0); // nothing left to take out

    // The settings and the removed travel are saved with the project.
    const std::string state = doc.editorState("");
    doc.rootMotion.clear();
    doc.applyEditorState(state);
    CHECK(doc.rootMotion.count("walk") == 1);
    doc.rootMotion["walk"].removed.sample(duration, rx, ry);
    CHECK_NEAR(rx, 300, 1e-2);

    doc.undo();
    CHECK_NEAR(travelX(doc, walk, hips), 300, 1e-2);
    doc.redo();
    CHECK_NEAR(travelX(doc, walk, hips), 0, 1e-2);
    CHECK(doc.restoreRootMotion(walk));
    CHECK_NEAR(travelX(doc, walk, hips), 300, 1e-2);
    for (int i = 0; i <= 20; i++) CHECK_NEAR(hipsValue(doc, walk, hips, 1, duration * i / 20), bob[i], 1e-3);

    // Renaming the animation keeps its settings.
    doc.selection = {Sel{SelType::Animation, walk, {}}};
    CHECK(doc.renameSelection("walk_forward"));
    CHECK(doc.rootMotion.count("walk_forward") == 1 && doc.rootMotion.count("walk") == 0);
}
