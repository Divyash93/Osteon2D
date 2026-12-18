// MP4 video (H.264, with an optional AAC sound track) written with the Windows Media Foundation sink writer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace osteon {

struct Mp4Options {
    int bitrate = 4000000;   // video bits per second
    std::string audioPath;   // a sound file to put in (WAV, MP3, M4A, a video's sound...); empty = no sound
    double audioStart = 0;   // the second of the sound heard at the start of the video (negative: silence first)
    float volume = 1;
};

/** Whether Windows has the Media Foundation H.264 encoder (Windows N editions lack it until the Media Feature Pack is installed). */
bool mp4EncoderAvailable();

/** A video bitrate (bits per second) for the dialog's compression 1 (largest, best) .. 9 (smallest). */
int mp4Bitrate(int w, int h, int fps, int compression);

/**
 * Writes RGBA frames (alpha ignored: composite them first) as an H.264 MP4. H.264 needs even sizes: an odd width or height gets one
 * more column or row, copied from the edge. The sound, when given, is cut or padded with silence to the video's length.
 * False with `error` when the file cannot be written. `note` (optional) says why the sound was left out of a video that was written.
 */
bool writeMp4(const std::string& path, int w, int h, int fps, const std::vector<std::vector<uint8_t>>& frames, const Mp4Options& o,
              std::string& error, std::string* note = nullptr);

/** Decodes a sound file (or a video's sound) to interleaved 16-bit stereo at `rate` Hz. */
bool decodeAudioStereo(const std::string& path, int rate, std::vector<int16_t>& out, std::string& error);

} // namespace osteon
