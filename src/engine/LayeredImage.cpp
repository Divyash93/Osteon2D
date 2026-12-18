#include "LayeredImage.h"
#include "Inflate.h"
#include "SizeLimits.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <stdexcept>

namespace osteon {
using namespace limits;

namespace {

std::string lowerExt(const std::string& path) {
    size_t dot = path.find_last_of('.'), slash = path.find_last_of("/\\");
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return "";
    std::string e = path.substr(dot + 1);
    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
    return e;
}

// Shrinks a layer to its visible pixels; false when nothing is visible.
bool trimLayer(PsdLayer& L) {
    const int w = L.width(), h = L.height();
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (L.rgba[((size_t)y * w + x) * 4 + 3]) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
    if (x1 < 0) return false;
    if (x0 == 0 && y0 == 0 && x1 == w - 1 && y1 == h - 1) return true;
    const int nw = x1 - x0 + 1, nh = y1 - y0 + 1;
    std::vector<uint8_t> px((size_t)nw * nh * 4);
    for (int y = 0; y < nh; y++) std::memcpy(&px[(size_t)y * nw * 4], &L.rgba[(((size_t)(y + y0)) * w + x0) * 4], (size_t)nw * 4);
    L.rgba = std::move(px);
    L.left += x0; L.top += y0;
    L.right = L.left + nw; L.bottom = L.top + nh;
    return true;
}

void checkLimits(const PsdDocument& d) {
    if (d.width <= 0 || d.height <= 0 || d.width > kMaxPsdSide || d.height > kMaxPsdSide) throw std::runtime_error("bad canvas size");
    if ((int)d.layers.size() > kMaxPsdLayers) throw std::runtime_error("too many layers");
}

void checkLayerSize(int w, int h) {
    if (w <= 0 || h <= 0 || w > kMaxImageSide * 4 || h > kMaxImageSide * 4 || (int64_t)w * h > kMaxImagePixels) throw std::runtime_error("a layer is too big");
}

// ---- Aseprite ----

struct LE {
    const std::vector<uint8_t>& d;
    size_t pos = 0;
    void need(size_t n) const { if (n > d.size() || pos > d.size() - n) throw std::runtime_error("unexpected end of file (damaged file?)"); }
    uint8_t u8() { need(1); return d[pos++]; }
    uint16_t u16() { need(2); uint16_t v = (uint16_t)(d[pos] | d[pos + 1] << 8); pos += 2; return v; }
    int16_t i16() { return (int16_t)u16(); }
    uint32_t u32() { need(4); uint32_t v = d[pos] | d[pos + 1] << 8 | d[pos + 2] << 16 | (uint32_t)d[pos + 3] << 24; pos += 4; return v; }
    std::string str() { uint16_t n = u16(); need(n); std::string s((const char*)&d[pos], n); pos += n; return s; }
    void skip(size_t n) { need(n); pos += n; }
};

} // namespace

bool readAsepriteMemory(const std::vector<uint8_t>& data, PsdDocument& out, std::string& err) {
    out = PsdDocument();
    try {
        LE r{data};
        r.u32(); // file size
        if (r.u16() != 0xA5E0) { err = "Not an Aseprite file"; return false; }
        const int frames = r.u16();
        out.width = r.u16();
        out.height = r.u16();
        const int depth = r.u16();
        const uint32_t flags = r.u32();
        r.skip(2 + 4 + 4);
        const int transparentIndex = r.u8();
        r.pos = 128;
        if (depth != 32 && depth != 16 && depth != 8) { err = "Unknown Aseprite colour depth"; return false; }
        if (frames < 1) { err = "The Aseprite file has no frames"; return false; }
        checkLimits(out);

        struct AseLayer { std::string name; int flags = 0, type = 0, level = 0, opacity = 255; };
        std::vector<AseLayer> layers;
        struct Cel { int layer, x, y, opacity, w, h; std::vector<uint8_t> px; };
        std::vector<Cel> cels;
        std::vector<uint8_t> palette(256 * 4, 0);
        bool newPalette = false;

        // The first frame holds the layers, the palette and the cels shown.
        const size_t frameStart = r.pos;
        const uint32_t frameBytes = r.u32();
        if (r.u16() != 0xF1FA) { err = "Damaged Aseprite frame"; return false; }
        const uint32_t oldChunks = r.u16();
        r.skip(2 + 2);
        const uint32_t newChunks = r.u32();
        const uint32_t chunks = newChunks ? newChunks : oldChunks;
        const size_t frameEnd = std::min(data.size(), frameStart + frameBytes);
        for (uint32_t c = 0; c < chunks && r.pos + 6 <= frameEnd; c++) {
            const size_t chunkStart = r.pos;
            const uint32_t size = r.u32();
            const int type = r.u16();
            if (size < 6 || chunkStart + size > frameEnd) { err = "Damaged Aseprite chunk"; return false; }
            const size_t chunkEnd = chunkStart + size;
            if (type == 0x2004) { // layer
                AseLayer L;
                L.flags = r.u16();
                L.type = r.u16();
                L.level = r.u16();
                r.skip(2 + 2 + 2);
                L.opacity = r.u8();
                if (!(flags & 1)) L.opacity = 255;
                r.skip(3);
                L.name = r.str();
                layers.push_back(L);
            } else if (type == 0x2005) { // cel
                Cel cel;
                cel.layer = r.u16();
                cel.x = r.i16();
                cel.y = r.i16();
                cel.opacity = r.u8();
                const int celType = r.u16();
                r.skip(2 + 5);
                if (celType == 0 || celType == 2) {
                    cel.w = r.u16();
                    cel.h = r.u16();
                    checkLayerSize(cel.w, cel.h);
                    const int bpp = depth / 8;
                    const bool background = cel.layer < (int)layers.size() && (layers[cel.layer].flags & 8);
                    const size_t bytes = (size_t)cel.w * cel.h * bpp;
                    std::vector<uint8_t> raw;
                    if (celType == 0) { r.need(bytes); raw.assign(data.begin() + r.pos, data.begin() + r.pos + bytes); }
                    else if (!inflateZlib(&data[r.pos], chunkEnd - r.pos, raw, bytes) || raw.size() != bytes) { err = "Damaged image data in the Aseprite file"; return false; }
                    cel.px.resize((size_t)cel.w * cel.h * 4);
                    for (size_t i = 0; i < (size_t)cel.w * cel.h; i++) {
                        uint8_t* o = &cel.px[i * 4];
                        if (depth == 32) std::memcpy(o, &raw[i * 4], 4);
                        else if (depth == 16) { o[0] = o[1] = o[2] = raw[i * 2]; o[3] = raw[i * 2 + 1]; }
                        else {
                            const int idx = raw[i];
                            std::memcpy(o, &palette[(size_t)idx * 4], 4);
                            if (idx == transparentIndex && !(background)) o[3] = 0; // the background layer has no transparent colour
                        }
                    }
                    cels.push_back(std::move(cel));
                }
                // linked cels (1) point at an earlier frame, which the first frame has none of; tilemaps (3) are skipped
            } else if (type == 0x2019) { // palette
                const uint32_t n = r.u32(), first = r.u32(), last = r.u32();
                (void)n;
                r.skip(8);
                for (uint32_t i = first; i <= last && i < 256; i++) {
                    const int f = r.u16();
                    palette[i * 4] = r.u8(); palette[i * 4 + 1] = r.u8(); palette[i * 4 + 2] = r.u8(); palette[i * 4 + 3] = r.u8();
                    if (f & 1) r.str();
                }
                newPalette = true;
            } else if ((type == 0x0004 || type == 0x0011) && !newPalette) { // old palettes
                const int packets = r.u16();
                int idx = 0;
                for (int p = 0; p < packets; p++) {
                    idx += r.u8();
                    int count = r.u8();
                    if (count == 0) count = 256;
                    for (int k = 0; k < count; k++, idx++) {
                        uint8_t rgb[3] = {r.u8(), r.u8(), r.u8()};
                        if (type == 0x0011) for (auto& v : rgb) v = (uint8_t)(v * 255 / 63);
                        if (idx < 256) { palette[idx * 4] = rgb[0]; palette[idx * 4 + 1] = rgb[1]; palette[idx * 4 + 2] = rgb[2]; palette[idx * 4 + 3] = 255; }
                    }
                }
            }
            r.pos = chunkEnd;
        }

        // Group paths, visibility and opacity from the child levels (a layer's group is the last layer one level up).
        std::vector<int> parent(layers.size(), -1);
        std::vector<int> stack;
        for (int i = 0; i < (int)layers.size(); i++) {
            stack.resize(std::min<size_t>(stack.size(), (size_t)layers[i].level));
            parent[i] = stack.empty() ? -1 : stack.back();
            if (layers[i].type == 1) { stack.resize((size_t)layers[i].level); stack.push_back(i); }
        }
        for (auto& cel : cels) {
            if (cel.layer < 0 || cel.layer >= (int)layers.size()) continue;
            const AseLayer& A = layers[cel.layer];
            if (A.type != 0) continue;
            PsdLayer L;
            L.name = A.name;
            L.left = cel.x; L.top = cel.y; L.right = cel.x + cel.w; L.bottom = cel.y + cel.h;
            L.visible = (A.flags & 1) != 0;
            float opacity = A.opacity / 255.0f * cel.opacity / 255.0f;
            for (int p = parent[cel.layer]; p >= 0; p = parent[p]) {
                L.groupPath.insert(L.groupPath.begin(), layers[p].name);
                L.visible = L.visible && (layers[p].flags & 1);
                opacity *= layers[p].opacity / 255.0f;
            }
            L.opacity = opacity;
            L.rgba = std::move(cel.px);
            if (!trimLayer(L)) continue;
            L.order = cel.layer;
            out.layers.push_back(std::move(L));
        }
        // Bottom to top, as in a PSD: the layer order, not the order the cels were stored in.
        std::stable_sort(out.layers.begin(), out.layers.end(), [](const PsdLayer& a, const PsdLayer& b) { return a.order < b.order; });
        return true;
    } catch (const std::exception& e) {
        err = std::string("Cannot read the Aseprite file: ") + e.what();
        return false;
    }
}

// ---- a small XML reader for stack.xml (OpenRaster) and maindoc.xml (Krita) ----

namespace {

struct XmlNode {
    std::string name;
    std::map<std::string, std::string> attrs;
    std::vector<XmlNode> children;
    std::string attr(const std::string& k, const std::string& def = "") const { auto it = attrs.find(k); return it == attrs.end() ? def : it->second; }
};

std::string xmlUnescape(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != '&') { o += s[i]; continue; }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos) { o += s[i]; continue; }
        std::string e = s.substr(i + 1, semi - i - 1);
        uint32_t c = 0;
        if (e == "amp") c = '&'; else if (e == "lt") c = '<'; else if (e == "gt") c = '>'; else if (e == "quot") c = '"'; else if (e == "apos") c = '\'';
        else if (!e.empty() && e[0] == '#') c = (uint32_t)std::strtoul(e.c_str() + (e.size() > 1 && (e[1] == 'x' || e[1] == 'X') ? 2 : 1), nullptr, e.size() > 1 && (e[1] == 'x' || e[1] == 'X') ? 16 : 10);
        else { o += s[i]; continue; }
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        i = semi;
    }
    return o;
}

