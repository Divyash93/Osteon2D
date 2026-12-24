#include "Gfx.h"
#include "Progress.h"
#include "WebP.h"
#include "SizeLimits.h"
#include "Geometry.h"
#include "Util.h"
#include <atomic>
#include <thread>
#include <memory>
#include <cfloat>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <propvarutil.h>
#include <filesystem>

namespace osteon {

template <class T> static void safeRelease(T*& p) { if (p) { p->Release(); p = nullptr; } }

// ---- WIC ------------------------------------------------------------------------------------

static IWICImagingFactory* wic() {
    static IWICImagingFactory* f = nullptr;
    if (!f && FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) f = nullptr;
    return f;
}

static thread_local std::string g_imageError;
const std::string& lastImageError() { return g_imageError; }

// Pixels of a decoded frame, within the size limits (limits::kMaxImageSide).
static bool copyPixels(IWICFormatConverter* conv, int& w, int& h, std::vector<uint8_t>& rgba) {
    UINT uw = 0, uh = 0;
    conv->GetSize(&uw, &uh);
    if (uw == 0 || uh == 0) { g_imageError = "the image is empty"; return false; }
    if (uw > (UINT)limits::kMaxImageSide || uh > (UINT)limits::kMaxImageSide) {
        g_imageError = "the image is " + std::to_string(uw) + " x " + std::to_string(uh) + " pixels; the largest Osteon can use is 16384 x 16384";
        return false;
    }
    w = (int)uw; h = (int)uh;
    try {
        rgba.resize((size_t)w * h * 4);
    } catch (const std::bad_alloc&) {
        g_imageError = "not enough memory for a " + std::to_string(w) + " x " + std::to_string(h) + " image";
        return false;
    }
    if (FAILED(conv->CopyPixels(nullptr, w * 4, (UINT)rgba.size(), rgba.data()))) { g_imageError = "the image data is damaged"; return false; }
    return true;
}

bool loadImageFile(const std::string& path, int& w, int& h, std::vector<uint8_t>& rgba) {
    g_imageError.clear();
    IWICImagingFactory* f = wic();
    if (!f) return false;
    IWICBitmapDecoder* dec = nullptr;
    if (FAILED(f->CreateDecoderFromFilename(widen(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    if (SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(f->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        ok = copyPixels(conv, w, h, rgba);
    }
    safeRelease(conv); safeRelease(frame); safeRelease(dec);
    return ok;
}

bool decodeImageMemory(const uint8_t* data, size_t size, int& w, int& h, std::vector<uint8_t>& rgba) {
    g_imageError.clear();
    IWICImagingFactory* f = wic();
    if (!f || !data || !size) return false;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    bool ok = false;
    if (SUCCEEDED(f->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromMemory((BYTE*)data, (DWORD)size)) &&
        SUCCEEDED(f->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &dec)) && SUCCEEDED(dec->GetFrame(0, &frame)) &&
        SUCCEEDED(f->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        ok = copyPixels(conv, w, h, rgba);
    }
    safeRelease(conv); safeRelease(frame); safeRelease(dec); safeRelease(stream);
    return ok;
}

bool loadImageFileSize(const std::string& path, int& w, int& h) {
    IWICImagingFactory* f = wic();
    if (!f) return false;
    IWICBitmapDecoder* dec = nullptr;
    if (FAILED(f->CreateDecoderFromFilename(widen(path).c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    IWICBitmapFrameDecode* frame = nullptr;
    UINT uw = 0, uh = 0;
    bool ok = SUCCEEDED(dec->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&uw, &uh));
    w = (int)uw; h = (int)uh;
    safeRelease(frame); safeRelease(dec);
    return ok;
}

static bool encode(const std::string& path, const GUID& container, int w, int h,
                   const std::vector<const uint8_t*>& frames, int delayCs, float quality = -1) {
    IWICImagingFactory* f = wic();
    if (!f) return false;
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* enc = nullptr;
    bool ok = SUCCEEDED(f->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(widen(path).c_str(), GENERIC_WRITE)) &&
              SUCCEEDED(f->CreateEncoder(container, nullptr, &enc)) && SUCCEEDED(enc->Initialize(stream, WICBitmapEncoderNoCache));
    bool gif = container == GUID_ContainerFormatGif;
    if (ok && gif && frames.size() > 1) {
        IWICMetadataQueryWriter* mw = nullptr;
        if (SUCCEEDED(enc->GetMetadataQueryWriter(&mw))) {
            PROPVARIANT v;
            PropVariantInit(&v);
            static UCHAR app[] = "NETSCAPE2.0";
            v.vt = VT_UI1 | VT_VECTOR; v.caub.cElems = 11; v.caub.pElems = app;
            mw->SetMetadataByName(L"/appext/application", &v);
            static UCHAR loop[] = {3, 1, 0, 0, 0}; // loop forever
            v.caub.cElems = 5; v.caub.pElems = loop;
            mw->SetMetadataByName(L"/appext/data", &v);
            mw->Release();
        }
    }
    size_t written = 0;
    for (const uint8_t* px : frames) {
        if (!ok) break;
        IWICBitmapFrameEncode* fe = nullptr;
        IPropertyBag2* props = nullptr;
        ok = SUCCEEDED(enc->CreateNewFrame(&fe, &props));
        if (ok && quality >= 0 && props) { // JPEG / WebP quality 0..1
            PROPBAG2 opt = {};
            opt.pstrName = const_cast<LPOLESTR>(L"ImageQuality");
            VARIANT qv;
            VariantInit(&qv);
            qv.vt = VT_R4; qv.fltVal = quality;
            props->Write(1, &opt, &qv);
        }
        ok = ok && SUCCEEDED(fe->Initialize(props)) && SUCCEEDED(fe->SetSize(w, h));
        IWICBitmap* bmp = nullptr;
        if (ok) ok = SUCCEEDED(f->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppRGBA, w * 4, w * h * 4, (BYTE*)px, &bmp));
        if (ok && gif) {
            IWICPalette* pal = nullptr;
            IWICFormatConverter* conv = nullptr;
            ok = SUCCEEDED(f->CreatePalette(&pal)) && SUCCEEDED(pal->InitializeFromBitmap(bmp, 256, FALSE)) &&
                 SUCCEEDED(f->CreateFormatConverter(&conv)) &&
                 SUCCEEDED(conv->Initialize(bmp, GUID_WICPixelFormat8bppIndexed, WICBitmapDitherTypeErrorDiffusion, pal, 0, WICBitmapPaletteTypeCustom));
            WICPixelFormatGUID fmt = GUID_WICPixelFormat8bppIndexed;
            if (ok) ok = SUCCEEDED(fe->SetPixelFormat(&fmt)) && SUCCEEDED(fe->SetPalette(pal));
            IWICMetadataQueryWriter* mw = nullptr;
            if (ok && SUCCEEDED(fe->GetMetadataQueryWriter(&mw))) {
                PROPVARIANT v;
                PropVariantInit(&v);
                v.vt = VT_UI2; v.uiVal = (USHORT)delayCs;
                mw->SetMetadataByName(L"/grctlext/Delay", &v);
                mw->Release();
            }
            if (ok) ok = SUCCEEDED(fe->WriteSource(conv, nullptr));
            safeRelease(conv); safeRelease(pal);
        } else if (ok) {
            WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppRGBA;
            ok = SUCCEEDED(fe->SetPixelFormat(&fmt));
            if (ok && fmt != GUID_WICPixelFormat32bppRGBA) {
                IWICFormatConverter* conv = nullptr;
                ok = SUCCEEDED(f->CreateFormatConverter(&conv)) &&
                     SUCCEEDED(conv->Initialize(bmp, fmt, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
                     SUCCEEDED(fe->WriteSource(conv, nullptr));
                safeRelease(conv);
            } else if (ok) {
                ok = SUCCEEDED(fe->WritePixels(h, w * 4, w * h * 4, (BYTE*)px));
            }
        }
        if (ok) ok = SUCCEEDED(fe->Commit());
        safeRelease(bmp); safeRelease(props); safeRelease(fe);
        if (frames.size() > 1) reportProgress(++written, frames.size());
    }
    if (ok) ok = SUCCEEDED(enc->Commit());
    safeRelease(enc); safeRelease(stream);
    return ok;
}

bool savePngFile(const std::string& path, int w, int h, const uint8_t* rgba) {
    return encode(path, GUID_ContainerFormatPng, w, h, {rgba}, 0);
}

bool saveJpegFile(const std::string& path, int w, int h, const uint8_t* rgba, int quality) {
    return encode(path, GUID_ContainerFormatJpeg, w, h, {rgba}, 0, std::min(1.0f, std::max(0.0f, quality / 100.0f)));
}

// WebP is written by Osteon's own lossless (VP8L) encoder, so it does not depend on a Windows codec.
bool imageFormatAvailable(ImageFormat) { return true; }

static bool writeBytes(const std::string& path, const std::vector<uint8_t>& bytes) {
    if (bytes.empty()) return false;
    FILE* f = _wfopen(widen(path).c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    return fclose(f) == 0 && ok;
}

bool saveWebpFile(const std::string& path, int w, int h, const uint8_t* rgba, int) {
    return writeBytes(path, encodeWebpLossless(w, h, rgba));
}

bool saveAnimatedWebpFile(const std::string& path, int w, int h, const std::vector<std::vector<uint8_t>>& frames, int frameMs) {
    return writeBytes(path, encodeWebpAnimation(w, h, frames, frameMs, 0));
}

bool encodeImageBytes(ImageFormat format, int w, int h, const uint8_t* rgba, int quality, std::vector<uint8_t>& out) {
    // WIC writes to files; a temporary file is the simplest bridge to a byte buffer.
    char tmp[MAX_PATH + 1], file[MAX_PATH + 1];
    if (!GetTempPathA(MAX_PATH, tmp) || !GetTempFileNameA(tmp, "ost", 0, file)) return false;
    std::string path = file;
    bool ok = format == ImageFormat::Png ? savePngFile(path, w, h, rgba)
            : format == ImageFormat::Jpeg ? saveJpegFile(path, w, h, rgba, quality)
                                          : saveWebpFile(path, w, h, rgba, quality);
    if (ok) {
        FILE* f = fopen(path.c_str(), "rb");
        ok = f != nullptr;
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            out.resize(n > 0 ? (size_t)n : 0);
            ok = n > 0 && fread(out.data(), 1, out.size(), f) == out.size();
            fclose(f);
        }
    }
    DeleteFileA(path.c_str());
    return ok;
}

bool saveGifFile(const std::string& path, int w, int h, const std::vector<std::vector<uint8_t>>& frames, int delayCs) {
    std::vector<const uint8_t*> ptrs;
    for (auto& f : frames) ptrs.push_back(f.data());
    return encode(path, GUID_ContainerFormatGif, w, h, ptrs, delayCs);
}

// ---- render targets -------------------------------------------------------------------------

void RenderTarget::release() {
    safeRelease(srv); safeRelease(rtv); safeRelease(tex); safeRelease(dsv); safeRelease(ds);
    safeRelease(msRtv); safeRelease(msTex);
    w = h = 0;
    samples = 1;
}

static const char* kShader = R"(
cbuffer View : register(b0) { float4 cam; float4 size; float4 bgA; float4 bgB; float4 more; }; // more.x: keep edges
struct VSIn { float2 pos : POSITION; float2 uv : TEXCOORD0; float4 light : COLOR0; float4 dark : COLOR1; };
struct PSIn { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; float4 light : COLOR0; float4 dark : COLOR1; };
Texture2D tex : register(t0);
Texture2D glowMap : register(t1); // ps_mask: 0 in the even see-through areas of the image, else 1
SamplerState smp : register(s0);
SamplerState smpPoint : register(s1);
PSIn vs_main(VSIn i) {
  PSIn o;
  float px = (i.pos.x - cam.x) * cam.z + size.x * 0.5;
  float py = size.y * 0.5 - (i.pos.y - cam.y) * cam.z;
  o.pos = float4(px / size.x * 2 - 1, 1 - py / size.y * 2, 0, 1);
  o.uv = i.uv; o.light = i.light; o.dark = i.dark;
  return o;
}
float4 ps_main(PSIn i) : SV_TARGET {
  float4 sharp = tex.Sample(smpPoint, i.uv);
  float4 t = lerp(sharp, tex.Sample(smp, i.uv), cam.w); // premultiplied; cam.w = smoothing (0 nearest .. 1 bilinear)
  if (more.x > 0.5 && sharp.a < 0.996) t = sharp;
  float4 o;
  o.a = t.a * i.light.a;
  o.rgb = ((t.a - 1.0) * i.dark.a + 1.0 - t.rgb) * i.dark.rgb + t.rgb * i.light.rgb;
  o.rgb *= i.light.a;
  return o;
}
float2 tri(float2 p) { return abs(frac(p * 0.5) - 0.5); }
float4 ps_checker(PSIn i) : SV_TARGET {
  float2 c;
  if (size.w > 1.5) return lerp(bgA, bgB, saturate(i.pos.y / size.y));
  if (size.w > 0.5) {
    // World-space cells: always the same ones, growing and shrinking with the zoom. Each pixel gets the average of the cells
    // it covers, so edges do not flicker while zooming, and cells far smaller than a pixel become one even colour.
    float2 p = float2((i.pos.x - size.x * 0.5) / cam.z + cam.x, cam.y - (i.pos.y - size.y * 0.5) / cam.z) / size.z;
    float w = 1.0 / (cam.z * size.z); // a pixel, in cells
    c = 2.0 * (tri(p - 0.5 * w) - tri(p + 0.5 * w)) / w;
    return lerp(bgA, bgB, 0.5 - 0.5 * c.x * c.y);
  } else {
    c = floor(i.pos.xy / size.z);
  }
  return fmod(abs(c.x + c.y), 2.0) < 1.0 ? bgA : bgB;
}
float4 ps_stencil(PSIn i) : SV_TARGET { return float4(0, 0, 0, 0); }

// ---- outlines ----
static const float2 ring[8] = { float2(1, 0), float2(0.7071, 0.7071), float2(0, 1), float2(-0.7071, 0.7071),
                                float2(-1, 0), float2(-0.7071, -0.7071), float2(0, -1), float2(0.7071, -0.7071) };
float alphaAt(float2 uv) { // outside the image there is nothing
  float2 inside = step(0, uv) * step(uv, 1);
  return tex.Sample(smp, uv).a * inside.x * inside.y;
}
// What the outline pass needs to know of each pixel: r = the solid side of a hard edge, g = solid, b = glow, a = drawn.
// Hard or soft is judged in the image's own pixels, so it does not change with the zoom.
float4 ps_mask(PSIn i) : SV_TARGET {
  float w, h;
  tex.GetDimensions(w, h);
  float2 s = max(2.0 / float2(w, h), 1.5 * fwidth(i.uv));
  float a = alphaAt(i.uv);
  float lo1 = a, hi1 = a, lo2 = a, hi2 = a;
  [unroll] for (int k = 0; k < 8; k++) {
    float n = alphaAt(i.uv + ring[k] * s), m = alphaAt(i.uv + ring[k] * s * 3);
    lo1 = min(lo1, n); hi1 = max(hi1, n);
    lo2 = min(lo2, m); hi2 = max(hi2, m);
  }
  float near = hi1 - lo1, wide = max(hi1, hi2) - min(lo1, lo2);
  // Hard: nearly all of the change happens within two pixels, and it goes down to (almost) nothing.
  float hard = smoothstep(0.45, 0.7, near / max(wide, 0.001)) * smoothstep(0.02, 0.06, near) * smoothstep(0.82, 0.94, 1 - lo1 / max(hi1, 0.001));
  float crisp = saturate((a - hi1 * 0.5) / max(fwidth(a), 0.02) + 0.5);
  float solid = lerp(smoothstep(0.03, 0.25, a), crisp, hard);
  float glow = (1 - hard) * glowMap.Sample(smp, i.uv).r * smoothstep(0.97, 0.75, a) * saturate(a * 1.7);
  return float4(solid * hard, solid, glow, 1);
}
// uv.x = line width in pixels. tex = the mask, as large as the target.
float4 ps_outline(PSIn i) : SV_TARGET {
  float4 c = tex.SampleLevel(smp, i.pos.xy / size.xy, 0);
  float edge = 0, around = 0;
  [unroll] for (int k = 0; k < 16; k++) {
    float2 d;
    sincos(k * 0.3926991, d.y, d.x);
    float4 m = tex.SampleLevel(smp, (i.pos.xy + d * i.uv.x) / size.xy, 0);
    float4 n = tex.SampleLevel(smp, (i.pos.xy + d * i.uv.x * 0.5) / size.xy, 0);
    float4 o = tex.SampleLevel(smp, (i.pos.xy + d * (i.uv.x + 1.2)) / size.xy, 0);
    // A mesh or image that ends in the middle of the art has its edge there too.
    edge = max(edge, max(max(m.r, m.g * (1 - c.a)), max(n.r, n.g * (1 - c.a))));
    around = max(around, max(o.r, o.g * (1 - c.a)));
  }
  float a = max(saturate(edge * 1.3) * (1 - c.g), c.b) * i.light.a;
  float shade = saturate(around) * (1 - c.g) * 0.35 * (1 - a); // a thin dark rim, so a white line shows on white art
  return float4(i.light.rgb * a, a + shade);
}
)";

static ID3DBlob* compile(const char* entry, const char* target) {
    ID3DBlob* code = nullptr;
    ID3DBlob* err = nullptr;
    if (FAILED(D3DCompile(kShader, strlen(kShader), "osteon", nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err))) {
        if (err) { OutputDebugStringA((const char*)err->GetBufferPointer()); err->Release(); }
        return nullptr;
    }
    safeRelease(err);
    return code;
}

bool Gfx::init(ID3D11Device* dev, ID3D11DeviceContext* c) {
    device = dev; ctx = c;
    maxSamples = 8;
    ID3DBlob* vsb = compile("vs_main", "vs_4_0");
    ID3DBlob* psb = compile("ps_main", "ps_4_0");
    ID3DBlob* pcb = compile("ps_checker", "ps_4_0");
    ID3DBlob* psb2 = compile("ps_stencil", "ps_4_0");
    ID3DBlob* pmb = compile("ps_mask", "ps_4_0");
    ID3DBlob* pob = compile("ps_outline", "ps_4_0");
    if (!vsb || !psb || !pcb || !psb2 || !pmb || !pob) return false;
    device->CreatePixelShader(pmb->GetBufferPointer(), pmb->GetBufferSize(), nullptr, &psMask);
    device->CreatePixelShader(pob->GetBufferPointer(), pob->GetBufferSize(), nullptr, &psOutline);
    pmb->Release(); pob->Release();
    device->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), nullptr, &vs);
    device->CreatePixelShader(psb->GetBufferPointer(), psb->GetBufferSize(), nullptr, &ps);
    device->CreatePixelShader(pcb->GetBufferPointer(), pcb->GetBufferSize(), nullptr, &psChecker);
    device->CreatePixelShader(psb2->GetBufferPointer(), psb2->GetBufferSize(), nullptr, &psStencil);
    D3D11_INPUT_ELEMENT_DESC il[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 1, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20, D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    device->CreateInputLayout(il, 4, vsb->GetBufferPointer(), vsb->GetBufferSize(), &layout);
    vsb->Release(); psb->Release(); pcb->Release(); psb2->Release();

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = 80;
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    device->CreateBuffer(&cbd, nullptr, &cb);

    // Premultiplied blend modes: normal, additive, multiply, screen.
    D3D11_BLEND src[4] = {D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_ONE};
    D3D11_BLEND dst[4] = {D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_INV_SRC_COLOR};
    for (int i = 0; i < 4; i++) {
        D3D11_BLEND_DESC bd = {};
        auto& rt = bd.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = src[i]; rt.DestBlend = dst[i]; rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ONE; rt.DestBlendAlpha = i == 1 ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        device->CreateBlendState(&bd, &blends[i]);
    }
    D3D11_BLEND_DESC nb = {};
    nb.RenderTarget[0].RenderTargetWriteMask = 0;
    device->CreateBlendState(&nb, &noColorWrite);
    D3D11_BLEND_DESC mb = {}; // the mask keeps the strongest value where triangles overlap
    auto& mt = mb.RenderTarget[0];
    mt.BlendEnable = TRUE;
    mt.SrcBlend = mt.DestBlend = mt.SrcBlendAlpha = mt.DestBlendAlpha = D3D11_BLEND_ONE;
    mt.BlendOp = mt.BlendOpAlpha = D3D11_BLEND_OP_MAX;
    mt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    device->CreateBlendState(&mb, &blendMax);

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    device->CreateRasterizerState(&rd, &raster);

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    device->CreateSamplerState(&sd, &sampler);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    device->CreateSamplerState(&sd, &samplerPoint);
    sd.Filter = D3D11_FILTER_ANISOTROPIC;
    sd.MaxAnisotropy = 8;
    device->CreateSamplerState(&sd, &samplerAniso);

    D3D11_DEPTH_STENCIL_DESC dd = {};
    device->CreateDepthStencilState(&dd, &dsOff);
    dd.StencilEnable = TRUE;
    dd.StencilReadMask = dd.StencilWriteMask = 0xff;
    dd.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
    dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_REPLACE;
    dd.FrontFace.StencilFailOp = dd.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
    dd.BackFace = dd.FrontFace;
    device->CreateDepthStencilState(&dd, &dsWrite);
    dd.FrontFace.StencilFunc = D3D11_COMPARISON_EQUAL;
    dd.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
    dd.BackFace = dd.FrontFace;
    device->CreateDepthStencilState(&dd, &dsTest);

    // 1x1 white texture for untextured fills.
    uint32_t white = 0xffffffff;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = td.Height = 1; td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init = {&white, 4, 0};
    ID3D11Texture2D* t = nullptr;
    if (FAILED(device->CreateTexture2D(&td, &init, &t)) || !t) return false;
    const bool ok = SUCCEEDED(device->CreateShaderResourceView(t, nullptr, &whiteSrv));
    t->Release();
    return ok;
}

void Gfx::shutdown() {
    images.clear();
    maskRT.release();
    safeRelease(psMask); safeRelease(psOutline); safeRelease(blendMax);
    safeRelease(vs); safeRelease(ps); safeRelease(psChecker); safeRelease(psStencil); safeRelease(layout);
    safeRelease(vb); safeRelease(ib); safeRelease(cb);
    vbCap = ibCap = 0; // remade on the next flush (after a graphics card reset, on the new device)
    verts.clear();
    indices.clear();
    batchTex = nullptr;
    for (auto& b : blends) safeRelease(b);
    safeRelease(noColorWrite); safeRelease(raster); safeRelease(sampler); safeRelease(samplerPoint); safeRelease(samplerAniso); safeRelease(missingSrv);
    safeRelease(dsOff); safeRelease(dsWrite); safeRelease(dsTest); safeRelease(whiteSrv);
}

ID3D11ShaderResourceView* Gfx::createTexture(int w, int h, const uint8_t* straightRgba) {
    if (!device || w <= 0 || h <= 0 || !straightRgba) return nullptr;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA sd = {straightRgba, (UINT)w * 4, 0};
    ID3D11Texture2D* t = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    if (SUCCEEDED(device->CreateTexture2D(&td, &sd, &t))) device->CreateShaderResourceView(t, nullptr, &srv);
    safeRelease(t);
    return srv;
}

static void fileState(const std::string& path, int64_t& stamp, int64_t& bytes) {
    std::error_code ec;
    const std::filesystem::path p(widen(path));
    const auto t = std::filesystem::last_write_time(p, ec);
    stamp = ec ? 0 : (int64_t)t.time_since_epoch().count();
    const auto n = std::filesystem::file_size(p, ec);
    bytes = ec ? 0 : (int64_t)n;
}

void Gfx::reloadImages() {
    for (auto it = images.begin(); it != images.end();) {
        int64_t stamp = 0, bytes = 0;
        if (it->second) fileState(it->first, stamp, bytes);
        if (it->second && stamp && stamp == it->second->stamp && bytes == it->second->bytes) ++it;
        else it = images.erase(it);
    }
}

// Reads an image and makes its premultiplied copy for the graphics card (safe on any thread once wic() exists).
static bool readImage(const std::string& path, Image& img, std::vector<uint8_t>& pm) {
    fileState(path, img.stamp, img.bytes); // before reading: a file saved meanwhile counts as changed
    if (!loadImageFile(path, img.w, img.h, img.rgba)) return false;
    pm = img.rgba;
    for (size_t i = 0; i < pm.size(); i += 4) {
        uint32_t a = pm[i + 3];
        if (a == 255) continue;
        pm[i] = (uint8_t)(pm[i] * a / 255); pm[i + 1] = (uint8_t)(pm[i + 1] * a / 255); pm[i + 2] = (uint8_t)(pm[i + 2] * a / 255);
    }
    return true;
}

void Gfx::preload(const std::vector<std::string>& paths) {
    struct Job { std::string path; std::unique_ptr<Image> img = std::make_unique<Image>(); std::vector<uint8_t> pm; bool ok = false; };
    std::vector<Job> jobs;
    for (const std::string& p : paths)
        if (!p.empty() && !images.count(p) && std::none_of(jobs.begin(), jobs.end(), [&](const Job& j) { return j.path == p; })) jobs.emplace_back().path = p;
    if (jobs.size() < 2 || !wic()) return; // image() reads a single one just as fast
    std::atomic<size_t> next{0};
    auto work = [&] {
        for (size_t k; (k = next++) < jobs.size();) {
            try { jobs[k].ok = readImage(jobs[k].path, *jobs[k].img, jobs[k].pm); } catch (const std::exception&) { jobs[k].ok = false; } // image() tries again and says why
        }
    };
    std::vector<std::thread> threads;
    const size_t count = std::min<size_t>({jobs.size(), std::max(1u, std::thread::hardware_concurrency()), 8});
    for (size_t t = 1; t < count; t++)
        threads.emplace_back([&] {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            work();
            if (SUCCEEDED(com)) CoUninitialize();
        });
    work();
    for (std::thread& t : threads) t.join();
    for (Job& j : jobs)
        if (j.ok) addImage(j.path, std::move(j.img), j.pm);
}

Image* Gfx::image(const std::string& path) {
    auto it = images.find(path);
    if (it != images.end()) return it->second.get();
    auto img = std::make_unique<Image>();
    std::vector<uint8_t> pm;
    if (!readImage(path, *img, pm)) {
        images[path] = nullptr;
        return nullptr;
    }
    return addImage(path, std::move(img), pm);
}

// Uploads with mips for smooth zoomed-out display.
Image* Gfx::addImage(const std::string& path, std::unique_ptr<Image> img, const std::vector<uint8_t>& pm) {
    static unsigned nextId = 0;
    img->id = ++nextId;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = img->w; td.Height = img->h; td.MipLevels = 0; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    td.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D* t = nullptr;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &t))) { images[path] = nullptr; return nullptr; }
    ctx->UpdateSubresource(t, 0, nullptr, pm.data(), img->w * 4, 0);
    device->CreateShaderResourceView(t, nullptr, &img->srv);
    ctx->GenerateMips(img->srv);
    t->Release();
    Image* raw = img.get();
    images[path] = std::move(img);
    return raw;
}

// A red box with a cross: stands for an image that cannot be loaded.
ID3D11ShaderResourceView* Gfx::missingImage() {
    if (missingSrv) return missingSrv;
    const int n = 128;
    std::vector<uint8_t> px((size_t)n * n * 4);
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            const int edge = std::min({x, y, n - 1 - x, n - 1 - y});
            const bool line = edge < 5 || std::abs(x - y) < 4 || std::abs(x + y - (n - 1)) < 4;
            const uint8_t c[4] = {(uint8_t)(line ? 235 : 110), (uint8_t)(line ? 60 : 16), (uint8_t)(line ? 60 : 16), (uint8_t)(line ? 255 : 170)}; // premultiplied
            std::copy(c, c + 4, &px[((size_t)y * n + x) * 4]);
        }
    return missingSrv = createTexture(n, n, px.data());
}

bool Gfx::ensureTarget(RenderTarget& rt, int w, int h, int samples) {
    w = std::max(1, w); h = std::max(1, h);
    samples = std::min(samples, maxSamples);
    for (UINT q = 0; samples > 1; samples /= 2) // what this graphics card can do
        if (device && SUCCEEDED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, samples, &q)) && q > 0 &&
            SUCCEEDED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT, samples, &q)) && q > 0) break;
    samples = std::max(1, samples);
    if (rt.w == w && rt.h == h && rt.tex && rt.samples == samples) return true;
    rt.release();
    rt.w = rt.h = 0;
    if (!device || w > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || h > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION) return false;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    bool ok = SUCCEEDED(device->CreateTexture2D(&td, nullptr, &rt.tex)) && rt.tex &&
              SUCCEEDED(device->CreateRenderTargetView(rt.tex, nullptr, &rt.rtv)) &&
              SUCCEEDED(device->CreateShaderResourceView(rt.tex, nullptr, &rt.srv));
    td.SampleDesc.Count = samples;
    if (samples > 1) {
        td.BindFlags = D3D11_BIND_RENDER_TARGET;
        ok = ok && SUCCEEDED(device->CreateTexture2D(&td, nullptr, &rt.msTex)) && rt.msTex && SUCCEEDED(device->CreateRenderTargetView(rt.msTex, nullptr, &rt.msRtv));
    }
    td.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ok = ok && SUCCEEDED(device->CreateTexture2D(&td, nullptr, &rt.ds)) && rt.ds &&
         SUCCEEDED(device->CreateDepthStencilView(rt.ds, nullptr, &rt.dsv));
    if (!ok) { rt.release(); if (samples > 1) maxSamples = 1; return samples > 1 && ensureTarget(rt, w, h); } // not enough video memory for many samples
    rt.w = w; rt.h = h;
    rt.samples = samples;
    return true;
}

