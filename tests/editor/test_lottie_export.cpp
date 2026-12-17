// File > Export > Lottie: images as layers with transforms baked per frame.
#include "../Test.h"
#include "Document.h"
#include "LottieExport.h"
#include "Util.h"
#include "json.hpp"
#include <cmath>
#include <filesystem>
#include <windows.h>
#include <objbase.h>

using namespace osteon;
namespace fs = std::filesystem;

namespace {

using test::repoPath;

// The value of a Lottie property at frame t, the way players read it.
std::vector<double> valueAt(const nlohmann::json& prop, double t) {
    auto vec = [](const nlohmann::json& v) { return v.is_array() ? v.get<std::vector<double>>() : std::vector<double>{v.get<double>()}; };
    if (prop["a"] == 0) return vec(prop["k"]);
    const nlohmann::json& keys = prop["k"];
    if (t <= keys[0]["t"].get<double>()) return vec(keys[0]["s"]);
    for (size_t i = 0; i + 1 < keys.size(); i++) {
        double t0 = keys[i]["t"], t1 = keys[i + 1]["t"];
        if (t < t0 || t >= t1) continue;
        std::vector<double> a = vec(keys[i]["s"]), b = vec(keys[i + 1]["s"]);
        if (keys[i].contains("h") && keys[i]["h"] == 1) return a;
        for (size_t k = 0; k < a.size(); k++) a[k] += (b[k] - a[k]) * (t - t0) / (t1 - t0);
        return a;
    }
    return vec(keys[keys.size() - 1]["s"]);
}

} // namespace

TEST(lottie_decompose_then_compose_gives_the_matrix_back) {
    const float cases[][4] = {{1, 0, 0, 1}, {0, 1, -1, 0}, {2, 0.5f, -0.3f, 1.5f}, {-1, 0, 0, 1}, {0.7f, -0.7f, 0.9f, 0.4f}, {1, 0, 0.8f, 1}, {0.2f, 0, 0, -3}};
    for (const auto& c : cases) {
        float m[6] = {c[0], c[1], c[2], c[3], 12.5f, -4}, back[6], r, sx, sy, sk;
        decomposeLottie(m, r, sx, sy, sk);
        composeLottie(r, sx, sy, sk, m[4], m[5], back);
        for (int i = 0; i < 6; i++) CHECK(std::fabs(back[i] - m[i]) < 1e-4f);
    }
    float r, sx, sy, sk, rot[6] = {0, 1, -1, 0, 0, 0}; // y down: x axis turned onto the y axis is 90 degrees clockwise
    decomposeLottie(rot, r, sx, sy, sk);
    CHECK(std::fabs(r - 90) < 1e-4f && std::fabs(sx - 1) < 1e-5f && std::fabs(sy - 1) < 1e-5f && std::fabs(sk) < 1e-4f);
}

TEST(lottie_layers_follow_draw_order_and_hide_what_is_not_drawn) {
    LottieImage img{"dot", 4, 4, {1, 2, 3}};
    auto piece = [](const char* key, int slot, float x, float alpha) {
        LottiePiece p;
        p.key = key;
        p.slot = slot;
        p.m[4] = x;
        p.alpha = alpha;
        return p;
    };
    std::vector<LottieFrame> frames(4);
    frames[0] = {{0, 1}, {piece("a", 0, 0, 1), piece("b", 1, 5, 1)}};
    frames[1] = {{0, 1}, {piece("a", 0, 10, 1)}};             // b not drawn
    frames[2] = {{1, 0}, {piece("a", 0, 20, 0.5f), piece("b", 1, 5, 1)}}; // draw order flips
    frames[3] = {{1, 0}, {piece("a", 0, 30, 0.5f), piece("b", 1, 5, 1)}};
    nlohmann::json j = nlohmann::json::parse(buildLottie(frames, {img}, 64, 32, 24, "test"));
    CHECK(j["fr"] == 24 && j["op"] == 3 && j["w"] == 64 && j["h"] == 32 && j["assets"].size() == 1);
    CHECK(j["assets"][0]["p"].get<std::string>().rfind("data:image/png;base64,", 0) == 0);
    const auto& L = j["layers"];
    CHECK(L.size() == 4);
    // First set (frames 0-1): b over a, listed top first. Second set (frames 2-3): a over b.
    CHECK(L[0]["nm"] == "b" && L[1]["nm"] == "a" && L[0]["ip"] == 0 && L[0]["op"] == 2);
    CHECK(L[2]["nm"] == "a" && L[3]["nm"] == "b" && L[2]["ip"] == 2 && L[2]["op"] == 4);
    CHECK(valueAt(L[0]["ks"]["o"], 0)[0] == 100 && valueAt(L[0]["ks"]["o"], 1)[0] == 0);   // b hidden in frame 1
    CHECK(valueAt(L[1]["ks"]["p"], 0.5)[0] == 5);                                            // a moves linearly between frames
    CHECK(valueAt(L[2]["ks"]["o"], 2)[0] == 50);
    CHECK(L[3]["ks"]["p"]["a"] == 0);                                                        // b never moves there: no keys
}

