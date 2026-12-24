// Direct3D 11 rendering of skeletons into offscreen targets, plus WIC image I/O.
#pragma once
#include "Skeleton.h"
#include <d3d11.h>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace osteon {

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba; // straight alpha, kept for hull tracing and packing
    ID3D11ShaderResourceView* srv = nullptr;
    ID3D11ShaderResourceView* glow = nullptr; // for outlines, made when first needed: where its see-through areas are a glow
    unsigned id = 0;           // new for every load, so what was worked out from the pixels can tell they changed
    int64_t stamp = 0, bytes = 0; // the file when it was read (time and size)
    ~Image() { if (srv) srv->Release(); if (glow) glow->Release(); }
};

// WIC helpers (paths are UTF-8).
/** Images over limits::kMaxImageSide (16384) on a side are refused: lastImageError() then says why. */
bool loadImageFile(const std::string& path, int& w, int& h, std::vector<uint8_t>& rgba);
/** Why the last loadImageFile / decodeImageMemory failed, or empty. */
const std::string& lastImageError();
bool loadImageFileSize(const std::string& path, int& w, int& h);
/** Decodes an image held in memory (PNG, JPEG ...) to straight-alpha RGBA. */
bool decodeImageMemory(const uint8_t* data, size_t size, int& w, int& h, std::vector<uint8_t>& rgba);
bool savePngFile(const std::string& path, int w, int h, const uint8_t* rgba);
enum class ImageFormat { Png, Jpeg, Webp };
/** JPEG quality 0..100. WebP is always lossless (its quality argument is ignored). */
bool saveJpegFile(const std::string& path, int w, int h, const uint8_t* rgba, int quality);
bool saveWebpFile(const std::string& path, int w, int h, const uint8_t* rgba, int quality);
bool imageFormatAvailable(ImageFormat f);
/** Lossless animated WebP, every frame RGBA, shown for frameMs milliseconds, looping forever. */
bool saveAnimatedWebpFile(const std::string& path, int w, int h, const std::vector<std::vector<uint8_t>>& frames, int frameMs);
/** One frame as encoded file bytes (alpha is dropped by JPEG). */
bool encodeImageBytes(ImageFormat format, int w, int h, const uint8_t* rgba, int quality, std::vector<uint8_t>& out);
/** Animated GIF; frames are RGBA (straight alpha), delay in 1/100 s. */
bool saveGifFile(const std::string& path, int w, int h, const std::vector<std::vector<uint8_t>>& frames, int delayCs);

struct RenderTarget {
    int w = 0, h = 0;
    int samples = 1;                       // above 1: drawn into msTex, and copied to tex by Gfx::end()
    ID3D11Texture2D* msTex = nullptr;
    ID3D11RenderTargetView* msRtv = nullptr;
    ID3D11RenderTargetView* drawTo() const { return msRtv ? msRtv : rtv; }
    ID3D11Texture2D* tex = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    ID3D11ShaderResourceView* srv = nullptr;
    ID3D11Texture2D* ds = nullptr;
    ID3D11DepthStencilView* dsv = nullptr;
    void release();
    ~RenderTarget() { release(); }
};

struct RenderOptions {
    bool background = true;      // checkerboard; false = transparent (exports)
    Color bgA{0.22f, 0.22f, 0.22f, 1}, bgB{0.26f, 0.26f, 0.26f, 1};
    float checker = 16;          // checker cell: pixels, or world units when checkerWorld is on
    bool gradient = false;       // instead of the checkerboard: bgA at the top to bgB at the bottom
    bool checkerWorld = false;   // the checkerboard scales and scrolls with the view, as in Spine
    std::function<bool(int slot)> slotVisible; // editor visibility toggles
    float smoothing = 1;         // texture filtering: 0 nearest .. 1 bilinear
    bool anisotropic = false;    // sharper images when they are drawn smaller than they are
    bool keepEdges = false;      // no smoothing where an image is see-through, so its edges stay crisp
    bool cullBack = false;       // triangles that show the image mirrored are not drawn
    bool missing = false;        // an image that cannot be loaded shows as a red box
    float alphaScale = 1;        // ghosting
    Color tint{1, 1, 1, 1};
};

class Gfx {
public:
    bool init(ID3D11Device* device, ID3D11DeviceContext* ctx);
    void shutdown();

    /** Returns the cached image for an absolute file path (loads on first use; nullptr if missing). */
    Image* image(const std::string& path);
    /** Reads several images at once, on several threads: opening a project does not wait for them one by one. */
    void preload(const std::vector<std::string>& paths);
    /** Reads images again whose file changed (or that were missing); the others stay loaded. */
    void reloadImages();