// Elements and attributes only (text, comments, declarations and CDATA are skipped).
XmlNode parseXml(const std::string& s) {
    XmlNode root;
    std::vector<XmlNode*> stack{&root};
    size_t i = 0;
    while ((i = s.find('<', i)) != std::string::npos) {
        if (s.compare(i, 4, "<!--") == 0) { size_t e = s.find("-->", i); i = e == std::string::npos ? s.size() : e + 3; continue; }
        if (s.compare(i, 9, "<![CDATA[") == 0) { size_t e = s.find("]]>", i); i = e == std::string::npos ? s.size() : e + 3; continue; }
        if (i + 1 < s.size() && (s[i + 1] == '?' || s[i + 1] == '!')) { size_t e = s.find('>', i); i = e == std::string::npos ? s.size() : e + 1; continue; }
        if (i + 1 < s.size() && s[i + 1] == '/') {
            if (stack.size() > 1) stack.pop_back();
            size_t e = s.find('>', i);
            i = e == std::string::npos ? s.size() : e + 1;
            continue;
        }
        size_t p = i + 1;
        XmlNode n;
        while (p < s.size() && !std::isspace((unsigned char)s[p]) && s[p] != '>' && s[p] != '/') n.name += s[p++];
        bool selfClose = false;
        for (;;) {
            while (p < s.size() && std::isspace((unsigned char)s[p])) p++;
            if (p >= s.size()) break;
            if (s[p] == '/') { selfClose = true; p++; continue; }
            if (s[p] == '>') { p++; break; }
            std::string key;
            while (p < s.size() && s[p] != '=' && !std::isspace((unsigned char)s[p]) && s[p] != '>' && s[p] != '/') key += s[p++];
            while (p < s.size() && std::isspace((unsigned char)s[p])) p++;
            if (p < s.size() && s[p] == '=') {
                p++;
                while (p < s.size() && std::isspace((unsigned char)s[p])) p++;
                if (p < s.size() && (s[p] == '"' || s[p] == '\'')) {
                    char q = s[p++];
                    size_t e = s.find(q, p);
                    if (e == std::string::npos) e = s.size();
                    n.attrs[key] = xmlUnescape(s.substr(p, e - p));
                    p = std::min(s.size(), e + 1);
                }
            }
        }
        stack.back()->children.push_back(std::move(n));
        if (!selfClose && stack.size() < 64) stack.push_back(&stack.back()->children.back());
        i = p;
    }
    return root;
}

