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
    r.path = first; r.x = 12; r.scale = 0.5f; r.opacity = 0.3f; r.front = true; r.startFrame = 4;
    doc.references.push_back(r);
    doc.audioTracks["walk"] = {normalizePath((dir / "voice.wav").string()), 0.25f, 0.8f, false};
    doc.previewLayers.push_back({"idle", 0.4f, true, false});
    std::string err;
    const std::string path = normalizePath((dir / "proj.ost").string());
    CHECK(doc.saveProject(path, err));
    Document back;
    back.keepRecent = false;
    CHECK(back.openFile(path, err));
    CHECK(back.references.size() == 1 && back.audioTracks.size() == 1 && back.previewLayers.size() == 1);
    if (back.references.size() == 1) {
        auto& b = back.references[0];
        CHECK(b.kind == r.kind && b.path == r.path && b.x == 12 && b.scale == 0.5f && b.front && b.startFrame == 4);
    }
    if (back.audioTracks.count("walk")) CHECK(back.audioTracks["walk"].offset == 0.25f && back.audioTracks["walk"].volume == 0.8f);
    if (!back.previewLayers.empty()) CHECK(back.previewLayers[0].animation == "idle" && back.previewLayers[0].additive && !back.previewLayers[0].on);
    // Renaming the animation carries its audio track and layers along.
    back.select({SelType::Animation, back.data.findAnimation("walk"), ""});
    back.renameSelection("stroll");
    CHECK(back.audioTracks.count("stroll") == 1 && back.audioTracks.count("walk") == 0);
    fs::remove_all(dir);
}
