// Key reduction: replaces dense keys (a key on every frame, baked or recorded motion) with the fewest keys that still
// follow the same motion, joined by smooth Bezier curves.
//
// The original curve is sampled (60 times a second and at every key). The simplified curve starts with the first and last
// key only; each key gets the value of the original curve there and a tangent that matches the original's slope on both
// sides, so speed carries through the key instead of kinking. Wherever the new curve strays further from the original than
// the tolerance, a key is added at the worst point, until the whole curve fits. Stepped keys, and keys that change a
// setting that is not a curve value (an IK bend direction), are kept as they are.
#pragma once
#include "Model.h"
#include <functional>

namespace osteon {

struct KeyReduceOptions {
    /** Multiplies the allowed error of every property: 1 is about half a degree of rotation, half a pixel of movement,
     *  half a percent of scale and one step of 8-bit colour. Higher keeps fewer keys and follows the motion less closely. */
    float tolerance = 1;
    float sampleRate = 60; // samples per second of the original curve
    /** The animation loops: when the first and last key hold the same values, both get the same tangent, so the loop
     *  joins without a bump. */
    bool loop = true;
    float duration = 0; // the animation's length, for the loop check (0: the last key's time)
};

struct KeyReduceResult {
    int timelines = 0;   // curve timelines looked at
    int changed = 0;     // timelines that now have fewer keys
    int keysBefore = 0, keysAfter = 0;
};

/** The error allowed for each value of a timeline of this type at tolerance 1 (degrees, pixels, scale, 0..1 colour or mix). */
float keyReduceBaseTolerance(TimelineType type);

/** Simplifies one timeline in place. Timelines that are not curves (attachment, draw order, events, deform, sequence) and
 *  timelines with fewer than three keys are left alone. The result is never longer than the original. */
KeyReduceResult reduceKeys(Timeline& timeline, const KeyReduceOptions& options);

/** Simplifies the timelines of `anim` that `include` accepts (all when it is empty). */
KeyReduceResult reduceKeys(Animation& anim, const KeyReduceOptions& options, const std::function<bool(int timelineIndex)>& include = {});

} // namespace osteon
