#include "ShareLink.h"
#include "Deflate.h"
#include "Document.h"
#include "Geometry.h"
#include "Gfx.h"
#include "Inflate.h"
#include "RigChecks.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace osteon {

namespace {

void putU32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; i++) o.push_back((uint8_t)(v >> (8 * i))); }

std::string cssColor(const float c[3]) {
    char b[16];
    auto v = [](float f) { return (int)std::lround(std::clamp(f, 0.0f, 1.0f) * 255); };
    std::snprintf(b, sizeof b, "#%02x%02x%02x", v(c[0]), v(c[1]), v(c[2]));
    return b;
}

} // namespace

std::string base64UrlEncode(const uint8_t* data, size_t size) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        const uint32_t n = (uint32_t)data[i] << 16 | (i + 1 < size ? (uint32_t)data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        out += k[n >> 18 & 63];
        out += k[n >> 12 & 63];
        if (i + 1 < size) out += k[n >> 6 & 63];
        if (i + 2 < size) out += k[n & 63];
    }
    return out;
}

bool base64UrlDecode(const std::string& text, std::vector<uint8_t>& out) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-' || c == '+') return 62;
        if (c == '_' || c == '/') return 63;
        return -1;
    };
    out.clear();
    uint32_t acc = 0;
    int bits = 0;
    for (char c : text) {
        if (c == '=') break;
        const int v = val(c);
        if (v < 0) return false;
        acc = acc << 6 | (uint32_t)v;
        bits += 6;
        if (bits >= 8) { bits -= 8; out.push_back((uint8_t)(acc >> bits)); }
    }
    return true;
}

bool buildSharePayload(const std::string& skeletonJson, const std::string& atlasText, const std::vector<SharePage>& pages,
                       const ShareLinkOptions& options, const JpegEncoder& jpeg, std::vector<uint8_t>& out, std::string& error) {
    nlohmann::json m;
    m["v"] = 1;
    try { m["skeleton"] = nlohmann::json::parse(skeletonJson); }
    catch (...) { error = "The skeleton could not be written"; return false; }
    m["atlas"] = atlasText;
    m["options"] = {{"title", options.title}, {"animation", options.animation}, {"skin", options.skin}, {"loop", options.loop},
                    {"controls", options.controls}, {"background", options.transparent ? std::string("transparent") : cssColor(options.background)}};
    std::vector<std::vector<uint8_t>> colour(pages.size()), alpha(pages.size());
    m["pages"] = nlohmann::json::array();
    for (size_t i = 0; i < pages.size(); i++) {
        const SharePage& p = pages[i];
        if (p.w <= 0 || p.h <= 0 || p.rgba.size() != (size_t)p.w * p.h * 4) { error = "Bad page image " + p.file; return false; }
        std::vector<uint8_t> px = p.rgba;
        bool opaque = true;
        for (size_t q = 3; q < px.size(); q += 4) if (px[q] != 255) { opaque = false; break; }
        if (!opaque) {
            alpha[i].resize((size_t)p.w * p.h);
            for (size_t q = 0; q < alpha[i].size(); q++) alpha[i][q] = px[q * 4 + 3];
            bleedTransparentColors(px, p.w, p.h);
        }
        for (size_t q = 3; q < px.size(); q += 4) px[q] = 255;
        if (!jpeg(px.data(), p.w, p.h, std::clamp(options.jpegQuality, 30, 100), colour[i]) || colour[i].empty()) {
            error = "Cannot encode the image " + p.file;
            return false;
        }
        m["pages"].push_back({{"file", p.file}, {"w", p.w}, {"h", p.h}, {"jpeg", colour[i].size()}, {"alpha", alpha[i].size()}});
    }
    const std::string text = m.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    out.clear();
    out.insert(out.end(), {'O', 'S', 'L', '1'});
    putU32(out, (uint32_t)text.size());
    out.insert(out.end(), text.begin(), text.end());
    for (size_t i = 0; i < pages.size(); i++) {
        out.insert(out.end(), colour[i].begin(), colour[i].end());
        out.insert(out.end(), alpha[i].begin(), alpha[i].end());
    }
    return true;
}

