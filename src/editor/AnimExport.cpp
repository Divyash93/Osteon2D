#include "AnimExport.h"
#include "Progress.h"
#include "Update.h"
#include "json.hpp"
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <unordered_map>

namespace osteon {

uint32_t pngCrc(const uint8_t* data, size_t size) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t n = 0; n < 256; n++) {
            uint32_t c = n;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[n] = c;
        }
        ready = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; i++) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

namespace {

const uint8_t kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};

struct Chunk {
    std::string type;
    std::vector<uint8_t> data;
};

uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
void put32(std::vector<uint8_t>& v, uint32_t x) { for (int s = 24; s >= 0; s -= 8) v.push_back((uint8_t)(x >> s)); }
void put16(std::vector<uint8_t>& v, uint16_t x) { v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x); }

bool readChunks(const std::vector<uint8_t>& png, std::vector<Chunk>& chunks) {
    if (png.size() < 8 || memcmp(png.data(), kSignature, 8) != 0) return false;
    size_t p = 8;
    while (p + 12 <= png.size()) {
        uint32_t len = be32(&png[p]);
        if (len > png.size() - p - 12) return false;
        Chunk c;
        c.type.assign((const char*)&png[p + 4], 4);
        c.data.assign(png.begin() + p + 8, png.begin() + p + 8 + len);
        if (pngCrc(&png[p + 4], len + 4) != be32(&png[p + 8 + len])) return false;
        p += 12 + len;
        bool end = c.type == "IEND";
        chunks.push_back(std::move(c));
        if (end) return true;
    }
    return false;
}

void writeChunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data) {
    put32(out, (uint32_t)data.size());
    size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    put32(out, pngCrc(&out[start], data.size() + 4));
}

} // namespace

bool buildApng(const std::vector<std::vector<uint8_t>>& framePngs, uint16_t delayNum, uint16_t delayDen, std::vector<uint8_t>& out, std::string& error) {
    out.clear();
    if (framePngs.empty()) { error = "No frames to write"; return false; }
    std::vector<std::vector<Chunk>> frames(framePngs.size());
    for (size_t i = 0; i < framePngs.size(); i++) {
        if (!readChunks(framePngs[i], frames[i]) || frames[i].empty() || frames[i][0].type != "IHDR" || frames[i][0].data.size() != 13) {
            error = "Frame " + std::to_string(i) + " is not a valid PNG";
            return false;
        }
        // Every frame shares the first frame's header and palette; frames that differ cannot be joined.
        if (frames[i][0].data != frames[0][0].data) { error = "Frame " + std::to_string(i) + " has a different size or pixel format"; return false; }
        for (const char* t : {"PLTE", "tRNS"}) {
            auto find = [&](const std::vector<Chunk>& cs) -> const std::vector<uint8_t>* {
                for (const Chunk& c : cs) if (c.type == t) return &c.data;
                return nullptr;
            };
            const std::vector<uint8_t>*a = find(frames[0]), *b = find(frames[i]);
            if ((a == nullptr) != (b == nullptr) || (a && *a != *b)) { error = "Frame " + std::to_string(i) + " has a different palette"; return false; }
        }
    }
    const std::vector<uint8_t>& ihdr = frames[0][0].data;
    const uint32_t w = be32(&ihdr[0]), h = be32(&ihdr[4]);
    out.insert(out.end(), kSignature, kSignature + 8);
    writeChunk(out, "IHDR", ihdr);
    std::vector<uint8_t> actl;
    put32(actl, (uint32_t)frames.size());
    put32(actl, 0); // loop forever
    writeChunk(out, "acTL", actl);
    // The first frame's other header chunks (colour space, palette ...) apply to the whole animation.
    for (size_t c = 1; c < frames[0].size() && frames[0][c].type != "IDAT"; c++)
        if (frames[0][c].type != "acTL" && frames[0][c].type != "fcTL") writeChunk(out, frames[0][c].type.c_str(), frames[0][c].data);
    uint32_t seq = 0;
    for (size_t f = 0; f < frames.size(); f++) {
        std::vector<uint8_t> fctl;
        put32(fctl, seq++);
        put32(fctl, w);
        put32(fctl, h);
        put32(fctl, 0);
        put32(fctl, 0);
        put16(fctl, delayNum);
        put16(fctl, delayDen);
        fctl.push_back(0); // dispose: none
        fctl.push_back(0); // blend: source, so the frame replaces what was there
        writeChunk(out, "fcTL", fctl);
        bool any = false;
        for (const Chunk& c : frames[f]) {
            if (c.type != "IDAT") continue;
            any = true;
            if (f == 0) { writeChunk(out, "IDAT", c.data); continue; }
            std::vector<uint8_t> fdat;
            put32(fdat, seq++);
            fdat.insert(fdat.end(), c.data.begin(), c.data.end());
            writeChunk(out, "fdAT", fdat);
        }
        if (!any) { error = "Frame " + std::to_string(f) + " has no image data"; out.clear(); return false; }
    }
    writeChunk(out, "IEND", {});
    return true;
}

