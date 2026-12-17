#include "LottieExport.h"
#include "Update.h"
#include "WebExport.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace osteon {

using Json = nlohmann::ordered_json;

namespace {

constexpr double kPi = 3.14159265358979323846;

double r3(double v) { double r = std::round(v * 1000) / 1000; return r == 0 ? 0 : r; } // no "-0"

// Lottie's blend mode numbers. Additive has no Lottie mode that players draw, so it uses Screen (the caller warns).
int lottieBlend(int blend) { return blend == 2 ? 1 : blend == 1 || blend == 3 ? 2 : 0; }

// An animatable property from one value per frame, starting at frame `start`.
// Linear keys follow the motion between frames; hold keys jump (visibility).
Json property(const std::vector<std::vector<double>>& values, int start, bool hold, bool scalar) {
    const size_t n = values.size();
    auto out = [&](const std::vector<double>& v) { return scalar ? Json(v[0]) : Json(v); };
    bool constant = true;
    for (size_t k = 1; k < n && constant; k++) constant = values[k] == values[0];
    if (constant) return Json{{"a", 0}, {"k", out(values[0])}};
    Json keys = Json::array();
    for (size_t k = 0; k < n; k++) {
        const bool same = k > 0 && values[k] == values[k - 1];
        if (hold ? same : same && k + 1 < n && values[k] == values[k + 1]) continue; // nothing changes at this key
        Json key = {{"t", start + (int)k}, {"s", values[k]}};
        if (k + 1 < n) {
            if (hold) key["h"] = 1;
            else { key["i"] = {{"x", Json::array({1})}, {"y", Json::array({1})}}; key["o"] = {{"x", Json::array({0})}, {"y", Json::array({0})}}; }
        }
        keys.push_back(std::move(key));
    }
    return Json{{"a", 1}, {"k", keys}};
}

} // namespace

void decomposeLottie(const float m[6], float& rotation, float& scaleX, float& scaleY, float& skew) {
    // m = R(rotation) * [[1, -tan(skew)], [0, 1]] * diag(scaleX, scaleY): a QR split of the 2x2 part.
    const double a = m[0], c = m[1], b = m[2], d = m[3];
    const double sx = std::hypot(a, c);
    double r = 0, shear = b, sy = d;
    if (sx > 1e-9) {
        r = std::atan2(c, a);
        shear = std::cos(r) * b + std::sin(r) * d;
        sy = -std::sin(r) * b + std::cos(r) * d;
    }
    rotation = (float)(r * 180 / kPi);
    scaleX = (float)sx;
    scaleY = (float)sy;
    skew = std::fabs(sy) > 1e-9 ? (float)(std::atan(-shear / sy) * 180 / kPi) : 0.0f;
}

void composeLottie(float rotation, float scaleX, float scaleY, float skew, float x, float y, float m[6]) {
    const double r = rotation * kPi / 180, t = std::tan(skew * kPi / 180), cs = std::cos(r), sn = std::sin(r);
    const double ub = -t * scaleY; // the upper-right of the skew * scale matrix
    m[0] = (float)(cs * scaleX);
    m[1] = (float)(sn * scaleX);
    m[2] = (float)(cs * ub - sn * scaleY);
    m[3] = (float)(sn * ub + cs * scaleY);
    m[4] = x;
    m[5] = y;
}

