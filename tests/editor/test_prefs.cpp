// The look-and-feel settings, the frame ruler's steps, and what the viewport settings do to the picture.
#include "../Test.h"
#include "Gfx.h"
#include "Prefs.h"
#include "Skeleton.h"
#include <filesystem>
#include <set>
#include <sstream>

using namespace osteon;

TEST(prefs_survive_saving_and_damage) {
    Prefs a;
    std::set<std::string> names;
    int count = 0;
    a.each([&](const char* key, int& v, int lo, int hi) { names.insert(key); count++; CHECK(v >= lo && v <= hi); v = v == hi ? lo : hi; });
    CHECK((int)names.size() == count); // no name twice
    std::ostringstream o;
    a.save(o);
    std::map<std::string, std::string> kv;
    std::istringstream in(o.str());
    for (std::string k, v; in >> k >> v;) kv[k] = v;
    Prefs b;
    b.load(kv);
    std::ostringstream again;
    b.save(again);
    CHECK(o.str() == again.str());
    Prefs c;
    c.load({{"msaa", "3"}, {"boneScale", "99999"}, {"breadcrumbs", "abc"}, {"smoothing", "-4"}});
    CHECK(c.msaa == 0 && c.boneScale == 300 && c.breadcrumbs == 20 && c.smoothing == 0);
}

TEST(ruler_steps_are_readable_at_every_zoom) {
    for (float fps : {1.0f, 24.0f, 25.0f, 29.97f, 30.0f, 60.0f, 120.0f})
        for (float px = 0.5f; px <= 80; px *= 1.13f)
            for (bool fewer : {false, true}) {
                const TickSteps t = tickSteps(px, fps, fewer);
                CHECK(t.minor >= 1 && t.label >= t.minor && t.label % t.minor == 0);
                CHECK(t.minor * px >= 5.9f && t.label * px >= 35.9f); // neither lines nor numbers run together
                const int second = std::max(1, (int)std::lround(fps));
                if (!fewer) CHECK(second % t.label == 0 || t.label % second == 0);
            }
    CHECK(tickSteps(12, 30, true).label == 10);
}

namespace {
struct Device {
    ID3D11Device* dev = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    Gfx gfx;
    bool ok = false;
    Device() {
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        ok = SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &dev, nullptr, &ctx)) && gfx.init(dev, ctx);
    }
    ~Device() { gfx.shutdown(); if (ctx) ctx->Release(); if (dev) dev->Release(); }
};

// A 40 x 40 picture (or a missing one) in the middle of a 100 x 100 view, turned by `angle`: its pixels.
std::vector<uint8_t> picture(const RenderOptions& opt, int samples, bool exists, float scaleX = 1, float angle = 0) {
    Device d;
    CHECK(d.ok);
    if (!d.ok) return {};
    const std::string file = (std::filesystem::temp_directory_path() / (exists ? "osteon_prefs.png" : "osteon_prefs_none.png")).string();
    if (exists) CHECK(savePngFile(file, 40, 40, std::vector<uint8_t>(40 * 40 * 4, 255).data()));
    SkeletonData data;
    data.bones.resize(1);
    data.bones[0].name = "root";
    data.slots.resize(1);
    data.slots[0].name = data.slots[0].attachment = "a";
    data.skins.resize(1);
    Attachment a;
    a.name = "a"; a.width = a.height = 40; a.scaleX = scaleX; a.rotation = angle;
    data.skins[0].set(0, a);
    Skeleton sk(data);
    sk.setToSetupPose();
    sk.updateWorldTransform(Physics::None);
    RenderTarget rt;
    CHECK(d.gfx.ensureTarget(rt, 100, 100, samples));
    d.gfx.begin(rt, 0, 0, 1, opt);
    d.gfx.drawSkeleton(sk, [&](const Attachment&, int) { return file; }, opt);
    d.gfx.end();
    return d.gfx.readback(rt);
}
int alphaAt(const std::vector<uint8_t>& p, int x, int y) { return p.empty() ? -1 : p[((size_t)y * 100 + x) * 4 + 3]; }
int partial(const std::vector<uint8_t>& p) { int n = 0; for (size_t i = 3; i < p.size(); i += 4) n += p[i] > 0 && p[i] < 255; return n; }
} // namespace

