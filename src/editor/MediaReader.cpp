#include "MediaReader.h"
#include "Util.h"
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace osteon {

namespace {

struct MfStartup {
    bool ok = false;
    MfStartup() { ok = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE)); }
    ~MfStartup() { if (ok) MFShutdown(); }
};
bool mediaFoundation() {
    static MfStartup s;
    return s.ok;
}

template <class T> void release(T*& p) { if (p) { p->Release(); p = nullptr; } }

double readDuration(IMFSourceReader* r) {
    PROPVARIANT v;
    PropVariantInit(&v);
    double d = 0;
    if (SUCCEEDED(r->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &v)) && v.vt == VT_UI8) d = v.uhVal.QuadPart / 1e7;
    PropVariantClear(&v);
    return d;
}

IMFSourceReader* openReader(const std::string& path, bool videoProcessing, std::string& error) {
    if (!mediaFoundation()) { error = "Media Foundation is not available on this computer"; return nullptr; }
    IMFAttributes* attrs = nullptr;
    MFCreateAttributes(&attrs, 1);
    if (attrs && videoProcessing) attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    IMFSourceReader* r = nullptr;
    HRESULT hr = MFCreateSourceReaderFromURL(widen(path).c_str(), attrs, &r);
    release(attrs);
    if (FAILED(hr) || !r) { error = "Cannot open " + path + " (unsupported or damaged file)"; return nullptr; }
    return r;
}

} // namespace

struct VideoReader::Impl {
    IMFSourceReader* reader = nullptr;
    LONG stride = 0;
    int rows = 0, left = 0, top = 0; // the decoded picture's height and where the visible part starts: decoders pad to whole blocks
    /** How the frames are laid out from here on. `w`, `h`: the visible size. */
    void readLayout(IMFMediaType* type, UINT32& w, UINT32& h) {
        MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &w, &h);
        stride = (LONG)MFGetAttributeUINT32(type, MF_MT_DEFAULT_STRIDE, w * 4);
        rows = (int)h;
        left = top = 0;
        MFVideoArea area = {};
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&area, sizeof area, nullptr)) && area.Area.cx > 0 && area.Area.cy > 0 &&
            area.OffsetX.value >= 0 && area.OffsetY.value >= 0 && (UINT32)(area.OffsetX.value + area.Area.cx) <= w && (UINT32)(area.OffsetY.value + area.Area.cy) <= h) {
            left = area.OffsetX.value;
            top = area.OffsetY.value;
            w = (UINT32)area.Area.cx;
            h = (UINT32)area.Area.cy;
        }
    }
    double lastTime = -1; // time of the last decoded sample
    std::vector<uint8_t> frame;
};

VideoReader::VideoReader() : impl_(std::make_unique<Impl>()) {}
VideoReader::~VideoReader() { close(); }
bool VideoReader::isOpen() const { return impl_->reader != nullptr; }

void VideoReader::close() {
    release(impl_->reader);
    impl_->lastTime = -1;
    shownFrame_ = -1;
}

bool VideoReader::open(const std::string& path, std::string& error) {
    close();
    IMFSourceReader* r = openReader(path, true, error);
    if (!r) return false;
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE);
    IMFMediaType* type = nullptr;
    MFCreateMediaType(&type);
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    HRESULT hr = r->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, type);
    release(type);
    if (FAILED(hr)) { r->Release(); error = "The video has no picture Osteon can decode"; return false; }
    IMFMediaType* cur = nullptr;
    r->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur);
    UINT32 w = 0, h = 0, num = 30, den = 1;
    impl_->readLayout(cur, w, h);
    MFGetAttributeRatio(cur, MF_MT_FRAME_RATE, &num, &den);
    release(cur);
    if (w == 0 || h == 0 || w > 8192 || h > 8192) { r->Release(); error = "Unsupported video size"; return false; }
    w_ = (int)w; h_ = (int)h;
    fps_ = den ? (double)num / den : 30;
    if (!(fps_ > 0 && fps_ < 1000)) fps_ = 30;
    impl_->reader = r;
    duration_ = readDuration(r);
    return true;
}

