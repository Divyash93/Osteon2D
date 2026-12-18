// Onion skin (ghosting): which times to draw faded copies of the pose at, around the current time.
#pragma once
#include "Model.h"
#include <vector>

namespace osteon {

struct OnionOptions {
    int count = 3;          // ghosts on each side
    int step = 2;           // frames between ghosts (frame mode)
    bool atKeys = false;    // ghosts at the neighbouring keys of the animation instead of every `step` frames
    bool before = true, after = true;
    bool loop = false;      // times past either end wrap around (a looping animation)
    float fps = 30;
};

struct OnionGhost {
    float time;
    int distance;  // 1 = nearest to the current time
    int direction; // -1 before, +1 after
};

/** The ghost times around `time` in `anim`, nearest first on each side. Times outside the animation are left out, or
 *  wrap around when looping; a time equal to the current one is never a ghost. */
std::vector<OnionGhost> onionGhosts(const Animation& anim, float time, const OnionOptions& options);

} // namespace osteon
