// The Export dialog: data (JSON, web page), image (GIF, PNG, APNG, WEBP, JPEG, sprite sheet) and video (AVI, MOV, MP4) exports.
#include "AnimExport.h"
#include "App.h"
#include "ExportBackground.h"
#include "Icons.h"
#include "Mp4Writer.h"
#include "Progress.h"
#include "RigChecks.h"
#include "Util.h"
#include "VideoWriter.h"
#include <iomanip>
#include <sstream>
#include <windows.h>

namespace osteon {

// ---- rendering frames for the image and video exports ----

void Editor::renderFrames(const ExportRender& r, std::vector<std::vector<uint8_t>>& frames, int& w, int& h) {
    Skeleton s(doc.data);
    s.skin = doc.skin;
    s.updateCacheOrder();
    const Animation* a = r.anim >= 0 && r.anim < (int)doc.data.animations.size() ? &doc.data.animations[r.anim] : nullptr;
    const float fps = std::max(1.0f, r.fps);
    int total = r.currentPose || !a ? 1 : std::max(1, (int)std::floor(a->duration() * fps + 0.5f) + 1);
    int from = r.currentPose ? 0 : std::max(0, std::min(r.frameFrom, total - 1));
    int to = r.currentPose ? 0 : (r.frameTo < 0 ? total - 1 : std::max(from, std::min(r.frameTo, total - 1)));
    auto timeOf = [&](int i) { return r.currentPose ? r.poseTime : i / fps; };
    auto pose = [&](int i, float time) {
        s.setToSetupPose();
        if (a) applyAnimation(*a, s, time, time, false, nullptr, 1, MixBlend::Setup);
        s.time = time;
        s.updateWorldTransform(a ? Physics::Update : Physics::None);
        (void)i;
    };
    // Bounds over the frames that will be written.
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = from; i <= to; i++) {
        pose(i, timeOf(i));
        float a0, b0, a1, b1;
        if (s.bounds(a0, b0, a1, b1)) { x0 = std::min(x0, a0); y0 = std::min(y0, b0); x1 = std::max(x1, a1); y1 = std::max(y1, b1); }
    }
    if (x0 > x1) { x0 = y0 = -1; x1 = y1 = 1; }
    if (!r.tightCrop && doc.data.width > 0 && doc.data.height > 0) { // the skeleton's own box, widened to hold the pose
        x0 = std::min(x0, doc.data.x); y0 = std::min(y0, doc.data.y);
        x1 = std::max(x1, doc.data.x + doc.data.width); y1 = std::max(y1, doc.data.y + doc.data.height);
    }
    if (r.bgSource == 2 && r.fitToReferences) // the area holds the reference layers too
        for (const Document::ReferenceLayer& ref : doc.references) {
            ID3D11ShaderResourceView* srv = nullptr;
            float q[8];
            if (!ref.visible || ref.opacity <= 0 || !referenceQuad(ref, timeOf(from), srv, q)) continue;
            for (int c = 0; c < 4; c++) { x0 = std::min(x0, q[c * 2]); y0 = std::min(y0, q[c * 2 + 1]); x1 = std::max(x1, q[c * 2]); y1 = std::max(y1, q[c * 2 + 1]); }
        }
    float scale = r.scale;
    const float bw = std::max(1e-3f, x1 - x0), bh = std::max(1e-3f, y1 - y0);
    if (r.sizeMode == 1) scale = std::max(1, r.sizePx - r.pad * 2) / bw;        // fit a pixel width
    else if (r.sizeMode == 2) scale = std::max(1, r.sizePx - r.pad * 2) / bh;   // fit a pixel height
    if (r.fitW > 0 && r.fitH > 0) scale = std::min(std::max(1, r.fitW - r.pad * 2) / bw, std::max(1, r.fitH - r.pad * 2) / bh); // fit a box
    w = std::max(1, (int)std::ceil(bw * scale) + r.pad * 2);
    h = std::max(1, (int)std::ceil(bh * scale) + r.pad * 2);
    if (r.evenSize) { w += w & 1; h += h & 1; }
    const int k = std::max(1, std::min(4, r.supersample));
    frames.clear();
    if (!gfx.ensureTarget(exportRT, w * k, h * k)) { w = h = 0; return; } // too big for the graphics card: no frames
    RenderOptions opt;
    opt.background = false;
    opt.smoothing = r.smoothing;
    // A background picture: placed in the output frame (Fit / Fill / Stretch / Centre), drawn in world units.
    Image* bgPic = r.bgSource == 1 && !r.bgImage.empty() ? gfx.image(r.bgImage) : nullptr;
    float bgQuad[8] = {};
    if (bgPic) {
        const PixelRect p = placeBackground(bgPic->w, bgPic->h, w, h, (BackgroundFit)std::clamp(r.bgFit, 0, 3));
        const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
        auto wx = [&](float px) { return cx + (px - w * 0.5f) / scale; };
        auto wy = [&](float py) { return cy + (h * 0.5f - py) / scale; };
        const float q[8] = {wx(p.x), wy(p.y + p.h), wx(p.x), wy(p.y), wx(p.x + p.w), wy(p.y), wx(p.x + p.w), wy(p.y + p.h)}; // BL, TL, TR, BR
        std::copy(q, q + 8, bgQuad);
    }
    s.physics.assign(s.physics.size(), PhysicsConstraint());
    // Warm up: run the physics for a few steps before the first frame so it does not start from rest.
    for (int i = r.warmup; i >= 1; i--) pose(from, timeOf(from) - i / fps);
    frames.clear();
    for (int i = from; i <= to; i++) {
        pose(i, timeOf(i));
        // The window may have drawn since the last frame (an export with a progress bar): look both up again.
        if (!gfx.ensureTarget(exportRT, w * k, h * k)) { frames.clear(); w = h = 0; return; }
        if (bgPic) bgPic = gfx.image(r.bgImage);
        gfx.begin(exportRT, (x0 + x1) / 2, (y0 + y1) / 2, scale * k, opt);
        if (bgPic) gfx.drawImage(bgPic->srv, bgQuad, 1);
        if (r.bgSource == 2) drawReferencesAt(false, timeOf(i)); // as in the viewport, frame by frame
        if (r.drawImages) gfx.drawSkeleton(s, [this](const Attachment& at, int seq) { return doc.imagePathFor(at, seq); }, opt);
        if (r.bgSource == 2) drawReferencesAt(true, timeOf(i));
        gfx.end();
        std::vector<uint8_t> big = gfx.readback(exportRT), px;
        if (k == 1) px = std::move(big);
        else { // box filter down to the export size, weighting colours by alpha
            px.assign((size_t)w * h * 4, 0);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    float sr = 0, sg = 0, sb = 0, sa = 0;
                    for (int dy = 0; dy < k; dy++)
                        for (int dx = 0; dx < k; dx++) {
                            const uint8_t* q = &big[((size_t)(y * k + dy) * w * k + (x * k + dx)) * 4];
                            float al = q[3] / 255.0f;
                            sr += q[0] * al; sg += q[1] * al; sb += q[2] * al; sa += al;
                        }
                    uint8_t* o = &px[((size_t)y * w + x) * 4];
                    if (sa > 0) { o[0] = (uint8_t)(sr / sa); o[1] = (uint8_t)(sg / sa); o[2] = (uint8_t)(sb / sa); }
                    o[3] = (uint8_t)(255.0f * sa / (k * k));
                }
        }
        if (!r.transparent)
            for (size_t p = 0; p < px.size(); p += 4) {
                float al = px[p + 3] / 255.0f;
                px[p] = (uint8_t)(px[p] * al + r.bg.r * 255 * (1 - al));
                px[p + 1] = (uint8_t)(px[p + 1] * al + r.bg.g * 255 * (1 - al));
                px[p + 2] = (uint8_t)(px[p + 2] * al + r.bg.b * 255 * (1 - al));
                px[p + 3] = 255;
            }
        frames.push_back(std::move(px));
        reportProgress(frames.size(), (size_t)(to - from + 1));
    }
}

