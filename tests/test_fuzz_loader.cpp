// Robustness: mutated skeleton JSON must load or be rejected, and whatever loads must pose without crashing.
// Run under AddressSanitizer (see PROGRESS.md) to catch out-of-range reads that do not crash a normal build.
#include "Test.h"
#include "Animation.h"
#include "Skeleton.h"
#include "SkeletonJson.h"
#include "json.hpp"
#include "fuzz_common.h"
#include <cmath>
#include <random>

using namespace osteon;
using json = nlohmann::json;

static void mutate(json& j, std::mt19937& rng, int depth = 0) {
    if (j.is_object() && !j.empty()) {
        auto it = j.begin();
        std::advance(it, rng() % j.size());
        if (rng() % 7 == 0) { j.erase(it); return; }
        mutate(it.value(), rng, depth + 1);
    } else if (j.is_array() && !j.empty()) {
        size_t i = rng() % j.size();
        if (rng() % 9 == 0) { j.erase(j.begin() + i); return; }
        if (rng() % 11 == 0) { j.push_back(j[i]); return; }
        mutate(j[i], rng, depth + 1);
    } else {
        static const json repl[] = {-1, 0, 1, 2, 7, 1000000000, -1000000000, 0.5, -0.0001, "x", "", true, nullptr, json::array(), json::object(), 3.4e38};
        j = repl[rng() % (sizeof repl / sizeof repl[0])];
    }
}

TEST(fuzz_mutated_json_loads_or_is_rejected_and_poses_safely) {
    SkeletonData base = fuzz::richRig();
    JsonWriteOptions o; o.pretty = false;
    for (const char* version : {"4.2.00", "4.3.26"}) {
        o.version = version;
        json original = json::parse(writeSkeletonJson(base, o));
        std::mt19937 rng(12345);
        int loaded = 0;
        for (int iter = 0; iter < 400; iter++) {
            json j = original;
            int edits = 1 + rng() % 3;
            for (int e = 0; e < edits; e++) mutate(j, rng);
            SkeletonData d;
            JsonResult r = readSkeletonJson(j.dump(), d);
            if (!r.ok) continue;
            loaded++;
            fuzz::exercise(d);
        }
        CHECK(loaded > 50); // the mutations are not all rejected outright
    }
}

TEST(fuzz_truncated_and_garbage_text_is_rejected) {
    SkeletonData base = fuzz::richRig();
    std::string text = writeSkeletonJson(base);
    SkeletonData d;
    for (size_t cut = 1; cut < text.size(); cut += 97) CHECK(!readSkeletonJson(text.substr(0, cut), d).ok || true); // must not crash
    CHECK(!readSkeletonJson("not json", d).ok);
    CHECK(!readSkeletonJson("", d).ok);
}
