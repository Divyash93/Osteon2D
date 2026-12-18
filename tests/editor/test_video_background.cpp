// Video export with a background: where a background picture goes in the frame, and MP4 (H.264 + AAC) through Media Foundation.
#include "../Test.h"
#include "ExportBackground.h"
#include "MediaReader.h"
#include "Mp4Writer.h"
#include "Util.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

using namespace osteon;
namespace fs = std::filesystem;

static bool sameRect(const PixelRect& r, float x, float y, float w, float h) {
    return std::fabs(r.x - x) < 1e-3f && std::fabs(r.y - y) < 1e-3f && std::fabs(r.w - w) < 1e-3f && std::fabs(r.h - h) < 1e-3f;
}

TEST(background_picture_fit_fill_stretch_centre) {
    // A wide 200 x 100 picture in a square 100 x 100 frame.
    CHECK(sameRect(placeBackground(200, 100, 100, 100, BackgroundFit::Fit), 0, 25, 100, 50));      // bars above and below
    CHECK(sameRect(placeBackground(200, 100, 100, 100, BackgroundFit::Fill), -50, 0, 200, 100));   // sides cut off
    CHECK(sameRect(placeBackground(200, 100, 100, 100, BackgroundFit::Stretch), 0, 0, 100, 100));
    CHECK(sameRect(placeBackground(200, 100, 100, 100, BackgroundFit::Centre), -50, 0, 200, 100)); // actual size
    // A small tall picture in a wide frame.
    CHECK(sameRect(placeBackground(20, 40, 300, 100, BackgroundFit::Fit), 125, 0, 50, 100));
    CHECK(sameRect(placeBackground(20, 40, 300, 100, BackgroundFit::Fill), 0, -250, 300, 600));
    CHECK(sameRect(placeBackground(20, 40, 300, 100, BackgroundFit::Centre), 140, 30, 20, 40));
    // Same shape: Fit and Fill agree.
    CHECK(sameRect(placeBackground(64, 32, 128, 64, BackgroundFit::Fit), 0, 0, 128, 64));
    CHECK(sameRect(placeBackground(64, 32, 128, 64, BackgroundFit::Fill), 0, 0, 128, 64));
    // Nothing to place.
    CHECK(placeBackground(0, 10, 100, 100, BackgroundFit::Fit).w == 0);
    CHECK(placeBackground(10, 10, 100, 0, BackgroundFit::Stretch).w == 0);
}

TEST(mp4_bitrate_follows_the_compression) {
    const int best = mp4Bitrate(1280, 720, 30, 1), normal = mp4Bitrate(1280, 720, 30, 6), small = mp4Bitrate(1280, 720, 30, 9);
    CHECK(best > normal && normal > small);
    CHECK(normal > 1000000 && normal < 10000000);
    CHECK(mp4Bitrate(8, 8, 1, 9) >= 300000);           // never starved
    CHECK(mp4Bitrate(8000, 8000, 240, 1) <= 60000000);  // nor absurd
}

// One second of 16-bit mono 8 kHz: half a second of silence, then a loud 440 Hz tone.
static std::string makeWav(const fs::path& path) {
    const int rate = 8000, n = rate;
    std::vector<int16_t> pcm(n);
    for (int i = n / 2; i < n; i++) pcm[i] = (int16_t)(20000 * std::sin(2 * 3.14159265 * 440 * i / rate));
    std::string b = "RIFF";
    auto u32 = [&](uint32_t v) { b.append((const char*)&v, 4); };
    auto u16 = [&](uint16_t v) { b.append((const char*)&v, 2); };
    u32(36 + n * 2); b += "WAVEfmt "; u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    b += "data"; u32(n * 2); b.append((const char*)pcm.data(), n * 2);
    writeTextFile(path.string(), b);
    return normalizePath(path.string());
}

static std::vector<uint8_t> solidFrame(int w, int h, const uint8_t top[3], const uint8_t bottom[3]) {
    std::vector<uint8_t> f((size_t)w * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t* c = y < h / 2 ? top : bottom;
            uint8_t* p = &f[((size_t)y * w + x) * 4];
            p[0] = c[0]; p[1] = c[1]; p[2] = c[2]; p[3] = 255;
        }
    return f;
}

static bool colourNear(const std::vector<uint8_t>& rgba, int w, int x, int y, int r, int g, int b) {
    const uint8_t* p = &rgba[((size_t)y * w + x) * 4];
    return std::abs(p[0] - r) <= 24 && std::abs(p[1] - g) <= 24 && std::abs(p[2] - b) <= 24;
}

