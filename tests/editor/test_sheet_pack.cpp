// Sprite sheet packing options: trim, tight packing, duplicate frames, several pages, power of two, extrude, JSON Array.
#include "../Test.h"
#include "AnimExport.h"
#include "Update.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>

using namespace osteon;

namespace {

using Frames = std::vector<std::vector<uint8_t>>;

// A w x h frame filled with colours that depend on the seed, opaque inside (bx, by, bw, bh) (clipped to the frame) and transparent elsewhere.
std::vector<uint8_t> blockFrame(int w, int h, int bx, int by, int bw, int bh, int seed) {
    std::vector<uint8_t> px((size_t)w * h * 4, 0);
    for (int y = by; y < std::min(h, by + bh); y++)
        for (int x = bx; x < std::min(w, bx + bw); x++) {
            uint8_t* p = &px[((size_t)y * w + x) * 4];
            p[0] = (uint8_t)(x * 13 + seed * 31);
            p[1] = (uint8_t)(y * 17 + seed * 7);
            p[2] = (uint8_t)(seed * 53 + 1);
            p[3] = (uint8_t)(128 + (x + y + seed) % 128);
        }
    return px;
}

const uint8_t* sheetPx(const SpriteSheet& s, int x, int y) { return &s.rgba[((size_t)y * s.w + x) * 4]; }
const uint8_t* framePx(const std::vector<uint8_t>& f, int w, int x, int y) { return &f[((size_t)y * w + x) * 4]; }

// The frame entries of a page by name, from either JSON format.
std::map<std::string, nlohmann::json> pageFrames(const SpriteSheet& s) {
    std::map<std::string, nlohmann::json> out;
    nlohmann::json j = nlohmann::json::parse(s.json);
    if (j["frames"].is_array()) for (const nlohmann::json& e : j["frames"]) out[e["filename"].get<std::string>()] = e;
    else for (auto it = j["frames"].begin(); it != j["frames"].end(); ++it) out[it.key()] = it.value();
    return out;
}

// Every frame's pixels come back from the sheet: the trimmed rectangle holds them and the rest of the frame is transparent.
bool roundTrips(const std::vector<SpriteSheet>& pages, const std::string& anim, const Frames& frames, int w, int h) {
    for (size_t f = 0; f < frames.size(); f++) {
        char id[64];
        std::snprintf(id, sizeof id, "%s_%04d", anim.c_str(), (int)f);
        const SpriteSheet* page = nullptr;
        nlohmann::json e;
        for (const SpriteSheet& p : pages) {
            auto all = pageFrames(p);
            if (all.count(id)) { page = &p; e = all[id]; }
        }
        if (!page || e["sourceSize"]["w"] != w || e["sourceSize"]["h"] != h) return false;
        const int x = e["frame"]["x"], y = e["frame"]["y"], fw = e["frame"]["w"], fh = e["frame"]["h"];
        const int ox = e["spriteSourceSize"]["x"], oy = e["spriteSourceSize"]["y"];
        if (e["spriteSourceSize"]["w"] != fw || e["spriteSourceSize"]["h"] != fh || x < 0 || y < 0 || x + fw > page->w || y + fh > page->h) return false;
        for (int yy = 0; yy < h; yy++)
            for (int xx = 0; xx < w; xx++) {
                const uint8_t* src = framePx(frames[f], w, xx, yy);
                const bool inside = xx >= ox && yy >= oy && xx < ox + fw && yy < oy + fh;
                if (inside ? memcmp(src, sheetPx(*page, x + xx - ox, y + yy - oy), 4) != 0 : src[3] != 0) return false;
            }
    }
    return true;
}

// The sheet JSON exactly as buildSpriteSheet wrote it before the packing options.
std::string oldGridJson(int n, int fw, int fh, int columns, int padding, const std::string& name, const std::string& image, float fps, int sw, int sh) {
    nlohmann::ordered_json framesJson = nlohmann::ordered_json::object(), names = nlohmann::ordered_json::array();
    const int duration = (int)std::lround(1000.0 / std::max(0.01f, fps));
    for (int i = 0; i < n; i++) {
        const int x = i % columns * (fw + padding), y = i / columns * (fh + padding);
        char id[32];
        std::snprintf(id, sizeof id, "_%04d", i);
        framesJson[name + id] = {{"frame", {{"x", x}, {"y", y}, {"w", fw}, {"h", fh}}},
                                 {"rotated", false},
                                 {"trimmed", false},
                                 {"spriteSourceSize", {{"x", 0}, {"y", 0}, {"w", fw}, {"h", fh}}},
                                 {"sourceSize", {{"w", fw}, {"h", fh}}},
                                 {"duration", duration}};
        names.push_back(name + id);
    }
    nlohmann::ordered_json doc;
    doc["frames"] = framesJson;
    doc["animations"] = {{name, names}};
    doc["meta"] = {{"app", "https://divyash93.github.io/Osteon2D/"}, {"version", kOsteonVersion}, {"image", image}, {"format", "RGBA8888"},
                   {"size", {{"w", sw}, {"h", sh}}}, {"scale", "1"}, {"frameRate", fps}};
    return doc.dump(2) + "\n";
}

Frames variedFrames(int w, int h, int n) {
    Frames frames;
    for (int f = 0; f < n; f++) frames.push_back(blockFrame(w, h, f % 5, (f * 3) % 4, 3 + f % 6, 2 + (f * 5) % 7, f));
    return frames;
}

} // namespace

