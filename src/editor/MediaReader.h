// Reading video frames and audio samples with Windows Media Foundation (MP4, MOV, AVI, WMV; WAV, MP3, AAC, WMA...).
// Used by the reference layer (a video behind the character) and the audio track of the timeline.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace osteon {

class VideoReader {
public:
    VideoReader();
    ~VideoReader();
    bool open(const std::string& path, std::string& error);
    void close();
    bool isOpen() const;
    int width() const { return w_; }
    int height() const { return h_; }
    double duration() const { return duration_; } // seconds
    double frameRate() const { return fps_; }
    /** The frame shown at `seconds` (clamped to the video) as straight RGBA, opaque. Decodes only when the frame changes;
     *  `changed` says whether rgba was rewritten. False when the video cannot be read there. */
    bool frameAt(double seconds, std::vector<uint8_t>& rgba, bool& changed);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    int w_ = 0, h_ = 0;
    double duration_ = 0, fps_ = 30;
    long long shownFrame_ = -1;
};

struct AudioSummary {
    double duration = 0;          // seconds
    int peaksPerSecond = 200;
    std::vector<float> peaks;     // the loudest sample (0..1) in each slice, mono
};

/** Decodes an audio file (or a video's sound) into a waveform summary. False with an error when it cannot be read. */
bool readAudioSummary(const std::string& path, AudioSummary& out, std::string& error, int peaksPerSecond = 200);

} // namespace osteon
