// Auto rig: guesses a skeleton for a character made of separate image parts (a PSD import, say).
//
// It works from where the parts are and how they touch, and uses layer names only as hints, because real files
// have names like "Gradient Fill 1 copy" or "thai left":
// - The torso is the part named like one (body, torso, chest...), or else the biggest part near the middle.
// - A small part lying inside a bigger one (an eye in the head) rides on that part's bone. So do parts named like
//   face details (eye, mouth, brow, nose...).
// - The other parts are joined outward from the torso: each one hangs from the already joined part it touches most
//   (contact measured against the smaller of the two, so a neck wins over the torso for the head). Hair, ears and
//   hats named as such hang from the head.
// - A joint sits in the middle of where the two parts meet; the bone runs from there to the far edge of its part.
// - The torso gets a hips bone (legs and anything joined low on the torso hang from it) and a torso bone.
// - Two-part limbs below the hips (thigh + shin) can get an IK constraint, and so can arms.
#pragma once
#include "MathUtil.h"
#include <string>
#include <vector>

namespace osteon {

/** What a layer or bone name says a part is ("left eye" -> Detail, "hair 2" -> HeadChild, "top cloth" -> Cape...). */
enum class PartRole { None, Detail, HeadChild, Head, Torso, Arm, Leg, Cape };
PartRole partRoleFromName(const std::string& name);

struct AutoRigPart {
    std::string name;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0; // world bounds, y up
};

struct AutoRigOptions {
    bool legIk = true;     // IK on two-part legs (thigh + shin) hanging from the hips
    bool armIk = false;    // IK on two-part arms hanging from the torso
    float margin = 0.02f;  // parts closer than this (times the character's height) count as touching
};

struct AutoRigBone {
    std::string name;
    int parent = -1;  // index in AutoRigPlan::bones; -1 = the skeleton's root bone
    Vec2 start, end;  // world
};

struct AutoRigIk {
    std::string name;
    int upper = -1, lower = -1; // bone indices; lower is upper's child
    Vec2 target;                // world position for a new target bone (the tip of the lower bone)
};

struct AutoRigPlan {
    std::vector<AutoRigBone> bones;  // parents come before children
    std::vector<int> partBone;       // for each part: the bone it rides on
    std::vector<int> partParent;     // for each part: the part it hangs from (-1: the torso, or no bone of its own)
    std::vector<AutoRigIk> ik;
    int torso = -1;                  // index of the torso part
    std::string error;               // set when there is nothing to rig
};

AutoRigPlan planAutoRig(const std::vector<AutoRigPart>& parts, const AutoRigOptions& options = {});

} // namespace osteon
