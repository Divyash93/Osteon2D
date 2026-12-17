// Lottie (Bodymovin JSON) export: every image the skeleton draws becomes an image layer whose transform is baked per frame.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace osteon {

/** What File > Export > Lottie writes. */
struct LottieOptions {
    int anim = -1;               // animation index, -1 = setup pose
    bool currentPose = false;    // one frame at poseTime
    float poseTime = 0;
    float scale = 1;             // when sizeMode == 0
    int sizeMode = 0, sizePx = 512; // 1 = fit a pixel width, 2 = fit a pixel height
    int pad = 2;
    int warmup = 1;              // physics steps before the first frame
    int frameFrom = 0, frameTo = -1; // inclusive; -1 = to the end
    bool tightCrop = true;
};

/** One image drawn in one frame. */
struct LottiePiece {
    std::string key;          // the same thing drawn in other frames has the same key (slot, image, mesh part)
    int slot = 0;
    int image = 0;            // index into the image list
    float m[6] = {1, 0, 0, 1, 0, 0}; // image pixels (y down) to composition pixels: x' = m0 x + m2 y + m4, y' = m1 x + m3 y + m5
    float alpha = 1;
    int blend = 0;            // BlendMode: 0 normal, 1 additive, 2 multiply, 3 screen
    std::vector<float> mask;  // x,y polygon in image pixels; empty = the whole image
};

struct LottieFrame {
    std::vector<int> drawOrder;       // slot indices, back to front
    std::vector<LottiePiece> pieces;
};

struct LottieImage {
    std::string name;
    int w = 0, h = 0;
    std::vector<uint8_t> png;
};

/** Splits an image-to-composition matrix into Lottie's rotation, scale and skew (degrees, factors, degrees; skew axis 0). */
void decomposeLottie(const float m[6], float& rotation, float& scaleX, float& scaleY, float& skew);

/** The matrix Lottie players build from those values (the inverse of decomposeLottie). */
void composeLottie(float rotation, float scaleX, float scaleY, float skew, float x, float y, float m[6]);

/**
 * The Lottie JSON. frames[i] is drawn at frame i; the composition is frameCount - 1 frames long so a looping animation
 * ends where it starts. Draw order changes start new layers; pieces that come and go are hidden with opacity.
 */
std::string buildLottie(const std::vector<LottieFrame>& frames, const std::vector<LottieImage>& images, int w, int h, float fps, const std::string& name);

} // namespace osteon
