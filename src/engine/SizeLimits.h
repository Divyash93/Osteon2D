// Size limits for everything Osteon reads. A file over a limit is refused with a clear message instead of running the
// computer out of memory or making a texture the graphics card cannot hold.
#pragma once
#include <cstdint>

namespace osteon::limits {

constexpr int kMaxImageSide = 16384;                 // the largest texture Direct3D 11 guarantees (and most GPUs)
constexpr int64_t kMaxImagePixels = int64_t(1) << 28; // one image or PSD layer: 268 million pixels, 1 GB as RGBA
constexpr int kMaxPsdSide = 300000;                  // the PSB format's own limit
constexpr int kMaxPsdLayers = 8000;                  // Photoshop's own layer limit
constexpr int64_t kMaxPsdTotalPixels = int64_t(1) << 29; // all layers of one PSD together: 2 GB as RGBA
constexpr int64_t kMaxProjectBytes = int64_t(1) << 30;   // a project or skeleton file: 1 GB

} // namespace osteon::limits
