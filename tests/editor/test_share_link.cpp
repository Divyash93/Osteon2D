// File > Share Link: the payload layout, base64url, image resizing and colour bleeding, and a link for the sample.
#include "../Test.h"
#include "Document.h"
#include "Gfx.h"
#include "ShareLink.h"
#include "json.hpp"
#include <string>
#include <vector>

using namespace osteon;

namespace {

bool fakeJpeg(const uint8_t* px, int w, int h, int quality, std::vector<uint8_t>& out) {
    out = {0xFF, 0xD8, (uint8_t)w, (uint8_t)h, (uint8_t)quality, px[0], px[1], px[2], px[3], 0xFF, 0xD9};
    return true;
}

} // namespace

TEST(share_link_base64url_and_payload_round_trip) {
    for (size_t n = 0; n < 40; n++) {
        std::vector<uint8_t> in(n), back;
        for (size_t i = 0; i < n; i++) in[i] = (uint8_t)(i * 37 + 11);
        const std::string t = base64UrlEncode(in.data(), in.size());
        CHECK(t.find_first_of("+/=") == std::string::npos);
        CHECK(base64UrlDecode(t, back) && back == in);
    }
    std::vector<uint8_t> junk;
    CHECK(!base64UrlDecode("ab$c", junk));

    // One opaque page and one with transparency: only the second carries an alpha mask.
    SharePage opaque{"a.png", 2, 1, {10, 20, 30, 255, 40, 50, 60, 255}};
    SharePage clear{"a_2.png", 2, 1, {0, 0, 0, 0, 200, 0, 0, 128}};
    ShareLinkOptions o;
    o.title = "Hero";
    o.animation = "walk";
    o.jpegQuality = 300; // clamped to 100
    std::vector<uint8_t> payload;
    std::string err;
    CHECK(buildSharePayload("{\"skeleton\":{\"spine\":\"4.2.00\"},\"bones\":[{\"name\":\"root\"}]}", "a.png\nsize:2,1\n", {opaque, clear}, o, fakeJpeg, payload, err));
    SharePayloadView v;
    CHECK(parseSharePayload(payload, v));
    const nlohmann::json m = nlohmann::json::parse(v.manifest);
    CHECK(m["v"] == 1);
    CHECK(m["skeleton"]["bones"][0]["name"] == "root");
    CHECK(m["atlas"] == "a.png\nsize:2,1\n");
    CHECK(m["options"]["title"] == "Hero");
    CHECK(m["options"]["animation"] == "walk");
    CHECK(m["options"]["background"] == "#1c1d21");
    CHECK(m["pages"].size() == 2u && m["pages"][1]["file"] == "a_2.png");
    CHECK(v.jpeg.size() == 2u && v.jpeg[0][4] == 100);
    CHECK(v.jpeg[0][8] == 255); // the colour image is always opaque
    CHECK(v.alpha[0].empty());
    CHECK((v.alpha[1] == std::vector<uint8_t>{0, 128}));
    // The clear pixel took the colour of its visible neighbour (no dark fringe).
    CHECK(v.jpeg[1][5] == 200);
    // Bad skeleton JSON or a bad page fails cleanly.
    CHECK(!buildSharePayload("not json", "", {opaque}, o, fakeJpeg, payload, err));
    CHECK(!buildSharePayload("{}", "", {SharePage{"x", 3, 3, {}}}, o, fakeJpeg, payload, err));
    // Truncated payloads are refused.
    CHECK(buildSharePayload("{}", "", {opaque, clear}, o, fakeJpeg, payload, err));
    std::vector<uint8_t> cut(payload.begin(), payload.end() - 1);
    CHECK(!parseSharePayload(cut, v));

    // Through the link and back.
    const std::string link = shareLinkFromPayload(kSharePlayerUrl, payload);
    CHECK(link.rfind(std::string(kSharePlayerUrl) + "#o1.", 0) == 0);
    std::vector<uint8_t> back;
    CHECK(payloadFromShareLink(link, back) && back == payload);
    CHECK(!payloadFromShareLink("https://example.com/#nothing", back));
}