// ---- dialog state ----

namespace {

enum ExportKind { kJson, kBinary, kHtml, kGif, kPng, kApng, kWebp, kAwebp, kJpeg, kAvi, kMov, kWebm, kSheet, kLottie, kMp4, kKindCount }; // new kinds go at the end: saved settings store the number

struct Settings {
    int kind = kJson;
    int exportType = 1;           // 0 current pose, 1 animation, 2 all animations
    std::string folder, file;     // output folder (data, image sequences) and output file (GIF, video)
    int warmup = 1;
    bool renderImages = true;
    int smoothing = 8;            // 0 nearest, 1..10 bilinear 10%..100%
    int msaa = 0;                 // 0 none, 1 = 2x, 2 = 4x
    bool crop = true;
    int sizeMode = 0;             // 0 scale %, 1 width px, 2 height px
    int size = 100;
    bool range = false;
    int rangeFrom = 0, rangeTo = 30;
    int encoding = 0;
    bool transparent = true;
    float bg[3] = {0.2f, 0.2f, 0.2f};
    int compression = 6;
    bool openAfter = false;
    // JSON
    bool pretty = true, nonessential = true, cleanUp = false;
    float jsonScale = 1;
    bool v43 = false;
    char version43[16] = "4.3.26";
    // Web page
    bool webControls = true, webLoop = true, webTransparent = false;
    // Sprite sheet
    int sheetColumns = 0, sheetPadding = 2; // 0 columns = as square as possible
    bool sheetTrim = false, sheetDedupe = false, sheetPot = false, sheetCombine = false; // combine: all animations in one sheet
    int sheetPack = 0, sheetMaxSize = 0, sheetExtrude = 0, sheetFormat = 0;              // pack 0 grid 1 tight; max size 0 = no limit; format 0 JSON Hash 1 JSON Array
    // Background and MP4 sound
    int bgSource = 0;             // 0 transparent or colour (as `transparent` says), 1 a picture, 2 the reference layers
    std::string bgImage;
    int bgFit = 0;                // BackgroundFit
    bool fitToReferences = false;
    bool mp4Audio = true;
};

const char* kindName(int k) {
    static const char* n[] = {"JSON", "Binary", "HTML", "GIF", "PNG", "APNG", "WEBP", "AWEBP", "JPEG", "AVI", "MOV", "WEBM", "Sprite sheet", "Lottie", "MP4"};
    return n[k];
}

const char* kindExt(int k) {
    static const char* e[] = {".json", ".skel", ".html", ".gif", ".png", ".png", ".webp", ".webp", ".jpg", ".avi", ".mov", ".webm", ".png", ".json", ".mp4"};
    return e[k];
}

bool isVideo(int k) { return k == kAvi || k == kMov || k == kWebm || k == kMp4; }
bool isImage(int k) { return k == kGif || k == kPng || k == kApng || k == kWebp || k == kAwebp || k == kJpeg || k == kSheet; }
// Animated images: one file per animation, like videos.
bool isAnimFile(int k) { return k == kGif || k == kApng || k == kAwebp || k == kLottie; }

// Why a format cannot be chosen (empty = available).
std::string unavailable(int k) {
    switch (k) {
    case kWebm: return "WebM needs a VP8/VP9 encoder, which Osteon does not include.";
    case kMp4: return mp4EncoderAvailable() ? std::string() : std::string(tr("MP4 needs the Windows H.264 encoder, which this computer does not have (on Windows N, install the Media Feature Pack)."));
    default: return {};
    }
}

std::string settingsPath() { return joinPath(appDataDir(), "export_settings.txt"); }

std::string serialize(const Settings& s) {
    std::ostringstream o;
    o << s.kind << ' ' << s.exportType << ' ' << s.warmup << ' ' << s.renderImages << ' ' << s.smoothing << ' ' << s.msaa << ' ' << s.crop << ' '
      << s.sizeMode << ' ' << s.size << ' ' << s.range << ' ' << s.rangeFrom << ' ' << s.rangeTo << ' ' << s.encoding << ' ' << s.transparent << ' '
      << s.bg[0] << ' ' << s.bg[1] << ' ' << s.bg[2] << ' ' << s.compression << ' ' << s.openAfter << ' ' << s.pretty << ' ' << s.nonessential << ' '
      << s.cleanUp << ' ' << s.jsonScale << ' ' << s.v43 << ' ' << s.webControls << ' ' << s.webLoop << ' ' << s.webTransparent << ' ' << s.sheetColumns << ' ' << s.sheetPadding
      << ' ' << s.sheetTrim << ' ' << s.sheetPack << ' ' << s.sheetDedupe << ' ' << s.sheetPot << ' ' << s.sheetMaxSize << ' ' << s.sheetExtrude << ' ' << s.sheetFormat << ' ' << s.sheetCombine;
    o << ' ' << s.bgSource << ' ' << s.bgFit << ' ' << s.fitToReferences << ' ' << s.mp4Audio << ' ' << std::quoted(s.bgImage);
    return o.str();
}

bool deserialize(const std::string& text, Settings& s) {
    std::istringstream in(text);
    Settings t = s;
    int kind;
    if (!(in >> kind >> t.exportType >> t.warmup >> t.renderImages >> t.smoothing >> t.msaa >> t.crop >> t.sizeMode >> t.size >> t.range >> t.rangeFrom >>
          t.rangeTo >> t.encoding >> t.transparent >> t.bg[0] >> t.bg[1] >> t.bg[2] >> t.compression >> t.openAfter >> t.pretty >> t.nonessential >> t.cleanUp >>
          t.jsonScale >> t.v43))
        return false;
    bool webControls, webLoop, webTransparent; // added later: older settings files end before them
    if (in >> webControls >> webLoop >> webTransparent) { t.webControls = webControls; t.webLoop = webLoop; t.webTransparent = webTransparent; }
    int sheetColumns, sheetPadding;
    if (in >> sheetColumns >> sheetPadding) { t.sheetColumns = std::max(0, std::min(64, sheetColumns)); t.sheetPadding = std::max(0, std::min(32, sheetPadding)); }
    bool sheetTrim, sheetDedupe, sheetPot, sheetCombine; // sprite sheet packing options, added later
    int sheetPack, sheetMaxSize, sheetExtrude, sheetFormat;
    if (in >> sheetTrim >> sheetPack >> sheetDedupe >> sheetPot >> sheetMaxSize >> sheetExtrude >> sheetFormat >> sheetCombine) {
        t.sheetTrim = sheetTrim; t.sheetDedupe = sheetDedupe; t.sheetPot = sheetPot; t.sheetCombine = sheetCombine;
        t.sheetPack = std::max(0, std::min(1, sheetPack)); t.sheetMaxSize = std::max(0, std::min(8192, sheetMaxSize));
        t.sheetExtrude = std::max(0, std::min(4, sheetExtrude)); t.sheetFormat = std::max(0, std::min(1, sheetFormat));
    }
    int bgSource, bgFit; // backgrounds and MP4 sound, added later
    bool fitToReferences, mp4Audio;
    std::string bgImage;
    if (in >> bgSource >> bgFit >> fitToReferences >> mp4Audio >> std::quoted(bgImage)) {
        t.bgSource = std::max(0, std::min(2, bgSource)); t.bgFit = std::max(0, std::min(3, bgFit));
        t.fitToReferences = fitToReferences; t.mp4Audio = mp4Audio; t.bgImage = bgImage;
    }
    if (kind < 0 || kind >= kKindCount || !unavailable(kind).empty()) kind = kJson;
    t.kind = kind;
    t.exportType = std::max(0, std::min(2, t.exportType));
    t.msaa = std::max(0, std::min(2, t.msaa));
    t.smoothing = std::max(0, std::min(10, t.smoothing));
    t.compression = std::max(1, std::min(9, t.compression));
    t.size = std::max(1, std::min(20000, t.size));
    t.jsonScale = t.jsonScale > 0 ? t.jsonScale : 1;
    s = t;
    return true;
}

bool inputPath(const char* label, std::string& s) {
    char buf[1024];
    strncpy_s(buf, s.c_str(), _TRUNCATE);
    bool r = ImGui::InputText(label, buf, sizeof buf);
    if (r) s = buf;
    return r;
}


std::string resourceText(int id) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
    const char* p = g ? (const char*)LockResource(g) : nullptr;
    return p ? std::string(p, SizeofResource(nullptr, r)) : std::string();
}

} // namespace

