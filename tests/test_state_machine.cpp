// Animation state machines: transitions, triggers, exit times, Any State, mixes, JSON and the blend pose.
#include "Test.h"
#include "StateMachine.h"
#include <string>

using namespace osteon;

namespace {

/** One root bone; each animation holds the bone's rotation at a constant value for `duration` seconds. */
SkeletonData makeData() {
    SkeletonData d;
    BoneData root;
    root.name = "root";
    d.bones.push_back(root);
    d.defaultSkin();
    auto add = [&](const char* name, float rot, float duration) {
        Animation a;
        a.name = name;
        Timeline t;
        t.type = TimelineType::Rotate;
        t.target = 0;
        Key k0; k0.v[0] = rot;
        Key k1; k1.time = duration; k1.v[0] = rot;
        t.keys = {k0, k1};
        a.timelines.push_back(t);
        d.animations.push_back(a);
    };
    add("idle", 10, 1);
    add("walk", 50, 0.5f);
    add("jump", 90, 1);
    return d;
}

StateMachine makeMachine() {
    StateMachine m;
    m.params = {{"speed", SmParamType::Float, 0}, {"jump", SmParamType::Trigger, 0}, {"grounded", SmParamType::Bool, 1}};
    SmState idle; idle.name = "Idle"; idle.animation = "idle";
    SmState walk; walk.name = "Walk"; walk.animation = "walk";
    SmState jump; jump.name = "Jump"; jump.animation = "jump"; jump.loop = false;
    m.states = {idle, walk, jump};
    m.entry = "Idle";
    SmTransition t1; t1.from = "Idle"; t1.to = "Walk"; t1.conditions = {{"speed", SmOp::Greater, 0.1f}}; t1.mix = 0.25f;
    SmTransition t2; t2.from = "Walk"; t2.to = "Idle"; t2.conditions = {{"speed", SmOp::Less, 0.1f}}; t2.mix = 0.1f;
    SmTransition t3; t3.anyState = true; t3.to = "Jump"; t3.conditions = {{"jump", SmOp::Triggered, 0}}; t3.mix = 0;
    SmTransition t4; t4.from = "Jump"; t4.to = "Idle"; t4.hasExitTime = true; t4.exitTime = 1; t4.mix = 0.2f;
    m.transitions = {t1, t2, t3, t4};
    return m;
}

float rootRotation(const SkeletonData& d, AnimationState& st) {
    Skeleton sk(d);
    sk.setToSetupPose();
    st.apply(sk);
    return sk.bones[0].rotation;
}

} // namespace

TEST(state_machine_starts_in_entry_and_follows_conditions) {
    SkeletonData d = makeData();
    StateMachine m = makeMachine();
    AnimationState st(&d);
    StateMachineRunner r(&m);
    r.reset();
    r.update(0.016f, st);
    CHECK(r.currentState() == "Idle");
    CHECK(r.activeTransition() == -1);
    CHECK_NEAR(rootRotation(d, st), 10, 1e-3);
    for (int i = 0; i < 10; i++) r.update(0.016f, st);
    CHECK(r.currentState() == "Idle"); // speed is 0
    r.setFloat("speed", 1);
    r.update(0.016f, st);
    CHECK(r.currentState() == "Walk");
    CHECK(r.previousState() == "Idle");
    CHECK(r.activeTransition() == 0);
    CHECK_NEAR(r.transitionProgress(), 0, 1e-6);
    r.setFloat("speed", 0); // the crossfade is not interruptible: Walk -> Idle waits until it ends
    r.update(0.1f, st);
    CHECK(r.currentState() == "Walk");
    CHECK_NEAR(r.transitionProgress(), 0.4, 1e-4);
    CHECK_NEAR(rootRotation(d, st), 10 + 40 * 0.4, 1e-2);
    r.update(0.2f, st); // the mix ends, so the machine may leave in the same update
    CHECK(r.currentState() == "Idle");
    CHECK(r.activeTransition() == 1);
    CHECK(r.transitionsTaken() == 2);
}

TEST(state_machine_interruptible_transition) {
    SkeletonData d = makeData();
    StateMachine m = makeMachine();
    m.transitions[0].interruptible = true;
    AnimationState st(&d);
    StateMachineRunner r(&m);
    r.update(0.016f, st);
    r.setFloat("speed", 1);
    r.update(0.016f, st);
    CHECK(r.currentState() == "Walk");
    r.setFloat("speed", 0);
    r.update(0.05f, st);
    CHECK(r.currentState() == "Idle");
}

