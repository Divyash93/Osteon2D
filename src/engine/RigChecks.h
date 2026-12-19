// Checks of a rig that need no editor: constraints that depend on each other in a circle, and features the game
// runtimes do not play yet.
#pragma once
#include "Model.h"
#include <string>
#include <vector>

namespace osteon {

/** Groups of constraints that follow each other in a circle, by name (one name: the constraint follows a bone it moves
 *  itself). What such a rig shows depends on the constraint order, and it can shake or drift while it plays. */
std::vector<std::vector<std::string>> findConstraintLoops(const SkeletonData& d);

/** One sentence per feature used by `d` that the Unity, Godot, web and C runtimes leave out. Empty when everything plays. */
std::vector<std::string> missingInGameRuntimes(const SkeletonData& d);

} // namespace osteon
