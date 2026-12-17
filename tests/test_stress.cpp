// Stress tests and speed budgets: a rig far bigger than usual characters (500 bones, 200 weighted meshes, 50
// animations) must pose, save and load fast enough to stay interactive. The budgets are generous (about 5x what a
// 2024 laptop needs) so they only fail on a real slowdown, and are skipped in the memory-check build, which is slow
// on purpose.
#include "Test.h"
#include "big_rig.h"
#include "Animation.h"
#include "Skeleton.h"
#include "SkeletonBinary.h"
#include "SkeletonJson.h"
#include <chrono>
#include <cmath>
#include <cstdio>

using namespace osteon;

namespace {

double msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

#ifdef OSTEON_ASAN
constexpr bool kTimed = false;
#else
constexpr bool kTimed = true;
#endif

void budget(const char* what, double ms, double limit) {
    std::printf("    %-34s %8.2f ms (budget %.0f)\n", what, ms, limit);
    if (kTimed && ms > limit) test::fail(__FILE__, __LINE__, std::string(what) + " is too slow");
}

} // namespace

TEST(stress_big_rig_poses_saves_and_loads_within_budget) {
    SkeletonData d = stress::bigRig();
    std::string why;
    CHECK(validateSkeletonData(d, why));
    if (!why.empty()) test::fail(__FILE__, __LINE__, why);

    // A frame: animation, constraints, world transforms and every mesh's world vertices.
    Skeleton sk(d);
    AnimationState st(&d);
    st.setAnimation(0, 3, true);
    st.setAnimation(1, 7, true);
    std::vector<float> out;
    auto frame = [&] {
        st.update(1 / 60.0f);
        sk.setToSetupPose();
        st.apply(sk);
        sk.updateWorldTransform(Physics::Update);
        for (auto& slot : sk.slots)
            if (const Attachment* a = sk.attachmentFor(slot)) sk.worldVertices(slot, *a, out);
    };
    frame();
    auto t0 = std::chrono::steady_clock::now();
    const int frames = 120;
    for (int i = 0; i < frames; i++) frame();
    budget("frame (500 bones, 200 meshes)", msSince(t0) / frames, 8);
    for (float v : out) CHECK(std::isfinite(v));

    // Switching animations with mixing.
    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 50; i++) { st.setAnimation(0, i, true); frame(); }
    budget("frame while switching animations", msSince(t0) / 50, 10);

    JsonWriteOptions o;
    t0 = std::chrono::steady_clock::now();
    const std::string text = writeSkeletonJson(d, o);
    budget("write JSON", msSince(t0), 1500);
    SkeletonData back;
    t0 = std::chrono::steady_clock::now();
    JsonResult r = readSkeletonJson(text, back);
    budget("read JSON", msSince(t0), 2500);
    CHECK(r.ok);
    CHECK(back.bones.size() == d.bones.size() && back.slots.size() == d.slots.size() && back.animations.size() == d.animations.size());

    t0 = std::chrono::steady_clock::now();
    const std::vector<uint8_t> bin = writeSkeletonBinary(d);
    budget("write binary", msSince(t0), 400);
    SkeletonData back2;
    t0 = std::chrono::steady_clock::now();
    JsonResult br = readSkeletonBinary(bin.data(), bin.size(), back2);
    budget("read binary", msSince(t0), 600);
    CHECK(br.ok);
    CHECK(back2.bones.size() == d.bones.size() && back2.animations.size() == d.animations.size());

    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; i++) { SkeletonData copy = d; CHECK(copy.bones.size() == 501); }
    budget("copy the data (one undo step)", msSince(t0) / 10, 40);
    std::printf("    data size about %.1f MB\n", approxMemoryBytes(d) / 1048576.0);
}
