// The project's state machine: saved in the editor block, kept in step with animation renames, written on export.
#include "../Test.h"
#include "Document.h"
#include "Util.h"
#include <cstdio>
#include <string>

using namespace osteon;

namespace {

bool openShowcase(Document& doc) {
    doc.keepRecent = false;
    std::string err;
    return doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err) && doc.data.animations.size() >= 2;
}

StateMachine machineFor(const SkeletonData& d) {
    StateMachine m;
    m.params = {{"speed", SmParamType::Float, 0}, {"attack", SmParamType::Trigger, 0}};
    SmState a; a.name = "A"; a.animation = d.animations[0].name; a.x = 10; a.y = 20;
    SmState b; b.name = "B"; b.animation = d.animations[1].name; b.loop = false;
    m.states = {a, b};
    m.entry = "A";
    SmTransition t; t.from = "A"; t.to = "B"; t.conditions = {{"speed", SmOp::Greater, 0.5f}}; t.mix = 0.3f;
    SmTransition any; any.anyState = true; any.to = "A"; any.conditions = {{"attack", SmOp::Triggered, 0}};
    m.transitions = {t, any};
    return m;
}

} // namespace

TEST(state_machine_saved_with_the_project) {
    Document doc;
    if (!openShowcase(doc)) { CHECK(false); return; }
    CHECK(doc.stateMachine.empty());
    doc.stateMachine = machineFor(doc.data);
    const std::string want = writeStateMachine(doc.stateMachine);
    const std::string path = test::tempPath("osteon_state_machine_test.ost");
    std::string err;
    CHECK(doc.saveProject(path, err));
    Document back;
    back.keepRecent = false;
    CHECK(back.openFile(path, err));
    CHECK(writeStateMachine(back.stateMachine) == want);
    // A new project and a project without a machine have none.
    back.newProject();
    CHECK(back.stateMachine.empty());
    Document other;
    if (openShowcase(other)) CHECK(other.stateMachine.empty());
    // A damaged block is dropped, the rest of the project still loads.
    Document bad;
    bad.keepRecent = false;
    bad.applyEditorState("{\"stateMachine\": {\"states\": [{\"name\": \"A\"}, {\"name\": \"A\"}]}, \"loop\": false}");
    CHECK(bad.stateMachine.empty());
    CHECK(!bad.loop);
    std::remove(path.c_str());
}

TEST(state_machine_undo_and_redo) {
    Document doc;
    if (!openShowcase(doc)) { CHECK(false); return; }
    doc.undoStack.clear();
    const StateMachine full = machineFor(doc.data);
    doc.stateMachine = full;
    const std::string fullText = writeStateMachine(full);

    // Deleting a state takes its arrows with it; undo brings all of it back, redo deletes it again.
    doc.stateMachine.removeState(1);
    const std::string without = writeStateMachine(doc.stateMachine);
    CHECK(without != fullText);
    doc.beginMachineEdit("State machine", full);
    doc.commitEdit();
    CHECK(doc.undoStack.size() == 1);
    doc.undo();
    CHECK(writeStateMachine(doc.stateMachine) == fullText);
    doc.redo();
    CHECK(writeStateMachine(doc.stateMachine) == without);
    doc.undo();

    // A drag is many small changes and one step.
    for (int i = 0; i < 5; i++) {
        const StateMachine before = doc.stateMachine;
        doc.stateMachine.states[0].x += 10;
        doc.beginMachineEdit("State machine", before);
    }
    doc.commitEdit();
    CHECK(doc.undoStack.size() == 1);
    CHECK(!doc.canRedo());
    doc.undo();
    CHECK(doc.stateMachine.states[0].x == 10);

    // A gesture that ends where it began is no step.
    doc.beginMachineEdit("State machine", doc.stateMachine);
    doc.commitEdit();
    CHECK(!doc.canUndo());

    // Other edits leave the machine alone, in one shared history.
    doc.checkpoint("Bone");
    doc.data.bones[0].x += 5;
    doc.undo();
    CHECK(writeStateMachine(doc.stateMachine) == fullText);
}

TEST(undoing_an_animation_rename_also_renames_it_back_in_the_state_machine) {
    Document doc;
    if (!openShowcase(doc)) { CHECK(false); return; }
    doc.stateMachine = machineFor(doc.data);
    const std::string old = doc.data.animations[0].name;
    doc.selection = {{SelType::Animation, 0, ""}};
    CHECK(doc.renameSelection("renamed_for_undo"));
    doc.undo();
    CHECK(doc.data.animations[0].name == old);
    CHECK(doc.stateMachine.states[0].animation == old);
    doc.redo();
    CHECK(doc.stateMachine.states[0].animation == "renamed_for_undo");
}

TEST(state_machine_follows_animation_renames) {
    Document doc;
    if (!openShowcase(doc)) { CHECK(false); return; }
    doc.stateMachine = machineFor(doc.data);
    const std::string old = doc.data.animations[0].name;
    doc.selection = {{SelType::Animation, 0, ""}};
    CHECK(doc.renameSelection("renamed_for_test"));
    CHECK(doc.stateMachine.states[0].animation == "renamed_for_test");
    CHECK(doc.stateMachine.states[1].animation == doc.data.animations[1].name);
    // The project keeps the new name.
    const std::string path = test::tempPath("osteon_state_machine_rename.ost");
    std::string err;
    CHECK(doc.saveProject(path, err));
    Document back;
    back.keepRecent = false;
    CHECK(back.openFile(path, err));
    CHECK(back.stateMachine.states.size() == 2 && back.stateMachine.states[0].animation == "renamed_for_test");
    CHECK(back.data.findAnimation("renamed_for_test") >= 0 && back.data.findAnimation(old) < 0);
    std::remove(path.c_str());
}

TEST(state_machine_written_next_to_export) {
    Document doc;
    if (!openShowcase(doc)) { CHECK(false); return; }
    const std::string json = test::tempPath("osteon_sm_export.json");
    CHECK(doc.exportStateMachine(json).empty()); // no machine: nothing written
    doc.stateMachine = machineFor(doc.data);
    const std::string written = doc.exportStateMachine(json);
    CHECK(written == test::tempPath("osteon_sm_export.states.json"));
    std::string text, err;
    CHECK(readTextFile(written, text));
    StateMachine back;
    CHECK(readStateMachine(text, back, err));
    CHECK(back.states.size() == 2 && back.transitions.size() == 2);
    CHECK(text.find("\"mixes\"") != std::string::npos);
    std::remove(written.c_str());
}