TEST(sheet_default_grid_matches_the_old_output) {
    const int w = 10, h = 6, n = 7;
    Frames frames = variedFrames(w, h, n);
    SheetOptions o;
    o.columns = 3;
    o.padding = 2;
    std::vector<SpriteSheet> pages = buildSpriteSheets({{"run", &frames, w, h}}, o, "run", 30);
    CHECK(pages.size() == 1);
    if (pages.size() != 1) return;
    const SpriteSheet& s = pages[0];
    CHECK(s.columns == 3 && s.rows == 3 && s.w == 3 * w + 2 * 2 && s.h == 3 * h + 2 * 2);
    CHECK(s.imageFile == "run.png" && s.jsonFile == "run.json");
    CHECK(s.json == oldGridJson(n, w, h, 3, 2, "run", "run.png", 30, s.w, s.h));
    SpriteSheet old = buildSpriteSheet(frames, w, h, 3, 2, "run", "run.png", 30);
    CHECK(old.json == s.json && old.rgba == s.rgba && old.w == s.w && old.h == s.h);
    // Auto columns stay as they were too.
    SpriteSheet a = buildSpriteSheet(Frames(16, frames[0]), w, h, 0, 0, "idle", "idle.png", 24);
    CHECK(a.json == oldGridJson(16, w, h, a.columns, 0, "idle", "idle.png", 24, a.w, a.h));
    CHECK(buildSpriteSheets({}, o, "x", 30).empty());
}

TEST(sheet_trim_keeps_offsets_and_source_size) {
    const int w = 10, h = 8;
    Frames frames = {blockFrame(w, h, 3, 2, 4, 4, 1), blockFrame(w, h, 0, 0, w, h, 2), std::vector<uint8_t>((size_t)w * h * 4, 0)};
    SheetOptions o;
    o.trim = true;
    o.padding = 1;
    std::vector<SpriteSheet> pages = buildSpriteSheets({{"t", &frames, w, h}}, o, "t", 30);
    CHECK(pages.size() == 1);
    if (pages.empty()) return;
    auto all = pageFrames(pages[0]);
    const nlohmann::json& a = all["t_0000"];
    CHECK(a["trimmed"] == true && a["frame"]["w"] == 4 && a["frame"]["h"] == 4);
    CHECK(a["spriteSourceSize"]["x"] == 3 && a["spriteSourceSize"]["y"] == 2 && a["spriteSourceSize"]["w"] == 4 && a["spriteSourceSize"]["h"] == 4);
    CHECK(a["sourceSize"]["w"] == w && a["sourceSize"]["h"] == h);
    CHECK(all["t_0001"]["trimmed"] == false && all["t_0001"]["frame"]["w"] == w);
    CHECK(all["t_0002"]["trimmed"] == true && all["t_0002"]["frame"]["w"] == 1 && all["t_0002"]["frame"]["h"] == 1); // fully transparent: one pixel
    CHECK(roundTrips(pages, "t", frames, w, h));
}