void Editor::exportDialog() {
    ImGui::SetNextWindowSize(ImVec2(800 * uiScale, 650 * uiScale), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(760 * uiScale, 620 * uiScale), ImVec2(1e9f, 1e9f)); // tall enough for every format; an old saved layout cannot leave it too small
    if (!beginDialog(trWindow("Export"), &showExport, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) { ImGui::End(); return; }
    // A plain header instead of the title bar: the name on the left, a close button on the right.
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Export"));
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 24 * uiScale);
    if (iconOnlyButton("##expclose", Icon::Delete, false, 24 * uiScale, "Close")) showExport = false;
    ImGui::Separator();
    static Settings st;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        std::string text;
        if (readTextFile(settingsPath(), text)) deserialize(text, st);
    }
    std::string base = doc.projectPath.empty() ? "skeleton" : stripExtension(fileName(doc.projectPath));
    if (st.folder.empty()) st.folder = doc.projectPath.empty() ? (doc.imagesDir.empty() ? "" : parentDir(doc.imagesDir)) : parentDir(doc.projectPath);
    const float u = uiScale;

    // ---- left: the formats ----
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * u, 12 * u)); // inner margin: nothing touches the panel edge
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * u, 5 * u));
    ImGui::BeginChild("##exptypes", ImVec2(140 * u, -44 * u), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    bool firstSection = true;
    auto section = [&](const char* title) { if (!firstSection) ImGui::Dummy(ImVec2(0, 4 * u)); firstSection = false; ImGui::TextColored(uiHeading(), "%s", tr(title)); };
    auto choice = [&](int k) {
        std::string why = unavailable(k);
        ImGui::BeginDisabled(!why.empty());
        if (ImGui::RadioButton(tr(kindName(k)), st.kind == k)) {
            st.kind = k;
            st.encoding = 0;
            if (k == kJpeg) st.transparent = false;
            if (k == kAvi) st.transparent = false;
            if (k == kMov) st.transparent = true;
            if (k == kMp4) st.transparent = false;
        }
        ImGui::EndDisabled();
        if (!why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", why.c_str());
    };
    section(tr("Data"));
    choice(kJson); choice(kBinary); choice(kHtml);
    section(tr("Image"));
    for (int k : {kGif, kPng, kApng, kWebp, kAwebp, kJpeg, kSheet, kLottie}) choice(k);
    section(tr("Video"));
    for (int k : {kAvi, kMov, kMp4, kWebm}) choice(k);
    ImGui::EndChild();
    ImGui::SameLine();

    // ---- right: the options ----
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(24 * u, 12 * u));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * u, 8 * u));
    ImGui::BeginChild("##expopts", ImVec2(0, -44 * u), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar(2);
    const int kind = st.kind;
    const bool video = isVideo(kind), binary = kind == kBinary, json = kind == kJson || binary;
    const float labelW = 116 * u;
    const float contentX = ImGui::GetCursorPosX(); // the left edge inside the panel's padding: rows are measured from here
    auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        float tw = ImGui::CalcTextSize(text).x;
        ImGui::SetCursorPosX(contentX + std::max(0.0f, labelW - tw - 8 * u));
        ImGui::TextColored(uiVec(theme::kTextSecondary), "%s", text);
        ImGui::SameLine(contentX + labelW + 4 * u);
    };
    const char* title = kind == kMp4 ? "Export MP4 (H.264)" : kind == kMov ? "Export QuickTime MOV" : kind == kAvi ? "Export AVI" : kind == kBinary ? "Export Binary (.skel)" : kind == kJson ? "Export JSON" : kind == kGif ? "Export GIF"
                      : kind == kPng ? "Export PNG sequence" : kind == kJpeg ? "Export JPEG sequence" : kind == kWebp ? "Export WEBP sequence"
                      : kind == kAwebp ? "Export animated WEBP" : kind == kApng ? "Export APNG" : kind == kSheet ? "Export sprite sheet" : kind == kLottie ? "Export Lottie" : kind == kHtml ? "Export web page" : "Export";
    const float rowStart = ImGui::GetCursorPosX(), rowWidth = ImGui::GetContentRegionAvail().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(uiHeading(), "%s", title);
    // Defaults / Preview sit at the right edge of the options area.
    ImGui::SameLine(rowStart + rowWidth - (86 + 80 + 8) * u);
    if (iconButton("##expdef", Icon::Sync, tr("Defaults"), false, ImVec2(86 * u, 24 * u), "Reset these options")) { Settings keep = st; st = Settings(); st.kind = kind; st.folder = keep.folder; st.file.clear(); if (kind == kAvi || kind == kJpeg || kind == kMp4) st.transparent = false; }
    ImGui::SameLine();
    ImGui::BeginDisabled();
    iconButton("##exppreview", Icon::Play, tr("Preview"), false, ImVec2(80 * u, 24 * u), "Preview is not available");
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 4 * u));
    ImGui::PushItemWidth(-170 * u); // leaves room for the text after a slider and the buttons after a path

    std::string outPath;
    static std::string webAnimation;
    if (kind == kHtml) {
        label(tr("Output file:"));
        if (st.file.empty()) st.file = joinPath(st.folder, base + ".html");
        else if (extension(st.file) != ".html") st.file = stripExtension(st.file) + ".html";
        inputPath("##exphtml", st.file);
        ImGui::SameLine();
        if (ImGui::Button(tr("...##exphtmlf"))) {
            std::string f = saveFileDialog(hwnd, L"Web page (*.html)\0*.html\0All files\0*.*\0", L"html", st.file, L"Export file");
            if (!f.empty()) st.file = f;
        }
        label(tr("Animation:"));
        if (doc.data.findAnimation(webAnimation) < 0)
            webAnimation = doc.animation >= 0 && doc.animation < (int)doc.data.animations.size() ? doc.data.animations[doc.animation].name
                         : doc.data.animations.empty() ? std::string() : doc.data.animations[0].name;
        ImGui::SetNextItemWidth(220 * u);
        if (ImGui::BeginCombo("##expwebanim", webAnimation.empty() ? tr("Setup pose") : webAnimation.c_str())) {
            for (auto& a : doc.data.animations) if (ImGui::Selectable(a.name.c_str(), a.name == webAnimation)) webAnimation = a.name;
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("The animation the page starts with"));
        label(tr("Playback:"));
        ImGui::Checkbox(tr("Loop"), &st.webLoop);
        label(tr("Page:"));
        ImGui::Checkbox(tr("Show controls (animation, skin, play / pause)"), &st.webControls);
        label(tr("Background:"));
        ImGui::Checkbox(tr("Transparent"), &st.webTransparent);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("For putting the page inside another page (iframe)"));
        if (!st.webTransparent) { ImGui::SameLine(); ImGui::ColorEdit3("##expwebbg", st.bg, ImGuiColorEditFlags_NoInputs); }
        ImGui::Dummy(ImVec2(0, 2 * u));
        ImGui::TextWrapped("%s", tr("One .html file with the player, the skeleton and its images inside. Open it in any browser, send it, "
                           "or put it on a website: no other files and no server are needed. The skin is the one selected in the editor."));
    } else if (json) {
        label(tr("Output folder"));
        inputPath("##expfolder", st.folder);
        ImGui::SameLine();
        if (ImGui::Button(tr("...##expf"))) { std::string f = pickFolderDialog(hwnd, L"Export folder"); if (!f.empty()) st.folder = f; }
        if (!binary) {
            label(tr("Format"));
            ImGui::Checkbox(tr("Pretty print"), &st.pretty);
        }
        label(tr("Data"));
        ImGui::Checkbox(tr("Nonessential (bone colors, mesh edges, images path)"), &st.nonessential);
        label(tr("Clean up"));
        ImGui::Checkbox(tr("Animation clean-up (remove keys that repeat their neighbours)"), &st.cleanUp);
        label(tr("Scale"));
        ImGui::SetNextItemWidth(120 * u);
        ImGui::DragFloat("##expjs", &st.jsonScale, 0.01f, 0.01f, 100, "%.2f");
        if (!binary) {
            label(tr("Version"));
            if (ImGui::RadioButton(tr("Spine 4.2 (runtimes)"), !st.v43)) st.v43 = false;
            ImGui::SameLine();
            if (ImGui::RadioButton(tr("Spine 4.3 editor"), st.v43)) st.v43 = true;
            if (st.v43) { ImGui::SameLine(); ImGui::SetNextItemWidth(80 * u); ImGui::InputText("##expver", st.version43, sizeof st.version43); }
        } else {
            ImGui::Dummy(ImVec2(0, 2 * u));
            ImGui::TextWrapped("%s", tr("Compact binary data (4.2 layout), much smaller and faster to load than JSON. Experimental: Osteon's own runtimes "
                               "and tools read it back, but it has not been tested with other loaders. Slider constraints and 4.3 transform links are left out."));
        }
    } else {
        // Export type.
        label(tr("Export type:"));
        static const char* types[] = {"Current pose", "Animation", "All animations"};
        ImGui::SetNextItemWidth(160 * u);
        if (ImGui::BeginCombo("##exptype", tr(types[st.exportType]))) {
            for (int i = 0; i < 3; i++) if (ImGui::Selectable(tr(types[i]), st.exportType == i)) st.exportType = i;
            ImGui::EndCombo();
        }
        // Output: a file for GIF and video, a folder for image sequences.
        const bool singleFile = video || isAnimFile(kind);
        if (singleFile) {
            label(tr("Output file:"));
            // The JSON export writes <project>.json: a Lottie file gets a name of its own, so it never replaces it.
            const std::string lottie = "-lottie", standard = base + (kind == kLottie ? lottie : "") + kindExt(kind);
            if (st.file.empty()) st.file = joinPath(st.folder, standard);
            else if (extension(st.file) != kindExt(kind)) {
                std::string stem = stripExtension(st.file);
                if (stem.ends_with(base + lottie)) stem.resize(stem.size() - lottie.size());
                st.file = stem + kindExt(kind);
            }
            if (kind == kLottie && fileName(st.file) == base + kindExt(kind)) st.file = stripExtension(st.file) + lottie + kindExt(kind);
            inputPath("##expfile", st.file);
            ImGui::SameLine();
            if (ImGui::Button(tr("*##expdefault"))) st.file = joinPath(st.folder, standard);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Default file: next to the project"));
            ImGui::SameLine();
            if (ImGui::Button(tr("...##expfile"))) {
                std::wstring filter = widen(std::string(kindName(kind)) + " (*" + kindExt(kind) + ")") + L'\0' + widen(std::string("*") + kindExt(kind)) + L'\0' + L"All files" + L'\0' + L"*.*" + L'\0';
                std::string f = saveFileDialog(hwnd, filter.c_str(), widen(std::string(kindExt(kind)).substr(1)).c_str(), st.file, L"Export file");
                if (!f.empty()) st.file = f;
            }
        } else {
            label(tr("Output folder:"));
            inputPath("##expfolder", st.folder);
            ImGui::SameLine();
            if (ImGui::Button(tr("...##expf"))) { std::string f = pickFolderDialog(hwnd, L"Export folder"); if (!f.empty()) st.folder = f; }
        }
        label(tr("Warm up:"));
        sliderInt("##expwarm", &st.warmup, 0, 60, "%d");
        if (kind != kLottie) { // Lottie keeps the images themselves: nothing is rendered
        label(tr("Render:"));
        ImGui::Checkbox(tr("Images"), &st.renderImages);
        for (const char* off : {"Bones", "Others", "Selection", "Titles"}) {
            ImGui::SameLine();
            ImGui::BeginDisabled();
            bool no = false;
            ImGui::Checkbox(off, &no);
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(tr("Only images are rendered into exports"));
        }
        label(tr("Smoothing:"));
        sliderInt("##expsmooth", &st.smoothing, 0, 10, "%d");
        ImGui::SameLine();
        ImGui::TextDisabled(st.smoothing == 0 ? "Nearest" : "Bilinear %d%%", st.smoothing * 10);
        label(tr("Multisample AA:"));
        static const char* aa[] = {"None", "2x", "4x"};
        ImGui::SetNextItemWidth(80 * u);
        if (ImGui::BeginCombo("##expaa", tr(aa[st.msaa]))) {
            for (int i = 0; i < 3; i++) if (ImGui::Selectable(tr(aa[i]), st.msaa == i)) st.msaa = i;
            ImGui::EndCombo();
        }
        }
        label(tr("Viewport:"));
        ImGui::Checkbox(tr("Crop"), &st.crop);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Checked: the image is cropped tightly to the skeleton. Unchecked: the skeleton's own bounds are kept"));
        label(tr("Size:"));
        static const char* sizes[] = {"Scale", "Width", "Height"};
        ImGui::SetNextItemWidth(80 * u);
        if (ImGui::BeginCombo("##expsizemode", tr(sizes[st.sizeMode]))) {
            for (int i = 0; i < 3; i++) if (ImGui::Selectable(tr(sizes[i]), st.sizeMode == i)) { st.sizeMode = i; st.size = i == 0 ? 100 : 512; }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        sliderInt("##expsize", &st.size, 1, st.sizeMode == 0 ? 400 : 4096, "%d");
        label(tr("Frames:"));
        ImGui::Checkbox(tr("Range"), &st.range);
        if (st.range) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(70 * u);
            ImGui::InputInt("##exprf", &st.rangeFrom, 0);
            ImGui::SameLine();
            ImGui::TextDisabled(tr("to"));
            ImGui::SameLine();
            ImGui::SetNextItemWidth(70 * u);
            ImGui::InputInt("##exprt", &st.rangeTo, 0);
            st.rangeFrom = std::max(0, st.rangeFrom);
            st.rangeTo = std::max(st.rangeFrom, st.rangeTo);
        }
        ImGui::Separator();
        // Encoding: video only.
        const bool lossy = kind == kJpeg || (kind == kMov && st.encoding == 1) || (kind == kAvi && st.encoding == 1) || kind == kMp4;
        if (kind == kMp4) {
            label(tr("Encoding:"));
            ImGui::TextDisabled("H.264 / AAC");
        } else if (video) {
            label(tr("Encoding:"));
            const char* enc[2] = {kind == kMov ? "PNG" : "Uncompressed", kind == kMov ? "JPEG" : "MJPEG"};
            ImGui::SetNextItemWidth(130 * u);
            if (ImGui::BeginCombo("##expenc", enc[st.encoding])) {
                for (int i = 0; i < 2; i++) if (ImGui::Selectable(enc[i], st.encoding == i)) st.encoding = i;
                ImGui::EndCombo();
            }
        }
        if (kind != kLottie) {
        // Background: transparent where the format keeps alpha, a colour, a picture or the reference layers.
        const bool alphaOk = kind == kGif || kind == kPng || kind == kApng || kind == kWebp || kind == kAwebp || kind == kSheet || kind == kMov || kind == kAvi;
        const bool encodingHasAlpha = !video || st.encoding == 0; // JPEG frames have none: choosing Transparent picks the other encoding
        label(tr("Background:"));
        if (!alphaOk || !encodingHasAlpha) st.transparent = false;
        static const char* bgModes[] = {"Transparent", "Colour", "Image", "Reference layers"};
        const int bgMode = st.bgSource == 1 ? 2 : st.bgSource == 2 ? 3 : st.transparent ? 0 : 1;
        ImGui::SetNextItemWidth(150 * u);
        if (ImGui::BeginCombo("##expbgmode", tr(bgModes[bgMode]))) {
            for (int i = 0; i < 4; i++) {
                ImGui::BeginDisabled(i == 0 && !alphaOk);
                if (ImGui::Selectable(tr(bgModes[i]), bgMode == i)) { st.bgSource = i < 2 ? 0 : i - 1; st.transparent = i == 0; if (i == 0 && video) st.encoding = 0; }
                ImGui::EndDisabled();
                if (i == 0 && !alphaOk && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(tr("This encoding has no alpha channel: the background colour is used"));
            }
            ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Behind the character: nothing, a colour, a picture, or the reference layers as placed in the viewport"));
        if (bgMode != 0) {
            ImGui::SameLine();
            ImGui::ColorEdit3("##expbg", st.bg, ImGuiColorEditFlags_NoInputs);
            if (bgMode >= 2 && ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Fills what the picture or the layers do not cover"));
        }
        if (kind == kMp4) {
            label("");
            ImGui::TextDisabled("%s", tr("MP4 cannot be transparent."));
            ImGui::SameLine();
            if (ImGui::SmallButton(tr("Use a transparent MOV"))) { st.kind = kMov; st.encoding = 0; st.bgSource = 0; st.transparent = true; }
        }
        if (st.bgSource == 1) {
            label(tr("Picture:"));
            inputPath("##expbgimg", st.bgImage);
            ImGui::SameLine();
            if (ImGui::Button(tr("...##expbgimgf"))) {
                std::string f = openFileDialog(hwnd, L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp\0All files\0*.*\0", L"Background Image");
                if (!f.empty()) st.bgImage = f;
            }
            label(tr("Placement:"));
            static const char* fits[] = {"Fit", "Fill", "Stretch", "Centre"};
            static const char* fitTips[] = {"The whole picture, as large as fits", "Covers the whole frame; the overflow is cut off", "Exactly the frame, shape changed", "Actual size, centred"};
            ImGui::SetNextItemWidth(110 * u);
            if (ImGui::BeginCombo("##expbgfit", tr(fits[st.bgFit]))) {
                for (int i = 0; i < 4; i++) {
                    if (ImGui::Selectable(tr(fits[i]), st.bgFit == i)) st.bgFit = i;
                    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(fitTips[i]));
                }
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr(fitTips[st.bgFit]));
        } else if (st.bgSource == 2) {
            label("");
            ImGui::Checkbox(tr("Fit the frame to the background"), &st.fitToReferences);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Widens the exported area to hold the reference layers too. Off: the area follows the character"));
            if (doc.references.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", tr("No reference layers yet.")); }
        }
        }
        if (kind == kLottie) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("%s", tr("A Lottie JSON with the images inside, for websites and apps (lottie-web, LottieFiles, Android, iOS). Each image keeps its own layer and moves frame by frame. Tints that stay the same are kept; tints that keep changing and clipping are not. Bending meshes become a layer per triangle."));
            ImGui::PopTextWrapPos();
        }
        if (kind == kSheet) {
            label(tr("Pack:"));
            static const char* packs[] = {"Grid", "Tight"};
            ImGui::SetNextItemWidth(100 * u);
            if (ImGui::BeginCombo("##expsheetpack", tr(packs[st.sheetPack]))) {
                for (int i = 0; i < 2; i++) if (ImGui::Selectable(tr(packs[i]), st.sheetPack == i)) st.sheetPack = i;
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Grid: every frame in a cell of the same size. Tight: frames of different sizes packed closely, best with Trim"));
            ImGui::SameLine();
            ImGui::Checkbox(tr("Trim"), &st.sheetTrim);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Crops each frame to its visible pixels; the JSON keeps the offset and the original size so engines place it correctly"));
            ImGui::SameLine();
            ImGui::Checkbox(tr("Remove duplicates"), &st.sheetDedupe);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Identical frames are stored once; every frame name still points to its picture"));
            label(tr("Columns:"));
            ImGui::BeginDisabled(st.sheetPack == 1);
            sliderInt("##expsheetcols", &st.sheetColumns, 0, 64, st.sheetColumns == 0 ? tr("Auto") : "%d");
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Auto makes the sheet about as wide as it is tall"));
            label(tr("Padding:"));
            sliderInt("##expsheetpad", &st.sheetPadding, 0, 32, "%d px");
            label(tr("Extrude:"));
            sliderInt("##expsheetext", &st.sheetExtrude, 0, 4, "%d px");
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Repeats each frame's edge pixels outward so texture filtering does not pick up the neighbouring frames"));
            label(tr("Max size:"));
            static const int maxSizes[] = {0, 1024, 2048, 4096, 8192};
            int maxIndex = 0;
            for (int i = 0; i < 5; i++) if (maxSizes[i] == st.sheetMaxSize) maxIndex = i;
            ImGui::SetNextItemWidth(100 * u);
            if (ImGui::BeginCombo("##expsheetmax", maxIndex == 0 ? tr("No limit") : std::to_string(maxSizes[maxIndex]).c_str())) {
                for (int i = 0; i < 5; i++)
                    if (ImGui::Selectable(i == 0 ? tr("No limit") : std::to_string(maxSizes[i]).c_str(), maxIndex == i)) st.sheetMaxSize = maxSizes[i];
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("The largest sheet; frames that do not fit go on more sheets (name_2.png ...) and the first JSON lists the others"));
            ImGui::SameLine();
            ImGui::Checkbox(tr("Power of two"), &st.sheetPot);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Rounds each sheet's width and height up to a power of two (64, 128, 256 ...) for older GPUs and engines"));
            label(tr("Format:"));
            static const char* formats[] = {"JSON Hash", "JSON Array"};
            ImGui::SetNextItemWidth(120 * u);
            if (ImGui::BeginCombo("##expsheetfmt", tr(formats[st.sheetFormat]))) {
                for (int i = 0; i < 2; i++) if (ImGui::Selectable(tr(formats[i]), st.sheetFormat == i)) st.sheetFormat = i;
                ImGui::EndCombo();
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("JSON Hash: frames by name (PixiJS, Phaser 3). JSON Array: a list of frames, each with a filename field (Phaser 2, Cocos and others)"));
            if (st.exportType == 2) {
                label(tr("Animations:"));
                ImGui::Checkbox(tr("All in one sheet"), &st.sheetCombine);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("One sheet for every animation: frames are named animation_0000 ... and the JSON has one entry per animation"));
            }
            ImGui::PushTextWrapPos(0);
            ImGui::TextDisabled("%s", tr("One PNG and one JSON per animation. The JSON names every frame, its place on the sheet and its duration, in the format PixiJS, Phaser and most engines read."));
            ImGui::PopTextWrapPos();
        }
        if (video || kind == kJpeg) {
            label(tr("Compression:"));
            ImGui::BeginDisabled(!lossy);
            sliderInt("##expcomp", &st.compression, 1, 9, "%d");
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled(!lossy ? "Lossless" : st.compression <= 3 ? "Low" : st.compression <= 6 ? "Medium%s" : "High", st.compression == 6 ? " (default)" : "");
        }
        if (kind == kMp4) {
            label(tr("Audio:"));
            ImGui::Checkbox(tr("Audio track"), &st.mp4Audio);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Each animation's audio track, with its start frame and volume, as AAC sound"));
            const Document::AudioTrack* track = doc.audioTrack();
            ImGui::SameLine();
            ImGui::TextDisabled("%s", track && !track->mute ? fileName(track->path).c_str() : tr("None"));
        } else if (video) {
            label(tr("Audio:"));
            ImGui::SetNextItemWidth(90 * u);
            if (ImGui::BeginCombo("##expaudio", "None")) { ImGui::Selectable(tr("None"), true); ImGui::EndCombo(); }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Audio is not muxed into videos"));
        }
    }
    ImGui::PopItemWidth();
    ImGui::EndChild();

    // ---- problems that would make the export wrong ----
    {
        static double lastCheck = -1;
        static std::vector<Document::Problem> errors;
        if (ImGui::GetTime() - lastCheck > 1.0) {
            errors.clear();
            for (auto& p : doc.findProblems()) if (p.error) errors.push_back(p);
            lastCheck = ImGui::GetTime();
        }
        if (!errors.empty()) {
            ImGui::Separator();
            ImGui::TextColored(uiNote(ImVec4(1.0f, 0.45f, 0.4f, 1)), "%s", (std::to_string(errors.size()) + " " + tr("problem(s) to fix before exporting:")).c_str());
            for (size_t i = 0; i < errors.size() && i < 3; i++) ImGui::BulletText("%s", errors[i].text.c_str());
            if (errors.size() > 3) ImGui::BulletText("...");
            if (ImGui::SmallButton(tr("Show all in the Problems view"))) showProblems = true;
        }
    }

    // ---- things that will look different in a game or web page ----
    if (json || kind == kHtml) {
        const std::vector<std::string> missing = missingInGameRuntimes(doc.data);
        if (!missing.empty()) ImGui::Separator();
        ImGui::PushTextWrapPos(0);
        for (const std::string& m : missing) ImGui::TextColored(uiNote(ImVec4(1.0f, 0.8f, 0.35f, 1)), "%s", m.c_str());
        ImGui::PopTextWrapPos();
    }

    // ---- bottom bar ----
    ImGui::Separator();
    if (iconButton("##expsave", Icon::Save, tr("Save"), false, ImVec2(86 * u, 26 * u))) writeTextFile(settingsPath(), serialize(st));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Remember these export settings"));
    ImGui::SameLine();
    if (iconButton("##exploadbtn", Icon::Folder, tr("Load"), false, ImVec2(86 * u, 26 * u))) { std::string text; if (readTextFile(settingsPath(), text) && deserialize(text, st)) setStatus("Export settings loaded"); else setStatus("No saved export settings"); }
    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 2 * 98 * u - 3 * ImGui::GetStyle().ItemSpacing.x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemInnerSpacing.x - ImGui::CalcTextSize(tr("Open after export")).x); // Cancel ends at the right edge
    ImGui::Checkbox(tr("Open after export"), &st.openAfter);
    ImGui::SameLine();
    const bool canExport = unavailable(kind).empty();
    ImGui::BeginDisabled(!canExport);
    bool doExport = iconButton("##expgo", Icon::Export, tr("Export"), false, ImVec2(98 * u, 26 * u));
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (iconButton("##expcancel", Icon::Delete, tr("Cancel"), false, ImVec2(98 * u, 26 * u))) showExport = false;
    ImGui::End();
    if (!doExport) return;

    // ---- run ----
    std::string outDir = isVideo(kind) || isAnimFile(kind) || kind == kHtml ? parentDir(st.file) : st.folder;
    if (outDir.empty() || !makeDirs(outDir)) { setStatus("Choose a valid output location"); return; }
    if (st.bgSource == 1 && kind != kHtml && !json && kind != kLottie && !gfx.image(st.bgImage)) { setStatus("The background picture cannot be read: " + st.bgImage); return; }
    // The work gets its own copy of the settings and runs behind the progress window.
    runExport([this, st = Settings(st), webAnimation = std::string(webAnimation), kind, json, binary, base, outDir](ExportJob& job) {
        int& written = job.result.files;
        int& failed = job.result.failed;
        std::string problem; // why the last file failed, or a size warning
        std::string unwritten; // the first file that could not be written
        auto count = [&](bool ok, const std::string& path) {
            (ok ? written : failed)++;
            if (!ok && unwritten.empty()) unwritten = fileName(path);
        };
        auto warningText = [](const std::vector<std::string>& w) { return w.empty() ? std::string() : std::to_string(w.size()) + " warning(s): " + w[0]; };
        auto finish = [&](std::string note) {
            if (!written && !failed) failed = 1;
            if (!unwritten.empty() && note.empty())
                note = unwritten + " " + tr("could not be written. Is it open in another program, or is the disk full?");
            job.result.folder = outDir;
            job.result.note = note;
            setStatus(written ? "Exported " + std::to_string(written) + " file(s) to " + outDir + (note.empty() ? "" : ". Note: " + note)
                              : "Export failed" + (note.empty() ? std::string() : ": " + note));
        };
        if (kind == kHtml) {
            WebPageOptions o;
            o.title = base;
            o.animation = webAnimation;
            o.skin = doc.skin >= 0 && doc.skin < (int)doc.data.skins.size() ? doc.data.skins[doc.skin].name : std::string();
            o.loop = st.webLoop;
            o.controls = st.webControls;
            o.transparent = st.webTransparent;
            for (int i = 0; i < 3; i++) o.background[i] = st.bg[i];
            std::vector<std::string> runtime = {resourceText(303), resourceText(304)};
            std::string err;
            std::vector<std::string> warnings;
            if (runtime[0].empty() || runtime[1].empty()) err = "The web runtime is missing from this build of Osteon";
            else if (doc.exportWebPage(st.file, o, runtime, err, &warnings)) written = 1;
            finish(written ? warningText(warnings) : err);
            if (written && st.openAfter) openUrl(st.file);
            return;
        }
        if (json) {
            std::string err, path = joinPath(st.folder, base + (binary ? ".skel" : ".json"));
            std::vector<std::string> warnings;
            const bool ok = binary ? doc.exportBinary(path, st.nonessential, err, st.jsonScale, st.cleanUp, &warnings)
                                   : doc.exportJson(path, st.pretty, st.nonessential, err, st.v43 ? std::string(st.version43) : std::string("4.2.00"), st.jsonScale, st.cleanUp);
            count(ok, path);
            if (ok && !doc.stateMachine.states.empty()) count(!doc.exportStateMachine(path).empty(), stripExtension(path) + ".states.json"); // <name>.states.json next to it
            if (ok && !doc.ragdoll.empty()) count(!doc.exportRagdoll(path, st.jsonScale).empty(), stripExtension(path) + ".ragdoll.json");
            finish(ok ? warningText(warnings) : err);
            if (ok && st.openAfter) openInExplorer(st.folder);
            return;
        }
        std::vector<int> anims; // -1 = the setup pose
        bool currentPose = st.exportType == 0;
        if (doc.data.animations.empty()) anims = {-1};
        else if (st.exportType == 2) for (size_t i = 0; i < doc.data.animations.size(); i++) anims.push_back((int)i);
        else anims = {std::max(0, doc.animation)};
        if (currentPose && doc.mode == Mode::Setup) anims = {-1};
        // Sprite sheets: with "All in one sheet" every animation's frames are kept until the last one is rendered.
        const bool combineSheets = kind == kSheet && st.exportType == 2 && st.sheetCombine && anims.size() > 1;
        struct RenderedAnim {
            std::string name;
            std::vector<std::vector<uint8_t>> frames;
            int w = 0, h = 0;
        };
        std::vector<RenderedAnim> sheetAnims;
        float sheetFps = 30;
        SheetOptions sheetOpt;
        sheetOpt.columns = st.sheetColumns;
        sheetOpt.padding = st.sheetPadding;
        sheetOpt.trim = st.sheetTrim;
        sheetOpt.tight = st.sheetPack == 1;
        sheetOpt.dedupe = st.sheetDedupe;
        sheetOpt.pot = st.sheetPot;
        sheetOpt.maxSize = st.sheetMaxSize;
        sheetOpt.extrude = st.sheetExtrude;
        sheetOpt.arrayFormat = st.sheetFormat == 1;
        auto writeSheets = [&](const std::vector<SheetAnimation>& list, const std::string& fileBase, float fps) {
            for (const SpriteSheet& sheet : buildSpriteSheets(list, sheetOpt, fileBase, fps)) {
                if (!savePngFile(joinPath(st.folder, sheet.imageFile), sheet.w, sheet.h, sheet.rgba.data()) || !writeTextFile(joinPath(st.folder, sheet.jsonFile), sheet.json)) { count(false, sheet.imageFile); continue; }
                written += 2;
                if (st.sheetMaxSize > 0 && (sheet.w > st.sheetMaxSize || sheet.h > st.sheetMaxSize))
                    problem = sheet.imageFile + " is " + std::to_string(sheet.w) + " x " + std::to_string(sheet.h) + " px: a frame is bigger than the max size; lower the size";
                else if (sheet.w > 4096 || sheet.h > 4096)
                    problem = sheet.imageFile + " is " + std::to_string(sheet.w) + " x " + std::to_string(sheet.h) + " px; some engines and phones load at most 4096 px: lower the size or the frame range, or set a max size";
            }
        };
        for (size_t n = 0; n < anims.size(); n++) {
            const int ai = anims[n];
            // Each animation gets its share of the bar: first its frames are drawn, then they are written.
            const float from = (float)n / anims.size(), share = 1.0f / anims.size();
            job.now = (ai >= 0 ? doc.data.animations[ai].name : std::string(tr("Setup pose"))) + (anims.size() > 1 ? "  (" + std::to_string(n + 1) + " / " + std::to_string(anims.size()) + ")" : "");
            job.range(from, from + share * (kind == kLottie ? 1.0f : 0.6f));
            reportProgress(0, 1); // a chance for the window to draw
            if (kind == kLottie) {
                LottieOptions lo;
                lo.anim = ai;
                lo.currentPose = currentPose;
                lo.poseTime = doc.time;
                lo.scale = st.sizeMode == 0 ? st.size / 100.0f : 1;
                lo.sizeMode = st.sizeMode;
                lo.sizePx = st.size;
                lo.warmup = st.warmup;
                lo.frameFrom = st.range ? st.rangeFrom : 0;
                lo.frameTo = st.range ? st.rangeTo : -1;
                lo.tightCrop = st.crop;
                const std::string name = ai >= 0 ? doc.data.animations[ai].name : "setup";
                const std::string file = st.exportType == 2 ? joinPath(outDir, stripExtension(fileName(st.file)) + "_" + name + ".json") : st.file;
                std::string err;
                std::vector<std::string> warnings;
                if (doc.exportLottie(file, lo, err, &warnings)) {
                    written++;
                    for (const std::string& wtext : warnings)
                        if (problem.find(wtext) == std::string::npos) problem += (problem.empty() ? "" : "; ") + wtext;
                } else {
                    failed++;
                    problem = err;
                }
                continue;
            }
            ExportRender r;
            r.anim = ai;
            r.currentPose = currentPose;
            r.poseTime = doc.time;
            r.fps = doc.data.fps > 0 ? doc.data.fps : 30;
            r.scale = st.sizeMode == 0 ? st.size / 100.0f : 1;
            r.sizeMode = st.sizeMode;
            r.sizePx = st.size;
            r.transparent = st.bgSource == 0 && st.transparent;
            r.bgSource = st.bgSource;
            r.bgImage = st.bgImage;
            r.bgFit = st.bgFit;
            r.fitToReferences = st.fitToReferences;
            r.evenSize = kind == kMp4;
            r.bg = Color(st.bg[0], st.bg[1], st.bg[2], 1);
            r.warmup = st.warmup;
            r.frameFrom = st.range ? st.rangeFrom : 0;
            r.frameTo = st.range ? st.rangeTo : -1;
            r.smoothing = st.smoothing == 0 ? 0.0f : 1.0f;
            r.supersample = st.msaa == 0 ? 1 : st.msaa == 1 ? 2 : 4;
            r.drawImages = st.renderImages;
            r.tightCrop = st.crop;
            std::vector<std::vector<uint8_t>> frames;
            int w = 0, h = 0;
            renderFrames(r, frames, w, h);
            if (frames.empty()) {
                problem = "the graphics card could not render an image this big; lower the size or the supersampling";
                failed++;
                continue;
            }
            job.range(from + share * 0.6f, from + share);
            std::string name = ai >= 0 ? doc.data.animations[ai].name : "setup";
            auto fileFor = [&](const std::string& suffix) {
                if (st.exportType == 2 && (isVideo(kind) || isAnimFile(kind))) return joinPath(outDir, stripExtension(fileName(st.file)) + "_" + name + kindExt(kind));
                return st.file.empty() ? joinPath(outDir, name + suffix) : st.file;
            };
            const int fps = std::max(1, (int)std::lround(r.fps));
            const int quality = std::max(30, 100 - (st.compression - 1) * 7);
            if (kind == kAwebp) {
                count(saveAnimatedWebpFile(fileFor(".webp"), w, h, frames, std::max(1, (int)std::lround(1000.0f / r.fps))), fileFor(".webp"));
            } else if (kind == kPng || kind == kJpeg || kind == kWebp) {
                const bool jpeg = kind == kJpeg, webp = kind == kWebp;
                const char* ext = jpeg ? ".jpg" : webp ? ".webp" : ".png";
                for (size_t f = 0; f < frames.size(); f++) {
                    char suffix[32];
                    std::snprintf(suffix, sizeof suffix, "_%04zu%s", f, ext);
                    std::string p = joinPath(st.folder, name + (frames.size() > 1 ? std::string(suffix) : std::string(ext)));
                    bool ok = jpeg ? saveJpegFile(p, w, h, frames[f].data(), quality) : webp ? saveWebpFile(p, w, h, frames[f].data(), 100) : savePngFile(p, w, h, frames[f].data());
                    count(ok, p);
                    reportProgress(f + 1, frames.size());
                }
            } else if (kind == kApng) {
                std::vector<std::vector<uint8_t>> pngs(frames.size());
                bool ok = true;
                for (size_t f = 0; ok && f < frames.size(); f++) { ok = encodeImageBytes(ImageFormat::Png, w, h, frames[f].data(), 0, pngs[f]); reportProgress(f + 1, frames.size()); }
                uint16_t num = 1, den = 30;
                apngDelay(r.fps, num, den);
                std::vector<uint8_t> apng;
                std::string err = "a frame could not be encoded";
                if (ok && buildApng(pngs, num, den, apng, err) && writeTextFile(fileFor(".png"), std::string(apng.begin(), apng.end()))) written++;
                else if (ok && !apng.empty()) count(false, fileFor(".png"));
                else { failed++; problem = err; }
            } else if (kind == kSheet) {
                if (combineSheets) {
                    sheetFps = r.fps;
                    sheetAnims.push_back({name, std::move(frames), w, h});
                } else {
                    writeSheets({{name, &frames, w, h}}, name, r.fps);
                }
            } else if (kind == kGif) {
                count(saveGifFile(fileFor(".gif"), w, h, frames, std::max(2, (int)std::lround(100.0f / r.fps))), fileFor(".gif"));
            } else if (kind == kAvi) {
                FrameEncoder enc;
                if (st.encoding == 1) enc = [quality](const uint8_t* px, int fw, int fh, std::vector<uint8_t>& o) { return encodeImageBytes(ImageFormat::Jpeg, fw, fh, px, quality, o); };
                const bool alpha = r.transparent && !enc;
                if (!enc && (double)w * h * (alpha ? 4 : 3) * frames.size() > 4.0e9) { // the format counts bytes in 32 bits
                    failed++;
                    problem = fileName(fileFor(".avi")) + " would be over 4 GB, more than an AVI can hold; use MOV, or lower the size";
                } else {
                    count(writeAvi(fileFor(".avi"), w, h, fps, frames, enc, alpha), fileFor(".avi"));
                }
            } else if (kind == kMov) {
                const bool jpeg = st.encoding == 1;
                FrameEncoder enc = [jpeg, quality](const uint8_t* px, int fw, int fh, std::vector<uint8_t>& o) {
                    return encodeImageBytes(jpeg ? ImageFormat::Jpeg : ImageFormat::Png, fw, fh, px, quality, o);
                };
                count(writeMov(fileFor(".mov"), w, h, fps, frames, enc, jpeg ? "jpeg" : "png ", !jpeg && r.transparent), fileFor(".mov"));
            } else if (kind == kMp4) {
                Mp4Options mo;
                mo.bitrate = mp4Bitrate(w, h, fps, st.compression);
                auto track = ai >= 0 && !currentPose && st.mp4Audio ? doc.audioTracks.find(name) : doc.audioTracks.end();
                if (track != doc.audioTracks.end() && !track->second.mute && !track->second.path.empty()) {
                    // The video starts at the first exported frame; the sound starts `offset` seconds into the animation.
                    const float afps = std::max(1.0f, r.fps);
                    const int total = std::max(1, (int)std::floor(doc.data.animations[ai].duration() * afps + 0.5f) + 1);
                    mo.audioPath = track->second.path;
                    mo.audioStart = std::max(0, std::min(r.frameFrom, total - 1)) / afps - track->second.offset;
                    mo.volume = track->second.volume;
                }
                std::string err, note;
                if (writeMp4(fileFor(".mp4"), w, h, fps, frames, mo, err, &note)) { written++; if (!note.empty()) problem = note; }
                else { failed++; problem = err; }
            }
        }
        if (combineSheets && !sheetAnims.empty()) {
            std::vector<SheetAnimation> list;
            for (const RenderedAnim& a : sheetAnims) list.push_back({a.name, &a.frames, a.w, a.h});
            writeSheets(list, base, sheetFps);
        }
        finish(problem);
        if (written && st.openAfter) openInExplorer(outDir);
    });
}

} // namespace osteon
