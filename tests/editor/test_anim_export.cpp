// Animated PNG and sprite sheet exports.
#include "../Test.h"
#include "AnimExport.h"
#include "Gfx.h"
#include "json.hpp"
#include <cstring>
#include <windows.h>

using namespace osteon;

namespace {

// A w x h frame whose pixels depend on the frame number, with transparent and half-transparent areas.
std::vector<uint8_t> testFrame(int w, int h, int f) {
    std::vector<uint8_t> px((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* p = &px[((size_t)y * w + x) * 4];
            p[0] = (uint8_t)(x * 9 + f * 40);
            p[1] = (uint8_t)(y * 7);
            p[2] = (uint8_t)(f * 60);
            p[3] = x < f * 3 ? 0 : y < h / 2 ? 255 : 128;
            if (p[3] == 0) p[0] = p[1] = p[2] = 0;
        }
    return px;
}

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

struct Chunk { std::string type; std::vector<uint8_t> data; bool crcOk; };

std::vector<Chunk> chunks(const std::vector<uint8_t>& png) {
    std::vector<Chunk> out;
    for (size_t p = 8; p + 12 <= png.size();) {
        uint32_t len = be32(&png[p]);
        Chunk c{std::string((const char*)&png[p + 4], 4), std::vector<uint8_t>(png.begin() + p + 8, png.begin() + p + 8 + len), false};
        c.crcOk = pngCrc(&png[p + 4], len + 4) == be32(&png[p + 8 + len]);
        out.push_back(c);
        p += 12 + len;
    }
    return out;
}

void addChunk(std::vector<uint8_t>& png, const std::string& type, const uint8_t* data, size_t n) {
    for (int s = 24; s >= 0; s -= 8) png.push_back((uint8_t)(n >> s));
    size_t start = png.size();
    png.insert(png.end(), type.begin(), type.end());
    png.insert(png.end(), data, data + n);
    uint32_t crc = pngCrc(&png[start], n + 4);
    for (int s = 24; s >= 0; s -= 8) png.push_back((uint8_t)(crc >> s));
}

} // namespace

TEST(png_crc_matches_the_standard_check_value) {
    const char* s = "123456789";
    CHECK(pngCrc((const uint8_t*)s, 9) == 0xCBF43926u);
}

TEST(apng_holds_every_frame_and_each_decodes_to_the_original) {
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED); // Windows' image codecs encode and decode the PNGs
    const int w = 20, h = 12, n = 4;
    std::vector<std::vector<uint8_t>> frames, pngs(n);
    for (int f = 0; f < n; f++) {
        frames.push_back(testFrame(w, h, f));
        CHECK(encodeImageBytes(ImageFormat::Png, w, h, frames[f].data(), 0, pngs[f]));
    }
    std::vector<uint8_t> apng;
    std::string err;
    CHECK(buildApng(pngs, 1, 30, apng, err));
    std::vector<Chunk> cs = chunks(apng);
    CHECK(cs.size() > 4 && cs[0].type == "IHDR" && cs[1].type == "acTL" && cs.back().type == "IEND");
    if (cs.size() <= 4) return;
    CHECK(be32(&cs[1].data[0]) == (uint32_t)n && be32(&cs[1].data[4]) == 0); // 4 frames, loops forever
    for (const Chunk& c : cs) CHECK(c.crcOk);

    // Sequence numbers count up from 0 across fcTL and fdAT; every fcTL covers the whole picture for 1/30 s.
    uint32_t seq = 0;
    int fctl = 0;
    for (const Chunk& c : cs) {
        if (c.type == "fcTL") {
            CHECK(be32(&c.data[0]) == seq++ && be32(&c.data[4]) == (uint32_t)w && be32(&c.data[8]) == (uint32_t)h);
            CHECK(be32(&c.data[12]) == 0 && be32(&c.data[16]) == 0 && c.data[20] == 0 && c.data[21] == 1 && c.data[22] == 0 && c.data[23] == 30);
            CHECK(c.data[24] == 0 && c.data[25] == 0);
            fctl++;
        } else if (c.type == "fdAT") {
            CHECK(be32(&c.data[0]) == seq++);
        }
    }
    CHECK(fctl == n);

    // Programs without APNG support show the first frame.
    int dw = 0, dh = 0;
    std::vector<uint8_t> px;
    CHECK(decodeImageMemory(apng.data(), apng.size(), dw, dh, px));
    CHECK(dw == w && dh == h && px == frames[0]);