TEST(sheet_tight_packing_has_no_overlaps_and_round_trips) {
    const int w = 12, h = 11, n = 23;
    Frames frames = variedFrames(w, h, n);
    for (int padding : {0, 2})
        for (bool pot : {false, true}) {
            SheetOptions o;
            o.trim = o.tight = true;
            o.padding = padding;
            o.pot = pot;
            std::vector<SpriteSheet> pages = buildSpriteSheets({{"p", &frames, w, h}}, o, "p", 30);
            CHECK(pages.size() == 1);
            if (pages.empty()) continue;
            CHECK(roundTrips(pages, "p", frames, w, h));
            std::vector<nlohmann::json> rects;
            for (auto& kv : pageFrames(pages[0])) rects.push_back(kv.second["frame"]);
            CHECK(rects.size() == (size_t)n);
            for (size_t i = 0; i < rects.size(); i++)
                for (size_t j = i + 1; j < rects.size(); j++) { // apart by at least the padding
                    const int ax = rects[i]["x"], ay = rects[i]["y"], aw = rects[i]["w"], ah = rects[i]["h"];
                    const int bx = rects[j]["x"], by = rects[j]["y"], bw = rects[j]["w"], bh = rects[j]["h"];
                    CHECK(ax + aw + padding <= bx || bx + bw + padding <= ax || ay + ah + padding <= by || by + bh + padding <= ay);
                }
            // Smaller than a grid of the same trimmed frames, and the same every time.
            SheetOptions g = o;
            g.tight = false;
            SpriteSheet grid = buildSpriteSheets({{"p", &frames, w, h}}, g, "p", 30)[0];
            if (!pot) CHECK((long long)pages[0].w * pages[0].h <= (long long)grid.w * grid.h);
            CHECK(buildSpriteSheets({{"p", &frames, w, h}}, o, "p", 30)[0].json == pages[0].json);
        }
}

TEST(sheet_dedupe_stores_identical_frames_once) {
    const int w = 9, h = 7;
    Frames frames;
    for (int f = 0; f < 6; f++) frames.push_back(blockFrame(w, h, 1, 1, 5, 4, f % 2));
    std::vector<uint8_t> moved((size_t)w * h * 4, 0); // the same picture as frame 0, moved 2 px right and 1 down: shared once trimmed
    for (int y = 0; y + 1 < h; y++) memcpy(&moved[((size_t)(y + 1) * w + 2) * 4], &frames[0][(size_t)y * w * 4], (size_t)(w - 2) * 4);
    frames.push_back(moved);
    SheetOptions o;
    o.dedupe = true;
    o.padding = 0;
    o.columns = 3;
    SpriteSheet s = buildSpriteSheets({{"d", &frames, w, h}}, o, "d", 30)[0];
    CHECK(s.w * s.h == 3 * w * h); // frames 0, 1 and the moved one
    o.trim = true;
    s = buildSpriteSheets({{"d", &frames, w, h}}, o, "d", 30)[0];
    CHECK(s.w * s.h == 2 * 5 * 4);
    auto all = pageFrames(s);
    CHECK(all.size() == 7);
    CHECK(all["d_0002"]["frame"] == all["d_0000"]["frame"] && all["d_0003"]["frame"] == all["d_0001"]["frame"] && all["d_0000"]["frame"] != all["d_0001"]["frame"]);
    CHECK(all["d_0006"]["frame"] == all["d_0000"]["frame"] && all["d_0006"]["spriteSourceSize"]["x"] == 3 && all["d_0006"]["spriteSourceSize"]["y"] == 2 && all["d_0000"]["spriteSourceSize"]["x"] == 1);
    nlohmann::json j = nlohmann::json::parse(s.json);
    CHECK(j["animations"]["d"].size() == 7 && j["animations"]["d"][4] == "d_0004" && j["animations"]["d"][6] == "d_0006");
    CHECK(roundTrips({s}, "d", frames, w, h));
}

TEST(sheet_splits_into_pages_at_the_max_size) {
    const int w = 30, h = 30, n = 20;
    Frames frames;
    for (int f = 0; f < n; f++) frames.push_back(blockFrame(w, h, 0, 0, w, h, f));
    for (bool tight : {false, true}) {
        SheetOptions o;
        o.padding = 2;
        o.maxSize = 64;
        o.tight = tight;
        std::vector<SpriteSheet> pages = buildSpriteSheets({{"m", &frames, w, h}}, o, "m", 30);
        CHECK(pages.size() == 5); // 2 x 2 frames per 64 px page
        if (pages.size() < 2) continue;
        size_t total = 0;
        for (size_t p = 0; p < pages.size(); p++) {
            CHECK(pages[p].w <= 64 && pages[p].h <= 64);
            CHECK(pages[p].imageFile == (p ? "m_" + std::to_string(p + 1) : std::string("m")) + ".png");
            nlohmann::json j = nlohmann::json::parse(pages[p].json);
            CHECK(j["meta"]["image"] == pages[p].imageFile);
            CHECK(j.contains("animations") == (p == 0));
            CHECK(j["meta"].contains("related_multi_packs") == (p == 0));
            total += j["frames"].size();
        }
        CHECK(total == (size_t)n);
        nlohmann::json first = nlohmann::json::parse(pages[0].json);
        CHECK(first["meta"]["related_multi_packs"].size() == 4 && first["meta"]["related_multi_packs"][0] == "m_2.json" && first["meta"]["related_multi_packs"][3] == "m_5.json");
        CHECK(first["animations"]["m"].size() == (size_t)n);
        CHECK(roundTrips(pages, "m", frames, w, h));
    }
    // A frame bigger than the limit still gets a page.
    SheetOptions o;
    o.maxSize = 16;
    o.tight = true;
    std::vector<SpriteSheet> pages = buildSpriteSheets({{"m", &frames, w, h}}, o, "m", 30);
    CHECK(pages.size() == (size_t)n && roundTrips(pages, "m", frames, w, h));
}

