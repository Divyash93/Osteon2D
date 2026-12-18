// Hitboxes and hurtboxes for fighting and action games. A box is a bounding box attachment whose kind is given by a name
// prefix ("hit_", "hurt_", "push_") on the attachment (or, failing that, on its slot). The editor also gives each kind its
// own colour, which the JSON export writes as the bounding box's nonessential "color".
#pragma once
#include "Skeleton.h"
#include <string>
#include <vector>

namespace osteon {

enum class BoxKind { None, Hit, Hurt, Push };

/** "hit_", "hurt_", "push_"; "" for None. */
const char* boxKindPrefix(BoxKind k);
/** "Hitbox", "Hurtbox", "Pushbox"; "Box" for None. */
const char* boxKindLabel(BoxKind k);
/** Hit red (ff3333), hurt blue (3399ff), push yellow (ffcc33); None the default bounding box green. */
Color boxKindColor(BoxKind k);
/** The kind a name's prefix gives (case-insensitive), or None. */
BoxKind boxKindFromName(const std::string& name);
/** The kind of a bounding box: its attachment name's prefix, else its slot name's prefix. */
BoxKind boxKindOf(const std::string& attachmentName, const std::string& slotName);

/** A bounding box that a slot shows right now, in world space. */
struct WorldBox {
    std::string name; // attachment name
    int slot = -1;
    BoxKind kind = BoxKind::None;
    std::vector<float> polygon; // x,y pairs
};

/** The bounding boxes the skeleton's slots show in its current pose (call after updateWorldTransform). With a prefix, only
 *  those whose attachment or slot name starts with it (case-insensitive); with none, every bounding box. */
std::vector<WorldBox> activeBoxes(const Skeleton& sk, const std::string& prefix = {});

/** True when two polygons (x,y pairs) overlap or touch: the separating axis test, exact for convex polygons (a concave
 *  polygon is tested as its outline's axes, which can report a hit inside a dent). */
bool polygonsOverlap(const std::vector<float>& a, const std::vector<float>& b);

} // namespace osteon