TEST(mp4_round_trip_with_sound) {
    if (!mp4EncoderAvailable()) { std::printf("  (skipped: no H.264 encoder on this computer)\n"); return; }
    const fs::path dir = fs::temp_directory_path() / "osteon_mp4_test";
    fs::create_directories(dir);
    const std::string wav = makeWav(dir / "tone.wav");
    // 30 frames at 15 fps = 2 s, an odd 127 x 95 (stored as 128 x 96). Red over blue for the first second, then all green.
    const int w = 127, h = 95, fps = 15;
    const uint8_t red[3] = {255, 0, 0}, blue[3] = {0, 0, 255}, green[3] = {0, 255, 0};
    std::vector<std::vector<uint8_t>> frames;
    for (int i = 0; i < 30; i++) frames.push_back(i < 15 ? solidFrame(w, h, red, blue) : solidFrame(w, h, green, green));
    Mp4Options o;
    o.bitrate = mp4Bitrate(w, h, fps, 3);
    o.audioPath = wav;
    o.audioStart = -0.25; // the sound starts a quarter second in: the tone from 0.75 s to 1.25 s, silence after
    o.volume = 0.5f;
    const std::string mp4 = normalizePath((dir / "clip.mp4").string());
    std::string err, note;
    CHECK(writeMp4(mp4, w, h, fps, frames, o, err, &note));
    CHECK(err.empty() && note.empty());

    VideoReader v;
    if (!v.open(mp4, err)) { test::fail(__FILE__, __LINE__, "cannot open the MP4: " + err); fs::remove_all(dir); return; }
    CHECK(v.width() == 128 && v.height() == 96);
    CHECK_NEAR(v.frameRate(), 15, 0.01);
    CHECK_NEAR(v.duration(), 2.0, 0.1);
    CHECK_NEAR(v.duration() * v.frameRate(), 30, 1.5);
    std::vector<uint8_t> rgba;
    bool changed = false;
    CHECK(v.frameAt(0.3, rgba, changed) && rgba.size() == 128 * 96 * 4);
    if (rgba.size() == 128 * 96 * 4) {
        CHECK(colourNear(rgba, 128, 64, 20, 255, 0, 0));   // top: red (not upside down)
        CHECK(colourNear(rgba, 128, 64, 75, 0, 0, 255));   // bottom: blue
    }
    CHECK(v.frameAt(1.5, rgba, changed) && rgba.size() == 128 * 96 * 4);
    if (rgba.size() == 128 * 96 * 4) {
        CHECK(colourNear(rgba, 128, 64, 20, 0, 255, 0));
        CHECK(colourNear(rgba, 128, 127, 95, 0, 255, 0)); // the added corner copies the edge
    }
    v.close();

    AudioSummary s;
    CHECK(readAudioSummary(mp4, s, err, 100));
    CHECK_NEAR(s.duration, 2.0, 0.1);
    if (s.peaks.size() >= 190) {
        CHECK(s.peaks[10] < 0.02f && s.peaks[60] < 0.02f);    // padding, then the file's own silence
        CHECK(s.peaks[90] > 0.2f && s.peaks[115] > 0.2f);     // the tone, at half volume (about 0.3)
        CHECK(s.peaks[100] < 0.45f);
        CHECK(s.peaks[150] < 0.02f && s.peaks[185] < 0.02f);  // after the sound ends: silence to the end
    } else {
        CHECK(s.peaks.size() >= 190);
    }
    fs::remove_all(dir);
}

TEST(mp4_without_a_readable_sound_still_writes_the_video) {
    if (!mp4EncoderAvailable()) return;
    const fs::path dir = fs::temp_directory_path() / "osteon_mp4_test2";
    fs::create_directories(dir);
    const uint8_t grey[3] = {128, 128, 128};
    std::vector<std::vector<uint8_t>> frames(5, solidFrame(64, 48, grey, grey));
    Mp4Options o;
    o.audioPath = normalizePath((dir / "missing.wav").string());
    const std::string mp4 = normalizePath((dir / "quiet.mp4").string());
    std::string err, note;
    CHECK(writeMp4(mp4, 64, 48, 10, frames, o, err, &note));
    CHECK(!note.empty());
    CHECK(fs::exists(mp4) && fs::file_size(mp4) > 0);
    AudioSummary s;
    CHECK(!readAudioSummary(mp4, s, err)); // no sound track
    // Bad input: nothing written.
    CHECK(!writeMp4(normalizePath((dir / "bad.mp4").string()), 64, 48, 10, {}, Mp4Options(), err));
    CHECK(!err.empty());
    fs::remove_all(dir);
}