TEST(sheet_power_of_two_size) {
    const int w = 10, h = 6;
    Frames frames = variedFrames(w, h, 3);
    SheetOptions o;
    o.columns = 3;
    o.pot = true;
    SpriteSheet s = buildSpriteSheets({{"q", &frames, w, h}}, o, "q", 30)[0];
    CHECK(s.w == 64 && s.h == 8); // 34 x 6 rounded up
    nlohmann::json j = nlohmann::json::parse(s.json);
    CHECK(j["meta"]["size"]["w"] == 64 && j["meta"]["size"]["h"] == 8);
    CHECK(roundTrips({s}, "q", frames, w, h));
}

TEST(sheet_extrude_repeats_edge_pixels) {
    const int w = 4, h = 3;
    Frames frames = {blockFrame(w, h, 0, 0, w, h, 3), blockFrame(w, h, 0, 0, w, h, 4)};
    SheetOptions o;
    o.padding = 1;
    o.extrude = 2;
    o.columns = 2;
    SpriteSheet s = buildSpriteSheets({{"e", &frames, w, h}}, o, "e", 30)[0];
    CHECK(s.w == 2 * (w + 4) + 1 && s.h == h + 4);
    auto all = pageFrames(s);
    CHECK(all["e_0000"]["frame"]["x"] == 2 && all["e_0000"]["frame"]["y"] == 2 && all["e_0000"]["frame"]["w"] == w);
    CHECK(all["e_0001"]["frame"]["x"] == 2 + w + 2 + 1 + 2);
    CHECK(roundTrips({s}, "e", frames, w, h));
    const int x = 2, y = 2;
    CHECK(memcmp(sheetPx(s, x - 2, y - 2), framePx(frames[0], w, 0, 0), 4) == 0);         // corner
    CHECK(memcmp(sheetPx(s, x - 1, y + 1), framePx(frames[0], w, 0, 1), 4) == 0);         // left edge
    CHECK(memcmp(sheetPx(s, x + w + 1, y + 2), framePx(frames[0], w, w - 1, 2), 4) == 0); // right edge
    CHECK(memcmp(sheetPx(s, x + 3, y + h + 1), framePx(frames[0], w, 3, h - 1), 4) == 0); // bottom edge
    CHECK(sheetPx(s, x + w + 2, y)[3] == 0);                                              // the padding stays clear
}

TEST(sheet_json_array_format_and_several_animations) {
    Frames walk = variedFrames(8, 8, 3), run = variedFrames(12, 6, 2);
    SheetOptions o;
    o.arrayFormat = true;
    o.trim = o.tight = true;
    std::vector<SpriteSheet> pages = buildSpriteSheets({{"walk", &walk, 8, 8}, {"run", &run, 12, 6}}, o, "hero", 24);
    CHECK(pages.size() == 1);
    if (pages.empty()) return;
    nlohmann::json j = nlohmann::json::parse(pages[0].json);
    CHECK(j["frames"].is_array() && j["frames"].size() == 5);
    std::set<std::string> names;
    for (const nlohmann::json& e : j["frames"]) names.insert(e["filename"].get<std::string>());
    CHECK(names == std::set<std::string>({"walk_0000", "walk_0001", "walk_0002", "run_0000", "run_0001"}));
    CHECK(j["frames"][0]["filename"] == "walk_0000" && j["frames"][0].contains("frame") && j["frames"][0].contains("spriteSourceSize"));
    CHECK(j["animations"].size() == 2 && j["animations"]["walk"].size() == 3 && j["animations"]["run"][1] == "run_0001");
    CHECK(j["meta"]["image"] == "hero.png");
    CHECK(roundTrips(pages, "walk", walk, 8, 8) && roundTrips(pages, "run", run, 12, 6));
}