std::string buildLottie(const std::vector<LottieFrame>& frames, const std::vector<LottieImage>& images, int w, int h, float fps, const std::string& name) {
    const int n = (int)frames.size();
    Json assets = Json::array();
    for (size_t i = 0; i < images.size(); i++)
        assets.push_back({{"id", "image_" + std::to_string(i)},
                          {"w", images[i].w},
                          {"h", images[i].h},
                          {"u", ""},
                          {"p", "data:image/png;base64," + base64Encode(images[i].png.data(), images[i].png.size())},
                          {"e", 1},
                          {"nm", images[i].name}});

    std::vector<std::unordered_map<std::string, int>> byKey(n);
    for (int f = 0; f < n; f++)
        for (int p = 0; p < (int)frames[f].pieces.size(); p++) byKey[f].emplace(frames[f].pieces[p].key, p);

    Json layers = Json::array();
    int index = 1;
    // Frames with the same draw order share layers; a new draw order starts a new set of layers.
    for (int a = 0; a < n;) {
        int b = a;
        while (b + 1 < n && frames[b + 1].drawOrder == frames[a].drawOrder) b++;
        std::vector<Json> segment; // back to front
        for (int slot : frames[a].drawOrder) {
            std::vector<std::string> keys; // in the order they first appear
            for (int f = a; f <= b; f++)
                for (const LottiePiece& p : frames[f].pieces)
                    if (p.slot == slot && std::find(keys.begin(), keys.end(), p.key) == keys.end()) keys.push_back(p.key);
            for (const std::string& key : keys) {
                const int count = b - a + 1;
                std::vector<const LottiePiece*> at(count, nullptr);
                for (int f = a; f <= b; f++) {
                    auto it = byKey[f].find(key);
                    if (it != byKey[f].end()) at[f - a] = &frames[f].pieces[it->second];
                }
                const LottiePiece* first = nullptr;
                for (const LottiePiece* p : at) if (p) { first = p; break; }
                // Frames where the piece is not drawn keep the nearest pose and go fully transparent.
                std::vector<std::vector<double>> pos, rot, scl, skw, opa;
                const LottiePiece* last = first;
                double prevRot = 0;
                for (int k = 0; k < count; k++) {
                    const LottiePiece* p = at[k] ? at[k] : last;
                    last = p;
                    float r, sx, sy, sk;
                    decomposeLottie(p->m, r, sx, sy, sk);
                    double rr = r;
                    if (k > 0) rr += 360 * std::round((prevRot - rr) / 360); // turn the short way between frames
                    prevRot = rr;
                    pos.push_back({r3(p->m[4]), r3(p->m[5]), 0});
                    rot.push_back({r3(rr)});
                    scl.push_back({r3(sx * 100), r3(sy * 100), 100});
                    skw.push_back({r3(sk)});
                    opa.push_back({at[k] ? r3(std::clamp(at[k]->alpha, 0.0f, 1.0f) * 100) : 0.0});
                }
                Json layer = {{"ddd", 0},
                              {"ind", index++},
                              {"ty", 2},
                              {"nm", key},
                              {"refId", "image_" + std::to_string(first->image)},
                              {"sr", 1},
                              {"ks", {{"o", property(opa, a, true, true)},
                                      {"r", property(rot, a, false, true)},
                                      {"p", property(pos, a, false, false)},
                                      {"a", {{"a", 0}, {"k", Json::array({0, 0, 0})}}},
                                      {"s", property(scl, a, false, false)},
                                      {"sk", property(skw, a, false, true)},
                                      {"sa", {{"a", 0}, {"k", 0}}}}},
                              {"ao", 0},
                              {"ip", a},
                              {"op", b + 1},
                              {"st", 0},
                              {"bm", lottieBlend(first->blend)}};
                if (!first->mask.empty()) {
                    Json v = Json::array(), zero = Json::array();
                    for (size_t i = 0; i + 1 < first->mask.size(); i += 2) {
                        v.push_back({r3(first->mask[i]), r3(first->mask[i + 1])});
                        zero.push_back({0, 0});
                    }
                    layer["hasMask"] = true;
                    layer["masksProperties"] = Json::array({{{"inv", false},
                                                             {"mode", "a"},
                                                             {"pt", {{"a", 0}, {"k", {{"i", zero}, {"o", zero}, {"v", v}, {"c", true}}}}},
                                                             {"o", {{"a", 0}, {"k", 100}}},
                                                             {"x", {{"a", 0}, {"k", 0}}},
                                                             {"nm", "Mask"}}});
                }
                segment.push_back(std::move(layer));
            }
        }
        for (auto it = segment.rbegin(); it != segment.rend(); ++it) layers.push_back(std::move(*it)); // Lottie lists the top layer first
        a = b + 1;
    }

    Json doc = {{"v", "5.7.4"},
                {"fr", fps},
                {"ip", 0},
                {"op", std::max(1, n - 1)},
                {"w", w},
                {"h", h},
                {"nm", name},
                {"ddd", 0},
                {"meta", {{"g", std::string("Osteon2D ") + kOsteonVersion}}},
                {"assets", assets},
                {"layers", layers},
                {"markers", Json::array()}};
    return doc.dump();
}

} // namespace osteon
