// Animating tools on the sample character: mirror (and the other tools of the same batch as they are added).
#include "../Test.h"
#include "Animation.h"
#include "Document.h"
#include "Util.h"
#include <cmath>
#include <filesystem>

using namespace osteon;

static bool openSample(Document& doc) {
    doc.keepRecent = false;
    std::string err;
    if (!doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err)) { test::fail(__FILE__, __LINE__, "cannot open the sample: " + err); return false; }
    return true;
}

TEST(mirror_walk_of_the_sample_swaps_front_and_back) {
    Document doc;
    if (!openSample(doc)) return;
    doc.setMode(Mode::Animate);
    doc.animation = doc.data.findAnimation("walk");
    const int front = doc.data.findBone("arm_upper_front"), back = doc.data.findBone("arm_upper_back");
    CHECK(front >= 0 && back >= 0);
    const Animation original = *doc.currentAnimation();
    const size_t count = doc.data.animations.size();
    MirrorOptions o;
    CHECK(doc.mirror(1, o, false) > 0);
    CHECK(doc.data.animations.size() == count + 1);
    const Animation& m = *doc.currentAnimation();
    CHECK(m.name == "walk mirrored");
    const Timeline* origFront = const_cast<Animation&>(original).find(TimelineType::Rotate, front);
    const Timeline* mirBack = const_cast<Animation&>(m).find(TimelineType::Rotate, back);
    CHECK(origFront && mirBack);
    if (!origFront || !mirBack) return;
    if (origFront && mirBack)
        for (float t = 0; t < original.duration(); t += 0.1f) CHECK_NEAR(timelineValue(*mirBack, 0, t), timelineValue(*origFront, 0, t), 1e-4);
    doc.undo();
    CHECK(doc.data.animations.size() == count);

    // The pose at one frame, only for the selected arm (and its partner).
    doc.animation = doc.data.findAnimation("walk");
    doc.setTime(0.2f);
    doc.clearSelection();
    doc.select({SelType::Bone, front, ""});
    const float wantFront = timelineValue(*doc.currentAnimation()->find(TimelineType::Rotate, back), 0, 0.2f);
    CHECK(doc.mirror(0, o, true) == 2);
    CHECK_NEAR(timelineValue(*doc.currentAnimation()->find(TimelineType::Rotate, front), 0, 0.2f), wantFront, 1e-4);
}

TEST(animation_layers_pose_unkeyed_bones_and_bake_them_in) {
    Document doc;
    if (!openSample(doc)) return;
    doc.setMode(Mode::Animate);
    // An animation that only turns the head; walk plays under it.
    doc.animation = doc.createAnimation("look");
    const int head = doc.data.findBone("head"), arm = doc.data.findBone("arm_upper_front");
    CHECK(head >= 0 && arm >= 0);
    if (head < 0 || arm < 0) return;
    Timeline& tl = doc.currentAnimation()->get(TimelineType::Rotate, head);
    tl.setKey(0).v[0] = 0;
    tl.setKey(1).v[0] = 30;
    Animation walk = doc.data.animations[doc.data.findAnimation("walk")]; // a copy: baking adds to the list
    const float t = 0.3f;
    const float walkArm = timelineValue(*walk.find(TimelineType::Rotate, arm), 0, t);
    doc.previewLayers.push_back({"walk", 1, false, true});
    doc.setTime(t);
    doc.updatePose();
    CHECK_NEAR(doc.sk.bones[arm].rotation, doc.data.bones[arm].rotation + walkArm, 1e-3); // from the layer
    CHECK_NEAR(doc.sk.bones[head].rotation, doc.data.bones[head].rotation + 9, 1e-3);     // from the edited animation
    // Half a layer: half the walk's arm swing.
    doc.previewLayers[0].alpha = 0.5f;
    doc.updatePose();
    CHECK_NEAR(doc.sk.bones[arm].rotation, doc.data.bones[arm].rotation + walkArm / 2, 1e-3);
    doc.previewLayers[0].alpha = 1;
    // Bake: one animation that shows the same without layers.
    const size_t count = doc.data.animations.size();
    CHECK(doc.bakeLayers("look walk") >= 0);
    CHECK(doc.data.animations.size() == count + 1);
    CHECK(doc.currentAnimation()->name == "look walk");
    doc.previewLayers.clear();
    for (float x : {0.1f, 0.3f, 0.75f}) {
        doc.setTime(x);
        doc.updatePose();
        CHECK_NEAR(doc.sk.bones[arm].rotation, doc.data.bones[arm].rotation + timelineValue(*walk.find(TimelineType::Rotate, arm), 0, x), 0.6);
        CHECK_NEAR(doc.sk.bones[head].rotation, doc.data.bones[head].rotation + 30 * x, 0.6);
    }
    doc.undo();
    CHECK(doc.data.animations.size() == count);
}

