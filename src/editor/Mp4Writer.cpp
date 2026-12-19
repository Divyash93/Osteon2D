#include "Mp4Writer.h"
#include "Progress.h"
#include "Util.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace osteon {

namespace {

constexpr int kAudioRate = 48000; // AAC in MP4: 44.1 or 48 kHz, 16-bit, mono or stereo

struct MfStartup {
    bool ok = false;
    MfStartup() { ok = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE)); }
    ~MfStartup() { if (ok) MFShutdown(); }
};
bool mediaFoundation() {
    static MfStartup s;
    return s.ok;
}

// COM for this call; left alone when the thread already uses another model.
struct ComScope {
    HRESULT hr;
    ComScope() : hr(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
    ~ComScope() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

IMFMediaType* videoType(const GUID& subtype, int w, int h, int fps) {
    IMFMediaType* t = nullptr;
    if (FAILED(MFCreateMediaType(&t)) || !t) return nullptr;
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    t->SetGUID(MF_MT_SUBTYPE, subtype);
    t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    MFSetAttributeSize(t, MF_MT_FRAME_SIZE, (UINT32)w, (UINT32)h);
    MFSetAttributeRatio(t, MF_MT_FRAME_RATE, (UINT32)fps, 1);
    MFSetAttributeRatio(t, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    return t;
}

IMFMediaType* audioType(const GUID& subtype, UINT32 bytesPerSecond) {
    IMFMediaType* t = nullptr;
    if (FAILED(MFCreateMediaType(&t)) || !t) return nullptr;
    t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    t->SetGUID(MF_MT_SUBTYPE, subtype);
    t->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
    t->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kAudioRate);
    t->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    t->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSecond);
    if (subtype == MFAudioFormat_PCM) t->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
    return t;
}

// One sample holding `bytes` filled by `fill`, at [time, time + duration) in 100 ns units.
bool writeSample(IMFSinkWriter* sw, DWORD stream, DWORD bytes, LONGLONG time, LONGLONG duration, const std::function<void(BYTE*)>& fill) {
    IMFMediaBuffer* buf = nullptr;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buf)) || !buf) return false;
    BYTE* p = nullptr;
    bool ok = SUCCEEDED(buf->Lock(&p, nullptr, nullptr)) && p;
    if (ok) {
        fill(p);
        buf->Unlock();
        ok = SUCCEEDED(buf->SetCurrentLength(bytes));
    }
    IMFSample* s = nullptr;
    ok = ok && SUCCEEDED(MFCreateSample(&s)) && s && SUCCEEDED(s->AddBuffer(buf)) && SUCCEEDED(s->SetSampleTime(time)) &&
         SUCCEEDED(s->SetSampleDuration(duration)) && SUCCEEDED(sw->WriteSample(stream, s));
    release(s);
    release(buf);
    return ok;
}

} // namespace

bool mp4EncoderAvailable() {
    static int cached = -1;
    if (cached < 0) {
        cached = 0;
        ComScope com;
        if (mediaFoundation()) {
            MFT_REGISTER_TYPE_INFO out = {MFMediaType_Video, MFVideoFormat_H264};
            IMFActivate** acts = nullptr;
            UINT32 count = 0;
            if (SUCCEEDED(MFTEnumEx(MFT_CATEGORY_VIDEO_ENCODER, MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_SORTANDFILTER, nullptr, &out, &acts, &count)) && acts) {
                cached = count > 0 ? 1 : 0;
                for (UINT32 i = 0; i < count; i++) if (acts[i]) acts[i]->Release();
                CoTaskMemFree(acts);
            }
        }
    }
    return cached == 1;
}

int mp4Bitrate(int w, int h, int fps, int compression) {
    const double bitsPerPixel = 0.3 * std::pow(0.75, std::clamp(compression, 1, 9) - 1); // 0.3 .. 0.03; 6 (default) = 0.07
    const double b = bitsPerPixel * std::max(1, w) * std::max(1, h) * std::clamp(fps, 1, 240);
    return (int)std::clamp(b, 300000.0, 60000000.0);
}

