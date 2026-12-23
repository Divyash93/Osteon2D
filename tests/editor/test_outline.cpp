// The hover / selection outline: crisp round a hard edge at any zoom, soft round a glow.
#include "../Test.h"
#include "Gfx.h"
#include "Skeleton.h"
#include <algorithm>
#include <cmath>
#include <filesystem>

using namespace osteon;

namespace {
struct Device {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    Gfx gfx;
    bool ok = false;
    Device() { // the software renderer: works without a graphics card, and the same everywhere
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        ok = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &dev, nullptr, &ctx)) && gfx.init(dev, ctx);
    }
    ~Device() { gfx.shutdown(); if (ctx) ctx->Release(); if (dev) dev->Release(); }
};

// A disc of radius 30 in a 128 x 128 picture that fades out over `fade` pixels, at most `top` opaque. Returns its alpha
// after drawing only the outline: along the line from the middle to the right, one value per screen pixel.
std::vector<int> outlineAcross(float fade, float top, float zoom, bool mesh = false, float halo = 0, bool valley = false) {
    Device d;
    CHECK(d.ok);
    if (!d.ok) return {};
    const std::string file = (std::filesystem::temp_directory_path() / "osteon_outline.png").string();
    std::vector<uint8_t> px(128 * 128 * 4, 255);
    for (int y = 0; y < 128; y++)
        for (int x = 0; x < 128; x++) {
            const float r = std::hypot(x + 0.5f - 64, y + 0.5f - 64);
            const float shape = top * std::clamp((30 + fade - r) / fade, 0.0f, 1.0f), glow = halo * std::clamp((60 - r) / 30, 0.0f, 1.0f);
            px[(y * 128 + x) * 4 + 3] = (uint8_t)std::lround(255 * std::max(shape, glow));
            if (valley) px[(y * 128 + x) * 4 + 3] = (uint8_t)std::lround(60 + 0.03f * (x - 96) * (x - 96)); // between two glows
        }
    CHECK(savePngFile(file, 128, 128, px.data()));
    SkeletonData data;
    data.bones.push_back({});
    data.bones[0].name = "root";
    data.slots.push_back({});
    data.slots[0].name = "s"; data.slots[0].bone = 0; data.slots[0].attachment = "a";
    Attachment a;
    a.name = "a"; a.width = a.height = 128;
    if (mesh) { // only the left 3/4 of the disc: the mesh ends in the middle of the art
        a.type = AttachmentType::Mesh;
        a.vertices = {-64, -64, -64, 64, 10, 64, 10, -64};
        a.uvs = {0, 1, 0, 0, 74 / 128.0f, 0, 74 / 128.0f, 1};
        a.triangles = {0, 1, 2, 2, 3, 0};
        a.hullLength = 4; a.worldVerticesLength = 8;
    }
    data.defaultSkin().set(0, a);
    Skeleton sk(data);
    sk.setToSetupPose();
    sk.updateWorldTransform(Physics::None);
    RenderTarget rt;
    const int n = (int)(128 * zoom);
    CHECK(d.gfx.ensureTarget(rt, n, n));
    RenderOptions opt;
    opt.background = false;
    d.gfx.begin(rt, 0, 0, zoom, opt);
    d.gfx.drawOutline(sk, {0}, [&](const Attachment&, int) { return file; }, Color(1, 1, 1, 1), 2);
    d.gfx.end();
    const std::vector<uint8_t> out = d.gfx.readback(rt);
    std::vector<int> row;
    for (int x = n / 2; x < n; x++) { // white only: the dark rim does not count
        const uint8_t* p = &out[((size_t)(n / 2) * n + x) * 4];
        row.push_back(p[0] * p[3] / 255);
    }
    rt.release();
    return row;
}
int strong(const std::vector<int>& row) { return (int)std::count_if(row.begin(), row.end(), [](int v) { return v > 100; }); }
int peak(const std::vector<int>& row) { return (int)(std::max_element(row.begin(), row.end()) - row.begin()); }
} // namespace

TEST(outline_is_a_thin_line_round_a_hard_edge_at_any_zoom) {
    for (float zoom : {0.5f, 1.0f, 2.0f, 6.0f}) {
        const std::vector<int> row = outlineAcross(1, 1, zoom);
        if (row.empty()) return;
        const int at = peak(row);
        CHECK(row[at] > 200);
        CHECK(strong(row) >= 1 && strong(row) <= 4);     // about 2 pixels
        CHECK(std::fabs(at - 30.5f * zoom) <= 2 + zoom); // on the edge of the art
        CHECK(row[0] == 0 && row.back() == 0);           // nothing inside, nothing far outside
    }
}

TEST(outline_of_a_see_through_shape_with_a_hard_edge_is_a_line_too) {
    const std::vector<int> row = outlineAcross(1, 0.4f, 2);
    if (row.empty()) return;
    CHECK(row[peak(row)] > 200);
    CHECK(strong(row) <= 5);
    int tinted = 0; // its flat inside is not tinted
    for (size_t x = 0; x < 54; x++) tinted += row[x] >= 10;
    CHECK(tinted == 0);
}

TEST(outline_of_a_glow_fades_out_with_it) {
    for (float zoom : {1.0f, 3.0f}) {
        const std::vector<int> row = outlineAcross(30, 1, zoom);
        if (row.empty()) return;
        auto at = [&](float px) { return row[(size_t)(px * zoom)]; };
        CHECK(at(5) < 10);                                // the solid middle stays clear
        CHECK(at(40) > 150);                              // the glow is tinted all along ...
        CHECK(at(50) > 60 && at(50) < at(40));
        CHECK(at(57) > 5 && at(57) < at(50));             // ... and fades to nothing
        CHECK(at(63) == 0);
        int jump = 0;
        for (size_t i = (size_t)(36 * zoom); i + 1 < row.size(); i++) jump = std::max(jump, std::abs(row[i + 1] - row[i]));
        CHECK(jump < 40);                                 // no hard line anywhere in it
    }
}

TEST(outline_of_a_sharp_core_in_a_weak_glow_has_no_gap) { // a thin bolt of lightning
    for (float zoom : {0.7f, 1.0f, 3.0f}) {
        const std::vector<int> row = outlineAcross(1, 1, zoom, false, 0.25f);
        if (row.empty()) return;
        const int beside = row[(size_t)(32.5f * zoom)], mid = row[(size_t)(38 * zoom)];
        CHECK(row[0] < 10);
        CHECK(mid > 40);        // the glow is tinted ...
        CHECK(beside >= mid - 5); // ... right up to the core
        for (float r = 34; r < 52; r++) // and it only ever fades on the way out
            CHECK(row[(size_t)((r + 1) * zoom)] <= row[(size_t)(r * zoom)] + 3);
    }
}

TEST(outline_of_two_glows_that_meet_has_no_holes) {
    for (float zoom : {1.0f, 2.0f, 5.0f}) {
        const std::vector<int> row = outlineAcross(1, 1, zoom, false, 0, true);
        if (row.empty()) return;
        for (float r = 8; r < 56; r++) CHECK(row[(size_t)(r * zoom)] > 60);
    }
}

TEST(outline_follows_a_mesh_that_cuts_the_art) {
    const std::vector<int> row = outlineAcross(1, 1, 2, true);
    if (row.empty()) return;
    CHECK(row[peak(row)] > 200);
    CHECK(std::abs(peak(row) - 20) <= 3); // where the mesh ends (x = 10), not where the disc does
    CHECK(strong(row) <= 4);
}
