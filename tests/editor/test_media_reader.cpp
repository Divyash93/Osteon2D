// The Media Foundation reader: the audio track's waveform and reference videos.
#include "../Test.h"
#include "MediaReader.h"
#include "Mp4Writer.h"
#include "Util.h"
#include "VideoWriter.h"
#include <cmath>
#include <cstring>
#include <filesystem>

using namespace osteon;
namespace fs = std::filesystem;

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

TEST(audio_summary_of_a_wav_shows_where_the_sound_is) {
    const fs::path dir = fs::temp_directory_path() / "osteon_media_test";
    fs::create_directories(dir);
    const std::string wav = makeWav(dir / "tone.wav");
    AudioSummary s;
    std::string err;
    CHECK(readAudioSummary(wav, s, err, 100));
    CHECK_NEAR(s.duration, 1.0, 0.02);
    CHECK(s.peaks.size() >= 95 && s.peaks.size() <= 105);
    if (s.peaks.size() >= 95) {
        CHECK(s.peaks[10] < 0.01f && s.peaks[40] < 0.01f);   // silence
        CHECK(s.peaks[60] > 0.5f && s.peaks[90] > 0.5f);     // the tone (20000 / 32768 = 0.61)
    }
    CHECK(!readAudioSummary(normalizePath((dir / "missing.wav").string()), s, err));
    fs::remove_all(dir);
}

TEST(video_reader_gives_the_frame_at_a_time) {
    const fs::path dir = fs::temp_directory_path() / "osteon_media_test";
    fs::create_directories(dir);
    // Ten 32x16 frames, frame i filled with grey level i * 25.
    std::vector<std::vector<uint8_t>> frames;
    for (int i = 0; i < 10; i++) {
        std::vector<uint8_t> f(32 * 16 * 4);
        for (size_t p = 0; p < f.size(); p += 4) { f[p] = f[p + 1] = f[p + 2] = (uint8_t)(i * 25); f[p + 3] = 255; }
        frames.push_back(f);
    }
    const std::string avi = normalizePath((dir / "grey.avi").string());
    CHECK(writeAvi(avi, 32, 16, 10, frames, {}));
    VideoReader v;
    std::string err;
    if (!v.open(avi, err)) { test::fail(__FILE__, __LINE__, "cannot open the test video: " + err); fs::remove_all(dir); return; }
    CHECK(v.width() == 32 && v.height() == 16);
    CHECK_NEAR(v.frameRate(), 10, 0.01);
    CHECK_NEAR(v.duration(), 1.0, 0.05);
    std::vector<uint8_t> rgba;
    bool changed = false;
    for (int want : {3, 7, 1, 9, 0}) { // forward, back (a seek), ...
        CHECK(v.frameAt(want / 10.0 + 0.01, rgba, changed));
        CHECK(rgba.size() == 32 * 16 * 4);
        if (rgba.size() == 32 * 16 * 4) CHECK(std::abs(rgba[(8 * 32 + 16) * 4] - want * 25) <= 3);
    }
    CHECK(v.frameAt(0.02, rgba, changed) && !changed); // the same frame again: nothing decoded
    v.close();
    fs::remove_all(dir);
}

// H.264 works in blocks of 16: a size that is not a multiple of it comes padded, and must not be read slanted.
TEST(video_reader_reads_mp4_of_any_size_straight) {
    if (!mp4EncoderAvailable()) return;
    const fs::path dir = fs::temp_directory_path() / "osteon_media_size_test";
    fs::create_directories(dir);
    for (auto [w, h] : {std::pair{146, 90}, std::pair{160, 96}, std::pair{202, 134}}) {
        // Dark left half, bright right half; the top quarter is mid grey.
        std::vector<uint8_t> f((size_t)w * h * 4, 255);
        auto level = [&](int x, int y) { return y < h / 4 ? 128 : x < w / 2 ? 30 : 220; };
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) for (int c = 0; c < 3; c++) f[((size_t)y * w + x) * 4 + c] = (uint8_t)level(x, y);
        const std::string mp4 = normalizePath((dir / (std::to_string(w) + ".mp4")).string());
        std::string err;
        CHECK(writeMp4(mp4, w, h, 10, std::vector<std::vector<uint8_t>>(6, f), {}, err));
        VideoReader v;
        CHECK(v.open(mp4, err));
        CHECK(v.width() == w && v.height() == h);
        std::vector<uint8_t> px;
        bool changed = false;
        for (double at : {0.05, 0.35, 0.05}) { // the first frame, a later one, and back
            CHECK(v.frameAt(at, px, changed) && px.size() == (size_t)w * h * 4);
            if (px.size() != (size_t)w * h * 4) break;
            int wrong = 0;
            for (int y : {4, h / 2, h - 4})
                for (int x : {4, w / 2 - 10, w / 2 + 10, w - 4}) wrong += std::abs(px[((size_t)y * w + x) * 4] - level(x, y)) > 14;
            CHECK(wrong == 0);
        }
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}
