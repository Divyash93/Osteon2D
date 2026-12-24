#include "../Test.h"
#include "TimelineFilter.h"

using namespace osteon;

TEST(timeline_filter_shows_only_the_lit_kinds) {
    using T = TimelineType;
    const int last = (int)T::SliderMix;
    for (int t = 0; t <= last; t++) CHECK(timelineFilterAllows({}, (T)t, Tool::Rotate)); // nothing lit: everything
    // Every kind of row has a filter of its own, and no filter is without one.
    std::set<int> all;
    for (int f = 0; f < FilterCount; f++) all.insert(f);
    for (int t = 0; t <= last; t++) CHECK(timelineFilterAllows(all, (T)t, Tool::Rotate));
    for (int f = 0; f < FilterCount; f++) {
        int n = 0;
        for (int t = 0; t <= last; t++) n += timelineFilterAllows({f}, (T)t, Tool::Rotate);
        CHECK(n > 0 && n < last);
    }
    // One axis: its own rows and the rows that hold both.
    CHECK(timelineFilterAllows({FilterTranslateX}, T::TranslateX, Tool::Pose) && timelineFilterAllows({FilterTranslateX}, T::Translate, Tool::Pose));
    CHECK(!timelineFilterAllows({FilterTranslateX}, T::TranslateY, Tool::Pose) && !timelineFilterAllows({FilterTranslateX}, T::ScaleX, Tool::Pose));
    CHECK(timelineFilterAllows({FilterAlpha}, T::RGBA, Tool::Pose) && !timelineFilterAllows({FilterAlpha}, T::RGB, Tool::Pose));
    CHECK(timelineFilterAllows({FilterEvents, FilterIk}, T::Ik, Tool::Pose) && !timelineFilterAllows({FilterEvents, FilterIk}, T::Path, Tool::Pose));
    // Current tool follows the tool; one without a property shows all four.
    CHECK(timelineFilterAllows({FilterCurrentTool}, T::ScaleY, Tool::Scale) && !timelineFilterAllows({FilterCurrentTool}, T::Rotate, Tool::Scale));
    CHECK(timelineFilterAllows({FilterCurrentTool}, T::Rotate, Tool::Pose) && !timelineFilterAllows({FilterCurrentTool}, T::Event, Tool::Pose));
}
