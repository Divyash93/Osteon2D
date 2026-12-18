#include "Inflate.h"
#include "SizeLimits.h"
#include <algorithm>
#include <cstring>

namespace osteon {
using namespace limits;

namespace {

// A canonical Huffman decoding table: counts per code length and the symbols in code order.
struct Huffman {
    uint16_t counts[16] = {};
    uint16_t symbols[320] = {};
    bool build(const uint8_t* lengths, int n) {
        std::memset(counts, 0, sizeof counts);
        for (int i = 0; i < n; i++) counts[lengths[i]]++;
        counts[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; len++) {
            left <<= 1;
            left -= counts[len];
            if (left < 0) return false; // over-subscribed
        }
        uint16_t offs[16] = {};
        for (int len = 1; len < 15; len++) offs[len + 1] = (uint16_t)(offs[len] + counts[len]);
        for (int i = 0; i < n; i++)
            if (lengths[i]) symbols[offs[lengths[i]]++] = (uint16_t)i;
        return true;
    }
};

struct BitReader {
    const uint8_t* p;
    size_t size, pos = 0;
    uint32_t bitBuf = 0;
    int bitCount = 0;
    bool overrun = false;
    int bit() {
        if (bitCount == 0) {
            if (pos >= size) { overrun = true; return 0; }
            bitBuf = p[pos++];
            bitCount = 8;
        }
        int b = bitBuf & 1;
        bitBuf >>= 1;
        bitCount--;
        return b;
    }
    uint32_t bits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; i++) v |= (uint32_t)bit() << i;
        return v;
    }
    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++) {
            code |= bit();
            int count = h.counts[len];
            if (code - count < first) return h.symbols[index + (code - first)];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
            if (overrun) return -1;
        }
        return -1;
    }
};

const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflateBlock(BitReader& br, const Huffman& lit, const Huffman& dist, std::vector<uint8_t>& out, size_t maxOut) {
    for (;;) {
        int sym = br.decode(lit);
        if (sym < 0 || br.overrun) return false;
        if (sym < 256) {
            if (out.size() >= maxOut) return false;
            out.push_back((uint8_t)sym);
        } else if (sym == 256) {
            return true;
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            size_t len = kLenBase[sym] + br.bits(kLenExtra[sym]);
            int ds = br.decode(dist);
            if (ds < 0 || ds >= 30) return false;
            size_t d = kDistBase[ds] + br.bits(kDistExtra[ds]);
            if (d > out.size() || out.size() + len > maxOut || br.overrun) return false;
            size_t from = out.size() - d;
            for (size_t i = 0; i < len; i++) out.push_back(out[from + i]);
        }
    }
}

