// Ease presets and the loop helper.
#include "Test.h"
#include "Animation.h"
#include "Ease.h"
#include "LoopTools.h"
#include <cmath>

using namespace osteon;

namespace {
struct TV { float time, v; };
Timeline row(TimelineType type, std::vector<TV> keys) {
    Timeline t;
    t.type = type;
    for (const TV& kv : keys) { Key k; k.time = kv.time; k.v[0] = kv.v; k.v[1] = kv.v * 0.5f; t.keys.push_back(k); }
    return t;
}
} // namespace

TEST(ease_presets_apply_and_read_back) {
    const auto& list = builtInEases();
    CHECK(list.size() >= 15);
    Timeline t = row(TimelineType::Translate, {{0, 0}, {1, 100}});
    for (const EasePreset& e : list) {
        CHECK(applyEase(t, 0, e));
        for (float x : {0.25f, 0.5f, 0.75f}) CHECK_NEAR(timelineValue(t, 0, x), 100 * easeValue(e, x), 1e-2);
        EasePreset back;
        CHECK(easeOfKey(t, 0, back));
        CHECK_NEAR(back.x1, e.x1, 1e-4); CHECK_NEAR(back.y1, e.y1, 1e-4); CHECK_NEAR(back.x2, e.x2, 1e-4); CHECK_NEAR(back.y2, e.y2, 1e-4);
    }
    CHECK(!applyEase(t, 1, list[0])); // the last key has no curve
    // "Back Out" overshoots past the next key's value.
    const EasePreset* back = nullptr;
    for (auto& e : list) if (e.name == "Back Out") back = &e;
    CHECK(back && easeValue(*back, 0.6f) > 1.0f);
    Timeline att; att.type = TimelineType::Attachment; att.keys.resize(2); att.keys[1].time = 1;
    CHECK(!applyEase(att, 0, list[0]));
}

TEST(ease_presets_save_and_load) {
    std::vector<EasePreset> mine = {{"Snappy", 0.1f, 0.9f, 0.2f, 1}, {"Wind up", 0.5f, -0.3f, 0.7f, 1}};
    auto back = easePresetsFromJson(easePresetsToJson(mine));
    CHECK(back.size() == 2 && back[0].name == "Snappy" && back[1].y1 == -0.3f);
    CHECK(easePresetsFromJson("not json").empty());
    CHECK(easePresetsFromJson("[{\"name\":1},{\"name\":\"ok\",\"curve\":[0,0,1,1]}]").size() == 1);
}

TEST(loop_finds_and_closes_open_rows) {
    Animation a;
    a.timelines.push_back(row(TimelineType::Rotate, {{0, 0}, {0.5f, 30}, {1, 0}}));      // closed
    a.timelines.push_back(row(TimelineType::Rotate, {{0, 0}, {0.5f, 30}, {1, 20}}));     // ends at 20
    a.timelines.push_back(row(TimelineType::Translate, {{0.2f, 5}, {0.6f, 40}}));        // starts late, stops early
    auto open = openLoopRows(a, 1);
    CHECK(open.size() == 2 && open[0] == 1 && open[1] == 2);
    CHECK(closeLoop(a, 1, false) == 2);
    CHECK(openLoopRows(a, 1).empty());
    CHECK(a.timelines[2].keys.front().time == 0 && a.timelines[2].keys.back().time == 1);
    CHECK_NEAR(a.timelines[2].keys.back().v[1], 2.5f, 1e-5);
}

TEST(loop_smooth_join_has_one_tangent) {
    Animation a;
    a.timelines.push_back(row(TimelineType::Rotate, {{0, 0}, {0.3f, 40}, {0.7f, -10}, {1, 15}}));
    closeLoop(a, 1, true);
    const Timeline& t = a.timelines[0];
    const float h = 1e-3f;
    const float start = (timelineValue(t, 0, h) - timelineValue(t, 0, 0)) / h, end = (timelineValue(t, 0, 1) - timelineValue(t, 0, 1 - h)) / h;
    CHECK_NEAR(start, end, 1.0);
    CHECK_NEAR(timelineValue(t, 0, 0.3f), 40, 1e-3); // inner keys untouched
}

TEST(loop_offset_moves_motion_around_the_loop_exactly) {
    Timeline t = row(TimelineType::Rotate, {{0, 0}, {0.25f, 30}, {0.6f, -20}, {1, 0}});
    // Bezier curves so the split has to be exact.
    for (int i = 0; i < 3; i++) applyEase(t, i, builtInEases()[4]);
    const Timeline before = t;
    for (float shift : {0.1f, 0.5f, -0.3f, 0.25f}) {
        Timeline s = before;
        CHECK(offsetLoop(s, shift, 1));
        CHECK(s.keys.front().time == 0 && std::fabs(s.keys.back().time - 1) < 1e-5f);
        for (float x = 0; x <= 1.0001f; x += 0.05f) {
            float src = std::fmod(x - shift + 2, 1.0f);
            CHECK_NEAR(timelineValue(s, 0, std::min(x, 1.0f)), timelineValue(before, 0, src), 2e-2);
        }
    }
}