TEST(animation_layer_mask_limits_the_layer_to_its_bones) {
    Document doc;
    if (!openSample(doc)) return;
    doc.setMode(Mode::Animate);
    doc.animation = doc.createAnimation("look");
    const int arm = doc.data.findBone("arm_upper_front");
    CHECK(arm > 0);
    if (arm <= 0) return;
    const Animation walk = doc.data.animations[doc.data.findAnimation("walk")];
    doc.previewLayers.push_back({"walk", 1, false, true, {"arm_upper_front"}});
    doc.setTime(0.3f);
    doc.updatePose();
    bool others = false, moved = std::fabs(doc.sk.bones[arm].rotation - doc.data.bones[arm].rotation) > 0.1f;
    for (int b = 0; b < (int)doc.data.bones.size(); b++) {
        bool inside = false;
        for (int p = b; p >= 0; p = doc.data.bones[p].parent) inside |= p == arm;
        if (!inside) others |= std::fabs(doc.sk.bones[b].rotation - doc.data.bones[b].rotation) > 1e-3f;
    }
    CHECK(moved && !others);
    // A renamed bone stays in the mask, also after undo and redo.
    doc.select({SelType::Bone, arm, ""});
    CHECK(doc.renameSelection("upper"));
    CHECK(doc.previewLayers[0].bones[0] == "upper");
    doc.undo();
    CHECK(doc.previewLayers[0].bones[0] == "arm_upper_front");
    doc.redo();
    CHECK(doc.previewLayers[0].bones[0] == "upper");
    // So does a renamed animation.
    doc.select({SelType::Animation, doc.data.findAnimation("walk"), ""});
    CHECK(doc.renameSelection("stroll"));
    doc.undo();
    CHECK(doc.previewLayers[0].animation == "walk");
}

TEST(layers_references_and_audio_are_undone_like_everything_else) {
    Document doc;
    if (!openSample(doc)) return;
    doc.setMode(Mode::Animate);
    doc.animation = doc.createAnimation("wave");
    const int wave = doc.animation;
    auto change = [&](auto&& f) { const Document::Extras before = doc.extras(); f(); doc.beginExtrasEdit("change", before); doc.commitEdit(); };
    change([&] { doc.previewLayers.push_back({"walk", 1, false, true}); });
    change([&] { doc.references.push_back({}); });
    change([&] { doc.audioTracks["wave"].volume = 0.5f; });
    change([&] { doc.rootMotion["wave"].y = true; });
    const size_t steps = doc.undoStack.size();
    change([&] {}); // nothing changed: no step
    CHECK(doc.undoStack.size() == steps);
    doc.undo();
    CHECK(!doc.rootMotion["wave"].y && doc.audioTracks.size() == 1);
    doc.undo();
    CHECK(doc.audioTracks.empty() && doc.references.size() == 1);
    doc.undo();
    CHECK(doc.references.empty() && doc.previewLayers.size() == 1);
    doc.undo();
    CHECK(doc.previewLayers.empty());
    for (int i = 0; i < 4; i++) doc.redo();
    CHECK(doc.previewLayers.size() == 1 && doc.references.size() == 1 && doc.audioTracks.size() == 1 && doc.rootMotion["wave"].y);
    // An empty animation plays as long as the layer under it.
    CHECK_NEAR(doc.playDuration(), doc.data.animations[doc.data.findAnimation("walk")].duration(), 1e-5);
    // Undoing a bake goes back to the animation it came from, with its layers on again.
    CHECK(doc.bakeLayers("wave walk") >= 0);
    CHECK(!doc.previewLayers[0].on && doc.animation != wave);
    doc.undo();
    CHECK(doc.previewLayers[0].on && doc.animation == wave);
}

