// Loop helper: make an animation's end meet its start, and offset rows in time around the loop (overlapping action).
#pragma once
#include "Model.h"
#include <functional>
#include <vector>

namespace osteon {

/** The curve rows (timeline indexes) whose pose at `duration` differs from their pose at 0 by more than the usual small
 *  amount (KeyReduce's tolerance: half a degree, half a pixel...). */
std::vector<int> openLoopRows(const Animation& anim, float duration);

/** Makes the rows `include` accepts (all when empty) end where they start: a key at 0 (rows that start later get one
 *  holding their first pose) and a key at `duration` with the same values. smooth: the join gets one tangent on both
 *  sides, so the motion carries through instead of stopping or kinking. Returns how many rows changed. */
int closeLoop(Animation& anim, float duration, bool smooth, const std::function<bool(int)>& include = {});

/** Moves a row's motion later by `shift` seconds around a loop of `duration` (earlier for a negative shift): what
 *  happened at 0 now happens at shift, and what ran past the end comes back in at the start. The row is closed first
 *  (closeLoop); curves that cross the loop point are split exactly. False for rows that are not curves. */
bool offsetLoop(Timeline& tl, float shift, float duration);

} // namespace osteon
