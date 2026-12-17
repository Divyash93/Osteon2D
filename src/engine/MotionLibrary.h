// Motion library: ready-made animations (idle, walk, run, jump...) generated for any humanoid rig.
//
// detectRigRoles finds the parts of a rig: the hips and torso, the head (and neck), arm and leg chains, and flowing
// chains (capes, hair, tails). Bone names say it when they can; otherwise the names of the slots on the bones
// ("right leg" on bone13); otherwise the direction of the chain (down from the hips: a leg). It also guesses which way
// the character faces, from where its eye sits on the head.
//
// A motion is a set of key poses written the way an animator thinks: "the front leg 25 degrees forward, the knee bent
// 15, the hips 3% of the leg length lower". makeMotion turns that into rotate and translate keys with smooth Bezier
// curves for the bones of this rig: "forward" becomes the rotation direction that moves each bone's tip toward where
// the character faces, hip moves scale with the leg length, flowing chains ripple behind with a delay per bone, and
// the targets of IK legs are keyed where the generated leg pose puts the feet.
#pragma once
#include "Skeleton.h"
#include <string>
#include <vector>

namespace osteon {

enum class Facing { Auto, Right, Left, Front };

struct RigRoles {
    int hips = -1, torso = -1, head = -1;      // hips may equal torso (a rig with one body bone)
    std::vector<int> neck;                     // bones between the torso and the head
    std::vector<std::vector<int>> legs, arms;  // chains, from the body outward; [0] is the one drawn in front
    std::vector<std::vector<int>> flowing;     // capes, hair, tails, scarves
    std::vector<int> legIk, armIk;             // per chain: an IK constraint on it, or -1
    Facing facing = Facing::Front;             // detected: Right, Left or Front
    float legLength = 100;                     // world length of a leg chain (scales hip movement)
    bool valid() const { return hips >= 0 && torso >= 0; }
};

RigRoles detectRigRoles(const SkeletonData& data);
/** One line per role for the UI: "Torso: front, Head: head, Legs: 2 (left leg, right leg)...". */
std::string describeRigRoles(const SkeletonData& data, const RigRoles& roles);

struct MotionInfo {
    const char* id;          // "walk"
    const char* name;        // "Walk": the default animation name
    const char* description;
    float duration;          // seconds at speed 1
    bool loop;
};
const std::vector<MotionInfo>& motionLibrary();

struct MotionOptions {
    float speed = 1;         // 2 = twice as fast (half the duration)
    float strength = 1;      // scales every angle and move
    Facing facing = Facing::Auto;
    bool followThrough = true; // capes, hair and tails ripple
};

/** Builds the animation `out` (named after the motion) for this rig. False with a reason when the rig lacks what the
 *  motion needs (a walk needs legs, a wave an arm). */
bool makeMotion(const SkeletonData& data, const RigRoles& roles, const std::string& id, const MotionOptions& options,
                Animation& out, std::string& error);

} // namespace osteon