TEST(lottie_export_places_every_image_where_the_skeleton_draws_it) {
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Document doc;
    std::string err;
    if (!doc.openFile(repoPath("runtimes/tests/picture_rig/rig.json"), err)) { test::fail(__FILE__, __LINE__, "cannot open the test rig: " + err); return; }
    doc.keepRecent = false;
    const int anim = doc.data.findAnimation("test");
    CHECK(anim >= 0);
    std::string out = normalizePath((fs::temp_directory_path() / "osteon_lottie_test.json").string());
    LottieOptions o;
    o.anim = anim;
    o.warmup = 0;
    std::vector<std::string> warnings;
    CHECK(doc.exportLottie(out, o, err, &warnings));
    bool bentWarning = false;
    for (const std::string& w : warnings) bentWarning |= w.find("per triangle") != std::string::npos;
    CHECK(bentWarning); // the cape is a weighted mesh that bends
    std::string text;
    CHECK(readTextFile(out, text));
    nlohmann::json j = nlohmann::json::parse(text);
    const float fps = doc.data.fps > 0 ? doc.data.fps : 30;
    const int frames = (int)std::floor(doc.data.animations[anim].duration() * fps + 0.5f) + 1;
    CHECK(j["op"] == frames - 1 && j["fr"] == fps);
    CHECK(j["assets"].size() == 7); // cape, upper_arm, torso, lower_arm, head, eye_open, eye_closed

    // Pose the skeleton like the exporter and compare the corners of every region with the layer that draws it.
    Skeleton s(doc.data);
    s.skin = doc.skin;
    s.updateCacheOrder();
    float x0 = 1e30f, y1 = -1e30f;
    for (int f = 0; f < frames; f++) {
        s.setToSetupPose();
        applyAnimation(doc.data.animations[anim], s, f / fps, f / fps, false, nullptr, 1, MixBlend::Setup);
        s.updateWorldTransform(Physics::Update);
        float a, b, c, d;
        if (s.bounds(a, b, c, d)) { x0 = std::min(x0, a); y1 = std::max(y1, d); }
    }
    std::map<std::string, nlohmann::json> assets;
    for (const auto& a : j["assets"]) assets[a["id"]] = a;
    int checked = 0;
    std::vector<float> world;
    for (int f : {0, frames / 3, frames - 1}) {
        s.setToSetupPose();
        applyAnimation(doc.data.animations[anim], s, f / fps, f / fps, false, nullptr, 1, MixBlend::Setup);
        s.updateWorldTransform(Physics::Update);
        for (int si : s.drawOrder) {
            const Slot& slot = s.slots[si];
            const Attachment* att = s.attachmentFor(slot);
            if (!att || att->type != AttachmentType::Region || !s.worldVertices(slot, *att, world)) continue;
            const std::string key = doc.data.slots[si].name + "/" + att->imagePath();
            const nlohmann::json* layer = nullptr;
            for (const auto& l : j["layers"])
                if (l["nm"] == key && l["ip"] <= f && (f < l["op"] || (f == frames - 1 && l["op"] == frames))) layer = &l;
            CHECK(layer != nullptr);
            if (!layer) continue;
            const auto& ks = (*layer)["ks"];
            CHECK(valueAt(ks["o"], f)[0] > 0);
            std::vector<double> p = valueAt(ks["p"], f), sc = valueAt(ks["s"], f);
            float m[6];
            composeLottie((float)valueAt(ks["r"], f)[0], (float)sc[0] / 100, (float)sc[1] / 100, (float)valueAt(ks["sk"], f)[0], (float)p[0], (float)p[1], m);
            const auto& asset = assets[(*layer)["refId"]];
            const float W = asset["w"], H = asset["h"];
            const float corners[4][2] = {{0, H}, {0, 0}, {W, 0}, {W, H}}; // BL, TL, TR, BR of the image
            for (int k = 0; k < 4; k++) {
                float cx = m[0] * corners[k][0] + m[2] * corners[k][1] + m[4], cy = m[1] * corners[k][0] + m[3] * corners[k][1] + m[5];
                float ex = world[k * 2] - x0 + o.pad, ey = y1 - world[k * 2 + 1] + o.pad;
                CHECK(std::fabs(cx - ex) < 0.02f && std::fabs(cy - ey) < 0.02f);
            }
            checked++;
        }
    }
    CHECK(checked >= 12);
    // The cape becomes a layer per triangle, each cut to its triangle.
    int capeParts = 0;
    for (const auto& l : j["layers"])
        if (l["nm"].get<std::string>().rfind("cape/cape#", 0) == 0) { capeParts++; CHECK(l["hasMask"] == true && l["masksProperties"][0]["pt"]["k"]["v"].size() == 3); }
    CHECK(capeParts > 0);
}

TEST(lottie_export_bakes_tints_that_stay_put) {
    (void)CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Document doc;
    std::string err;
    if (!doc.openFile(repoPath("runtimes/tests/picture_rig/rig.json"), err)) { test::fail(__FILE__, __LINE__, "cannot open the test rig: " + err); return; }
    doc.keepRecent = false;
    const int arm = doc.data.findSlot("upper_arm");
    CHECK(arm >= 0);
    doc.data.slots[arm].color = Color(0.5f, 0.5f, 1, 1); // a darker, bluer arm in every frame
    LottieOptions o;
    o.anim = doc.data.findAnimation("wave");
    std::vector<std::string> warnings;
    std::string out = normalizePath((fs::temp_directory_path() / "osteon_lottie_tint.json").string());
    CHECK(doc.exportLottie(out, o, err, &warnings));
    for (const std::string& w : warnings) CHECK(w.find("tint") == std::string::npos);
    std::string text;
    CHECK(readTextFile(out, text));
    nlohmann::json j = nlohmann::json::parse(text);
    bool tintedAsset = false, plainArm = false, tintedLayer = false;
    for (const auto& a : j["assets"]) {
        tintedAsset |= a["nm"] == "upper_arm #8080FF";
        plainArm |= a["nm"] == "upper_arm";
    }
    for (const auto& l : j["layers"]) tintedLayer |= l["nm"] == "upper_arm/upper_arm #8080FF";
    CHECK(tintedAsset && tintedLayer);
    CHECK(!plainArm); // the untinted arm is never drawn, so it is left out
    CHECK(j["assets"].size() == 6);
}