void apngDelay(float fps, uint16_t& num, uint16_t& den) {
    fps = std::max(0.01f, fps);
    if (std::fabs(fps - std::round(fps)) < 1e-3f && fps <= 65535) { num = 1; den = (uint16_t)std::lround(fps); return; }
    num = (uint16_t)std::clamp(std::lround(1000.0 / fps), 1L, 65535L);
    den = 1000;
}

namespace {

// A picture stored on a sheet: the kept part of a frame (trimmed or whole), shared by the frames that are duplicates of it.
struct SheetItem {
    const std::vector<uint8_t>* src = nullptr;
    int srcW = 0;               // the source frame's width
    int sx = 0, sy = 0, w = 0, h = 0; // the kept part of the source frame
    int page = 0, x = 0, y = 0; // where its pixels go (the extruded border is around them)
};

// A named frame: which item holds its pixels and where they sit in the original frame.
struct SheetFrameRef {
    std::string name;
    int item = 0, ox = 0, oy = 0, srcW = 0, srcH = 0;
};

struct PackRect {
    int x = 0, y = 0, w = 0, h = 0;
};

bool rectContains(const PackRect& a, const PackRect& b) { return b.x >= a.x && b.y >= a.y && b.x + b.w <= a.x + a.w && b.y + b.h <= a.y + a.h; }

// MaxRects bin packing with the bottom-left rule: each rectangle goes where its bottom edge is highest, then leftmost.
// Deterministic: the result depends only on the order and sizes of the rectangles.
class MaxRects {
public:
    MaxRects(int w, int h) { free_.push_back({0, 0, w, h}); }
    bool insert(int w, int h, PackRect& out) {
        const PackRect* best = nullptr;
        int bestBottom = INT_MAX, bestX = INT_MAX;
        for (const PackRect& f : free_)
            if (f.w >= w && f.h >= h && (f.y + h < bestBottom || (f.y + h == bestBottom && f.x < bestX))) {
                best = &f;
                bestBottom = f.y + h;
                bestX = f.x;
            }
        if (!best) return false;
        out = {best->x, best->y, w, h};
        split(out);
        return true;
    }

private:
    std::vector<PackRect> free_;
    void split(const PackRect& u) {
        std::vector<PackRect> next;
        for (const PackRect& f : free_) {
            if (u.x >= f.x + f.w || u.x + u.w <= f.x || u.y >= f.y + f.h || u.y + u.h <= f.y) { next.push_back(f); continue; }
            if (u.x > f.x) next.push_back({f.x, f.y, u.x - f.x, f.h});
            if (u.x + u.w < f.x + f.w) next.push_back({u.x + u.w, f.y, f.x + f.w - u.x - u.w, f.h});
            if (u.y > f.y) next.push_back({f.x, f.y, f.w, u.y - f.y});
            if (u.y + u.h < f.y + f.h) next.push_back({f.x, u.y + u.h, f.w, f.y + f.h - u.y - u.h});
        }
        free_.clear();
        for (size_t i = 0; i < next.size(); i++) { // drop free rectangles inside others (of two equal ones, keep the first)
            bool inside = false;
            for (size_t j = 0; j < next.size() && !inside; j++)
                inside = i != j && rectContains(next[j], next[i]) && (!rectContains(next[i], next[j]) || j < i);
            if (!inside) free_.push_back(next[i]);
        }
    }
};

int nextPow2(int v) {
    int p = 1;
    while (p < v && p < (1 << 30)) p <<= 1;
    return p;
}

// Finds the part of a frame with alpha > 0. A fully transparent frame keeps one transparent pixel.
void opaqueBounds(const std::vector<uint8_t>& px, int w, int h, int& x0, int& y0, int& bw, int& bh) {
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; y++) {
        const uint8_t* row = &px[(size_t)y * w * 4];
        for (int x = 0; x < w; x++)
            if (row[x * 4 + 3]) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = y;
            }
    }
    if (maxX < 0) { x0 = y0 = 0; bw = bh = 1; return; }
    x0 = minX;
    y0 = minY;
    bw = maxX - minX + 1;
    bh = maxY - minY + 1;
}

