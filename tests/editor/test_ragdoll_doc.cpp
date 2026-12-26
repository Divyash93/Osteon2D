// The ragdoll in the editor: undo, the project file, a renamed bone, the exported file, and a fall kept as an animation.
#include "../Test.h"
#include "Animation.h"
#include "Document.h"
#include "Util.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

using namespace osteon;

namespace {

bool open(Document& doc) {
    doc.keepRecent = false;
    std::string err;
    if (!doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err)) return false;
    return autoRagdoll(doc.data, doc.ragdoll, err);
}

std::string scratch(const char* name) {
    const auto dir = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::string s = dir.string();
    std::replace(s.begin(), s.end(), '\\', '/');
    return s;
}

} // namespace

TEST(ragdoll_undo_save_rename_export) {
    Document doc;
    CHECK(open(doc));
    CHECK(doc.ragdoll.bodies.size() == 16);
    const RagdollData made = doc.ragdoll;

    const Document::Extras before = doc.extras();
    doc.beginExtrasEdit("Ragdoll", before);
    doc.ragdoll.gravity = 77;
    doc.commitEdit();
    doc.undo();
    CHECK(doc.ragdoll == made);
    doc.redo();
    CHECK(doc.ragdoll.gravity == 77);
    doc.undo();

    // A renamed bone keeps its part.
    const std::string old = made.bodies.back().bone;
    doc.setMode(Mode::Setup);
    doc.selection = {{SelType::Bone, doc.data.findBone(old)}};
    CHECK(doc.renameSelection("renamed_bone"));
    CHECK(doc.ragdoll.find(old) < 0);
    CHECK(doc.ragdoll.find("renamed_bone") == (int)made.bodies.size() - 1);
    doc.undo();
    CHECK(doc.ragdoll == made);

    const std::string dir = scratch("osteon_ragdoll_doc");
    std::string err;
    CHECK(doc.saveProject(dir + "/hero.ost", err));
    Document again;
    again.keepRecent = false;
    CHECK(again.openFile(dir + "/hero.ost", err));
    CHECK(again.ragdoll.bodies.size() == made.bodies.size());
    CHECK(again.ragdoll == made);
    again.newProject();
    CHECK(again.ragdoll.empty());
    CHECK(again.exportRagdoll(dir + "/none.json", 1).empty());

    const std::string file = doc.exportRagdoll(dir + "/hero.json", 0.5f);
    CHECK(file == dir + "/hero.ragdoll.json");
    std::string text;
    CHECK(readTextFile(file, text));
    RagdollData half;
    CHECK(readRagdoll(text, half, err));
    CHECK(half.bodies.size() == made.bodies.size());
    CHECK_NEAR(half.gravity, made.gravity / 2, 0.01);
    CHECK_NEAR(half.bodies[0].length, made.bodies[0].length / 2, 0.01);
}

TEST(ragdoll_fall_becomes_an_animation) {
    Document doc;
    CHECK(open(doc));
    doc.setMode(Mode::Animate);
    doc.animation = doc.data.findAnimation("walk");
    CHECK(doc.animation >= 0);
    doc.time = 0.3f;
    doc.updatePose();

    Ragdoll rag(doc.data, doc.ragdoll);
    RagdollCollider ground;
    rag.colliders = {ground};
    doc.ragdollRun = &rag;
    rag.start(doc.sk, 200, 0);
    Document::RagdollTake take;
    doc.beginRagdollTake(take, doc.sk, rag);
    doc.addRagdollFrame(take, doc.sk, 0);
    CHECK(take.parts.size() == 16);
    std::vector<std::vector<Vec2>> seen; // where the bones were, every 1/30 s
    auto look = [&] { std::vector<Vec2> v; for (int b : take.parts) v.push_back({doc.sk.bones[b].worldX, doc.sk.bones[b].worldY}); seen.push_back(v); };
    look();
    float t = 0;
    for (int i = 1; i <= 360; i++) {
        doc.ragdollDelta = 1.0f / 60;
        t += doc.ragdollDelta;
        doc.updatePose();
        if (!rag.resting()) doc.addRagdollFrame(take, doc.sk, t);
        if (i % 2 == 0) look();
    }
    CHECK(rag.resting());
    // A pose computed again without time passing stays.
    doc.updatePose();
    CHECK_NEAR(doc.sk.bones[take.parts[0]].worldY, seen.back()[0].y, 1e-3);

    doc.ragdollRun = nullptr;
    doc.sk.overrides.clear();
    const size_t undo = doc.undoStack.size(), count = doc.data.animations.size();
    const int a = doc.bakeRagdoll(take, "ragdoll");
    CHECK(a == (int)count);
    CHECK(doc.undoStack.size() == undo + 1);
    if (a < 0) return;
    const float len = doc.data.animations[a].duration();
    CHECK(len > 0.5f && len < 6);
    size_t keys = 0;
    for (const Timeline& tl : doc.data.animations[a].timelines) keys += tl.keys.size();
    std::printf("  ragdoll animation: %.2f s, %zu keys\n", len, keys);
    float worst = 0;
    for (size_t f = 0; f < seen.size(); f++) {
        doc.time = std::min(len, f / 30.0f);
        doc.updatePose();
        for (size_t i = 0; i < take.parts.size(); i++)
            worst = std::max(worst, std::hypot(doc.sk.bones[take.parts[i]].worldX - seen[f][i].x, doc.sk.bones[take.parts[i]].worldY - seen[f][i].y));
    }
    std::printf("  farthest from what was seen: %.2f units\n", worst);
    CHECK(worst < 25); // about 1000 tall
    doc.undo();
    CHECK(doc.data.animations.size() == count);
    CHECK(doc.bakeRagdoll(Document::RagdollTake(), "x") == -1);
}
