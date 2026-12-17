// Robustness of every file reader: damaged binary skeletons, PSDs and atlases must load or be rejected, never crash or
// read out of bounds (the memory-check build, build.bat asan, turns a silent bad read into a failure). The long-running
// version of these is tools/fuzz.cpp.
#include "Test.h"
#include "Geometry.h"
#include "Psd.h"
#include "SkeletonBinary.h"
#include "SkeletonJson.h"
#include "fuzz_common.h"
#include "test_psd.h"

using namespace osteon;

TEST(fuzz_damaged_binary_skeletons_load_or_are_rejected) {
    const SkeletonData base = fuzz::richRig();
    const std::vector<uint8_t> original = writeSkeletonBinary(base);
    {
        SkeletonData d;
        CHECK(readSkeletonBinary(original.data(), original.size(), d).ok);
    }
    std::mt19937 rng(777);
    int loaded = 0;
    for (int iter = 0; iter < 1500; iter++) {
        std::vector<uint8_t> b = original;
        fuzz::mutateBytes(b, rng);
        SkeletonData d;
        if (!readSkeletonBinary(b.data(), b.size(), d).ok) continue;
        loaded++;
        fuzz::exercise(d);
    }
    CHECK(loaded > 0);
    SkeletonData d;
    for (size_t cut = 0; cut < original.size(); cut++) readSkeletonBinary(original.data(), cut, d); // every truncation
    CHECK(!readSkeletonBinary(nullptr, 0, d).ok);
}

TEST(fuzz_damaged_psds_load_or_are_rejected) {
    std::vector<std::vector<uint8_t>> seeds;
    seeds.push_back(psdtest::makeFixture());
    {
        psdtest::Layer a; a.name = "a"; a.right = 5; a.bottom = 4; a.rle = true; a.rgba = psdtest::pattern(5, 4, 3);
        psdtest::Layer m; m.name = "m"; m.left = 1; m.right = 4; m.bottom = 3; m.withMask = true; m.rgba = psdtest::pattern(3, 3, 9);
        seeds.push_back(psdtest::writePsd(8, 6, {a, m}));
        psdtest::Layer raw = a;
        raw.rle = false; // the test writer's RLE row counts are PSD-sized only
        seeds.push_back(psdtest::writePsd(8, 6, {raw}, 8, 3, 2)); // PSB
    }
    std::mt19937 rng(4242);
    int loaded = 0;
    for (const auto& seed : seeds) {
        PsdDocument doc;
        std::string err;
        CHECK(readPsdMemory(seed, doc, err));
        for (int iter = 0; iter < 800; iter++) {
            std::vector<uint8_t> b = seed;
            fuzz::mutateBytes(b, rng);
            PsdDocument d;
            if (!readPsdMemory(b, d, err)) { CHECK(!err.empty()); continue; }
            loaded++;
            for (const PsdLayer& l : d.layers) CHECK(l.rgba.size() == (size_t)l.width() * l.height() * 4);
        }
        for (size_t cut = 0; cut < seed.size(); cut += 3) {
            PsdDocument d;
            readPsdMemory(std::vector<uint8_t>(seed.begin(), seed.begin() + cut), d, err);
        }
    }
    CHECK(loaded > 0);
}

TEST(fuzz_damaged_atlases_parse_or_are_rejected) {
    const std::string original =
        "page1.png\nsize:256,128\nformat:RGBA8888\nfilter:Linear,Linear\nrepeat:none\n"
        "hat\nrotate:90\nbounds:10,20,30,40\noffsets:2,3,50,60\nsplit:1,2,3,4\npad:1,1,1,1\n"
        "arm\nbounds:100,0,16,16\nindex:3\n\npage2.png\nsize:64,64\nleg\nbounds:0,0,8,8\n";
    std::mt19937 rng(99);
    for (int iter = 0; iter < 3000; iter++) {
        std::string s = original;
        fuzz::mutateText(s, rng);
        std::vector<AtlasPage> pages;
        std::vector<AtlasRegion> regions;
        if (!parseAtlas(s, pages, regions)) continue;
        for (const AtlasRegion& r : regions) CHECK(r.page >= 0 && r.page < (int)pages.size());
    }
}

TEST(fuzz_damaged_json_text_and_editor_blocks) {
    const SkeletonData base = fuzz::richRig();
    const std::string original = writeSkeletonJson(base);
    std::mt19937 rng(31337);
    for (int iter = 0; iter < 600; iter++) {
        std::string s = original;
        fuzz::mutateText(s, rng);
        readEditorBlock(s);
        SkeletonData d;
        if (readSkeletonJson(s, d).ok) fuzz::exercise(d);
    }
}
