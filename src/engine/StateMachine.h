// Animation state machines for games: parameters, states that play an animation, and transitions with conditions, exit
// times and crossfade (mix) durations. A runner evaluates the machine and drives an AnimationState.
#pragma once
#include "Animation.h"
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace osteon {

enum class SmParamType { Bool, Trigger, Float, Int };
/** Condition tests. Bool: IsTrue, IsFalse. Trigger: Triggered. Float: Greater, Less. Int: Greater, Less, Equal, NotEqual. */
enum class SmOp { IsTrue, IsFalse, Triggered, Greater, Less, Equal, NotEqual };

struct SmParam {
    std::string name;
    SmParamType type = SmParamType::Bool;
    float def = 0; // the starting value (bool: 0 or 1; triggers always start unset)
};

struct SmCondition {
    std::string param;
    SmOp op = SmOp::IsTrue;
    float value = 0; // compared with Float and Int parameters
};

struct SmState {
    std::string name;
    std::string animation; // may name an animation that no longer exists: the state then plays nothing
    bool loop = true;
    float speed = 1;
    /** A blend state plays several animations along a float or int parameter (idle at 0, walk at 1, run at 3): the two around
     *  the parameter's value are mixed and kept in step. Two or more clips make a blend; `animation` is not used then. */
    struct Clip { std::string animation; float at = 0; };
    std::vector<Clip> blend;
    std::string blendParam;
    bool isBlend() const { return !blend.empty(); }
    float x = 0, y = 0;    // position in the editor's graph
};

struct SmTransition {
    bool anyState = false; // from every state (except the target itself)
    std::string from, to;
    std::vector<SmCondition> conditions; // all must pass
    bool hasExitTime = false;
    float exitTime = 1;    // fraction of the from state's animation (each loop for looping states)
    float mix = 0.2f;      // crossfade seconds
    bool interruptible = false; // other transitions may cut the crossfade short
};

struct StateMachine {
    std::vector<SmParam> params;
    std::vector<SmState> states;
    std::vector<SmTransition> transitions;
    std::string entry;         // the state the machine starts in (the first state when empty or unknown)
    float anyX = 0, anyY = -80; // the "Any State" node in the editor's graph

    bool empty() const { return states.empty() && params.empty() && transitions.empty(); }
    int findState(const std::string& name) const;
    int findParam(const std::string& name) const;
    /** The entry state's index, or -1 without states. */
    int entryState() const;
    /** Renames and keeps transitions, conditions and the entry pointing at the new name. */
    void renameState(std::string from, std::string to); // by value: `from` is often the state's own name, which changes here
    void renameParam(std::string from, std::string to);
    void renameAnimation(std::string from, std::string to);
    /** Removes a state with its transitions. */
    void removeState(int index);
    /** Removes a parameter and the conditions that test it. */
    void removeParam(int index);
    /** A name not used by any state ("State", "State 2", ...). */
    std::string uniqueStateName(const std::string& base) const;
    std::string uniqueParamName(const std::string& base) const;
};

/** Whether `op` can test a parameter of type `t`. */
bool smOpValid(SmParamType t, SmOp op);
/** The first operator valid for `t`. */
SmOp smDefaultOp(SmParamType t);
const char* smOpName(SmOp op);       // "true", "false", "triggered", ">", "<", "==", "!="
const char* smParamTypeName(SmParamType t); // "bool", "trigger", "float", "int"

/** Checks names, references and numbers. Missing animations are allowed. */
bool validateStateMachine(const StateMachine& m, std::string& error);
/** JSON text. With `mixTable`, also a "mixes" list of animation pairs and durations for runtimes that only know per-pair
 *  mixes (see stateMachineMixTable). */
std::string writeStateMachine(const StateMachine& m, bool pretty = true, bool mixTable = false);
/** Reads JSON written by writeStateMachine. Refuses bad data (out is left unchanged) and says why in `error`. */
bool readStateMachine(const std::string& json, StateMachine& out, std::string& error, bool repair = false);
/** Mends links to names that no longer exist: Osteon 0.3.0 left the old name behind when a state or parameter was
 *  renamed. A lost state name goes to the only state nothing points at; when that is unclear, its arrows are dropped.
 *  A lost parameter is added again. readStateMachine does this when `repair` is set. */
void repairStateMachine(StateMachine& m);

/** (from animation, to animation) -> mix seconds from the transitions; Any State transitions count for every state.
 *  When several transitions join the same pair of animations, the first one listed wins. */
std::map<std::pair<std::string, std::string>, float> stateMachineMixTable(const StateMachine& m);
/** Fills st.mixes from stateMachineMixTable for the animations that exist in st.data. Returns how many pairs were set. */
int applyMixTable(const StateMachine& m, AnimationState& st);

/** Poses `sk` (from its setup pose) as a crossfade `t` seconds into a `mix` second transition from `fromAnim` (at
 *  `fromTime` when the transition starts) to `toAnim`; -1 = no animation. The same blend the runner plays. */
void poseTransition(const SkeletonData& d, Skeleton& sk, int fromAnim, bool fromLoop, float fromTime, float fromSpeed,
                    int toAnim, bool toLoop, float toSpeed, float mix, float t);
/** The same between two states of a machine (-1 = none), blend states included: they use their parameter's starting value. */
void poseTransition(const SkeletonData& d, Skeleton& sk, const StateMachine& m, int fromState, float fromTime, int toState, float mix, float t);
/** Starts a state's animation, or its blend at `value`, on track 0. */
std::shared_ptr<AnimationState::Entry> playState(AnimationState& st, const SmState& s, float value);
/** One pass of a state in seconds (a blend state: at its parameter's starting value). 0 with no state or animation. */
float stateDuration(const SkeletonData& d, const StateMachine& m, int state);
/** A parameter's starting value; 0 for an unknown one. */
float paramDefault(const StateMachine& m, const std::string& name);

/** Plays a StateMachine. Parameter values are kept by name, so the machine can be edited while it runs. */
class StateMachineRunner {
public:
    explicit StateMachineRunner(const StateMachine* m = nullptr) : machine(m) {}
    const StateMachine* machine;

    /** Parameter defaults, triggers unset, and back to the entry state (entered on the next update, without a mix). */
    void reset();
    void setBool(const std::string& name, bool v) { values[name] = v ? 1.0f : 0.0f; }
    void setFloat(const std::string& name, float v) { values[name] = v; }
    void setInt(const std::string& name, int v) { values[name] = (float)v; }
    void fireTrigger(const std::string& name) { values[name] = 1; }
    /** The current value (the parameter's default if it was never set; 0 for unknown names). */
    float value(const std::string& name) const;
    bool triggerPending(const std::string& name) const { return value(name) != 0; }

    /** Advances `st` by `delta` seconds (st.timeScale applies), then takes at most one transition whose conditions pass:
     *  it starts the target state's animation on track 0 with the transition's mix and consumes the triggers it tested. */
    void update(float delta, AnimationState& st);

    const std::string& currentState() const { return current; }
    const std::string& previousState() const { return previous; }
    /** The transition being crossfaded (index into machine->transitions), or -1. */
    int activeTransition() const;
    /** 0..1 through the crossfade, or -1 when none is running. */
    float transitionProgress() const { return progress; }
    /** Seconds in the current state (scaled by its speed). */
    float stateTime() const { return time; }
    /** How many transitions were taken since reset. */
    int transitionsTaken() const { return taken; }

private:
    void enter(int stateIndex, int transitionIndex, AnimationState& st);
    bool conditionsPass(const SmTransition& t) const;
    bool exitTimeReached(const SmTransition& t, const SmState& s) const;
    std::map<std::string, float> values;
    std::string current, previous;
    int transition = -1;
    std::string transitionFrom, transitionTo; // to check the index still means the same transition after edits
    float progress = -1, time = 0;
    float phase = 0, prevPhase = -1; // how many passes of the state's animation were played; phase is -1 when it has no length
    int taken = 0;
    bool started = false;
};

} // namespace osteon