void Gfx::begin(RenderTarget& rt, float camX, float camY, float zoom, const RenderOptions& opt) {
    current = &rt;
    viewZoom = zoom; viewX = camX; viewY = camY;
    float clear[4] = {0, 0, 0, 0};
    if (!rt.rtv || !rt.dsv) { current = nullptr; return; } // the target could not be made: draw nothing
    ID3D11RenderTargetView* target = rt.drawTo();
    ctx->ClearRenderTargetView(target, clear);
    ctx->ClearDepthStencilView(rt.dsv, D3D11_CLEAR_STENCIL | D3D11_CLEAR_DEPTH, 1, 0);
    ctx->OMSetRenderTargets(1, &target, rt.dsv);
    D3D11_VIEWPORT vp = {0, 0, (float)rt.w, (float)rt.h, 0, 1};
    ctx->RSSetViewports(1, &vp);
    ctx->RSSetState(raster);
    ctx->IASetInputLayout(layout);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs, nullptr, 0);
    ctx->PSSetShader(ps, nullptr, 0);
    ID3D11SamplerState* samplers[2] = {opt.anisotropic && samplerAniso ? samplerAniso : sampler, samplerPoint};
    ctx->PSSetSamplers(0, 2, samplers);
    ctx->OMSetDepthStencilState(dsOff, 0);
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx->Map(cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        float* f = (float*)m.pData;
        float data[20] = {camX, camY, zoom, opt.smoothing, (float)rt.w, (float)rt.h, opt.checker, opt.gradient ? 2.0f : opt.checkerWorld ? 1.0f : 0.0f,
                          opt.bgA.r, opt.bgA.g, opt.bgA.b, opt.bgA.a, opt.bgB.r, opt.bgB.g, opt.bgB.b, opt.bgB.a, opt.keepEdges ? 1.0f : 0.0f};
        memcpy(f, data, sizeof data);
        ctx->Unmap(cb, 0);
    }
    ctx->VSSetConstantBuffers(0, 1, &cb);
    ctx->PSSetConstantBuffers(0, 1, &cb);
    batchTex = nullptr;
    batchBlend = BlendMode::Normal;
    setBlend(BlendMode::Normal);
    if (opt.background) {
        // Full-viewport quad in world space.
        float hw = rt.w / 2.0f / zoom, hh = rt.h / 2.0f / zoom;
        verts = {{camX - hw, camY - hh, 0, 0, 0xffffffff, 0}, {camX - hw, camY + hh, 0, 0, 0xffffffff, 0},
                 {camX + hw, camY + hh, 0, 0, 0xffffffff, 0}, {camX + hw, camY - hh, 0, 0, 0xffffffff, 0}};
        indices = {0, 1, 2, 2, 3, 0};
        ctx->PSSetShader(psChecker, nullptr, 0);
        batchTex = whiteSrv;
        flush();
        ctx->PSSetShader(ps, nullptr, 0);
    }
}

