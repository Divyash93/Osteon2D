// Key reduction: dense keys become a few smooth keys that follow the same motion.
#include "Test.h"
#include "Animation.h"
#include "KeyReduce.h"
#include <cmath>

using namespace osteon;

namespace {

// A key every 1/30 s on a sine wave, joined by straight lines (like a baked or recorded animation).
Timeline denseSine(TimelineType type, float amplitude, float seconds, float fps = 30) {
    Timeline tl;
    tl.type = type;
    for (int f = 0; f <= (int)std::lround(seconds * fps); f++) {
        Key k;
        k.time = f / fps;
        k.v[0] = amplitude * std::sin(k.time / seconds * 6.2831853f);
        k.v[1] = amplitude * 0.5f * std::cos(k.time / seconds * 6.2831853f);
        tl.keys.push_back(k);
    }
    return tl;
}

float maxDifference(const Timeline& a, const Timeline& b, int values, float seconds) {
    float worst = 0;
    for (float t = 0; t <= seconds; t += 1 / 240.0f)
        for (int v = 0; v < values; v++) worst = std::max(worst, std::fabs(timelineValue(a, v, t) - timelineValue(b, v, t)));
    return worst;
}

} // namespace

TEST(key_reduce_turns_a_dense_rotation_into_a_few_smooth_keys) {
    Timeline tl = denseSine(TimelineType::Rotate, 30, 1);
    const Timeline before = tl;
    KeyReduceOptions o;
    o.duration = 1;
    KeyReduceResult r = reduceKeys(tl, o);
    CHECK(r.keysBefore == 31);
    CHECK(r.keysAfter < 10);
    CHECK(r.changed == 1);
    CHECK(maxDifference(before, tl, 1, 1) <= 0.5f * 1.05f + 0.35f); // within tolerance of the sampled curve (+ the straight-line wiggle between dense keys)
    for (size_t i = 0; i + 1 < tl.keys.size(); i++) CHECK(tl.keys[i].curve == CurveType::Bezier);
    CHECK(tl.keys.front().time == 0 && std::fabs(tl.keys.back().time - 1) < 1e-5f);
}

TEST(key_reduce_keeps_speed_through_each_key) {
    Timeline tl = denseSine(TimelineType::Rotate, 30, 1);
    KeyReduceOptions o;
    o.duration = 1;
    reduceKeys(tl, o);
    // Smooth: the slope just before each inner key equals the slope just after it.
    for (size_t i = 1; i + 1 < tl.keys.size(); i++) {
        const float t = tl.keys[i].time, h = 1e-3f;
        const float left = (timelineValue(tl, 0, t) - timelineValue(tl, 0, t - h)) / h;
        const float right = (timelineValue(tl, 0, t + h) - timelineValue(tl, 0, t)) / h;
        CHECK_NEAR(left, right, 2.0);
    }
}

TEST(key_reduce_joins_a_loop_smoothly) {
    Timeline tl = denseSine(TimelineType::Translate, 40, 1);
    KeyReduceOptions o;
    o.duration = 1;
    reduceKeys(tl, o);
    const float h = 1e-3f;
    for (int v = 0; v < 2; v++) {
        const float start = (timelineValue(tl, v, h) - timelineValue(tl, v, 0)) / h;
        const float end = (timelineValue(tl, v, 1) - timelineValue(tl, v, 1 - h)) / h;
        CHECK_NEAR(start, end, 3.0);
    }
}

TEST(key_reduce_higher_tolerance_keeps_fewer_keys) {
    Timeline a = denseSine(TimelineType::Rotate, 30, 2), b = a;
    KeyReduceOptions fine, rough;
    fine.tolerance = 0.25f; rough.tolerance = 4;
    reduceKeys(a, fine);
    reduceKeys(b, rough);
    CHECK(b.keys.size() <= a.keys.size());
    CHECK(a.keys.size() < 61);
}

TEST(key_reduce_keeps_stepped_keys_and_leaves_other_timelines) {
    Timeline tl = denseSine(TimelineType::Rotate, 30, 1);
    tl.keys[15].curve = CurveType::Stepped;
    const float steppedAt = tl.keys[15].time, steppedValue = tl.keys[15].v[0], nextAt = tl.keys[16].time;
    reduceKeys(tl, KeyReduceOptions{});
    bool foundStep = false, foundNext = false;
    for (auto& k : tl.keys) {
        if (std::fabs(k.time - steppedAt) < 1e-5f) { foundStep = k.curve == CurveType::Stepped && k.v[0] == steppedValue; }
        if (std::fabs(k.time - nextAt) < 1e-5f) foundNext = true;
    }
    CHECK(foundStep && foundNext);

    Timeline att;
    att.type = TimelineType::Attachment;
    for (int i = 0; i < 10; i++) { Key k; k.time = i / 30.0f; k.str = "a"; att.keys.push_back(k); }
    KeyReduceResult r = reduceKeys(att, KeyReduceOptions{});
    CHECK(att.keys.size() == 10 && r.timelines == 0);
}

TEST(key_reduce_never_adds_keys_and_keeps_few_key_timelines) {
    Timeline two;
    two.type = TimelineType::Rotate;
    Key a; a.time = 0; Key b; b.time = 1; b.v[0] = 90;
    two.keys = {a, b};
    reduceKeys(two, KeyReduceOptions{});
    CHECK(two.keys.size() == 2 && two.keys[0].curve == CurveType::Linear);

    // Jagged noise cannot be simplified much: the result is never longer than the input.
    Timeline noise;
    noise.type = TimelineType::Rotate;
    for (int i = 0; i < 20; i++) { Key k; k.time = i / 30.0f; k.v[0] = (i % 2) ? 20.0f : -20.0f; noise.keys.push_back(k); }
    reduceKeys(noise, KeyReduceOptions{});
    CHECK(noise.keys.size() <= 20);
}

TEST(key_reduce_animation_counts_and_filters) {
    Animation anim;
    anim.timelines.push_back(denseSine(TimelineType::Rotate, 30, 1));
    anim.timelines.push_back(denseSine(TimelineType::Rotate, 30, 1));
    KeyReduceResult r = reduceKeys(anim, KeyReduceOptions{}, [](int i) { return i == 1; });
    CHECK(r.timelines == 1 && r.keysBefore == 31 && r.keysAfter < 10);
    CHECK(anim.timelines[0].keys.size() == 31);
}
