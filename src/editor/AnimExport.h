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
    int w = 0, h = 0, columns = 0, rows = 0; // columns and rows: grid layout only (0 when packed tightly)
    std::vector<uint8_t> rgba;
    std::string json;
    std::string imageFile, jsonFile; // this page's file names (buildSpriteSheets)
};

/** How buildSpriteSheets lays frames out. The defaults give the plain grid of buildSpriteSheet. */
struct SheetOptions {
    int columns = 0, padding = 2; // grid columns (0 = about square); transparent pixels between frames
    bool trim = false;            // crop each frame to its non-transparent pixels (the JSON keeps the offset and the original size)
    bool tight = false;           // pack frames of different sizes closely (MaxRects) instead of on a grid
    bool dedupe = false;          // identical frames (after trimming) are stored once and shared by name
    bool pot = false;             // round each sheet's width and height up to a power of two
    int maxSize = 0;              // largest sheet width / height; frames that do not fit go on more sheets (0 = no limit)
    int extrude = 0;              // repeat each frame's edge pixels this far outward (0..4) against texture bleeding
    bool arrayFormat = false;     // "frames" as an array of objects with "filename" (TexturePacker JSON Array) instead of by name (JSON Hash)
};

/** One animation's frames for buildSpriteSheets: all frameW x frameH RGBA, named name_0000, name_0001 ... */
struct SheetAnimation {
    std::string name;
    const std::vector<std::vector<uint8_t>>* frames = nullptr;
    int w = 0, h = 0;
};

/**
 * Puts the frames of one or more animations on sprite sheets (pages). Page 1 is fileBase.png / fileBase.json, the next
 * ones fileBase_2.png / fileBase_2.json ...; with several pages the first JSON names the others in "meta.related_multi_packs"
 * (the PixiJS multipack convention) and holds "animations", while every page lists the frames stored on it.
 * Returns no pages when there are no frames.
 */
std::vector<SpriteSheet> buildSpriteSheets(const std::vector<SheetAnimation>& anims, const SheetOptions& options, const std::string& fileBase, float fps);

/**
 * Lays the frames (each frameW x frameH, RGBA) out left to right, top to bottom, `padding` pixels apart.
 * columns 0 picks a roughly square sheet. The JSON lists every frame and the animation in the format PixiJS, Phaser
 * and most engines read ("frames" by name, "animations", "meta.image").
 */
SpriteSheet buildSpriteSheet(const std::vector<std::vector<uint8_t>>& frames, int frameW, int frameH, int columns, int padding,
                             const std::string& name, const std::string& imageFile, float fps);

} // namespace osteon