bool parseSharePayload(const std::vector<uint8_t>& payload, SharePayloadView& view) {
    if (payload.size() < 8 || payload[0] != 'O' || payload[1] != 'S' || payload[2] != 'L' || payload[3] != '1') return false;
    const uint32_t n = payload[4] | payload[5] << 8 | payload[6] << 16 | (uint32_t)payload[7] << 24;
    if (n > payload.size() - 8) return false;
    view.manifest.assign(payload.begin() + 8, payload.begin() + 8 + n);
    size_t pos = 8 + (size_t)n;
    try {
        const nlohmann::json m = nlohmann::json::parse(view.manifest);
        view.jpeg.clear();
        view.alpha.clear();
        for (const auto& p : m.at("pages")) {
            const size_t j = p.at("jpeg").get<size_t>(), a = p.at("alpha").get<size_t>();
            if (j > payload.size() - pos || a > payload.size() - pos - j) return false;
            view.jpeg.emplace_back(payload.begin() + (ptrdiff_t)pos, payload.begin() + (ptrdiff_t)(pos + j));
            pos += j;
            view.alpha.emplace_back(payload.begin() + (ptrdiff_t)pos, payload.begin() + (ptrdiff_t)(pos + a));
            pos += a;
        }
    } catch (...) {
        return false;
    }
    return pos == payload.size();
}

std::string shareLinkFromPayload(const std::string& baseUrl, const std::vector<uint8_t>& payload) {
    const std::vector<uint8_t> z = deflateRaw(payload.data(), payload.size(), 9);
    return baseUrl + "#o1." + base64UrlEncode(z.data(), z.size());
}

bool payloadFromShareLink(const std::string& link, std::vector<uint8_t>& payload) {
    const size_t p = link.find("#o1.");
    std::vector<uint8_t> z;
    if (p == std::string::npos || !base64UrlDecode(link.substr(p + 4), z)) return false;
    return inflateRaw(z.data(), z.size(), payload, (size_t)256 << 20);
}

std::vector<uint8_t> resizeRgba(const std::vector<uint8_t>& src, int w, int h, int nw, int nh) {
    std::vector<uint8_t> out((size_t)nw * nh * 4, 0);
    if (w <= 0 || h <= 0 || nw <= 0 || nh <= 0) return out;
    const double sx = (double)w / nw, sy = (double)h / nh;
    for (int y = 0; y < nh; y++) {
        const double y0 = y * sy, y1 = y0 + sy;
        for (int x = 0; x < nw; x++) {
            const double x0 = x * sx, x1 = x0 + sx;
            double r = 0, g = 0, b = 0, a = 0, area = 0;
            for (int yy = (int)y0; yy < std::min(h, (int)std::ceil(y1)); yy++) {
                const double wy = std::min(y1, yy + 1.0) - std::max(y0, (double)yy);
                for (int xx = (int)x0; xx < std::min(w, (int)std::ceil(x1)); xx++) {
                    const double wgt = wy * (std::min(x1, xx + 1.0) - std::max(x0, (double)xx));
                    if (wgt <= 0) continue;
                    const uint8_t* q = &src[((size_t)yy * w + xx) * 4];
                    const double al = q[3] / 255.0 * wgt;
                    r += q[0] * al; g += q[1] * al; b += q[2] * al; a += al;
                    area += wgt;
                }
            }
            uint8_t* o = &out[((size_t)y * nw + x) * 4];
            if (a > 0) { o[0] = (uint8_t)std::lround(r / a); o[1] = (uint8_t)std::lround(g / a); o[2] = (uint8_t)std::lround(b / a); }
            o[3] = area > 0 ? (uint8_t)std::lround(std::min(255.0, 255.0 * a / area)) : 0;
        }
    }
    return out;
}