bool decodeAudioStereo(const std::string& path, int rate, std::vector<int16_t>& out, std::string& error) {
    out.clear();
    rate = rate > 0 ? rate : kAudioRate;
    ComScope com;
    if (!mediaFoundation()) { error = "Media Foundation is not available on this computer"; return false; }
    IMFSourceReader* r = nullptr;
    if (FAILED(MFCreateSourceReaderFromURL(widen(path).c_str(), nullptr, &r)) || !r) { error = "Cannot open " + path + " (unsupported or damaged file)"; return false; }
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    IMFMediaType* type = nullptr;
    HRESULT hr = MFCreateMediaType(&type);
    if (SUCCEEDED(hr) && type) {
        type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        hr = r->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, type);
    }
    release(type);
    if (FAILED(hr)) { r->Release(); error = "The file has no sound Osteon can decode"; return false; }
    IMFMediaType* cur = nullptr;
    UINT32 srcRate = 44100, channels = 2;
    if (SUCCEEDED(r->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur)) && cur) {
        srcRate = std::max<UINT32>(1, MFGetAttributeUINT32(cur, MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100));
        channels = std::max<UINT32>(1, MFGetAttributeUINT32(cur, MF_MT_AUDIO_NUM_CHANNELS, 2));
    }
    release(cur);
    std::vector<float> src; // interleaved, the file's own rate and channels
    const size_t limit = (size_t)srcRate * channels * 3600; // an hour
    for (;;) {
        DWORD flags = 0;
        IMFSample* sample = nullptr;
        if (FAILED(r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &sample))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { release(sample); break; }
        if (!sample) continue;
        IMFMediaBuffer* buf = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
            BYTE* p = nullptr;
            DWORD len = 0;
            if (SUCCEEDED(buf->Lock(&p, nullptr, &len)) && p) {
                const float* f = (const float*)p;
                src.insert(src.end(), f, f + len / sizeof(float));
                buf->Unlock();
            }
            release(buf);
        }
        release(sample);
        if (src.size() > limit) break;
    }
    r->Release();
    const size_t srcFrames = src.size() / channels;
    if (srcFrames == 0) { error = "The file has no sound"; return false; }
    // Linear resampling to `rate`; mono is copied to both sides, channels after the first two are dropped.
    const size_t frames = (size_t)((double)srcFrames * rate / srcRate);
    out.resize(frames * 2);
    const double step = (double)srcRate / rate;
    for (size_t j = 0; j < frames; j++) {
        const double pos = j * step;
        const size_t i0 = std::min(srcFrames - 1, (size_t)pos), i1 = std::min(srcFrames - 1, i0 + 1);
        const float t = (float)(pos - (double)i0);
        for (UINT32 c = 0; c < 2; c++) {
            const UINT32 sc = std::min(c, channels - 1);
            const float v = src[i0 * channels + sc] * (1 - t) + src[i1 * channels + sc] * t;
            out[j * 2 + c] = (int16_t)std::lround(std::clamp(v, -1.0f, 1.0f) * 32767);
        }
    }
    return true;
}

