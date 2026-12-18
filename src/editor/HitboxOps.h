// Hitbox / hurtbox document operations: a new box slot on a bone, and keying a box on for a range of frames.
#pragma once
#include "Document.h"
#include "Hitboxes.h"

namespace osteon {

/** A new slot on `bone` holding a rectangle bounding box of the given kind, named with the kind's prefix ("hit_<bone>",
 *  "hurt_<bone>", ...), in the kind's colour, sized to the images on the bone (or to the bone itself when it has none).
 *  The slot shows the box in the setup pose and the box is selected. One undo step. Returns the slot, or -1. */
int addBoxOnBone(Document& doc, int bone, BoxKind kind);

/** Keys the slot's attachment in the current animation so the box `att` is shown only on frames first..last: the box at
 *  `first`, none at last + 1 (unless last is the animation's final frame), and none at frame 0 when first > 0 and the
 *  slot has no earlier key. Attachment keys between first and last + 1 are replaced; keys outside are kept, so several
 *  ranges can be set one after another. One undo step. False when there is no animation or the slot is invalid. */
bool setBoxActiveFrames(Document& doc, int slot, const std::string& att, int first, int last);

/** The first range of frames on which the current animation keys `att` on for the slot. False when it has no such key. */
bool boxActiveFrames(Document& doc, int slot, const std::string& att, int& first, int& last);

} // namespace osteon