uint64_t itemHash(const SheetItem& it) {
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&](const uint8_t* p, size_t n) { for (size_t i = 0; i < n; i++) hash = (hash ^ p[i]) * 1099511628211ull; };
    const int dims[2] = {it.w, it.h};
    mix((const uint8_t*)dims, sizeof dims);
    for (int r = 0; r < it.h; r++) mix(&(*it.src)[((size_t)(it.sy + r) * it.srcW + it.sx) * 4], (size_t)it.w * 4);
    return hash;
}

bool sameItem(const SheetItem& a, const SheetItem& b) {
    if (a.w != b.w || a.h != b.h) return false;
    for (int r = 0; r < a.h; r++)
        if (memcmp(&(*a.src)[((size_t)(a.sy + r) * a.srcW + a.sx) * 4], &(*b.src)[((size_t)(b.sy + r) * b.srcW + b.sx) * 4], (size_t)a.w * 4) != 0) return false;
    return true;
}

// Copies an item's pixels to (x, y) on the sheet and repeats its edge pixels `extrude` pixels outward.
void blitItem(std::vector<uint8_t>& sheet, int sheetW, const SheetItem& it, int extrude) {
    for (int dy = -extrude; dy < it.h + extrude; dy++) {
        const int sr = it.sy + std::clamp(dy, 0, it.h - 1);
        const uint8_t* srcRow = &(*it.src)[((size_t)sr * it.srcW + it.sx) * 4];
        uint8_t* dst = &sheet[((size_t)(it.y + dy) * sheetW + it.x) * 4];
        memcpy(dst, srcRow, (size_t)it.w * 4);
        for (int e = 1; e <= extrude; e++) {
            memcpy(dst - e * 4, srcRow, 4);
            memcpy(dst + (size_t)(it.w - 1 + e) * 4, srcRow + (size_t)(it.w - 1) * 4, 4);
        }
    }
}

// A tight layout of some items: their cell positions (padded, top-left) and the sheet size.
struct TightLayout {
    std::vector<PackRect> cells; // same order as the items given
    int w = 0, h = 0;            // sheet size (power of two if asked)
    bool ok = false;
};

// Packs the items, each cellW x cellH (pixels + 2 * extrude + padding), into a bin binW x binH. Those that do not fit
// are returned in `left`.
TightLayout packInto(const std::vector<PackRect>& sizes, const std::vector<int>& order, int binW, int binH, int padding, bool pot, std::vector<int>* left) {
    TightLayout l;
    l.cells.assign(sizes.size(), PackRect{});
    MaxRects bin(binW, binH);
    int right = 0, bottom = 0;
    l.ok = true;
    for (int i : order) {
        PackRect r;
        if (!bin.insert(sizes[i].w, sizes[i].h, r)) {
            l.ok = false;
            l.cells[i] = {-1, -1, 0, 0};
            if (left) left->push_back(i);
            continue;
        }
        l.cells[i] = r;
        right = std::max(right, r.x + r.w);
        bottom = std::max(bottom, r.y + r.h);
    }
    l.w = std::max(1, right - padding);
    l.h = std::max(1, bottom - padding);
    if (pot) { l.w = nextPow2(l.w); l.h = nextPow2(l.h); }
    return l;
}