TEST(state_machine_triggers_are_consumed) {
    SkeletonData d = makeData();
    StateMachine m = makeMachine();
    AnimationState st(&d);
    StateMachineRunner r(&m);
    r.update(0.016f, st);
    r.fireTrigger("jump");
    CHECK(r.triggerPending("jump"));
    r.update(0.016f, st);
    CHECK(r.currentState() == "Jump"); // from Any State
    CHECK(!r.triggerPending("jump"));
    CHECK(r.activeTransition() == -1); // mix 0
    CHECK_NEAR(rootRotation(d, st), 90, 1e-3);
    // A trigger not used stays set until a transition uses it; Any State never goes to the state it is in.
    r.fireTrigger("jump");
    r.update(0.016f, st);
    CHECK(r.currentState() == "Jump");
    CHECK(r.triggerPending("jump"));
}

TEST(state_machine_exit_time) {
    SkeletonData d = makeData();
    StateMachine m = makeMachine();
    m.entry = "Jump";
    AnimationState st(&d);
    StateMachineRunner r(&m);
    r.update(0.5f, st);
    CHECK(r.currentState() == "Jump");
    r.update(0.4f, st);
    CHECK(r.currentState() == "Jump"); // 0.9 of 1 s
    r.update(0.2f, st);
    CHECK(r.currentState() == "Idle");
    CHECK_NEAR(r.transitionProgress(), 0, 1e-6);
    // Looping state: the exit fraction counts on every loop.
    StateMachine loop = makeMachine();
    SmTransition t; t.from = "Walk"; t.to = "Idle"; t.hasExitTime = true; t.exitTime = 0.5f; t.mix = 0;
    loop.transitions = {t};
    loop.entry = "Walk";
    loop.states[1].speed = 1;
    AnimationState st2(&d);
    StateMachineRunner r2(&loop);
    r2.update(0.1f, st2); // walk lasts 0.5 s: 0.2 of it
    CHECK(r2.currentState() == "Walk");
    r2.update(0.1f, st2);
    CHECK(r2.currentState() == "Walk");
    r2.update(0.1f, st2); // 0.6 passes 0.5
    CHECK(r2.currentState() == "Idle");
    // An exit time with a condition that becomes true later waits for the next loop.
    loop.transitions[0].conditions = {{"grounded", SmOp::IsFalse, 0}};
    AnimationState st3(&d);
    StateMachineRunner r3(&loop);
    r3.update(0.3f, st3); // past 0.5 but grounded
    r3.setBool("grounded", false);
    r3.update(0.1f, st3); // 0.8: no crossing
    CHECK(r3.currentState() == "Walk");
    r3.update(0.4f, st3); // 1.6 crosses 1.5
    CHECK(r3.currentState() == "Idle");
}

TEST(state_machine_mix_durations_applied) {
    SkeletonData d = makeData();
    StateMachine m = makeMachine();
    AnimationState st(&d);
    StateMachineRunner r(&m);
    r.update(0.016f, st);
    r.setFloat("speed", 2);
    r.update(0.016f, st);
    CHECK(st.tracks[0]->from != nullptr);
    CHECK_NEAR(st.tracks[0]->mixDuration, 0.25, 1e-6);
    // The mix table: Any State transitions count from every other state.
    auto table = stateMachineMixTable(m);
    CHECK_NEAR((table[{"idle", "walk"}]), 0.25, 1e-6);
    CHECK_NEAR((table[{"walk", "idle"}]), 0.1, 1e-6);
    CHECK((table.count({"idle", "jump"}) == 1 && table.count({"walk", "jump"}) == 1 && table.count({"jump", "jump"}) == 0));
    AnimationState plain(&d);
    CHECK(applyMixTable(m, plain) == (int)table.size());
    CHECK_NEAR(plain.mixDuration(0, 1), 0.25, 1e-6);
    CHECK_NEAR(plain.mixDuration(2, 0), 0.2, 1e-6);
}

TEST(state_machine_blend_pose) {
    SkeletonData d = makeData();
    Skeleton sk(d);
    poseTransition(d, sk, 0, true, 0.3f, 1, 1, true, 1, 0.5f, 0.25f);
    CHECK_NEAR(sk.bones[0].rotation, 30, 1e-2); // halfway from 10 to 50
    poseTransition(d, sk, 0, true, 0.3f, 1, 1, true, 1, 0.5f, 0);
    CHECK_NEAR(sk.bones[0].rotation, 10, 1e-2);
    poseTransition(d, sk, 0, true, 0.3f, 1, 1, true, 1, 0.5f, 0.6f);
    CHECK_NEAR(sk.bones[0].rotation, 50, 1e-2);
    poseTransition(d, sk, 0, true, 0, 1, 1, true, 1, 0, 0);
    CHECK_NEAR(sk.bones[0].rotation, 50, 1e-2);
    poseTransition(d, sk, 0, true, 0, 1, -1, true, 1, 1, 0.5f); // no target: half the from pose
    CHECK_NEAR(sk.bones[0].rotation, 5, 1e-2);
}