const XmlNode* findChild(const XmlNode& n, const std::string& name) {
    for (auto& c : n.children) if (c.name == name) return &c;
    return nullptr;
}

float attrFloat(const XmlNode& n, const char* k, float def) {
    std::string v = n.attr(k);
    if (v.empty()) return def;
    try { return std::stof(v); } catch (...) { return def; }
}

int attrInt(const XmlNode& n, const char* k, int def) {
    std::string v = n.attr(k);
    if (v.empty()) return def;
    try { return (int)std::lround(std::stod(v)); } catch (...) { return def; }
}

} // namespace

bool readOpenRasterMemory(const std::vector<uint8_t>& data, PsdDocument& out, std::string& err) {
    out = PsdDocument();
    ZipReader zip;
    if (!zip.open(data, err)) return false;
    std::vector<uint8_t> xml;
    if (!zip.read("stack.xml", xml, err)) { err = "Not an OpenRaster file (no stack.xml)"; return false; }
    XmlNode doc = parseXml(std::string(xml.begin(), xml.end()));
    const XmlNode* image = findChild(doc, "image");
    if (!image) { err = "Damaged OpenRaster file"; return false; }
    out.width = attrInt(*image, "w", 0);
    out.height = attrInt(*image, "h", 0);
    try {
        checkLimits(out);
        // stack.xml lists the top layer first; collect top-down, then reverse.
        std::vector<PsdLayer> topDown;
        std::function<void(const XmlNode&, std::vector<std::string>, bool, float, int, int)> walk =
            [&](const XmlNode& stack, std::vector<std::string> path, bool visible, float opacity, int ox, int oy) {
                for (auto& c : stack.children) {
                    const bool vis = visible && c.attr("visibility", "visible") != "hidden";
                    const float op = opacity * std::clamp(attrFloat(c, "opacity", 1), 0.0f, 1.0f);
                    const int x = ox + attrInt(c, "x", 0), y = oy + attrInt(c, "y", 0);
                    if (c.name == "stack") {
                        auto p = path;
                        p.push_back(c.attr("name"));
                        walk(c, p, vis, op, x, y);
                    } else if (c.name == "layer") {
                        std::vector<uint8_t> png;
                        std::string src = c.attr("src"), e2;
                        if (src.empty() || !zip.read(src, png, e2)) continue;
                        PsdLayer L;
                        int w = 0, h = 0;
                        if (!decodePng(png.data(), png.size(), w, h, L.rgba, e2)) throw std::runtime_error(src + ": " + e2);
                        L.name = c.attr("name");
                        L.left = x; L.top = y; L.right = x + w; L.bottom = y + h;
                        L.visible = vis;
                        L.opacity = op;
                        L.groupPath = path;
                        if (trimLayer(L)) topDown.push_back(std::move(L));
                    }
                }
            };
        const XmlNode* stack = findChild(*image, "stack");
        if (stack) walk(*stack, {}, true, 1, 0, 0);
        out.layers.assign(std::make_move_iterator(topDown.rbegin()), std::make_move_iterator(topDown.rend()));
        return true;
    } catch (const std::exception& e) {
        err = std::string("Cannot read the OpenRaster file: ") + e.what();
        return false;
    }
}

