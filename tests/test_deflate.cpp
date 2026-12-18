#include "Test.h"
#include "Deflate.h"
#include "Inflate.h"
#include <cstdlib>
#include <string>

using namespace osteon;

namespace {

bool roundTrip(const std::vector<uint8_t>& in, size_t* packed = nullptr) {
    const std::vector<uint8_t> z = deflateRaw(in.data(), in.size());
    if (packed) *packed = z.size();
    std::vector<uint8_t> back;
    return inflateRaw(z.data(), z.size(), back, in.size() + 16) && back == in;
}

} // namespace

TEST(deflate_round_trips_through_inflate) {
    CHECK(roundTrip({}));
    CHECK(roundTrip({42}));
    // Text with repeats compresses well.
    std::string text;
    for (int i = 0; i < 4000; i++) text += "{\"bone\":\"arm_" + std::to_string(i % 17) + "\",\"x\":" + std::to_string(i * 3 % 101) + "},";
    std::vector<uint8_t> t(text.begin(), text.end());
    size_t packed = 0;
    CHECK(roundTrip(t, &packed));
    CHECK(packed < t.size() / 4);
    // Long runs (an alpha mask) pack to almost nothing; matches cross the 64 KB block edges.
    std::vector<uint8_t> runs(300000, 0);
    for (size_t i = 100000; i < 180000; i++) runs[i] = 255;
    CHECK(roundTrip(runs, &packed));
    CHECK(packed < 3000);
    // Noise does not grow by more than the stored-block headers.
    std::vector<uint8_t> noise(200000);
    uint32_t s = 12345;
    for (uint8_t& b : noise) { s = s * 1103515245u + 12345u; b = (uint8_t)(s >> 16); }
    CHECK(roundTrip(noise, &packed));
    CHECK(packed <= noise.size() + 64);
    // Every level works.
    for (int level = 1; level <= 9; level++) {
        const std::vector<uint8_t> z = deflateRaw(t.data(), t.size(), level);
        std::vector<uint8_t> back;
        CHECK(inflateRaw(z.data(), z.size(), back, t.size()) && back == t);
    }
}