TEST(state_machine_missing_animation_and_edits) {
    SkeletonData d = makeData();
    StateMachine m = makeMachine();
    m.renameAnimation("walk", "run");
    CHECK(m.states[1].animation == "run");
    m.renameState("Walk", "Run");
    CHECK(m.transitions[0].to == "Run" && m.transitions[1].from == "Run");
    m.renameParam("speed", "velocity");
    CHECK(m.transitions[0].conditions[0].param == "velocity");
    std::string err;
    CHECK(validateStateMachine(m, err));
    // "run" does not exist: the state plays nothing (setup pose) and the machine keeps working.
    AnimationState st(&d);
    StateMachineRunner r(&m);
    r.update(0.016f, st);
    r.setFloat("velocity", 1);
    r.update(0.016f, st);
    CHECK(r.currentState() == "Run");
    CHECK(st.tracks[0]->animation == -1);
    m.removeParam(m.findParam("velocity"));
    CHECK(m.transitions[0].conditions.empty());
    m.removeState(m.findState("Run"));
    CHECK(m.transitions.size() == 2);
    CHECK(m.uniqueStateName("Idle") == "Idle 2");
}

TEST(state_machine_json_round_trip) {
    StateMachine m = makeMachine();
    m.states[0].x = 12; m.states[0].y = -4;
    m.transitions[0].interruptible = true;
    m.params[0].def = 0.5f;
    m.anyX = 7;
    const std::string text = writeStateMachine(m, true, true);
    StateMachine back;
    std::string err;
    CHECK(readStateMachine(text, back, err));
    CHECK(writeStateMachine(back, true, true) == text);
    CHECK(back.states.size() == 3 && back.transitions.size() == 4 && back.params.size() == 3);
    CHECK(back.entry == "Idle");
    CHECK(back.transitions[2].anyState && !back.transitions[0].anyState);
    CHECK(back.transitions[3].hasExitTime && !back.transitions[0].hasExitTime);
    CHECK(back.transitions[0].interruptible);
    CHECK(back.states[2].loop == false);
    CHECK_NEAR(back.params[0].def, 0.5, 1e-6);
    CHECK_NEAR(back.anyX, 7, 1e-6);
    CHECK(text.find("\"mixes\"") != std::string::npos);
}

TEST(state_machine_bad_data_refused) {
    StateMachine keep = makeMachine();
    std::string err;
    const char* bad[] = {
        "",
        "[]",
        "{\"states\": 3}",
        "{\"states\": [{\"animation\": \"idle\"}]}",                                       // no name
        "{\"states\": [{\"name\": \"A\"}, {\"name\": \"A\"}]}",                             // duplicate
        "{\"states\": [{\"name\": \"A\", \"loop\": \"yes\"}]}",                             // wrong type
        "{\"states\": [{\"name\": \"A\"}], \"transitions\": [{\"from\": \"A\", \"to\": \"B\"}]}", // unknown state
        "{\"states\": [{\"name\": \"A\"}], \"transitions\": [{\"from\": \"A\", \"to\": \"A\", \"conditions\": [{\"param\": \"x\", \"op\": \"true\"}]}]}",
        "{\"parameters\": [{\"name\": \"x\", \"type\": \"bool\"}], \"states\": [{\"name\": \"A\"}], \"transitions\": [{\"from\": \"A\", \"to\": \"A\", \"conditions\": [{\"param\": \"x\", \"op\": \">\"}]}]}",
        "{\"parameters\": [{\"name\": \"x\", \"type\": \"vector\"}]}",
        "{\"states\": [{\"name\": \"A\"}], \"transitions\": [{\"from\": \"A\", \"to\": \"A\", \"mix\": -1}]}",
        "{\"states\": [{\"name\": \"A\"}], \"entry\": \"B\"}",
        "{\"osteonStateMachine\": 99}",
        "{\"states\": [{\"name\": \"A\", \"speed\": 1e300}]}",
    };
    for (const char* b : bad) {
        StateMachine out = keep;
        err.clear();
        const bool ok = readStateMachine(b, out, err);
        CHECK(!ok);
        CHECK(!err.empty());
        CHECK(out.states.size() == keep.states.size()); // left unchanged
    }
    StateMachine empty;
    CHECK(readStateMachine("{}", empty, err) && empty.empty());
}