bool VideoReader::frameAt(double seconds, std::vector<uint8_t>& rgba, bool& changed) {
    changed = false;
    if (!impl_->reader) return false;
    seconds = std::clamp(seconds, 0.0, std::max(0.0, duration_ - 0.5 / fps_));
    const long long index = (long long)std::floor(seconds * fps_ + 1e-6);
    if (index == shownFrame_ && !rgba.empty()) return true;
    const double want = index / fps_;
    // Seek when going back or jumping far ahead; otherwise read on (playback).
    if (impl_->lastTime < 0 || want < impl_->lastTime - 1e-3 || want > impl_->lastTime + 1.0) {
        PROPVARIANT v;
        InitPropVariantFromInt64((LONGLONG)(want * 1e7), &v);
        impl_->reader->SetCurrentPosition(GUID_NULL, v);
        PropVariantClear(&v);
        impl_->lastTime = -1;
    }
    bool got = false;
    for (int guard = 0; guard < 2000; guard++) {
        DWORD flags = 0;
        LONGLONG ts = 0;
        IMFSample* sample = nullptr;
        if (FAILED(impl_->reader->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &sample))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { release(sample); break; }
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) { // an H.264 decoder tells its padding with the first frame
            IMFMediaType* cur = nullptr;
            UINT32 w = 0, h = 0;
            if (SUCCEEDED(impl_->reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur))) impl_->readLayout(cur, w, h);
            release(cur);
        }
        if (!sample) continue;
        const double t = ts / 1e7;
        IMFMediaBuffer* buf = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf))) {
            BYTE* p = nullptr;
            DWORD len = 0;
            if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
                const LONG stride = impl_->stride ? impl_->stride : w_ * 4;
                const int rows = impl_->rows, left = impl_->left, top = impl_->top;
                if ((size_t)std::abs(stride) * rows <= len && (left + w_) * 4 <= std::abs(stride) && top + h_ <= rows) {
                    impl_->frame.resize((size_t)w_ * h_ * 4);
                    for (int y = 0; y < h_; y++) {
                        const BYTE* row = (stride > 0 ? p + (size_t)(top + y) * stride : p + (size_t)(rows - 1 - top - y) * (-stride)) + (size_t)left * 4;
                        uint8_t* o = &impl_->frame[(size_t)y * w_ * 4];
                        for (int x = 0; x < w_; x++) { o[x * 4] = row[x * 4 + 2]; o[x * 4 + 1] = row[x * 4 + 1]; o[x * 4 + 2] = row[x * 4]; o[x * 4 + 3] = 255; }
                    }
                    got = true;
                }
                buf->Unlock();
            }
            release(buf);
        }
        release(sample);
        impl_->lastTime = t;
        if (t + 0.5 / fps_ >= want) break; // this sample covers the wanted time
    }
    if (!got && impl_->frame.empty()) return false;
    rgba = impl_->frame;
    shownFrame_ = index;
    changed = true;
    return true;
}

bool readAudioSummary(const std::string& path, AudioSummary& out, std::string& error, int peaksPerSecond) {
    out = AudioSummary();
    out.peaksPerSecond = std::max(10, peaksPerSecond);
    IMFSourceReader* r = openReader(path, false, error);
    if (!r) return false;
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE);
    r->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, TRUE);
    IMFMediaType* type = nullptr;
    MFCreateMediaType(&type);
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    HRESULT hr = r->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, nullptr, type);
    release(type);
    if (FAILED(hr)) { r->Release(); error = "The file has no sound Osteon can decode"; return false; }
    IMFMediaType* cur = nullptr;
    r->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, &cur);
    const UINT32 rate = MFGetAttributeUINT32(cur, MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
    const UINT32 channels = std::max<UINT32>(1, MFGetAttributeUINT32(cur, MF_MT_AUDIO_NUM_CHANNELS, 2));
    release(cur);
    out.duration = readDuration(r);
    const double perPeak = (double)rate / out.peaksPerSecond;
    double pos = 0; // sample frames read
    for (;;) {
        DWORD flags = 0;
        IMFSample* sample = nullptr;
        if (FAILED(r->ReadSample((DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM, 0, nullptr, &flags, nullptr, &sample))) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { release(sample); break; }
        if (!sample) continue;
        IMFMediaBuffer* buf = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf))) {
            BYTE* p = nullptr;
            DWORD len = 0;
            if (SUCCEEDED(buf->Lock(&p, nullptr, &len))) {
                const float* f = (const float*)p;
                const size_t frames = len / (sizeof(float) * channels);
                for (size_t i = 0; i < frames; i++, pos++) {
                    float m = 0;
                    for (UINT32 c = 0; c < channels; c++) m = std::max(m, std::fabs(f[i * channels + c]));
                    const size_t slot = (size_t)(pos / perPeak);
                    if (slot >= out.peaks.size()) out.peaks.resize(slot + 1, 0);
                    out.peaks[slot] = std::max(out.peaks[slot], std::min(1.0f, m));
                }
                buf->Unlock();
            }
            release(buf);
        }
        release(sample);
        if (out.peaks.size() > (size_t)out.peaksPerSecond * 3600) break; // an hour is plenty for a timeline
    }
    r->Release();
    if (out.duration <= 0) out.duration = pos / rate;
    if (out.peaks.empty()) { error = "The file has no sound"; return false; }
    return true;
}

} // namespace osteon
