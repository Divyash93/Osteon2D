#include "WebP.h"
#include "Progress.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <future>
#include <queue>
#include <thread>

namespace osteon {

namespace {

struct BitWriter {
    std::vector<uint8_t> out;
    uint64_t acc = 0;
    int nbits = 0;
    void put(uint32_t value, int bits) { // LSB first
        acc |= (uint64_t)(value & (bits >= 32 ? 0xFFFFFFFFu : ((1u << bits) - 1))) << nbits;
        nbits += bits;
        while (nbits >= 8) { out.push_back((uint8_t)acc); acc >>= 8; nbits -= 8; }
    }
    void finish() { if (nbits > 0) { out.push_back((uint8_t)acc); acc = 0; nbits = 0; } }
};

struct Code { std::vector<uint8_t> len; std::vector<uint16_t> bits; int used = 0; int single = -1; };

// Huffman code lengths for `freq`, none longer than `limit` (frequencies are flattened until they fit).
std::vector<uint8_t> huffmanLengths(std::vector<uint32_t> freq, int limit) {
    const int n = (int)freq.size();
    std::vector<uint8_t> len(n, 0);
    for (;;) {
        struct Node { uint64_t w; int left, right; };
        std::vector<Node> nodes;
        using Item = std::pair<uint64_t, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
        for (int i = 0; i < n; i++) if (freq[i]) { nodes.push_back({freq[i], -1, -i - 1}); pq.push({freq[i], (int)nodes.size() - 1}); }
        std::fill(len.begin(), len.end(), 0);
        if (nodes.size() == 1) { len[-nodes[0].right - 1] = 1; return len; }
        if (nodes.empty()) return len;
        while (pq.size() > 1) {
            Item a = pq.top(); pq.pop();
            Item b = pq.top(); pq.pop();
            nodes.push_back({a.first + b.first, a.second, b.second});
            pq.push({a.first + b.first, (int)nodes.size() - 1});
        }
        // Depth of every leaf.
        int maxLen = 0;
        std::vector<std::pair<int, int>> stack = {{pq.top().second, 0}};
        while (!stack.empty()) {
            auto [idx, depth] = stack.back();
            stack.pop_back();
            const Node& nd = nodes[idx];
            if (nd.left == -1 && nd.right < 0) { len[-nd.right - 1] = (uint8_t)depth; maxLen = std::max(maxLen, depth); continue; }
            stack.push_back({nd.left, depth + 1});
            stack.push_back({nd.right, depth + 1});
        }
        if (maxLen <= limit) return len;
        for (auto& f : freq) if (f) f = (f + 1) / 2 + 1; // flatten and retry
    }
}

// Canonical codes, stored bit-reversed so they can be written LSB first.
void assignCodes(Code& c) {
    const int n = (int)c.len.size();
    int maxLen = 0;
    for (uint8_t l : c.len) maxLen = std::max<int>(maxLen, l);
    std::vector<int> count(maxLen + 2, 0), next(maxLen + 2, 0);
    for (uint8_t l : c.len) if (l) count[l]++;
    int code = 0;
    for (int b = 1; b <= maxLen; b++) { code = (code + count[b - 1]) << 1; next[b] = code; }
    c.bits.assign(n, 0);
    for (int i = 0; i < n; i++) {
        int l = c.len[i];
        if (!l) continue;
        int v = next[l]++, r = 0;
        for (int b = 0; b < l; b++) r |= ((v >> b) & 1) << (l - 1 - b);
        c.bits[i] = (uint16_t)r;
    }
}

Code makeCode(const std::vector<uint32_t>& freq, int limit) {
    Code c;
    for (uint32_t f : freq) if (f) c.used++;
    for (size_t i = 0; i < freq.size(); i++) if (freq[i]) { c.single = (int)i; break; }
    c.len = c.used >= 2 ? huffmanLengths(freq, limit) : std::vector<uint8_t>(freq.size(), 0);
    assignCodes(c);
    return c;
}

// Writes the prefix code description. alphabet = number of symbols (280 for green, 256, 40 ...).
void writeCode(BitWriter& bw, const Code& c, int alphabet) {
    if (c.used <= 1) { // simple code with one symbol (which then takes no bits per pixel)
        int sym = c.single < 0 ? 0 : c.single;
        bw.put(1, 1);                 // simple
        bw.put(0, 1);                 // one symbol
        if (sym < 2) { bw.put(0, 1); bw.put(sym, 1); } else { bw.put(1, 1); bw.put(sym, 8); }
        return;
    }
    bw.put(0, 1); // normal code
    // Code lengths are sent through a second Huffman code over the symbols 0..15.
    std::vector<uint32_t> lf(19, 0);
    for (int i = 0; i < alphabet; i++) lf[c.len[i]]++;
    std::vector<uint8_t> ll = huffmanLengths(lf, 7);
    int lused = 0;
    for (uint8_t l : ll) if (l) lused++;
    if (lused == 1) { // a lone length symbol still needs a 1-bit code
        for (int i = 0; i < 19; i++) if (ll[i]) ll[i] = 1;
    }
    Code lc;
    lc.len = ll;
    assignCodes(lc);
    static const int order[19] = {17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    int num = 19;
    while (num > 4 && ll[order[num - 1]] == 0) num--;
    bw.put(num - 4, 4);
    for (int i = 0; i < num; i++) bw.put(ll[order[i]], 3);
    bw.put(0, 1); // max_symbol = the whole alphabet
    for (int i = 0; i < alphabet; i++) {
        if (lused == 1) continue; // a single length symbol costs no bits
        bw.put(lc.bits[c.len[i]], ll[c.len[i]]);
    }
}

void putSymbol(BitWriter& bw, const Code& c, int sym) {
    if (c.used <= 1) return;
    bw.put(c.bits[sym], c.len[sym]);
}

// A length or distance as a prefix symbol and extra bits.
struct Prefix { int sym, bits; uint32_t extra; };
Prefix prefixOf(uint32_t v) {
    if (v <= 4) return {(int)v - 1, 0, 0};
    const uint32_t d = v - 1;
    int high = 0;
    while (d >> (high + 1)) high++;
    return {2 * high + (int)((d >> (high - 1)) & 1), high - 1, d & ((1u << (high - 1)) - 1)};
}

// Pixels are 0xAARRGGBB here.
struct Token { uint32_t argb; uint32_t len = 0, dist = 0; }; // len 0: a plain pixel; else a copy from dist pixels back

// Repeats: the pixel before, the row above (which is all it takes for empty areas) and earlier look-alikes.
std::vector<Token> findCopies(const std::vector<uint32_t>& px, int w) {
    const int n = (int)px.size(), kMaxLen = 4096, kWindow = (1 << 20) - 120, kTries = 12, kMinFar = 4;
    std::vector<int> head(1 << 16, -1), prev(n, -1);
    auto hashAt = [&](int i) { return (uint32_t)(((px[i] * 0x9E3779B1u) ^ (px[i + 1] * 0x85EBCA6Bu) ^ (px[i + 2] * 0xC2B2AE35u)) >> 16); };
    auto run = [&](int i, int from) {
        const int most = std::min(kMaxLen, n - i);
        int l = 0;
        while (l < most && px[i + l] == px[from + l]) l++;
        return l;
    };
    std::vector<Token> out;
    for (int i = 0; i < n;) {
        int best = 0, dist = 0;
        auto consider = [&](int d, int least) {
            if (d > i) return;
            const int l = run(i, i - d);
            if (l >= least && l > best) { best = l; dist = d; }
        };
        consider(1, 2);
        if (w > 1) consider(w, 2);
        if (best < 64 && i + 2 < n) {
            int c = head[hashAt(i)];
            for (int t = 0; t < kTries && c >= 0 && i - c <= kWindow; t++, c = prev[c]) consider(i - c, std::max(kMinFar, best + 3));
        }
        const int step = std::max(1, best);
        if (best) out.push_back({0, (uint32_t)best, (uint32_t)dist});
        else out.push_back({px[i]});
        // Every pixel of a short copy can be found again; of a long one (an empty area) the ends are enough.
        for (int k = i; k < i + step && k + 2 < n; k++) {
            if (step > 64 && k > i + 16 && k < i + step - 16) continue;
            const uint32_t hsh = hashAt(k);
            prev[k] = head[hsh];
            head[hsh] = k;
        }
        i += step;
    }
    return out;
}

// One entropy-coded image: the picture itself, or the small one that holds the predictors.
void writeImage(BitWriter& bw, const std::vector<uint32_t>& px, int w, bool top) {
    const std::vector<Token> tokens = findCopies(px, w);
    auto planeCode = [&](uint32_t d) { // near distances have short codes of their own
        return d == 1 ? 2u : d == (uint32_t)w ? 1u : d == (uint32_t)w + 1 ? 3u : d == (uint32_t)w - 1 ? 4u : d + 120;
    };
    std::vector<uint32_t> fg(280, 0), fr(256, 0), fb(256, 0), fa(256, 0), fd(40, 0);
    for (const Token& t : tokens) {
        if (t.len) { fg[256 + prefixOf(t.len).sym]++; fd[prefixOf(planeCode(t.dist)).sym]++; continue; }
        fg[(t.argb >> 8) & 255]++; fr[(t.argb >> 16) & 255]++; fb[t.argb & 255]++; fa[t.argb >> 24]++;
    }
    const Code cg = makeCode(fg, 15), cr = makeCode(fr, 15), cb = makeCode(fb, 15), ca = makeCode(fa, 15), cd = makeCode(fd, 15);
    bw.put(0, 1);          // no colour cache
    if (top) bw.put(0, 1); // no meta prefix image
    writeCode(bw, cg, 280);
    writeCode(bw, cr, 256);
    writeCode(bw, cb, 256);
    writeCode(bw, ca, 256);
    writeCode(bw, cd, 40);
    for (const Token& t : tokens) {
        if (!t.len) {
            putSymbol(bw, cg, (t.argb >> 8) & 255);
            putSymbol(bw, cr, (t.argb >> 16) & 255);
            putSymbol(bw, cb, t.argb & 255);
            putSymbol(bw, ca, t.argb >> 24);
            continue;
        }
        const Prefix l = prefixOf(t.len), d = prefixOf(planeCode(t.dist));
        putSymbol(bw, cg, 256 + l.sym);
        bw.put(l.extra, l.bits);
        putSymbol(bw, cd, d.sym);
        bw.put(d.extra, d.bits);
    }
}

uint32_t average(uint32_t a, uint32_t b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }
uint32_t subtract(uint32_t a, uint32_t b) { // each channel on its own
    const uint32_t ag = 0x00FF00FFu + (a & 0xFF00FF00u) - (b & 0xFF00FF00u), rb = 0xFF00FF00u + (a & 0x00FF00FFu) - (b & 0x00FF00FFu);
    return (ag & 0xFF00FF00u) | (rb & 0x00FF00FFu);
}

// What the format's predictor `mode` expects from the pixels left, above, above right and above left.
uint32_t predict(int mode, uint32_t L, uint32_t T, uint32_t TR, uint32_t TL) {
    auto ch = [](uint32_t v, int s) { return (int)((v >> s) & 255); };
    switch (mode) {
    case 1: return L;
    case 2: return T;
    case 4: return TL;
    case 7: return average(L, T);
    case 10: return average(average(L, TL), average(T, TR));
    case 11: {
        int left = 0, above = 0;
        for (int s = 0; s < 32; s += 8) { left += std::abs(ch(T, s) - ch(TL, s)); above += std::abs(ch(L, s) - ch(TL, s)); }
        return left < above ? L : T;
    }
    case 12: {
        uint32_t v = 0;
        for (int s = 0; s < 32; s += 8) v |= (uint32_t)std::clamp(ch(L, s) + ch(T, s) - ch(TL, s), 0, 255) << s;
        return v;
    }
    default: return 0xFF000000u;
    }
}

// The VP8L bitstream of one image.
std::vector<uint8_t> vp8lStream(int w, int h, const uint8_t* rgba, bool& hasAlpha) {
    hasAlpha = false;
    std::vector<uint32_t> px((size_t)w * h);
    for (size_t i = 0; i < px.size(); i++) {
        const uint8_t* p = rgba + i * 4;
        // Subtract-green transform.
        px[i] = ((uint32_t)p[3] << 24) | ((uint32_t)(uint8_t)(p[0] - p[1]) << 16) | ((uint32_t)p[1] << 8) | (uint8_t)(p[2] - p[1]);
        if (p[3] != 255) hasAlpha = true;
    }
    // Predictor transform: each block of 16 x 16 pixels keeps only the difference to what its best predictor expects.
    const int bits = 4, bw16 = (w + 15) >> bits, bh16 = (h + 15) >> bits;
    static const int modes[] = {11, 1, 2, 7, 12, 4, 10, 0};
    std::vector<uint32_t> rest(px.size()), chosen((size_t)bw16 * bh16);
    auto residual = [&](int mode, int x, int y) {
        const size_t i = (size_t)y * w + x;
        if (y == 0) return subtract(px[i], x == 0 ? 0xFF000000u : px[i - 1]);
        if (x == 0) return subtract(px[i], px[i - w]);
        return subtract(px[i], predict(mode, px[i - 1], px[i - w], px[i - w + 1], px[i - w - 1])); // at the right edge "above right" is this row's first pixel, as the format says
    };
    for (int by = 0; by < bh16; by++)
        for (int bx = 0; bx < bw16; bx++) {
            const int x0 = bx << bits, y0 = by << bits, x1 = std::min(w, x0 + 16), y1 = std::min(h, y0 + 16);
            int best = 11;
            long long least = -1;
            for (int mode : modes) {
                long long cost = 0;
                for (int y = y0; y < y1 && (least < 0 || cost < least); y++)
                    for (int x = x0; x < x1; x++) {
                        const uint32_t r = residual(mode, x, y);
                        for (int s = 0; s < 32; s += 8) cost += std::abs((int)(int8_t)(uint8_t)(r >> s));
                    }
                if (least < 0 || cost < least) { least = cost; best = mode; }
                if (least == 0) break;
            }
            chosen[(size_t)by * bw16 + bx] = 0xFF000000u | ((uint32_t)best << 8);
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) rest[(size_t)y * w + x] = residual(best, x, y);
        }
    BitWriter bw;
    bw.put(0x2f, 8);                    // signature
    bw.put(w - 1, 14); bw.put(h - 1, 14);
    bw.put(hasAlpha ? 1 : 0, 1);
    bw.put(0, 3);                       // version
    bw.put(1, 1); bw.put(2, 2);         // transform present: subtract green
    bw.put(1, 1); bw.put(0, 2);         // transform present: predictor
    bw.put(bits - 2, 3);
    writeImage(bw, chosen, bw16, false);
    bw.put(0, 1);                       // no more transforms
    writeImage(bw, rest, w, true);
    bw.finish();
    return bw.out;
}

void le32(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 4; i++) o.push_back((uint8_t)(v >> (8 * i))); }
void le24(std::vector<uint8_t>& o, uint32_t v) { for (int i = 0; i < 3; i++) o.push_back((uint8_t)(v >> (8 * i))); }
void fourcc(std::vector<uint8_t>& o, const char* s) { o.insert(o.end(), s, s + 4); }
void chunk(std::vector<uint8_t>& o, const char* id, const std::vector<uint8_t>& payload) {
    fourcc(o, id);
    le32(o, (uint32_t)payload.size());
    o.insert(o.end(), payload.begin(), payload.end());
    if (payload.size() & 1) o.push_back(0);
}
bool sizeOk(int w, int h) { return w >= 1 && h >= 1 && w <= 16384 && h <= 16384; }

} // namespace