bool writeMp4(const std::string& path, int w, int h, int fps, const std::vector<std::vector<uint8_t>>& frames, const Mp4Options& o,
              std::string& error, std::string* note) {
    error.clear();
    if (note) note->clear();
    if (frames.empty() || w <= 0 || h <= 0 || fps <= 0) { error = "Nothing to write"; return false; }
    for (const auto& f : frames)
        if (f.size() != (size_t)w * h * 4) { error = "A frame has the wrong size"; return false; }
    const int W = w + (w & 1), H = h + (h & 1); // H.264 needs even sizes
    ComScope com;
    if (!mediaFoundation()) { error = "Media Foundation is not available on this computer"; return false; }
    std::vector<int16_t> pcm;
    bool withAudio = !o.audioPath.empty();
    if (withAudio) {
        std::string why;
        if (!decodeAudioStereo(o.audioPath, kAudioRate, pcm, why)) {
            withAudio = false;
            if (note) *note = "the sound was left out: " + why;
        }
    }
    const std::wstring wpath = widen(path);
    IMFSinkWriter* sw = nullptr;
    DWORD video = 0, audio = 0;
    auto open = [&](bool sound, std::string& why) {
        release(sw);
        IMFAttributes* attrs = nullptr;
        if (FAILED(MFCreateAttributes(&attrs, 2)) || !attrs) { why = "Media Foundation is not available on this computer"; return false; }
        attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
        attrs->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
        HRESULT hr = MFCreateSinkWriterFromURL(wpath.c_str(), nullptr, attrs, &sw);
        release(attrs);
        if (FAILED(hr) || !sw) { why = "Cannot write " + path + " (is it open in another program?)"; return false; }
        IMFMediaType* t = videoType(MFVideoFormat_H264, W, H, fps);
        hr = E_FAIL;
        if (t) {
            t->SetUINT32(MF_MT_AVG_BITRATE, (UINT32)std::max(1, o.bitrate));
            t->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Main);
            hr = sw->AddStream(t, &video);
        }
        release(t);
        if (FAILED(hr)) { why = "This computer has no H.264 video encoder (on Windows N, install the Media Feature Pack)"; return false; }
        t = videoType(MFVideoFormat_RGB32, W, H, fps);
        hr = E_FAIL;
        if (t) {
            t->SetUINT32(MF_MT_DEFAULT_STRIDE, (UINT32)(W * 4)); // top-down rows
            hr = sw->SetInputMediaType(video, t, nullptr);
        }
        release(t);
        if (FAILED(hr)) { why = "The H.264 encoder does not take a " + std::to_string(W) + " x " + std::to_string(H) + " video (too big?)"; return false; }
        if (sound) {
            t = audioType(MFAudioFormat_AAC, 24000); // 192 kbit/s
            hr = t ? sw->AddStream(t, &audio) : E_FAIL;
            release(t);
            if (SUCCEEDED(hr)) {
                t = audioType(MFAudioFormat_PCM, kAudioRate * 4);
                hr = t ? sw->SetInputMediaType(audio, t, nullptr) : E_FAIL;
                release(t);
            }
            if (FAILED(hr)) { why = "this computer has no AAC sound encoder"; return false; }
        }
        if (FAILED(sw->BeginWriting())) { why = "The MP4 writer could not start"; return false; }
        return true;
    };
    std::string why;
    if (!open(withAudio, why)) {
        bool ok = false;
        if (withAudio) {
            const std::string soundWhy = why;
            withAudio = false;
            ok = open(false, why);
            if (ok && note) *note = "the sound was left out: " + soundWhy;
        }
        if (!ok) {
            release(sw);
            DeleteFileW(wpath.c_str());
            error = why;
            return false;
        }
    }

    const long long audioTotal = (long long)frames.size() * kAudioRate / fps; // the sound is cut or padded to the video's length
    const long long shift = std::llround(o.audioStart * kAudioRate);
    const long long pcmFrames = (long long)pcm.size() / 2;
    const float volume = std::max(0.0f, o.volume);
    long long audioPos = 0;
    auto writeAudioUntil = [&](long long until) {
        while (audioPos < until) {
            const long long n = std::min<long long>(4096, until - audioPos);
            const long long from = audioPos;
            bool ok = writeSample(sw, audio, (DWORD)(n * 4), from * 10000000 / kAudioRate, (from + n) * 10000000 / kAudioRate - from * 10000000 / kAudioRate,
                                  [&](BYTE* p) {
                                      int16_t* s = (int16_t*)p;
                                      for (long long j = 0; j < n; j++) {
                                          const long long m = from + j + shift;
                                          for (int c = 0; c < 2; c++) {
                                              const long v = m >= 0 && m < pcmFrames ? std::lround(pcm[(size_t)(m * 2 + c)] * volume) : 0;
                                              s[j * 2 + c] = (int16_t)std::clamp(v, -32768L, 32767L);
                                          }
                                      }
                                  });
            if (!ok) return false;
            audioPos += n;
        }
        return true;
    };
    bool ok = true;
    for (size_t i = 0; ok && i < frames.size(); i++) {
        const LONGLONG t0 = (LONGLONG)i * 10000000 / fps, t1 = (LONGLONG)(i + 1) * 10000000 / fps;
        const uint8_t* src = frames[i].data();
        ok = writeSample(sw, video, (DWORD)W * H * 4, t0, t1 - t0, [&](BYTE* p) {
            for (int y = 0; y < H; y++) {
                const uint8_t* row = src + (size_t)std::min(y, h - 1) * w * 4;
                BYTE* o4 = p + (size_t)y * W * 4;
                for (int x = 0; x < W; x++) {
                    const uint8_t* q = row + (size_t)std::min(x, w - 1) * 4;
                    o4[x * 4] = q[2];
                    o4[x * 4 + 1] = q[1];
                    o4[x * 4 + 2] = q[0];
                    o4[x * 4 + 3] = 255;
                }
            }
        });
        if (ok && withAudio) ok = writeAudioUntil(std::min(audioTotal, (long long)(i + 1) * kAudioRate / fps));
        reportProgress(i + 1, frames.size());
    }
    if (ok && withAudio) ok = writeAudioUntil(audioTotal);
    ok = ok && SUCCEEDED(sw->Finalize());
    release(sw);
    if (!ok) {
        DeleteFileW(wpath.c_str());
        error = "Writing " + path + " failed (disk full, or the encoder stopped)";
        return false;
    }
    return true;
}

} // namespace osteon
