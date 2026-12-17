// Long-running fuzzer for every file reader. The unit tests (tests/test_fuzz_*.cpp) run a few thousand cases on each
// build; this keeps going for as long as you let it, with a new seed each time.
//
//   osteon_fuzz <json|binary|psd|atlas|all> [seconds=60] [seed=time]
//
// Before each case the input is written to fuzz_current.<format> in the current folder: if the program crashes, that
// file is the input that crashed it. Build with "build.bat asan" (build_asan\osteon_fuzz.exe) so bad memory reads stop
// at the exact line instead of passing silently. Exit code 0 = no crash.
#include "Geometry.h"
#include "Psd.h"
#include "SkeletonBinary.h"
#include "SkeletonJson.h"
#include "fuzz_common.h"
#include "test_psd.h"
#include <chrono>
#include <cstdio>
#include <cstring>

using namespace osteon;

static void save(const char* ext, const void* p, size_t n) {
    std::string name = std::string("fuzz_current.") + ext;
    if (FILE* f = fopen(name.c_str(), "wb")) { fwrite(p, 1, n, f); fclose(f); }
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: osteon_fuzz <json|binary|psd|atlas|all> [seconds] [seed]\n"); return 2; }
    const std::string what = argv[1];
    const double seconds = argc > 2 ? atof(argv[2]) : 60;
    const unsigned seed = argc > 3 ? (unsigned)strtoul(argv[3], nullptr, 10) : (unsigned)std::chrono::steady_clock::now().time_since_epoch().count();
    printf("osteon_fuzz %s for %.0f s, seed %u\n", what.c_str(), seconds, seed);
    std::mt19937 rng(seed);
    const bool all = what == "all";

    const SkeletonData rig = fuzz::richRig();
    const std::string jsonSeed = writeSkeletonJson(rig);
    JsonWriteOptions v43;
    v43.version = "4.3.26";
    const std::string json43Seed = writeSkeletonJson(rig, v43);
    const std::vector<uint8_t> binSeed = writeSkeletonBinary(rig);
    std::vector<std::vector<uint8_t>> psdSeeds = {psdtest::makeFixture()};
    {
        psdtest::Layer a; a.name = "a"; a.right = 5; a.bottom = 4; a.rle = true; a.rgba = psdtest::pattern(5, 4, 3);
        psdtest::Layer m; m.name = "m"; m.left = 1; m.right = 4; m.bottom = 3; m.withMask = true; m.rgba = psdtest::pattern(3, 3, 9);
        psdSeeds.push_back(psdtest::writePsd(8, 6, {a, m}));
    }
    const std::string atlasSeed =
        "page1.png\nsize:256,128\nformat:RGBA8888\nfilter:Linear,Linear\nrepeat:none\n"
        "hat\nrotate:90\nbounds:10,20,30,40\noffsets:2,3,50,60\nsplit:1,2,3,4\npad:1,1,1,1\n"
        "arm\nbounds:100,0,16,16\nindex:3\n\npage2.png\nsize:64,64\nleg\nbounds:0,0,8,8\n";

    const auto start = std::chrono::steady_clock::now();
    long long cases = 0, loaded = 0;
    for (;;) {
        const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (elapsed >= seconds) break;
        const int pick = all ? (int)(cases % 4) : what == "json" ? 0 : what == "binary" ? 1 : what == "psd" ? 2 : what == "atlas" ? 3 : -1;
        if (pick < 0) { fprintf(stderr, "unknown format %s\n", what.c_str()); return 2; }
        cases++;
        // Stack a few rounds of mutations now and then, to reach deeper damage.
        const int rounds = 1 + (rng() % 8 == 0 ? (int)(rng() % 6) : 0);
        if (pick == 0) {
            std::string s = rng() % 2 ? jsonSeed : json43Seed;
            for (int r = 0; r < rounds; r++) fuzz::mutateText(s, rng);
            save("json", s.data(), s.size());
            readEditorBlock(s);
            SkeletonData d;
            if (readSkeletonJson(s, d).ok) { loaded++; fuzz::exercise(d); }
        } else if (pick == 1) {
            std::vector<uint8_t> b = binSeed;
            for (int r = 0; r < rounds; r++) fuzz::mutateBytes(b, rng);
            save("skel", b.data(), b.size());
            SkeletonData d;
            if (readSkeletonBinary(b.data(), b.size(), d).ok) { loaded++; fuzz::exercise(d); }
        } else if (pick == 2) {
            std::vector<uint8_t> b = psdSeeds[rng() % psdSeeds.size()];
            for (int r = 0; r < rounds; r++) fuzz::mutateBytes(b, rng);
            save("psd", b.data(), b.size());
            PsdDocument doc;
            std::string err;
            if (readPsdMemory(b, doc, err)) loaded++;
        } else {
            std::string s = atlasSeed;
            for (int r = 0; r < rounds; r++) fuzz::mutateText(s, rng);
            save("atlas", s.data(), s.size());
            std::vector<AtlasPage> pages;
            std::vector<AtlasRegion> regions;
            if (parseAtlas(s, pages, regions)) loaded++;
        }
        if (cases % 20000 == 0) printf("  %lld cases, %lld loaded, %.0f s\n", cases, loaded, elapsed);
    }
    printf("done: %lld cases, %lld loaded, no crash\n", cases, loaded);
    return 0;
}