TEST(pose_library_saves_applies_and_undoes) {
    Document doc;
    if (!openSample(doc)) return;
    CHECK(doc.savePose("nope", false) == -1); // Setup mode
    doc.setMode(Mode::Animate);
    doc.animation = doc.createAnimation("poses");
    doc.autoKey = true;
    const int head = doc.data.findBone("head"), arm = doc.data.findBone("arm_upper_front");
    CHECK(head > 0 && arm > 0);
    if (head <= 0 || arm <= 0) return;
    const float h0 = doc.data.bones[head].rotation, a0 = doc.data.bones[arm].rotation;
    doc.setTime(0);
    doc.updatePose();
    auto turn = [&](int b, float by) {
        Document::LocalPose p = doc.bonePose(b);
        p.rotation = doc.data.bones[b].rotation + by;
        doc.setBonePose(b, p, (int)Channel::Rotate);
        doc.updatePose();
    };
    turn(head, 20);
    turn(arm, 170);
    const int i = doc.savePose("hello", false);
    CHECK(i == 0 && doc.savePose("hello", false) == 1);
    CHECK(doc.poses.size() == 2 && doc.poses[1].name == "hello 2");
    doc.deletePose(1);
    doc.undo();
    CHECK(doc.poses.size() == 2);
    doc.redo();
    CHECK(doc.poses.size() == 1);
    // Another animation: half of it, then all of it; the arm goes the short way from -170 to 170.
    doc.animation = doc.createAnimation("other");
    doc.setTime(0.5f);
    doc.updatePose();
    turn(arm, -170);
    CHECK(doc.applySavedPose(0, 0.5f, false) == (int)doc.data.bones.size());
    CHECK_NEAR(doc.sk.bones[head].rotation, h0 + 10, 1e-2);
    CHECK_NEAR(doc.sk.bones[arm].rotation, a0 - 180, 1e-2);
    CHECK(doc.currentAnimation()->timelines.size() == 2); // only what the pose moves is keyed
    doc.undo();
    doc.updatePose();
    CHECK_NEAR(doc.sk.bones[head].rotation, h0, 1e-2);
    doc.select({SelType::Bone, head, ""});
    CHECK(doc.applySavedPose(0, 1, true) == 1);
    CHECK_NEAR(doc.sk.bones[head].rotation, h0 + 20, 1e-2);
    // Without Auto Key the pose is only shown, until it is keyed: one undo step, and it stays when the time changes.
    doc.autoKey = false;
    doc.animation = doc.createAnimation("by hand");
    doc.setTime(0.5f);
    doc.updatePose();
    CHECK(!doc.keyPending());
    CHECK(doc.applySavedPose(0, 1, false) > 0 && !doc.pending.empty() && doc.currentAnimation()->timelines.empty());
    CHECK(doc.keyPending() && doc.pending.empty());
    doc.setTime(0);
    doc.setTime(0.5f);
    doc.updatePose();
    CHECK_NEAR(doc.sk.bones[head].rotation, h0 + 20, 1e-2);
    doc.undo();
    CHECK(doc.currentAnimation()->timelines.empty());
    // Saved with the project; a renamed bone stays in the pose and a deleted one is left out.
    CHECK(doc.renameSelection("skull"));
    Document back;
    back.data = doc.data;
    back.applyEditorState(doc.editorState());
    CHECK(back.poses.size() == 1);
    if (back.poses.size() == 1) {
        CHECK(back.poses[0].bones.size() == doc.data.bones.size() && back.poses[0].bones[head].bone == "skull");
        CHECK_NEAR(back.poses[0].bones[head].rotation, 20, 1e-2);
    }
    doc.deleteSelection();
    CHECK(doc.applySavedPose(0, 1, false) < (int)back.data.bones.size());
}

TEST(references_audio_and_layers_are_saved_with_the_project) {
    namespace fs = std::filesystem;
    Document doc;
    if (!openSample(doc)) return;
    const fs::path dir = fs::temp_directory_path() / "osteon_animtools_test";
    fs::remove_all(dir);
    fs::create_directories(dir);
    // An image sequence next to the project.
    for (int i : {3, 1, 2, 10}) writeTextFile((dir / ("run_" + std::to_string(i) + ".png")).string(), "x");
    writeTextFile((dir / "run_notes.png").string(), "x");
    const std::string first = normalizePath((dir / "run_2.png").string());
    auto seq = Document::imageSequence(first);
    CHECK(seq.size() == 4);
    if (seq.size() == 4) CHECK(fileName(seq[0]) == "run_1.png" && fileName(seq[3]) == "run_10.png");
    Document::ReferenceLayer r;
    r.kind = Document::ReferenceLayer::Kind::Sequence;
    r.path = first; r.x = 12; r.scale = 0.5f; r.stretch = 1.5f; r.opacity = 0.3f; r.front = true; r.startFrame = 4;
    doc.references.push_back(r);
    doc.audioTracks["walk"] = {normalizePath((dir / "voice.wav").string()), 0.25f, 0.8f, false};
    doc.previewLayers.push_back({"idle", 0.4f, true, false, {"head"}});
    std::string err;
    const std::string path = normalizePath((dir / "proj.ost").string());
    CHECK(doc.saveProject(path, err));
    Document back;
    back.keepRecent = false;
    CHECK(back.openFile(path, err));
    CHECK(back.references.size() == 1 && back.audioTracks.size() == 1 && back.previewLayers.size() == 1);
    if (back.references.size() == 1) {
        auto& b = back.references[0];
        CHECK(b.kind == r.kind && b.path == r.path && b.x == 12 && b.scale == 0.5f && b.stretch == 1.5f && b.front && b.startFrame == 4);
    }
    if (back.audioTracks.count("walk")) CHECK(back.audioTracks["walk"].offset == 0.25f && back.audioTracks["walk"].volume == 0.8f);
    if (!back.previewLayers.empty()) CHECK(back.previewLayers[0].animation == "idle" && back.previewLayers[0].additive && !back.previewLayers[0].on && back.previewLayers[0].bones == std::vector<std::string>{"head"});
    // Renaming the animation carries its audio track and layers along.
    back.select({SelType::Animation, back.data.findAnimation("walk"), ""});
    back.renameSelection("stroll");
    CHECK(back.audioTracks.count("stroll") == 1 && back.audioTracks.count("walk") == 0);
    fs::remove_all(dir);
}