std::vector<uint8_t> encodeWebpLossless(int w, int h, const uint8_t* rgba) {
    if (!sizeOk(w, h) || !rgba) return {};
    bool alpha = false;
    std::vector<uint8_t> stream = vp8lStream(w, h, rgba, alpha);
    std::vector<uint8_t> out;
    fourcc(out, "RIFF"); le32(out, 0); fourcc(out, "WEBP");
    chunk(out, "VP8L", stream);
    uint32_t size = (uint32_t)out.size() - 8;
    for (int i = 0; i < 4; i++) out[4 + i] = (uint8_t)(size >> (8 * i));
    return out;
}

std::vector<uint8_t> encodeWebpAnimation(int w, int h, const std::vector<std::vector<uint8_t>>& frames, int frameMs, int loopCount) {
    if (!sizeOk(w, h) || frames.empty()) return {};
    for (auto& f : frames) if (f.size() < (size_t)w * h * 4) return {};
    std::vector<std::vector<uint8_t>> streams(frames.size());
    bool anyAlpha = false;
    const size_t together = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8);
    for (size_t at = 0; at < frames.size(); at += together) { // a few frames at once
        const size_t end = std::min(frames.size(), at + together);
        std::vector<std::future<bool>> jobs;
        for (size_t f = at; f < end; f++)
            jobs.push_back(std::async(std::launch::async, [&, f] { bool alpha = false; streams[f] = vp8lStream(w, h, frames[f].data(), alpha); return alpha; }));
        for (auto& j : jobs) anyAlpha |= j.get();
        reportProgress(end, frames.size());
    }
    std::vector<uint8_t> out;
    fourcc(out, "RIFF"); le32(out, 0); fourcc(out, "WEBP");
    std::vector<uint8_t> vp8x;
    vp8x.push_back((uint8_t)(0x02 | (anyAlpha ? 0x10 : 0))); // animation (+ alpha) flags
    le24(vp8x, 0);
    le24(vp8x, (uint32_t)(w - 1)); le24(vp8x, (uint32_t)(h - 1));
    chunk(out, "VP8X", vp8x);
    std::vector<uint8_t> anim = {0xFF, 0xFF, 0xFF, 0xFF, (uint8_t)loopCount, (uint8_t)(loopCount >> 8)}; // background colour, loop count
    chunk(out, "ANIM", anim);
    for (auto& s : streams) {
        std::vector<uint8_t> anmf;
        le24(anmf, 0); le24(anmf, 0);                          // frame x, y (in units of 2 pixels)
        le24(anmf, (uint32_t)(w - 1)); le24(anmf, (uint32_t)(h - 1));
        le24(anmf, (uint32_t)std::max(1, frameMs));
        anmf.push_back(0x01);                                  // do not blend with the previous frame, no disposal
        chunk(anmf, "VP8L", s);
        chunk(out, "ANMF", anmf);
    }
    uint32_t size = (uint32_t)out.size() - 8;
    for (int i = 0; i < 4; i++) out[4 + i] = (uint8_t)(size >> (8 * i));
    return out;
}

} // namespace osteon
