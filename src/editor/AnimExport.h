// Animated PNG and sprite sheets, built from rendered frames.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace osteon {

/** CRC-32 as PNG chunks use it. */
uint32_t pngCrc(const uint8_t* data, size_t size);

/**
 * Joins PNG files, one per frame and all the same size and pixel format, into one animated PNG that loops forever.
 * Each frame shows for delayNum / delayDen seconds and replaces the whole picture (transparent pixels stay transparent).
 */
bool buildApng(const std::vector<std::vector<uint8_t>>& framePngs, uint16_t delayNum, uint16_t delayDen, std::vector<uint8_t>& out, std::string& error);

/** The APNG delay for a frame rate: exact for whole frame rates (1/30 s), else in milliseconds. */
void apngDelay(float fps, uint16_t& num, uint16_t& den);

struct SpriteSheet {
    int w = 0, h = 0, columns = 0, rows = 0;
    std::vector<uint8_t> rgba;
    std::string json;
};

/**
 * Lays the frames (each frameW x frameH, RGBA) out left to right, top to bottom, `padding` pixels apart.
 * columns 0 picks a roughly square sheet. The JSON lists every frame and the animation in the format PixiJS, Phaser
 * and most engines read ("frames" by name, "animations", "meta.image").
 */
SpriteSheet buildSpriteSheet(const std::vector<std::vector<uint8_t>>& frames, int frameW, int frameH, int columns, int padding,
                             const std::string& name, const std::string& imageFile, float fps);

} // namespace osteon