void bleedTransparentColors(std::vector<uint8_t>& rgba, int w, int h) {
    std::vector<uint8_t> known((size_t)w * h);
    size_t unknown = 0;
    for (size_t i = 0; i < known.size(); i++) { known[i] = rgba[i * 4 + 3] > 0; unknown += !known[i]; }
    std::vector<size_t> grow;
    for (int pass = 0; pass < 16 && unknown > 0; pass++) {
        grow.clear();
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const size_t i = (size_t)y * w + x;
                if (known[i]) continue;
                int r = 0, g = 0, b = 0, n = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                        const size_t j = (size_t)ny * w + nx;
                        if (known[j] != 1) continue;
                        r += rgba[j * 4]; g += rgba[j * 4 + 1]; b += rgba[j * 4 + 2]; n++;
                    }
                if (!n) continue;
                rgba[i * 4] = (uint8_t)(r / n); rgba[i * 4 + 1] = (uint8_t)(g / n); rgba[i * 4 + 2] = (uint8_t)(b / n);
                grow.push_back(i);
            }
        if (grow.empty()) break;
        for (size_t i : grow) known[i] = 1;
        unknown -= grow.size();
    }
    // Far from any visible pixel the colour does not matter: one flat grey keeps JPEG small.
    for (size_t i = 0; i < known.size(); i++)
        if (!known[i]) rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 128;
}

bool Document::buildShareLink(const ShareLinkOptions& options, std::string& link, std::string& error, std::vector<std::string>* warnings) const {
    std::set<std::string> used;
    for (const Skin& skin : data.skins)
        for (const auto& [si, atts] : skin.attachments)
            for (const auto& [an, a] : atts) {
                if (a.type != AttachmentType::Region && a.type != AttachmentType::Mesh && a.type != AttachmentType::LinkedMesh) continue;
                if (a.seqCount <= 0) { used.insert(a.imagePath()); continue; }
                for (int i = 0; i < a.seqCount; i++) {
                    char buf[32];
                    std::snprintf(buf, sizeof buf, "%0*d", std::max(1, a.seqDigits), a.seqStart + i);
                    used.insert(a.imagePath() + buf);
                }
            }
    const float scale = std::clamp(options.imageScale, 0.05f, 1.0f);
    std::vector<std::string> names;
    std::vector<std::vector<uint8_t>> pixels;
    std::vector<std::pair<int, int>> sizes;
    for (const std::string& n : used) {
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        const std::string file = imageFileFor(n);
        if (file.empty() || !loadImageFile(file, w, h, px)) {
            if (warnings) warnings->push_back(file.empty() || lastImageError().empty() ? "image not found: " + n : n + ": " + lastImageError());
            continue;
        }
        if (scale < 1) {
            const int nw = std::max(1, (int)std::lround(w * scale)), nh = std::max(1, (int)std::lround(h * scale));
            px = resizeRgba(px, w, h, nw, nh);
            w = nw;
            h = nh;
        }
        names.push_back(n);
        pixels.push_back(std::move(px));
        sizes.push_back({w, h});
    }
    if (names.empty()) { error = "No images found for this skeleton; set the images folder first"; return false; }
    PackedAtlas atlas = packImages(names, pixels, sizes, "skeleton", 4096, 2, false, false);
    if (warnings) {
        for (const std::string& n : atlas.tooBig) warnings->push_back("image larger than 4096 pixels left out: " + n);
        for (const std::string& m : missingInGameRuntimes(data)) warnings->push_back(m);
    }
    std::vector<SharePage> pages;
    for (size_t p = 0; p < atlas.pages.size(); p++)
        pages.push_back({atlas.pageFiles[p], atlas.pageSizes[p].first, atlas.pageSizes[p].second, std::move(atlas.pages[p])});
    JsonWriteOptions opt;
    opt.pretty = false;
    opt.nonessential = false;
    ShareLinkOptions o = options;
    if (!o.animation.empty() && data.findAnimation(o.animation) < 0) o.animation.clear();
    if (!o.skin.empty() && data.findSkin(o.skin) < 0) o.skin.clear();
    std::vector<uint8_t> payload;
    const JpegEncoder jpeg = [](const uint8_t* px, int w, int h, int q, std::vector<uint8_t>& out) { return encodeImageBytes(ImageFormat::Jpeg, w, h, px, q, out); };
    if (!buildSharePayload(writeSkeletonJson(data, opt), atlas.atlasText, pages, o, jpeg, payload, error)) return false;
    link = shareLinkFromPayload(kSharePlayerUrl, payload);
    return true;
}

} // namespace osteon