// The most compact tight layout of all the given items: tries several sheet widths and keeps the smallest area
// (long thin sheets cost a little more). maxSize > 0 prefers layouts that stay within it. The result has every item placed.
TightLayout packCompact(const std::vector<PackRect>& sizes, const std::vector<int>& order, int padding, bool pot, int maxSize) {
    double area = 0;
    int widest = 1;
    for (int i : order) { area += (double)sizes[i].w * sizes[i].h; widest = std::max(widest, sizes[i].w); }
    std::vector<int> widths;
    for (double f : {0.7, 0.8, 0.9, 1.0, 1.1, 1.25, 1.4, 1.6, 1.8, 2.0}) widths.push_back(std::max(widest, (int)std::ceil(std::sqrt(area) * f)));
    if (pot)
        for (int p = nextPow2(std::max(1, widest - padding)); p <= 2 * (int)std::ceil(std::sqrt(area)) + widest && p < (1 << 20); p <<= 1) widths.push_back(std::max(widest, p + padding));
    if (maxSize > 0) widths.push_back(std::max(widest, maxSize + padding));
    std::sort(widths.begin(), widths.end());
    widths.erase(std::unique(widths.begin(), widths.end()), widths.end());
    TightLayout best;
    auto better = [&](const TightLayout& a, const TightLayout& b) { // is a better than b
        const bool fitA = maxSize <= 0 || (a.w <= maxSize && a.h <= maxSize), fitB = maxSize <= 0 || (b.w <= maxSize && b.h <= maxSize);
        if (fitA != fitB) return fitA;
        // The smallest area, with long thin sheets made a little dearer (engines and GPUs limit the longest side).
        auto cost = [](const TightLayout& l) { return (double)l.w * l.h * (1 + 0.1 * ((double)std::max(l.w, l.h) / std::min(l.w, l.h) - 1)); };
        const double costA = cost(a), costB = cost(b);
        if (costA != costB) return costA < costB;
        return std::max(a.w, a.h) < std::max(b.w, b.h);
    };
    for (int bw : widths) {
        TightLayout l = packInto(sizes, order, bw, 1 << 28, padding, pot, nullptr);
        if (l.ok && (!best.ok || better(l, best))) best = std::move(l);
    }
    return best;
}

