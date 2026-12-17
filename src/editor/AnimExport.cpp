#include "AnimExport.h"
#include "Update.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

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

SpriteSheet buildSpriteSheet(const std::vector<std::vector<uint8_t>>& frames, int frameW, int frameH, int columns, int padding,
                             const std::string& name, const std::string& imageFile, float fps) {
    SpriteSheet s;
    const int n = (int)frames.size();
    if (n == 0 || frameW <= 0 || frameH <= 0) return s;
    padding = std::max(0, padding);
    if (columns <= 0) columns = (int)std::lround(std::sqrt((double)n * (frameH + padding) / (frameW + padding)));
    s.columns = std::clamp(columns, 1, n);
    s.rows = (n + s.columns - 1) / s.columns;
    s.w = s.columns * frameW + (s.columns - 1) * padding;
    s.h = s.rows * frameH + (s.rows - 1) * padding;
    s.rgba.assign((size_t)s.w * s.h * 4, 0);

    nlohmann::ordered_json framesJson = nlohmann::ordered_json::object(), names = nlohmann::ordered_json::array();
    const int duration = (int)std::lround(1000.0 / std::max(0.01f, fps));
    for (int i = 0; i < n; i++) {
        const int x = i % s.columns * (frameW + padding), y = i / s.columns * (frameH + padding);
        for (int row = 0; row < frameH; row++)
            memcpy(&s.rgba[((size_t)(y + row) * s.w + x) * 4], &frames[i][(size_t)row * frameW * 4], (size_t)frameW * 4);
        char id[32];
        std::snprintf(id, sizeof id, "_%04d", i);
        std::string frameName = name + id;
        framesJson[frameName] = {{"frame", {{"x", x}, {"y", y}, {"w", frameW}, {"h", frameH}}},
                                 {"rotated", false},
                                 {"trimmed", false},
                                 {"spriteSourceSize", {{"x", 0}, {"y", 0}, {"w", frameW}, {"h", frameH}}},
                                 {"sourceSize", {{"w", frameW}, {"h", frameH}}},
                                 {"duration", duration}};
        names.push_back(frameName);
    }
    nlohmann::ordered_json doc;
    doc["frames"] = framesJson;
    doc["animations"] = {{name, names}};
    doc["meta"] = {{"app", "https://divyash93.github.io/Osteon2D/"},
                   {"version", kOsteonVersion},
                   {"image", imageFile},
                   {"format", "RGBA8888"},
                   {"size", {{"w", s.w}, {"h", s.h}}},
                   {"scale", "1"},
                   {"frameRate", fps}};
    s.json = doc.dump(2) + "\n";
    return s;
}

} // namespace osteon