TEST(viewport_settings_change_the_picture) {
    RenderOptions o;
    o.background = false;
    CHECK(alphaAt(picture(o, 1, true), 50, 50) == 255);
    CHECK(alphaAt(picture(o, 1, false), 50, 50) == 0);
    o.missing = true;
    const auto box = picture(o, 1, false);
    CHECK(alphaAt(box, 50, 50) == 255 && box[(50 * 100 + 50) * 4] > 200 && box[(50 * 100 + 50) * 4 + 1] < 90); // the red cross
    o.cullBack = true;
    CHECK(alphaAt(picture(o, 1, true), 50, 50) == 255);
    CHECK(alphaAt(picture(o, 1, true, 1, 200), 50, 50) == 255); // turned is not mirrored
    CHECK(alphaAt(picture(o, 1, true, -1), 50, 50) == 0);
    // More samples: soft edges on a turned image, and the same picture otherwise.
    CHECK(partial(picture(o, 1, true, 1, 20)) == 0);
    const auto smooth = picture(o, 4, true, 1, 20);
    CHECK(partial(smooth) > 40 && alphaAt(smooth, 50, 50) == 255 && alphaAt(smooth, 2, 2) == 0);
    o.background = o.gradient = true;
    o.bgA = Color(1, 1, 1, 1); o.bgB = Color(0, 0, 0, 1);
    const auto g = picture(o, 1, true);
    CHECK(!g.empty() && g[4] > 240 && g[(99 * 100 + 1) * 4] < 15);
}

TEST(axis_lines_lie_under_the_images_one_pixel_wide) {
    Device d;
    CHECK(d.ok);
    if (!d.ok) return;
    RenderOptions o;
    o.gradient = true;
    o.bgA = o.bgB = Color(1, 1, 1, 1);
    for (float zoom : {0.3f, 1.0f, 7.7f})
        for (float cam : {0.0f, 3.3f}) {
            RenderTarget rt;
            CHECK(d.gfx.ensureTarget(rt, 100, 100));
            d.gfx.begin(rt, cam, cam, zoom, o);
            d.gfx.drawAxis(false, 0, 1, Color(0, 0, 0, 1));
            d.gfx.drawAxis(true, 0, 1, Color(0, 0, 0, 1));
            d.gfx.end();
            const auto p = d.gfx.readback(rt);
            const int x = (int)std::floor(50 - cam * zoom), y = (int)std::floor(50 + cam * zoom);
            int dark = 0;
            for (size_t i = 0; i < p.size(); i += 4) dark += p[i] < 128;
            CHECK(dark == 199); // one row and one column, sharp
            CHECK(p[((size_t)3 * 100 + x) * 4] < 10 && p[((size_t)y * 100 + 97) * 4] < 10);
        }
}

TEST(checkers_keep_their_place_and_colours_at_every_zoom) {
    Device d;
    CHECK(d.ok);
    if (!d.ok) return;
    RenderOptions o;
    o.checkerWorld = true;
    o.checker = 50;
    o.bgA = Color(0, 0, 0, 1);
    o.bgB = Color(1, 1, 1, 1);
    auto shot = [&](float zoom, float cam) {
        RenderTarget rt;
        CHECK(d.gfx.ensureTarget(rt, 100, 100));
        d.gfx.begin(rt, cam, cam, zoom, o);
        d.gfx.end();
        return d.gfx.readback(rt);
    };
    // The middle of the first cells around the origin, from close by to far out: no cell ever swaps its colour or changes its size.
    for (float zoom : {1.9f, 0.9f, 0.5f, 0.25f, 0.21f, 0.19f, 0.15f, 0.1f, 0.09f}) {
        const auto p = shot(zoom, 0);
        for (int cy = -2; cy < 2; cy++)
            for (int cx = -2; cx < 2; cx++) {
                const int x = (int)std::floor(50 + (cx + 0.5f) * 50 * zoom), y = (int)std::floor(50 - (cy + 0.5f) * 50 * zoom);
                if (x < 0 || y < 0 || x > 99 || y > 99) continue;
                const int v = p[((size_t)y * 100 + x) * 4];
                CHECK((cx + cy) % 2 == 0 ? v < 60 : v > 195);
            }
    }
    // Cells far smaller than a pixel: one even colour, wherever the view is.
    for (float cam : {0.0f, 1234.5f}) {
        const auto p = shot(0.001f, cam);
        int lo = 255, hi = 0;
        for (size_t i = 0; i < p.size(); i += 4) { lo = std::min(lo, (int)p[i]); hi = std::max(hi, (int)p[i]); }
        CHECK(lo > 115 && hi < 140);
    }
}