// ---- Krita ----

namespace {

// One Krita paint layer: tiles of 64x64 pixels, LZF compressed with the bytes of each pixel stored plane by plane.
bool readKritaLayer(const std::vector<uint8_t>& d, int offX, int offY, PsdLayer& L, std::string& err) {
    size_t p = 0;
    auto line = [&]() {
        size_t e = p;
        while (e < d.size() && d[e] != '\n') e++;
        std::string s((const char*)d.data() + p, e - p);
        p = std::min(d.size(), e + 1);
        return s;
    };
    int tileW = 64, tileH = 64, pixelSize = 4, tiles = 0;
    std::string v = line();
    if (v.rfind("VERSION", 0) != 0) { err = "Unknown Krita layer data"; return false; }
    for (int i = 0; i < 8; i++) {
        std::string s = line();
        if (s.rfind("TILEWIDTH ", 0) == 0) tileW = std::atoi(s.c_str() + 10);
        else if (s.rfind("TILEHEIGHT ", 0) == 0) tileH = std::atoi(s.c_str() + 11);
        else if (s.rfind("PIXELSIZE ", 0) == 0) pixelSize = std::atoi(s.c_str() + 10);
        else if (s.rfind("DATA ", 0) == 0) { tiles = std::atoi(s.c_str() + 5); break; }
    }
    if (pixelSize != 4) { err = "Only 8-bit RGBA Krita layers can be read (export as PSD for others)"; return false; }
    if (tileW <= 0 || tileH <= 0 || tileW > 1024 || tileH > 1024 || tiles < 0) { err = "Damaged Krita layer data"; return false; }
    struct Tile { int x, y; std::vector<uint8_t> bgra; };
    std::vector<Tile> list;
    const size_t tileBytes = (size_t)tileW * tileH * 4;
    int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (int t = 0; t < tiles; t++) {
        std::string h = line();
        int tx = 0, ty = 0, size = 0;
        char comp[16] = {};
        if (std::sscanf(h.c_str(), "%d,%d,%15[^,],%d", &tx, &ty, comp, &size) != 4 || size < 1 || p + (size_t)size > d.size()) { err = "Damaged Krita tile"; return false; }
        Tile tile{tx, ty, {}};
        const uint8_t flag = d[p];
        if (flag == 1) {
            std::vector<uint8_t> planar;
            if (!lzfDecompress(&d[p + 1], (size_t)size - 1, planar, tileBytes)) { err = "Damaged Krita tile"; return false; }
            tile.bgra.resize(tileBytes);
            const size_t n = (size_t)tileW * tileH;
            for (size_t i = 0; i < n; i++)
                for (int c = 0; c < 4; c++) tile.bgra[i * 4 + c] = planar[c * n + i];
        } else {
            if ((size_t)size - 1 < tileBytes) { err = "Damaged Krita tile"; return false; }
            tile.bgra.assign(d.begin() + p + 1, d.begin() + p + 1 + tileBytes);
        }
        p += (size_t)size;
        x0 = std::min(x0, tx); y0 = std::min(y0, ty);
        x1 = std::max(x1, tx + tileW); y1 = std::max(y1, ty + tileH);
        list.push_back(std::move(tile));
    }
    if (list.empty()) return false;
    checkLayerSize(x1 - x0, y1 - y0);
    L.left = x0 + offX; L.top = y0 + offY; L.right = x1 + offX; L.bottom = y1 + offY;
    const int w = x1 - x0;
    L.rgba.assign((size_t)w * (y1 - y0) * 4, 0);
    for (auto& t : list)
        for (int y = 0; y < tileH; y++)
            for (int x = 0; x < tileW; x++) {
                const uint8_t* s = &t.bgra[((size_t)y * tileW + x) * 4];
                uint8_t* o = &L.rgba[(((size_t)(t.y - y0 + y)) * w + (t.x - x0 + x)) * 4];
                o[0] = s[2]; o[1] = s[1]; o[2] = s[0]; o[3] = s[3];
            }
    return true;
}

} // namespace

