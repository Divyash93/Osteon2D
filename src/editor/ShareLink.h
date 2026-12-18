// File > Share Link: the whole animation (skeleton, atlas and images) packed into the address of the Osteon2D web
// player. Nothing is uploaded: the data sits after the '#', which browsers never send to the server.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace osteon {

/** The player page on the Osteon2D website (docs/play.html, made by tools/make_site.py). */
constexpr const char* kSharePlayerUrl = "https://divyash93.github.io/Osteon2D/play.html";
/** Browsers open addresses up to about 2 MB; chat apps often cut links much shorter than that. */
constexpr size_t kShareLinkMaxBrowser = 2000000, kShareLinkLongForChat = 60000;

struct ShareLinkOptions {
    std::string title = "Osteon2D animation";
    std::string animation;      // played first; empty = the first animation
    std::string skin;           // empty = the default skin
    bool loop = true;
    bool controls = true;       // animation / skin pickers and a play button
    bool transparent = false;
    float background[3] = {0.11f, 0.114f, 0.129f};
    float imageScale = 1;       // 0.1..1: smaller images make a shorter link
    int jpegQuality = 80;       // 30..100: colour is JPEG, transparency is kept exactly
};

struct SharePage {
    std::string file;
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

using JpegEncoder = std::function<bool(const uint8_t* rgba, int w, int h, int quality, std::vector<uint8_t>& out)>;

/**
 * The link's data before compression: "OSL1", the manifest length (uint32, little endian), the manifest JSON
 * {"v":1, "skeleton", "atlas", "options", "pages":[{"file","w","h","jpeg":bytes,"alpha":bytes}]}, then for every
 * page its JPEG (colour) and its alpha mask (w*h bytes, or nothing when the page is fully opaque).
 */
bool buildSharePayload(const std::string& skeletonJson, const std::string& atlasText, const std::vector<SharePage>& pages,
                       const ShareLinkOptions& options, const JpegEncoder& jpeg, std::vector<uint8_t>& out, std::string& error);

struct SharePayloadView {
    std::string manifest;
    std::vector<std::vector<uint8_t>> jpeg, alpha;
};
bool parseSharePayload(const std::vector<uint8_t>& payload, SharePayloadView& view);

std::string base64UrlEncode(const uint8_t* data, size_t size);
bool base64UrlDecode(const std::string& text, std::vector<uint8_t>& out);

/** baseUrl#o1.<base64url of the DEFLATE-compressed payload>. */
std::string shareLinkFromPayload(const std::string& baseUrl, const std::vector<uint8_t>& payload);
/** The payload back from a link (for tests and checks). */
bool payloadFromShareLink(const std::string& link, std::vector<uint8_t>& payload);

/** Area-average resize of straight-alpha RGBA, colours weighted by alpha. */
std::vector<uint8_t> resizeRgba(const std::vector<uint8_t>& src, int w, int h, int nw, int nh);
/** Gives fully transparent pixels the colour of their nearest visible neighbours, so JPEG leaves no dark fringes. */
void bleedTransparentColors(std::vector<uint8_t>& rgba, int w, int h);

} // namespace osteon
