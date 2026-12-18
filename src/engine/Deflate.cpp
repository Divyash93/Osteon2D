#include "Deflate.h"
#include <algorithm>
#include <cstring>

namespace osteon {

namespace {

const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

constexpr int kWindow = 32768;
constexpr int kMinMatch = 3, kMaxMatch = 258;
constexpr int kHashBits = 15;
constexpr size_t kBlock = 65535; // the largest stored block

struct Token { uint16_t len; uint16_t dist; uint8_t lit; }; // len 0 = literal

int lenSymbol(int len) { int i = 28; while (kLenBase[i] > len) i--; return i; }
int distSymbol(int dist) { int i = 29; while (kDistBase[i] > dist) i--; return i; }

int litBits(int sym) { return sym < 144 ? 8 : sym < 256 ? 9 : sym < 280 ? 7 : 8; }

class BitWriter {
public:
    std::vector<uint8_t> out;
    void bits(uint32_t v, int n) { // least significant bit first
        acc |= (uint64_t)v << count;
        count += n;
        while (count >= 8) { out.push_back((uint8_t)acc); acc >>= 8; count -= 8; }
    }
    void huff(uint32_t code, int n) { // Huffman codes go most significant bit first
        uint32_t r = 0;
        for (int i = 0; i < n; i++) r |= ((code >> i) & 1u) << (n - 1 - i);
        bits(r, n);
    }
    void align() { if (count > 0) bits(0, 8 - count); }
    void flush() { align(); }

private:
    uint64_t acc = 0;
    int count = 0;
};

void writeLit(BitWriter& w, int sym) {
    if (sym < 144) w.huff(0x30 + sym, 8);
    else if (sym < 256) w.huff(0x190 + sym - 144, 9);
    else if (sym < 280) w.huff(sym - 256, 7);
    else w.huff(0xC0 + sym - 280, 8);
}

} // namespace

std::vector<uint8_t> deflateRaw(const uint8_t* data, size_t size, int level) {
    BitWriter w;
    if (size == 0) { // one empty final fixed block: BFINAL, BTYPE 01, end of block
        w.bits(1, 1);
        w.bits(1, 2);
        writeLit(w, 256);
        w.flush();
        return w.out;
    }
    const int maxChain = std::clamp(level, 1, 9) * 16;
    std::vector<int32_t> head((size_t)1 << kHashBits, -1), prev(kWindow, -1);
    auto hash = [&](size_t p) { return ((uint32_t)data[p] << 10 ^ (uint32_t)data[p + 1] << 5 ^ data[p + 2]) & ((1u << kHashBits) - 1); };
    auto insert = [&](size_t p) {
        if (p + 2 >= size) return;
        uint32_t h = hash(p);
        prev[p & (kWindow - 1)] = head[h];
        head[h] = (int32_t)p;
    };

    std::vector<Token> tokens;
    size_t pos = 0;
    while (pos < size) {
        const size_t blockStart = pos, blockEnd = std::min(size, pos + kBlock);
        tokens.clear();
        while (pos < blockEnd) {
            int bestLen = 0, bestDist = 0;
            if (pos + kMinMatch <= size) {
                const int limit = (int)std::min<size_t>(kMaxMatch, size - pos);
                int32_t cand = head[hash(pos)];
                for (int chain = 0; cand >= 0 && chain < maxChain; chain++) {
                    const int dist = (int)(pos - (size_t)cand);
                    if (dist > kWindow - 1 || dist <= 0) break;
                    if (data[cand + bestLen] == data[pos + bestLen]) {
                        int l = 0;
                        while (l < limit && data[cand + l] == data[pos + l]) l++;
                        if (l > bestLen) { bestLen = l; bestDist = dist; if (l == limit) break; }
                    }
                    const int32_t next = prev[(size_t)cand & (kWindow - 1)];
                    if (next >= cand) break;
                    cand = next;
                }
            }
            // A match may run past the block end; the next block simply starts later.
            if (bestLen >= kMinMatch) {
                tokens.push_back({(uint16_t)bestLen, (uint16_t)bestDist, 0});
                for (int i = 0; i < bestLen; i++) insert(pos + i);
                pos += bestLen;
            } else {
                tokens.push_back({0, 0, data[pos]});
                insert(pos);
                pos++;
            }
        }
        const bool last = pos >= size;
        // Fixed-code cost in bits against a stored block (header, alignment, LEN/NLEN, bytes).
        size_t fixedBits = 3 + 7;
        for (const Token& t : tokens) {
            if (t.len == 0) fixedBits += litBits(t.lit);
            else {
                const int ls = lenSymbol(t.len), ds = distSymbol(t.dist);
                fixedBits += litBits(257 + ls) + kLenExtra[ls] + 5 + kDistExtra[ds];
            }
        }
        const size_t raw = pos - blockStart;
        if (raw <= kBlock && fixedBits > (raw + 5) * 8 + 7) {
            w.bits(last ? 1 : 0, 1);
            w.bits(0, 2);
            w.align();
            w.bits((uint32_t)raw, 16);
            w.bits((uint32_t)(~raw & 0xFFFF), 16);
            for (size_t i = blockStart; i < pos; i++) w.bits(data[i], 8);
        } else {
            w.bits(last ? 1 : 0, 1);
            w.bits(1, 2);
            for (const Token& t : tokens) {
                if (t.len == 0) { writeLit(w, t.lit); continue; }
                const int ls = lenSymbol(t.len), ds = distSymbol(t.dist);
                writeLit(w, 257 + ls);
                if (kLenExtra[ls]) w.bits(t.len - kLenBase[ls], kLenExtra[ls]);
                w.huff((uint32_t)ds, 5);
                if (kDistExtra[ds]) w.bits(t.dist - kDistBase[ds], kDistExtra[ds]);
            }
            writeLit(w, 256);
        }
    }
    w.flush();
    return w.out;
}

} // namespace osteon