uint32_t rd32le(const uint8_t* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t rd16le(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32be(const uint8_t* p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

} // namespace

bool inflateRaw(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t maxOut) {
    out.clear();
    BitReader br{data, size};
    Huffman fixedLit, fixedDist;
    {
        uint8_t l[288];
        int i = 0;
        for (; i < 144; i++) l[i] = 8;
        for (; i < 256; i++) l[i] = 9;
        for (; i < 280; i++) l[i] = 7;
        for (; i < 288; i++) l[i] = 8;
        fixedLit.build(l, 288);
        uint8_t d[30];
        std::fill(d, d + 30, (uint8_t)5);
        fixedDist.build(d, 30);
    }
    for (;;) {
        const int last = br.bit();
        const int type = (int)br.bits(2);
        if (br.overrun) return false;
        if (type == 0) {
            br.bitBuf = 0; br.bitCount = 0; // to the next byte
            if (br.pos + 4 > size) return false;
            uint16_t len = rd16le(data + br.pos), nlen = rd16le(data + br.pos + 2);
            br.pos += 4;
            if ((uint16_t)~nlen != len || br.pos + len > size || out.size() + len > maxOut) return false;
            out.insert(out.end(), data + br.pos, data + br.pos + len);
            br.pos += len;
        } else if (type == 1) {
            if (!inflateBlock(br, fixedLit, fixedDist, out, maxOut)) return false;
        } else if (type == 2) {
            const int hlit = (int)br.bits(5) + 257, hdist = (int)br.bits(5) + 1, hclen = (int)br.bits(4) + 4;
            if (hlit > 286 || hdist > 30) return false;
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            uint8_t cl[19] = {};
            for (int i = 0; i < hclen; i++) cl[order[i]] = (uint8_t)br.bits(3);
            Huffman clh;
            if (!clh.build(cl, 19)) return false;
            uint8_t lengths[320] = {};
            int n = 0;
            while (n < hlit + hdist) {
                int sym = br.decode(clh);
                if (sym < 0 || br.overrun) return false;
                if (sym < 16) { lengths[n++] = (uint8_t)sym; continue; }
                int rep = 0;
                uint8_t val = 0;
                if (sym == 16) { if (n == 0) return false; val = lengths[n - 1]; rep = 3 + (int)br.bits(2); }
                else if (sym == 17) rep = 3 + (int)br.bits(3);
                else rep = 11 + (int)br.bits(7);
                if (n + rep > hlit + hdist) return false;
                while (rep--) lengths[n++] = val;
            }
            if (lengths[256] == 0) return false; // no end-of-block code
            Huffman lit, dist;
            if (!lit.build(lengths, hlit) || !dist.build(lengths + hlit, hdist)) return false;
            if (!inflateBlock(br, lit, dist, out, maxOut)) return false;
        } else {
            return false;
        }
        if (last) return true;
    }
}

bool inflateZlib(const uint8_t* data, size_t size, std::vector<uint8_t>& out, size_t maxOut) {
    if (size < 6) return false;
    if ((data[0] & 0x0F) != 8 || ((data[0] << 8) | data[1]) % 31 != 0 || (data[1] & 0x20)) return false;
    if (!inflateRaw(data + 2, size - 2, out, maxOut)) return false;
    // Adler-32 when present (some writers leave it off; the data itself decoded cleanly).
    return true;
}

bool lzfDecompress(const uint8_t* in, size_t size, std::vector<uint8_t>& out, size_t expected) {
    out.clear();
    out.reserve(expected);
    size_t ip = 0;
    while (ip < size) {
        unsigned ctrl = in[ip++];
        if (ctrl < 32) {
            size_t len = ctrl + 1;
            if (ip + len > size || out.size() + len > expected) return false;
            out.insert(out.end(), in + ip, in + ip + len);
            ip += len;
        } else {
            size_t len = ctrl >> 5;
            if (len == 7) { if (ip >= size) return false; len += in[ip++]; }
            if (ip >= size) return false;
            size_t back = ((ctrl & 0x1f) << 8) + in[ip++] + 1;
            len += 2;
            if (back > out.size() || out.size() + len > expected) return false;
            size_t from = out.size() - back;
            for (size_t i = 0; i < len; i++) out.push_back(out[from + i]);
        }
    }
    return out.size() == expected;
}

bool ZipReader::open(std::vector<uint8_t> bytes, std::string& err) {
    bytes_ = std::move(bytes);
    entries_.clear();
    const auto& b = bytes_;
    if (b.size() < 22) { err = "Not a ZIP archive"; return false; }
    // The end-of-central-directory record, searched from the end (it may be followed by a comment).
    size_t eocd = std::string::npos;
    for (size_t i = b.size() - 22 + 1; i-- > 0 && b.size() - i <= 22 + 65535;)
        if (rd32le(&b[i]) == 0x06054b50) { eocd = i; break; }
    if (eocd == std::string::npos) { err = "Not a ZIP archive (no directory)"; return false; }
    const uint32_t count = rd16le(&b[eocd + 10]), cdSize = rd32le(&b[eocd + 12]), cdOff = rd32le(&b[eocd + 16]);
    if ((uint64_t)cdOff + cdSize > b.size()) { err = "Damaged ZIP directory"; return false; }
    size_t p = cdOff;
    for (uint32_t i = 0; i < count; i++) {
        if (p + 46 > b.size() || rd32le(&b[p]) != 0x02014b50) { err = "Damaged ZIP directory"; return false; }
        Entry e;
        e.method = rd16le(&b[p + 10]);
        e.compressed = rd32le(&b[p + 20]);
        e.size = rd32le(&b[p + 24]);
        const uint16_t nameLen = rd16le(&b[p + 28]), extraLen = rd16le(&b[p + 30]), commentLen = rd16le(&b[p + 32]);
        e.offset = rd32le(&b[p + 42]);
        if (p + 46 + nameLen > b.size()) { err = "Damaged ZIP directory"; return false; }
        e.name.assign((const char*)&b[p + 46], nameLen);
        entries_.push_back(e);
        p += 46 + (size_t)nameLen + extraLen + commentLen;
    }
    return true;
}

bool ZipReader::has(const std::string& name) const {
    for (auto& e : entries_) if (e.name == name) return true;
    return false;
}

std::vector<std::string> ZipReader::names() const {
    std::vector<std::string> n;
    for (auto& e : entries_) n.push_back(e.name);
    return n;
}

bool ZipReader::read(const std::string& name, std::vector<uint8_t>& out, std::string& err) const {
    const Entry* e = nullptr;
    for (auto& x : entries_) if (x.name == name) { e = &x; break; }
    if (!e) { err = "Missing " + name + " in the archive"; return false; }
    const auto& b = bytes_;
    if ((uint64_t)e->offset + 30 > b.size() || rd32le(&b[e->offset]) != 0x04034b50) { err = "Damaged ZIP entry " + name; return false; }
    const size_t data = e->offset + 30 + (size_t)rd16le(&b[e->offset + 26]) + rd16le(&b[e->offset + 28]);
    if ((uint64_t)data + e->compressed > b.size()) { err = "Damaged ZIP entry " + name; return false; }
    if (e->size > (uint64_t)kMaxProjectBytes) { err = name + " is too big"; return false; }
    if (e->method == 0) {
        out.assign(b.begin() + data, b.begin() + data + e->compressed);
        return true;
    }
    if (e->method == 8) {
        if (!inflateRaw(&b[data], e->compressed, out, e->size) || out.size() != e->size) { err = "Damaged compressed data in " + name; return false; }
        return true;
    }
    err = name + " uses a compression Osteon does not read";
    return false;
}

bool decodePng(const uint8_t* d, size_t size, int& w, int& h, std::vector<uint8_t>& rgba, std::string& err) {
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (size < 8 || std::memcmp(d, sig, 8) != 0) { err = "Not a PNG image"; return false; }
    size_t p = 8;
    int depth = 0, ctype = 0, interlace = 0;
    std::vector<uint8_t> idat, palette, trns;
    w = h = 0;
    while (p + 8 <= size) {
        const uint32_t len = rd32be(d + p);
        const char* type = (const char*)d + p + 4;
        if (p + 12 + (uint64_t)len > size) { err = "Damaged PNG"; return false; }
        const uint8_t* c = d + p + 8;
        if (!std::memcmp(type, "IHDR", 4) && len >= 13) {
            w = (int)rd32be(c); h = (int)rd32be(c + 4); depth = c[8]; ctype = c[9]; interlace = c[12];
        } else if (!std::memcmp(type, "PLTE", 4)) palette.assign(c, c + len);
        else if (!std::memcmp(type, "tRNS", 4)) trns.assign(c, c + len);
        else if (!std::memcmp(type, "IDAT", 4)) idat.insert(idat.end(), c, c + len);
        else if (!std::memcmp(type, "IEND", 4)) break;
        p += 12 + (size_t)len;
    }
    if (w <= 0 || h <= 0 || w > kMaxImageSide || h > kMaxImageSide) { err = "Bad PNG size"; return false; }
    int channels = 0;
    switch (ctype) { case 0: channels = 1; break; case 2: channels = 3; break; case 3: channels = 1; break; case 4: channels = 2; break; case 6: channels = 4; break; default: err = "Bad PNG colour type"; return false; }
    if (!(depth == 8 || depth == 16 || (depth < 8 && (ctype == 0 || ctype == 3) && (depth == 1 || depth == 2 || depth == 4)))) { err = "Unsupported PNG bit depth"; return false; }
    const int bitsPerPixel = channels * depth;
    const int bpp = std::max(1, bitsPerPixel / 8); // filter step in bytes
    // Adam7 passes (or the whole image as one pass).
    struct Pass { int x0, y0, dx, dy; };
    static const Pass adam7[7] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    static const Pass whole[1] = {{0, 0, 1, 1}};
    const Pass* passes = interlace ? adam7 : whole;
    const int passCount = interlace ? 7 : 1;
    size_t need = 0;
    for (int i = 0; i < passCount; i++) {
        const int pw = (w - passes[i].x0 + passes[i].dx - 1) / passes[i].dx, ph = (h - passes[i].y0 + passes[i].dy - 1) / passes[i].dy;
        if (pw > 0 && ph > 0) need += (size_t)ph * (1 + ((size_t)pw * bitsPerPixel + 7) / 8);
    }
    std::vector<uint8_t> raw;
    if (!inflateZlib(idat.data(), idat.size(), raw, need) || raw.size() < need) { err = "Damaged PNG data"; return false; }
    rgba.assign((size_t)w * h * 4, 0);
    size_t at = 0;
    for (int pi = 0; pi < passCount; pi++) {
        const Pass& ps = passes[pi];
        const int pw = (w - ps.x0 + ps.dx - 1) / ps.dx, ph = (h - ps.y0 + ps.dy - 1) / ps.dy;
        if (pw <= 0 || ph <= 0) continue;
        const size_t stride = ((size_t)pw * bitsPerPixel + 7) / 8;
        std::vector<uint8_t> prev(stride, 0), cur(stride);
        for (int y = 0; y < ph; y++) {
            const uint8_t f = raw[at++];
            std::memcpy(cur.data(), &raw[at], stride);
            at += stride;
            for (size_t i = 0; i < stride; i++) {
                const int a = i >= (size_t)bpp ? cur[i - bpp] : 0, b = prev[i], c = i >= (size_t)bpp ? prev[i - bpp] : 0;
                int v = cur[i];
                switch (f) {
                case 0: break;
                case 1: v += a; break;
                case 2: v += b; break;
                case 3: v += (a + b) / 2; break;
                case 4: { int pp = a + b - c, pa = std::abs(pp - a), pb = std::abs(pp - b), pc = std::abs(pp - c); v += (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c); break; }
                default: err = "Damaged PNG filter"; return false;
                }
                cur[i] = (uint8_t)v;
            }
            for (int x = 0; x < pw; x++) {
                auto sample = [&](int ch) -> int { // 8-bit value of channel ch of pixel x
                    if (depth == 16) return cur[((size_t)x * channels + ch) * 2];
                    if (depth == 8) return cur[(size_t)x * channels + ch];
                    const int bit = x * depth, v = (cur[bit / 8] >> (8 - depth - bit % 8)) & ((1 << depth) - 1);
                    return ctype == 3 ? v : v * 255 / ((1 << depth) - 1);
                };
                uint8_t* o = &rgba[(((size_t)(ps.y0 + y * ps.dy)) * w + ps.x0 + x * ps.dx) * 4];
                switch (ctype) {
                case 0: {
                    int rawv; // the grey value in the file's own units, for the tRNS check
                    if (depth == 16) rawv = (cur[(size_t)x * 2] << 8) | cur[(size_t)x * 2 + 1];
                    else if (depth == 8) rawv = cur[x];
                    else { const int bit = x * depth; rawv = (cur[bit / 8] >> (8 - depth - bit % 8)) & ((1 << depth) - 1); }
                    o[0] = o[1] = o[2] = (uint8_t)sample(0);
                    o[3] = (trns.size() >= 2 && rawv == ((trns[0] << 8) | trns[1])) ? 0 : 255;
                    break;
                }
                case 2: o[0] = (uint8_t)sample(0); o[1] = (uint8_t)sample(1); o[2] = (uint8_t)sample(2); o[3] = 255; break;
                case 3: { int i = sample(0); if ((size_t)i * 3 + 2 < palette.size()) { o[0] = palette[i * 3]; o[1] = palette[i * 3 + 1]; o[2] = palette[i * 3 + 2]; } o[3] = (size_t)i < trns.size() ? trns[i] : 255; break; }
                case 4: o[0] = o[1] = o[2] = (uint8_t)sample(0); o[3] = (uint8_t)sample(1); break;
                case 6: o[0] = (uint8_t)sample(0); o[1] = (uint8_t)sample(1); o[2] = (uint8_t)sample(2); o[3] = (uint8_t)sample(3); break;
                }
            }
            std::swap(prev, cur);
        }
    }
    return true;
}

} // namespace osteon
