// Mirror: the opposite pose or animation of a character, from bones (and slots, constraints) paired by name.
//
// Pairs: left/right, front/back (whole words or name parts, any case) and the short forms _l/_r, .L/.R, -l/-r, l_/r_.
// Swap moves each paired item's keys to its partner: the other step of a walk for a side-view character (front <-> back).
// Flip also mirrors the motion across the vertical axis, for a character seen from the front: rotations turn the other
// way and moves go the other way, worked out from the setup pose so each bone moves as the mirror image of its partner
// (or of itself, for a bone in the middle). It expects a setup pose that is symmetric.
#pragma once
#include "Model.h"
#include <functional>
#include <string>
#include <vector>

namespace osteon {

/** The partner name of `name` ("arm_l" -> "arm_r", "thigh_front" -> "thigh_back"), or "" when it has no side. */
std::string mirrorName(const std::string& name);

struct MirrorMap {
    std::vector<int> bones, slots, ik, transforms, paths, physics; // partner index, or the item itself when it has none
    int pairs = 0;                                                 // bone pairs found
    std::vector<std::pair<int, int>> bonePairs;                    // for showing them
};
MirrorMap mirrorMap(const SkeletonData& data);

struct MirrorOptions {
    bool swap = true;  // paired items exchange their keys
    bool flip = false; // and mirror the motion across the vertical axis
};

/** Mirrors the timelines of `anim` in place (those `include` accepts, by index; all when empty). Deform, draw order and
 *  event timelines are left as they are. Returns how many timelines changed. */
int mirrorAnimation(const SkeletonData& data, Animation& anim, const MirrorOptions& options, const std::function<bool(int)>& include = {});

/** Keys the mirror of the pose at `time` into `anim` at that time, for the bones `include` accepts (all when empty):
 *  each bone takes its partner's pose (flipped when asked). Returns how many bones were keyed. */
int mirrorPose(const SkeletonData& data, Animation& anim, float time, const MirrorOptions& options, const std::function<bool(int bone)>& include = {});

} // namespace osteon