bool readKritaMemory(const std::vector<uint8_t>& data, PsdDocument& out, std::string& err) {
    out = PsdDocument();
    ZipReader zip;
    if (!zip.open(data, err)) return false;
    std::vector<uint8_t> xml;
    if (!zip.read("maindoc.xml", xml, err)) { err = "Not a Krita file (no maindoc.xml)"; return false; }
    XmlNode doc = parseXml(std::string(xml.begin(), xml.end()));
    const XmlNode* d = findChild(doc, "DOC");
    const XmlNode* image = d ? findChild(*d, "IMAGE") : nullptr;
    if (!image) { err = "Damaged Krita file"; return false; }
    out.width = attrInt(*image, "width", 0);
    out.height = attrInt(*image, "height", 0);
    const std::string imageName = image->attr("name");
    int skipped = 0;
    try {
        checkLimits(out);
        std::vector<PsdLayer> topDown;
        std::function<void(const XmlNode&, std::vector<std::string>, bool, float, int, int)> walk =
            [&](const XmlNode& layers, std::vector<std::string> path, bool visible, float opacity, int ox, int oy) {
                for (auto& c : layers.children) {
                    if (c.name != "layer") continue;
                    const std::string type = c.attr("nodetype");
                    const bool vis = visible && c.attr("visible", "1") != "0";
                    const float op = opacity * std::clamp(attrFloat(c, "opacity", 255) / 255.0f, 0.0f, 1.0f);
                    const int x = ox + attrInt(c, "x", 0), y = oy + attrInt(c, "y", 0);
                    if (type == "grouplayer") {
                        if (const XmlNode* sub = findChild(c, "layers")) {
                            auto p = path;
                            p.push_back(c.attr("name"));
                            walk(*sub, p, vis, op, x, y);
                        }
                    } else if (type == "paintlayer") {
                        const std::string cs = c.attr("colorspacename", "RGBA");
                        if (cs != "RGBA") { skipped++; continue; }
                        std::vector<uint8_t> bytes;
                        std::string e2;
                        if (!zip.read(imageName + "/layers/" + c.attr("filename"), bytes, e2)) { skipped++; continue; }
                        PsdLayer L;
                        if (!readKritaLayer(bytes, x, y, L, e2)) { if (!e2.empty()) throw std::runtime_error(e2); continue; }
                        L.name = c.attr("name");
                        L.visible = vis;
                        L.opacity = op;
                        L.groupPath = path;
                        if (trimLayer(L)) topDown.push_back(std::move(L));
                    } else {
                        skipped++; // vector, file, fill, clone and filter layers
                    }
                }
            };
        if (const XmlNode* layers = findChild(*image, "layers")) walk(*layers, {}, true, 1, 0, 0);
        out.layers.assign(std::make_move_iterator(topDown.rbegin()), std::make_move_iterator(topDown.rend()));
        out.skippedLayers = skipped;
        return true;
    } catch (const std::exception& e) {
        err = std::string("Cannot read the Krita file: ") + e.what();
        return false;
    }
}

bool isLayeredImageFile(const std::string& path) {
    const std::string e = lowerExt(path);
    return e == "psd" || e == "psb" || e == "ase" || e == "aseprite" || e == "kra" || e == "ora";
}

const char* layeredImagePattern() { return "*.psd;*.psb;*.ase;*.aseprite;*.kra;*.ora"; }

bool readLayeredImage(const std::string& path, PsdDocument& out, std::string& err) {
    const std::string e = lowerExt(path);
    if (e == "psd" || e == "psb") return readPsd(path, out, err);
    std::ifstream f(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
    if (!f) { err = "Cannot read " + path; return false; }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if ((int64_t)data.size() > kMaxProjectBytes) { err = "The file is too big"; return false; }
    if (e == "ase" || e == "aseprite") return readAsepriteMemory(data, out, err);
    if (e == "kra") return readKritaMemory(data, out, err);
    if (e == "ora") return readOpenRasterMemory(data, out, err);
    err = "Osteon does not read ." + e + " files";
    return false;
}

} // namespace osteon