    // Rebuild each frame as a plain PNG from its own image data and decode it.
    std::vector<std::vector<uint8_t>> idat(n);
    int frame = -1;
    for (const Chunk& c : cs) {
        if (c.type == "fcTL") frame++;
        else if (c.type == "IDAT") idat[frame].insert(idat[frame].end(), c.data.begin(), c.data.end());
        else if (c.type == "fdAT") idat[frame].insert(idat[frame].end(), c.data.begin() + 4, c.data.end());
    }
    for (int f = 0; f < n; f++) {
        std::vector<uint8_t> png(apng.begin(), apng.begin() + 8);
        addChunk(png, "IHDR", cs[0].data.data(), cs[0].data.size());
        addChunk(png, "IDAT", idat[f].data(), idat[f].size());
        addChunk(png, "IEND", nullptr, 0);
        CHECK(decodeImageMemory(png.data(), png.size(), dw, dh, px));
        CHECK(px == frames[f]);
    }
}

TEST(apng_refuses_frames_that_do_not_match) {
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<std::vector<uint8_t>> pngs(2);
    CHECK(encodeImageBytes(ImageFormat::Png, 8, 8, testFrame(8, 8, 0).data(), 0, pngs[0]));
    CHECK(encodeImageBytes(ImageFormat::Png, 9, 8, testFrame(9, 8, 0).data(), 0, pngs[1]));
    std::vector<uint8_t> out;
    std::string err;
    CHECK(!buildApng(pngs, 1, 30, out, err) && !err.empty() && out.empty());
    CHECK(!buildApng({}, 1, 30, out, err));
    CHECK(!buildApng({{1, 2, 3}}, 1, 30, out, err));
}

TEST(apng_delay_is_exact_for_whole_frame_rates) {
    uint16_t num, den;
    apngDelay(30, num, den);
    CHECK(num == 1 && den == 30);
    apngDelay(24, num, den);
    CHECK(num == 1 && den == 24);
    apngDelay(29.97f, num, den);
    CHECK(num == 33 && den == 1000);
}

TEST(sprite_sheet_places_frames_in_a_grid_and_describes_them) {
    const int w = 10, h = 6, n = 7;
    std::vector<std::vector<uint8_t>> frames;
    for (int f = 0; f < n; f++) frames.push_back(testFrame(w, h, f));
    SpriteSheet s = buildSpriteSheet(frames, w, h, 3, 2, "run", "run.png", 30);
    CHECK(s.columns == 3 && s.rows == 3);
    CHECK(s.w == 3 * w + 2 * 2 && s.h == 3 * h + 2 * 2);
    nlohmann::json j = nlohmann::json::parse(s.json);
    CHECK(j["frames"].size() == (size_t)n);
    CHECK(j["animations"]["run"].size() == (size_t)n && j["animations"]["run"][6] == "run_0006");
    CHECK(j["meta"]["image"] == "run.png" && j["meta"]["size"]["w"] == s.w && j["meta"]["size"]["h"] == s.h);
    for (int f = 0; f < n; f++) {
        char id[16];
        std::snprintf(id, sizeof id, "run_%04d", f);
        const nlohmann::json& fr = j["frames"][id]["frame"];
        int x = fr["x"], y = fr["y"];
        CHECK(x == f % 3 * (w + 2) && y == f / 3 * (h + 2) && fr["w"] == w && fr["h"] == h);
        CHECK(j["frames"][id]["duration"] == 33);
        for (int row = 0; row < h; row++) // the pixels at that place are the frame's
            CHECK(memcmp(&s.rgba[((size_t)(y + row) * s.w + x) * 4], &frames[f][(size_t)row * w * 4], (size_t)w * 4) == 0);
    }
    // The padding and the unused cells stay transparent.
    CHECK(s.rgba[((size_t)0 * s.w + w) * 4 + 3] == 0);
    CHECK(s.rgba[((size_t)(s.h - 1) * s.w + s.w - 1) * 4 + 3] == 0);

    // Auto columns: about square.
    SpriteSheet a = buildSpriteSheet(std::vector<std::vector<uint8_t>>(16, frames[0]), w, h, 0, 0, "idle", "idle.png", 24);
    CHECK(a.columns * a.rows >= 16 && a.columns * a.rows < 16 + a.columns); // no empty row
    CHECK(std::abs(a.w - a.h) <= std::max(w, h) * 2);
    CHECK(buildSpriteSheet({}, w, h, 0, 0, "x", "x.png", 30).rgba.empty());
}
