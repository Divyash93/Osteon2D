// Onion skin: the times ghosts are drawn at.
#include "Test.h"
#include "OnionSkin.h"
#include <cmath>

using namespace osteon;

namespace {
Animation keysAt(std::vector<float> times) {
    Animation a;
    Timeline tl;
    tl.type = TimelineType::Rotate;
    for (float t : times) { Key k; k.time = t; tl.keys.push_back(k); }
    a.timelines.push_back(tl);
    return a;
}
bool has(const std::vector<OnionGhost>& g, float t, int dir) {
    for (auto& x : g) if (std::fabs(x.time - t) < 1e-4f && x.direction == dir) return true;
    return false;
}
} // namespace

TEST(onion_frames_around_the_current_time) {
    Animation a = keysAt({0, 1});
    OnionOptions o;
    o.count = 2; o.step = 3; o.fps = 30;
    auto g = onionGhosts(a, 0.5f, o);
    CHECK(g.size() == 4);
    CHECK(has(g, 0.4f, -1) && has(g, 0.3f, -1) && has(g, 0.6f, 1) && has(g, 0.7f, 1));
}

TEST(onion_frames_stop_at_the_ends_unless_looping) {
    Animation a = keysAt({0, 1});
    OnionOptions o;
    o.count = 2; o.step = 3; o.fps = 30;
    auto g = onionGhosts(a, 0.05f, o);
    CHECK(!has(g, -0.05f, -1) && g.size() == 2); // only the two after
    o.loop = true;
    g = onionGhosts(a, 0.05f, o);
    CHECK(g.size() == 4 && has(g, 0.95f, -1) && has(g, 0.85f, -1));
}

TEST(onion_before_or_after_only) {
    Animation a = keysAt({0, 1});
    OnionOptions o;
    o.after = false;
    auto g = onionGhosts(a, 0.5f, o);
    for (auto& x : g) CHECK(x.direction == -1);
    CHECK(!g.empty());
}

TEST(onion_at_keys_uses_the_neighbouring_keys) {
    Animation a = keysAt({0, 0.25f, 0.5f, 0.75f, 1});
    OnionOptions o;
    o.atKeys = true; o.count = 2;
    auto g = onionGhosts(a, 0.5f, o); // on a key: that key is not a ghost
    CHECK(g.size() == 4);
    CHECK(has(g, 0.25f, -1) && has(g, 0, -1) && has(g, 0.75f, 1) && has(g, 1, 1));
    g = onionGhosts(a, 0.6f, o);
    CHECK(has(g, 0.5f, -1) && has(g, 0.25f, -1) && has(g, 0.75f, 1) && has(g, 1, 1));
}

TEST(onion_at_keys_wraps_a_loop_without_doubling_the_join) {
    Animation a = keysAt({0, 0.5f, 1});
    OnionOptions o;
    o.atKeys = true; o.count = 2; o.loop = true;
    auto g = onionGhosts(a, 0.25f, o);
    // before: 0, then around the loop to 0.5 (the 1.0 key is the same pose as 0, so it is skipped)
    CHECK(has(g, 0, -1) && has(g, 0.5f, -1));
    CHECK(has(g, 0.5f, 1));
    int before = 0;
    for (auto& x : g) before += x.direction < 0;
    CHECK(before == 2);
}