TEST(share_link_resize_and_bleed) {
    // 4x2 -> 2x1: each output pixel averages a 2x2 block; transparent pixels do not darken the colour.
    std::vector<uint8_t> src(4 * 2 * 4, 0);
    auto set = [&](int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) { uint8_t* p = &src[(y * 4 + x) * 4]; p[0] = r; p[1] = g; p[2] = b; p[3] = a; };
    set(0, 0, 255, 0, 0, 255); set(1, 0, 255, 0, 0, 255); set(0, 1, 255, 0, 0, 255); // three red, one clear
    for (int x = 2; x < 4; x++) for (int y = 0; y < 2; y++) set(x, y, 0, 0, 255, 255);
    const std::vector<uint8_t> out = resizeRgba(src, 4, 2, 2, 1);
    CHECK(out[0] == 255 && out[1] == 0 && out[2] == 0);
    CHECK_NEAR(out[3], 191, 1);
    CHECK(out[4] == 0 && out[6] == 255 && out[7] == 255);
    // Upscaling and same size keep the pixels.
    CHECK(resizeRgba(src, 4, 2, 4, 2) == src);

    // Bleed: a 5x1 strip with green on the left; the clear pixels turn green near it, grey stays only where unreachable.
    std::vector<uint8_t> strip(40 * 4, 0);
    strip[1] = 200;
    strip[3] = 255;
    bleedTransparentColors(strip, 40, 1);
    CHECK(strip[4 + 1] == 200 && strip[4 + 3] == 0); // alpha untouched
    CHECK(strip[16 * 4 + 1] == 200);
    CHECK(strip[39 * 4] == 128 && strip[39 * 4 + 1] == 128); // further than 16 pixels: flat grey
}

TEST(share_link_for_the_sample) {
    Document doc;
    doc.keepRecent = false;
    std::string err;
    if (!doc.openFile(test::repoPath("samples/showcase/showcase.ost"), err)) { test::fail(__FILE__, __LINE__, "cannot open the sample: " + err); return; }
    ShareLinkOptions o;
    o.animation = "walk";
    std::string full, half;
    std::vector<std::string> warnings;
    CHECK(doc.buildShareLink(o, full, err, &warnings));
    CHECK(warnings.empty());
    o.imageScale = 0.5f;
    CHECK(doc.buildShareLink(o, half, err));
    CHECK(half.size() < full.size() * 3 / 4);
    CHECK(full.size() < kShareLinkMaxBrowser);

    std::vector<uint8_t> payload;
    CHECK(payloadFromShareLink(half, payload));
    SharePayloadView v;
    CHECK(parseSharePayload(payload, v));
    const nlohmann::json m = nlohmann::json::parse(v.manifest);
    CHECK(m["skeleton"]["bones"].size() == doc.data.bones.size());
    CHECK(m["skeleton"]["animations"].contains("walk"));
    CHECK(m["options"]["animation"] == "walk");
    CHECK(!m["pages"].empty());
    // The colour is a real JPEG of the page size; the mask covers every pixel.
    for (size_t i = 0; i < v.jpeg.size(); i++) {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        CHECK(decodeImageMemory(v.jpeg[i].data(), v.jpeg[i].size(), w, h, px));
        CHECK(w == m["pages"][i]["w"].get<int>() && h == m["pages"][i]["h"].get<int>());
        CHECK(v.alpha[i].empty() || v.alpha[i].size() == (size_t)w * h);
        CHECK(m["atlas"].get<std::string>().find(m["pages"][i]["file"].get<std::string>()) != std::string::npos);
    }
    // An animation that does not exist falls back to the first one.
    o.animation = "no such animation";
    CHECK(doc.buildShareLink(o, half, err));
    CHECK(payloadFromShareLink(half, payload) && parseSharePayload(payload, v));
    CHECK(nlohmann::json::parse(v.manifest)["options"]["animation"] == "");
}
