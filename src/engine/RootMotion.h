// Root motion: the travel of one bone (usually "hips" or "root") through an animation, so a walk or run can play in
// place while the game moves the character by the same amount.
#pragma once
#include "Model.h"

namespace osteon {

struct RootMotionAxes { bool x = true, y = false; };

/** Linear: only the steady travel (start to end) is taken out; the bob and the surge within a step stay.
 *  All: every bit of motion on the chosen axes is taken out; the bone holds its first value. */
enum class RootMotionMode { Linear, All };

/** The bone a game usually takes root motion from: the first child of the root whose translate keys move, else the
 *  root when its keys move, else -1. */
int defaultRootMotionBone(const SkeletonData& d, const Animation& anim);

/** True when `bone` has translate keys (translate, translatex or translatey) in `anim`. */
bool hasTranslateKeys(const Animation& anim, int bone);

/** The bone's translate offset at `t` (its animated x, y, in its parent's space) minus the one at 0. Axes that are
 *  off read 0. */
void rootMotionTravel(const Animation& anim, int bone, float t, RootMotionAxes axes, float& x, float& y);

/** The travel over one loop: rootMotionTravel at `duration`. */
void rootMotionDistance(const Animation& anim, int bone, float duration, RootMotionAxes axes, float& dx, float& dy);

/** Units per second: the length of the distance over one loop divided by `duration` (0 for no duration). */
float rootMotionSpeed(const Animation& anim, int bone, float duration, RootMotionAxes axes);

/** Where the character is at `t` seconds when the animation loops: loops played times the distance, plus the travel
 *  inside the current loop (All) or the steady share of the distance (Linear: distance * t / duration). */
void rootMotionPosition(const Animation& anim, int bone, float t, float duration, RootMotionAxes axes, RootMotionMode mode,
                        float& x, float& y);

/** The motion taken out of an animation: one curve per axis (TranslateX / TranslateY timelines, value 0, starting
 *  at 0). An axis that was not taken out has no keys. */
struct RootMotionCurve {
    int bone = -1;
    RootMotionAxes axes;
    RootMotionMode mode = RootMotionMode::Linear;
    float duration = 0;
    Timeline x, y;
    bool empty() const { return x.keys.empty() && y.keys.empty(); }
    /** The removed travel at `t` inside one loop (clamped to the curve). */
    void sample(float t, float& outX, float& outY) const;
    /** Unbounded, for a looping animation: loops played times the distance, plus sample() inside the loop. */
    void position(float t, float& outX, float& outY) const;
};

/** A copy of `anim` that plays in place on the chosen axes: the bone's travel on them is taken out of its translate
 *  keys (all of them: translate, translatex, translatey). `motion` gets what was taken out. With nothing to take out
 *  (no keys on the bone, no axis), the copy is unchanged and `motion` empty. */
Animation extractRootMotion(const Animation& anim, int bone, float duration, RootMotionAxes axes, RootMotionMode mode,
                            RootMotionCurve& motion);

/** The reverse: a copy of `anim` with `motion` added back to its bone's translate keys. Exact for what
 *  extractRootMotion took out of an animation that was not edited since; close otherwise. */
Animation bakeRootMotion(const Animation& anim, const RootMotionCurve& motion);

} // namespace osteon