// Builds the pages. imageName / jsonName give each page's file names.
std::vector<SpriteSheet> buildPages(const std::vector<SheetAnimation>& anims, const SheetOptions& opt, float fps, const std::function<std::string(int)>& imageName,
                                    const std::function<std::string(int)>& jsonName) {
    std::vector<SpriteSheet> pages;
    const int padding = std::max(0, opt.padding), extrude = std::clamp(opt.extrude, 0, 4), maxSize = std::max(0, opt.maxSize);

    // Frames and the items that hold their pixels.
    std::vector<SheetItem> items;
    std::vector<SheetFrameRef> frames;
    std::unordered_map<uint64_t, std::vector<int>> byHash;
    for (const SheetAnimation& a : anims) {
        if (!a.frames || a.w <= 0 || a.h <= 0) continue;
        for (size_t f = 0; f < a.frames->size(); f++) {
            reportProgress(f, a.frames->size() * 2);
            const std::vector<uint8_t>& px = (*a.frames)[f];
            if (px.size() < (size_t)a.w * a.h * 4) continue;
            SheetItem it;
            it.src = &px;
            it.srcW = a.w;
            it.w = a.w;
            it.h = a.h;
            if (opt.trim) opaqueBounds(px, a.w, a.h, it.sx, it.sy, it.w, it.h);
            char id[32];
            std::snprintf(id, sizeof id, "_%04d", (int)f);
            SheetFrameRef fr{a.name + id, (int)items.size(), it.sx, it.sy, a.w, a.h};
            if (opt.dedupe) {
                std::vector<int>& same = byHash[itemHash(it)];
                for (int k : same)
                    if (sameItem(items[k], it)) { fr.item = k; break; }
                if (fr.item == (int)items.size()) same.push_back(fr.item);
            }
            if (fr.item == (int)items.size()) items.push_back(it);
            frames.push_back(std::move(fr));
        }
    }
    if (items.empty()) return pages;
    const int n = (int)items.size();

    struct PageLayout {
        int w = 0, h = 0, columns = 0, rows = 0;
    };
    std::vector<PageLayout> layouts;
    if (!opt.tight) {
        // Grid: every cell as big as the largest item; maxSize limits the columns and the rows per page.
        int cellW = 1, cellH = 1;
        for (const SheetItem& it : items) { cellW = std::max(cellW, it.w); cellH = std::max(cellH, it.h); }
        const int sw = cellW + 2 * extrude, sh = cellH + 2 * extrude;
        int columns = opt.columns;
        if (columns <= 0) columns = (int)std::lround(std::sqrt((double)n * (sh + padding) / (sw + padding)));
        columns = std::clamp(columns, 1, n);
        int rowsPerPage = INT_MAX;
        if (maxSize > 0) {
            columns = std::min(columns, std::max(1, (maxSize + padding) / (sw + padding)));
            rowsPerPage = std::max(1, (maxSize + padding) / (sh + padding));
        }
        const int perPage = (int)std::min<long long>((long long)columns * rowsPerPage, n);
        for (int first = 0, page = 0; first < n; first += perPage, page++) {
            const int count = std::min(perPage, n - first);
            PageLayout pl;
            pl.columns = std::min(columns, count);
            pl.rows = (count + pl.columns - 1) / pl.columns;
            pl.w = pl.columns * sw + (pl.columns - 1) * padding;
            pl.h = pl.rows * sh + (pl.rows - 1) * padding;
            for (int k = 0; k < count; k++) {
                SheetItem& it = items[first + k];
                it.page = page;
                it.x = k % pl.columns * (sw + padding) + extrude;
                it.y = k / pl.columns * (sh + padding) + extrude;
            }
            layouts.push_back(pl);
        }
    } else {
        // Tight: MaxRects, largest items first. With maxSize, each page takes what fits and the rest goes on the next;
        // an item bigger than maxSize gets a page of its own.
        std::vector<PackRect> sizes(n);
        for (int i = 0; i < n; i++) sizes[i] = {0, 0, items[i].w + 2 * extrude + padding, items[i].h + 2 * extrude + padding};
        std::vector<int> remaining(n);
        for (int i = 0; i < n; i++) remaining[i] = i;
        std::stable_sort(remaining.begin(), remaining.end(), [&](int a, int b) { return sizes[a].h != sizes[b].h ? sizes[a].h > sizes[b].h : sizes[a].w > sizes[b].w; });
        std::vector<int> oversize;
        if (maxSize > 0) {
            std::vector<int> fit;
            for (int i : remaining) (sizes[i].w - padding > maxSize || sizes[i].h - padding > maxSize ? oversize : fit).push_back(i);
            remaining = fit;
        }
        auto addPage = [&](const TightLayout& l, const std::vector<int>& which) {
            for (int i : which) {
                items[i].page = (int)layouts.size();
                items[i].x = l.cells[i].x + extrude;
                items[i].y = l.cells[i].y + extrude;
            }
            layouts.push_back({l.w, l.h, 0, 0});
        };
        while (!remaining.empty()) {
            TightLayout all = packCompact(sizes, remaining, padding, opt.pot, maxSize);
            if (maxSize <= 0 || (all.w <= maxSize && all.h <= maxSize)) { addPage(all, remaining); break; }
            std::vector<int> left;
            TightLayout full = packInto(sizes, remaining, maxSize + padding, maxSize + padding, padding, opt.pot, &left);
            std::vector<int> placed; // never empty: the first item always fits an empty page
            for (int i : remaining)
                if (full.cells[i].x >= 0) placed.push_back(i);
            TightLayout compact = packCompact(sizes, placed, padding, opt.pot, maxSize);
            addPage(compact.w <= maxSize && compact.h <= maxSize ? compact : full, placed);
            remaining = left;
        }
        for (int i : oversize) addPage(packCompact(sizes, {i}, padding, opt.pot, 0), {i});
    }
    if (opt.pot)
        for (PageLayout& pl : layouts) { pl.w = nextPow2(pl.w); pl.h = nextPow2(pl.h); }

    // Pixels.
    pages.resize(layouts.size());
    for (size_t p = 0; p < layouts.size(); p++) {
        SpriteSheet& s = pages[p];
        s.w = layouts[p].w;
        s.h = layouts[p].h;
        s.columns = layouts[p].columns;
        s.rows = layouts[p].rows;
        s.imageFile = imageName((int)p);
        s.jsonFile = jsonName((int)p);
        s.rgba.assign((size_t)s.w * s.h * 4, 0);
    }
    for (const SheetItem& it : items) blitItem(pages[it.page].rgba, pages[it.page].w, it, extrude);

    // JSON, one per page: the frames stored on it; the first page also has the animations and the other pages' names.
    const int duration = (int)std::lround(1000.0 / std::max(0.01f, fps));
    std::vector<nlohmann::ordered_json> framesJson(pages.size(), opt.arrayFormat ? nlohmann::ordered_json::array() : nlohmann::ordered_json::object());
    for (const SheetFrameRef& fr : frames) {
        const SheetItem& it = items[fr.item];
        nlohmann::ordered_json e = {{"frame", {{"x", it.x}, {"y", it.y}, {"w", it.w}, {"h", it.h}}},
                                    {"rotated", false},
                                    {"trimmed", it.w != fr.srcW || it.h != fr.srcH},
                                    {"spriteSourceSize", {{"x", fr.ox}, {"y", fr.oy}, {"w", it.w}, {"h", it.h}}},
                                    {"sourceSize", {{"w", fr.srcW}, {"h", fr.srcH}}},
                                    {"duration", duration}};
        if (opt.arrayFormat) {
            nlohmann::ordered_json named = {{"filename", fr.name}};
            named.update(e);
            framesJson[it.page].push_back(std::move(named));
        } else {
            framesJson[it.page][fr.name] = std::move(e);
        }
    }
    nlohmann::ordered_json animations = nlohmann::ordered_json::object();
    {
        size_t f = 0;
        for (const SheetAnimation& a : anims) {
            if (!a.frames || a.w <= 0 || a.h <= 0) continue;
            nlohmann::ordered_json names = nlohmann::ordered_json::array();
            for (const std::vector<uint8_t>& px : *a.frames)
                if (px.size() >= (size_t)a.w * a.h * 4) names.push_back(frames[f++].name);
            animations[a.name] = std::move(names);
        }
    }
    for (size_t p = 0; p < pages.size(); p++) {
        SpriteSheet& s = pages[p];
        nlohmann::ordered_json doc;
        doc["frames"] = std::move(framesJson[p]);
        if (p == 0) doc["animations"] = animations;
        doc["meta"] = {{"app", "https://divyash93.github.io/Osteon2D/"},
                       {"version", kOsteonVersion},
                       {"image", s.imageFile},
                       {"format", "RGBA8888"},
                       {"size", {{"w", s.w}, {"h", s.h}}},
                       {"scale", "1"},
                       {"frameRate", fps}};
        if (p == 0 && pages.size() > 1) {
            nlohmann::ordered_json related = nlohmann::ordered_json::array();
            for (size_t q = 1; q < pages.size(); q++) related.push_back(pages[q].jsonFile);
            doc["meta"]["related_multi_packs"] = std::move(related);
        }
        s.json = doc.dump(2) + "\n";
    }
    return pages;
}

std::string pageFile(const std::string& base, int page, const char* ext) { return base + (page ? "_" + std::to_string(page + 1) : std::string()) + ext; }

} // namespace

std::vector<SpriteSheet> buildSpriteSheets(const std::vector<SheetAnimation>& anims, const SheetOptions& options, const std::string& fileBase, float fps) {
    return buildPages(anims, options, fps, [&](int p) { return pageFile(fileBase, p, ".png"); }, [&](int p) { return pageFile(fileBase, p, ".json"); });
}

SpriteSheet buildSpriteSheet(const std::vector<std::vector<uint8_t>>& frames, int frameW, int frameH, int columns, int padding,
                             const std::string& name, const std::string& imageFile, float fps) {
    SheetOptions o;
    o.columns = columns;
    o.padding = padding;
    std::vector<SpriteSheet> pages = buildPages({{name, &frames, frameW, frameH}}, o, fps, [&](int) { return imageFile; },
                                                [&](int) { return imageFile.substr(0, imageFile.rfind('.')) + ".json"; });
    return pages.empty() ? SpriteSheet() : std::move(pages[0]);
}

} // namespace osteon