    /** A shader-resource texture from straight-alpha RGBA (what ImGui expects); the caller releases it. */
    ID3D11ShaderResourceView* createTexture(int w, int h, const uint8_t* straightRgba);
    /** Makes rt w x h. False when the graphics card cannot (too big, out of video memory, lost device): rt is then
     *  empty (0 x 0) and begin/readback do nothing with it. */
    bool ensureTarget(RenderTarget& rt, int w, int h, int samples = 1);
    int maxSamples = 8; // falls to 1 when the video memory is too small for more
    /** Starts rendering into rt. `view` maps world (y-up) to pixel space: px = (x - camX) * zoom + w/2. */
    void begin(RenderTarget& rt, float camX, float camY, float zoom, const RenderOptions& opt);
    /** `imagePath(attachment, sequenceIndex)` resolves an attachment's image file (-1 = setup frame). */
    void drawSkeleton(const Skeleton& sk, const std::function<std::string(const Attachment&, int)>& imagePath, const RenderOptions& opt);
    /** An outline round the images of these slots, drawn from their own alpha over what is in the target. A hard edge gets
     *  a crisp line `width` pixels wide just outside it, at any zoom; a soft edge (a glow) is tinted as softly as it fades. */
    void drawOutline(const Skeleton& sk, const std::vector<int>& slots, const std::function<std::string(const Attachment&, int)>& imagePath,
                     const Color& color, float width, bool smooth = true);
    /** One textured quad (corners in world units: bottom-left, top-left, top-right, bottom-right) at `alpha`. */
    void drawImage(ID3D11ShaderResourceView* srv, const float world[8], float alpha, const Color& tint = {1, 1, 1, 1});
    /** A straight line across the whole target, `pixels` wide and exactly on the pixels: at this height, or upright at this x. */
    void drawAxis(bool upright, float at, int pixels, const Color& color);
    void end();
    /** Reads the target back as straight-alpha RGBA. */
    std::vector<uint8_t> readback(RenderTarget& rt);

    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* ctx = nullptr;

private:
    struct Vertex { float x, y, u, v; uint32_t light, dark; };
    void flush();
    void setBlend(BlendMode b);
    void drawBackground(const RenderOptions& opt);
    /** The image a slot shows now, with its world vertices in `world`; nullptr when it shows none. */
    Image* addImage(const std::string& path, std::unique_ptr<Image> img, const std::vector<uint8_t>& premultiplied);
    Image* slotImage(const Skeleton& sk, int slot, const std::function<std::string(const Attachment&, int)>& imagePath,
                     std::vector<float>& world, const Attachment*& geom);
    void addSlotGeometry(const Attachment& geom, const std::vector<float>& world, uint32_t light, uint32_t dark, bool cullBack = false);
    ID3D11ShaderResourceView* missingImage();

    std::map<std::string, std::unique_ptr<Image>> images;
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11PixelShader* psChecker = nullptr;
    ID3D11PixelShader* psStencil = nullptr;
    ID3D11PixelShader* psMask = nullptr, *psOutline = nullptr;
    ID3D11InputLayout* layout = nullptr;
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ib = nullptr;
    ID3D11Buffer* cb = nullptr;
    ID3D11BlendState* blends[4] = {};
    ID3D11BlendState* noColorWrite = nullptr;
    ID3D11BlendState* blendMax = nullptr;
    RenderTarget maskRT;   // drawOutline: where the edges of the outlined images are
    float viewZoom = 1, viewX = 0, viewY = 0;
    ID3D11RasterizerState* raster = nullptr;
    ID3D11SamplerState* sampler = nullptr;
    ID3D11SamplerState* samplerPoint = nullptr, *samplerAniso = nullptr;
    ID3D11ShaderResourceView* missingSrv = nullptr;
    ID3D11DepthStencilState* dsOff = nullptr, *dsWrite = nullptr, *dsTest = nullptr;
    ID3D11ShaderResourceView* whiteSrv = nullptr;
    RenderTarget* current = nullptr;
    std::vector<Vertex> verts;
    std::vector<uint32_t> indices;
    ID3D11ShaderResourceView* batchTex = nullptr;
    BlendMode batchBlend = BlendMode::Normal;
    size_t vbCap = 0, ibCap = 0;
    size_t vbPos = 0, ibPos = 0; // where the next batch goes
};

} // namespace osteon
