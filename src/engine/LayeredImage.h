// Layered images from painting programs, read into the same layer list as a PSD (Psd.h) so they import, rig and live
// reload the same way:
//   .psd .psb       Photoshop (and anything that saves PSD: Krita, GIMP, Affinity, Clip Studio...)
//   .ase .aseprite  Aseprite: the layers of the first frame
//   .kra            Krita: 8-bit RGBA paint layers (other layer kinds are skipped; export as PSD to keep them)
//   .ora            OpenRaster (Krita, GIMP, MyPaint)
#pragma once
#include "Psd.h"

namespace osteon {

/** True when the file name has one of the extensions above. */
bool isLayeredImageFile(const std::string& path);
/** The file dialog filter text for these formats, e.g. "*.psd;*.psb;*.ase;...". */
const char* layeredImagePattern();

bool readLayeredImage(const std::string& path, PsdDocument& out, std::string& err);

bool readAsepriteMemory(const std::vector<uint8_t>& data, PsdDocument& out, std::string& err);
bool readKritaMemory(const std::vector<uint8_t>& data, PsdDocument& out, std::string& err);
bool readOpenRasterMemory(const std::vector<uint8_t>& data, PsdDocument& out, std::string& err);

} // namespace osteon