void Gfx::setBlend(BlendMode b) {
    float f[4] = {0, 0, 0, 0};
    ctx->OMSetBlendState(blends[(int)b], f, 0xffffffff);
}

void Gfx::flush() {
    if (indices.empty()) return;
    // Batches are written one after another into the buffers, and only a full buffer is started again (discarded): a
    // discard for each small batch makes the driver keep many copies, and wait for the graphics card when it runs out.
    auto room = [&](ID3D11Buffer*& buf, size_t& cap, size_t& pos, size_t need, size_t itemSize, UINT bind) {
        if (need > cap) {
            safeRelease(buf);
            cap = std::max<size_t>(need * 2, 32768);
            pos = 0;
            D3D11_BUFFER_DESC bd = {};
            bd.ByteWidth = (UINT)(cap * itemSize);
            bd.Usage = D3D11_USAGE_DYNAMIC; bd.BindFlags = bind; bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            device->CreateBuffer(&bd, nullptr, &buf);
        }
        if (pos + need > cap) pos = 0;
    };
    room(vb, vbCap, vbPos, verts.size(), sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER);
    room(ib, ibCap, ibPos, indices.size(), 4, D3D11_BIND_INDEX_BUFFER);
    auto write = [&](ID3D11Buffer* buf, size_t pos, const void* data, size_t count, size_t itemSize) {
        D3D11_MAPPED_SUBRESOURCE m;
        if (FAILED(ctx->Map(buf, 0, pos ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
        memcpy((uint8_t*)m.pData + pos * itemSize, data, count * itemSize);
        ctx->Unmap(buf, 0);
        return true;
    };
    // A buffer that could not be made or mapped (out of video memory, a lost device): skip this batch, never write
    // through a null pointer. A lost device is noticed at Present and everything is remade.
    if (!vb || !ib || !write(vb, vbPos, verts.data(), verts.size(), sizeof(Vertex)) || !write(ib, ibPos, indices.data(), indices.size(), 4)) {
        if (!vb || !ib) { safeRelease(vb); safeRelease(ib); vbCap = ibCap = 0; }
        verts.clear();
        indices.clear();
        return;
    }
    UINT stride = sizeof(Vertex), offset = 0;
    ctx->IASetVertexBuffers(0, 1, &vb, &stride, &offset);
    ctx->IASetIndexBuffer(ib, DXGI_FORMAT_R32_UINT, 0);
    ID3D11ShaderResourceView* srv = batchTex ? batchTex : whiteSrv;
    ctx->PSSetShaderResources(0, 1, &srv);
    ctx->DrawIndexed((UINT)indices.size(), (UINT)ibPos, (INT)vbPos);
    vbPos += verts.size();
    ibPos += indices.size();
    verts.clear();
    indices.clear();
}

Image* Gfx::slotImage(const Skeleton& sk, int si, const std::function<std::string(const Attachment&, int)>& imagePath,
                      std::vector<float>& world, const Attachment*& geom) {
    const Slot& slot = sk.slots[si];
    const Attachment* att = sk.attachmentFor(slot);
    if (!att || (att->type != AttachmentType::Region && att->type != AttachmentType::Mesh && att->type != AttachmentType::LinkedMesh)) return nullptr;
    geom = att;
    if (att->type == AttachmentType::LinkedMesh)
        geom = sk.data->findAttachment(att->parentSkin.empty() ? 0 : sk.data->findSkin(att->parentSkin), si, att->parentMesh);
    Image* img = geom ? image(imagePath(*att, slot.sequenceIndex)) : nullptr;
    return img && img->srv && sk.worldVertices(slot, *att, world) ? img : nullptr;
}

void Gfx::addSlotGeometry(const Attachment& geom, const std::vector<float>& world, uint32_t light, uint32_t dark, bool cullBack) {
    const size_t firstIndex = indices.size();
    const uint32_t base = (uint32_t)verts.size();
    if (geom.type == AttachmentType::Region) {
        const float uv[8] = {0, 1, 0, 0, 1, 0, 1, 1};
        for (int i = 0; i < 4; i++) verts.push_back({world[i * 2], world[i * 2 + 1], uv[i * 2], uv[i * 2 + 1], light, dark});
        for (int t : {0, 1, 2, 2, 3, 0}) indices.push_back(base + t);
    } else {
        for (size_t i = 0; i + 1 < world.size() && i + 1 < geom.uvs.size(); i += 2)
            verts.push_back({world[i], world[i + 1], geom.uvs[i], geom.uvs[i + 1], light, dark});
        for (int t : geom.triangles) indices.push_back(base + t);
    }
    if (!cullBack) return;
    // Facing away: the picture is seen mirrored. Judged against the texture, so the order of a triangle's corners does not matter.
    size_t keep = firstIndex;
    for (size_t i = firstIndex; i + 2 < indices.size(); i += 3) {
        const uint32_t t[3] = {indices[i], indices[i + 1], indices[i + 2]};
        if (t[0] >= verts.size() || t[1] >= verts.size() || t[2] >= verts.size()) continue;
        const Vertex &a = verts[t[0]], &b = verts[t[1]], &c = verts[t[2]];
        const float world2 = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x), uv2 = (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
        if ((world2 > 0) == (uv2 > 0)) continue; // v runs down and y up, so they differ in sign when it faces us
        for (uint32_t k : t) indices[keep++] = k;
    }
    indices.resize(keep);
}

// A see-through area is a glow when its alpha varies, and glass or a flat shadow when it is even: only the first is tinted by
// an outline. Decided for each connected area as a whole, so a glow never gets holes where it happens to be flat.
static std::vector<uint8_t> glowAreas(const Image& im, int& w, int& h) {
    const int step = std::max(1, (std::max(im.w, im.h) + 1023) / 1024); // a coarse look is enough, and quick on big images
    w = (im.w + step - 1) / step; h = (im.h + step - 1) / step;
    auto alpha = [&](int i) { return im.rgba[((size_t)(i / w * step) * im.w + (size_t)(i % w) * step) * 4 + 3]; };
    std::vector<uint8_t> out((size_t)w * h * 4, 255);
    std::vector<char> seen((size_t)w * h, 0);
    std::vector<int> area;
    for (int first = 0; first < w * h; first++) {
        auto visit = [&](int i) {
            const int a = alpha(i);
            if (seen[i] || a < 8 || a > 247) return;
            seen[i] = 1;
            area.push_back(i);
        };
        area.clear();
        visit(first);
        if (area.empty()) continue;
        int count[256] = {};
        for (size_t k = 0; k < area.size(); k++) {
            const int i = area[k], x = i % w;
            count[alpha(i)]++;
            if (x > 0) visit(i - 1);
            if (x + 1 < w) visit(i + 1);
            if (i >= w) visit(i - w);
            if (i + w < w * h) visit(i + w);
        }
        int most = 0; // the most pixels within a narrow band of alpha
        for (int a = 0, sum = 0; a < 256; a++) {
            sum += count[a] - (a >= 13 ? count[a - 13] : 0);
            most = std::max(most, sum);
        }
        if (most * 5 >= (int)area.size() * 3)
            for (int i : area) out[(size_t)i * 4] = 0;
    }
    return out;
}

void Gfx::drawOutline(const Skeleton& sk, const std::vector<int>& slots, const std::function<std::string(const Attachment&, int)>& imagePath,
                      const Color& color, float width, bool smooth) {
    if (!current || slots.empty()) return;
    flush();
    RenderTarget& target = *current;
    if (!ensureTarget(maskRT, target.w, target.h)) return;
    const float none[4] = {0, 0, 0, 0};
    ctx->ClearRenderTargetView(maskRT.rtv, none);
    ctx->OMSetRenderTargets(1, &maskRT.rtv, nullptr);
    ctx->OMSetDepthStencilState(dsOff, 0);
    ctx->OMSetBlendState(blendMax, none, 0xffffffff);
    ctx->PSSetShader(psMask, nullptr, 0);
    ID3D11SamplerState* used = nullptr;
    ctx->PSGetSamplers(0, 1, &used);
    ctx->PSSetSamplers(0, 1, smooth ? &sampler : &samplerPoint); // the image's own pixels show in an outline that is not smoothed
    float x0 = FLT_MAX, y0 = FLT_MAX, x1 = -FLT_MAX, y1 = -FLT_MAX;
    std::vector<float> world;
    for (int si : slots) {
        const Attachment* geom = nullptr;
        if (si < 0 || si >= (int)sk.slots.size() || !sk.bones[sk.slots[si].bone].active) continue;
        Image* img = slotImage(sk, si, imagePath, world, geom);
        if (!img) continue;
        if (!img->glow) {
            int w = 0, h = 0;
            const std::vector<uint8_t> areas = glowAreas(*img, w, h);
            img->glow = createTexture(w, h, areas.data());
        }
        ID3D11ShaderResourceView* glow = img->glow ? img->glow : whiteSrv;
        ctx->PSSetShaderResources(1, 1, &glow);
        batchTex = img->srv;
        addSlotGeometry(*geom, world, 0xffffffff, 0);
        for (const Vertex& v : verts) { x0 = std::min(x0, v.x); x1 = std::max(x1, v.x); y0 = std::min(y0, v.y); y1 = std::max(y1, v.y); }
        flush();
    }
    ctx->PSSetSamplers(0, 1, &sampler);
    ID3D11RenderTargetView* back = target.drawTo();
    ctx->OMSetRenderTargets(1, &back, target.dsv);
    setBlend(BlendMode::Normal);
    if (x0 <= x1 && y0 <= y1) { // only round the images: the rest of the target has no outline
        const float m = (width + 3) / viewZoom;
        x0 -= m; y0 -= m; x1 += m; y1 += m;
        const uint32_t c = color.toABGR();
        verts = {{x0, y0, width, 0, c, 0}, {x0, y1, width, 0, c, 0}, {x1, y1, width, 0, c, 0}, {x1, y0, width, 0, c, 0}};
        indices = {0, 1, 2, 2, 3, 0};
        ctx->PSSetShader(psOutline, nullptr, 0);
        batchTex = maskRT.srv;
        flush();
    }
    ID3D11ShaderResourceView* unbind[2] = {};
    ctx->PSSetShaderResources(0, 2, unbind); // the mask is drawn into again next time
    ctx->PSSetSamplers(0, 1, &used);
    safeRelease(used);
    ctx->PSSetShader(ps, nullptr, 0);
    batchTex = nullptr;
    batchBlend = BlendMode::Normal;
}

void Gfx::drawSkeleton(const Skeleton& sk, const std::function<std::string(const Attachment&, int)>& imagePath, const RenderOptions& opt) {
    if (!current) return; // begin() found no usable target
    std::vector<float> world;
    int clipEnd = -1; // slot index ending the active clip
    bool clipping = false;
    auto endClip = [&] {
        flush();
        ctx->ClearDepthStencilView(current->dsv, D3D11_CLEAR_STENCIL, 1, 0);
        ctx->OMSetDepthStencilState(dsOff, 0);
        clipping = false;
        clipEnd = -1;
    };
    for (int si : sk.drawOrder) {
        const Slot& slot = sk.slots[si];
        bool visible = sk.bones[slot.bone].active && (!opt.slotVisible || opt.slotVisible(si));
        const Attachment* att = visible ? sk.attachmentFor(slot) : nullptr;
        if (att && att->type == AttachmentType::Clipping) {
            if (clipping) endClip();
            if (sk.worldVertices(slot, *att, world) && world.size() >= 6) {
                flush();
                std::vector<int> tris = triangulate(world);
                ctx->OMSetDepthStencilState(dsWrite, 1);
                float f[4] = {0, 0, 0, 0};
                ctx->OMSetBlendState(noColorWrite, f, 0xffffffff);
                for (size_t i = 0; i + 1 < world.size(); i += 2) verts.push_back({world[i], world[i + 1], 0, 0, 0xffffffff, 0});
                for (int t : tris) indices.push_back(t);
                batchTex = whiteSrv;
                flush();
                setBlend(batchBlend);
                ctx->OMSetDepthStencilState(dsTest, 1);
                clipping = true;
                clipEnd = sk.data->findSlot(att->endSlot);
            }
            continue;
        }
        if (att && (att->type == AttachmentType::Region || att->type == AttachmentType::Mesh || att->type == AttachmentType::LinkedMesh)) {
            const Attachment* geom = nullptr;
            Image* img = slotImage(sk, si, imagePath, world, geom);
            ID3D11ShaderResourceView* srv = img ? img->srv : nullptr;
            if (!srv && opt.missing && geom && !image(imagePath(*att, slot.sequenceIndex)) && sk.worldVertices(slot, *att, world)) srv = missingImage();
            if (srv) {
                const SlotData& sd = sk.data->slots[si];
                BlendMode blend = sd.blend;
                if (srv != batchTex || blend != batchBlend) {
                    flush();
                    batchTex = srv;
                    if (blend != batchBlend) { batchBlend = blend; setBlend(blend); }
                }
                Color light = sk.color * slot.color * att->color * opt.tint;
                light.a *= opt.alphaScale;
                uint32_t lc = light.toABGR();
                uint32_t dc = slot.hasDark ? Color(slot.dark.r, slot.dark.g, slot.dark.b, 1).toABGR() : 0;
                addSlotGeometry(*geom, world, lc, dc, opt.cullBack);
            }
        }
        if (clipping && si == clipEnd) endClip();
    }
    flush();
    if (clipping) endClip();
}

void Gfx::drawAxis(bool upright, float at, int pixels, const Color& color) {
    if (!current) return;
    // The pixel the line starts in, back in world units (px = (x - camX) * zoom + w/2, py = h/2 - (y - camY) * zoom).
    const float w = (float)current->w, h = (float)current->h;
    const float px = std::floor(upright ? (at - viewX) * viewZoom + w / 2 : h / 2 - (at - viewY) * viewZoom) - (pixels - 1) / 2;
    if (px < -pixels || px > (upright ? w : h)) return;
    const float x0 = upright ? (px - w / 2) / viewZoom + viewX : viewX - w / 2 / viewZoom, x1 = upright ? x0 + pixels / viewZoom : viewX + w / 2 / viewZoom;
    const float y1 = upright ? viewY + h / 2 / viewZoom : (h / 2 - px) / viewZoom + viewY, y0 = upright ? viewY - h / 2 / viewZoom : y1 - pixels / viewZoom;
    const float quad[8] = {x0, y0, x0, y1, x1, y1, x1, y0};
    drawImage(whiteSrv, quad, color.a, color);
}

void Gfx::drawImage(ID3D11ShaderResourceView* srv, const float world[8], float alpha, const Color& tint) {
    if (!srv || !current) return;
    if (srv != batchTex || batchBlend != BlendMode::Normal) {
        flush();
        batchTex = srv;
        if (batchBlend != BlendMode::Normal) { batchBlend = BlendMode::Normal; setBlend(BlendMode::Normal); }
    }
    const uint32_t lc = Color(tint.r, tint.g, tint.b, std::clamp(alpha, 0.0f, 1.0f)).toABGR();
    const float uv[8] = {0, 1, 0, 0, 1, 0, 1, 1};
    const uint32_t base = (uint32_t)verts.size();
    for (int i = 0; i < 4; i++) verts.push_back({world[i * 2], world[i * 2 + 1], uv[i * 2], uv[i * 2 + 1], lc, 0});
    for (int t : {0, 1, 2, 2, 3, 0}) indices.push_back(base + t);
    flush();
}

void Gfx::end() {
    flush();
    ID3D11RenderTargetView* none = nullptr;
    ctx->OMSetRenderTargets(1, &none, nullptr);
    if (current && current->msTex) ctx->ResolveSubresource(current->tex, 0, current->msTex, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    current = nullptr;
}

std::vector<uint8_t> Gfx::readback(RenderTarget& rt) {
    std::vector<uint8_t> out((size_t)rt.w * rt.h * 4);
    if (!rt.tex) return out;
    D3D11_TEXTURE2D_DESC td = {};
    rt.tex->GetDesc(&td);
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
    ID3D11Texture2D* st = nullptr;
    if (FAILED(device->CreateTexture2D(&td, nullptr, &st))) return out;
    ctx->CopyResource(st, rt.tex);
    D3D11_MAPPED_SUBRESOURCE m;
    if (SUCCEEDED(ctx->Map(st, 0, D3D11_MAP_READ, 0, &m))) {
        for (int y = 0; y < rt.h; y++) {
            const uint8_t* src = (const uint8_t*)m.pData + (size_t)y * m.RowPitch;
            uint8_t* dst = out.data() + (size_t)y * rt.w * 4;
            for (int x = 0; x < rt.w * 4; x += 4) {
                uint8_t a = src[x + 3];
                for (int c = 0; c < 3; c++) dst[x + c] = a ? (uint8_t)std::min(255, src[x + c] * 255 / a) : 0;
                dst[x + 3] = a;
            }
        }
        ctx->Unmap(st, 0);
    }
    st->Release();
    return out;
}

} // namespace osteon
