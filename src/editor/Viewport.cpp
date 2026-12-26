// The main editor viewport: rendering, overlays (bones, gizmos, meshes), picking and tools.
#include "App.h"
#include "Geometry.h"
#include "Icons.h"
#include "OnionSkin.h"
#include "Hitboxes.h"
#include "RigTemplates.h"
#include "imgui_internal.h"

namespace osteon {

static const char* const kShearMeshNote = "The image is a mesh now, so it can lean";

static ImU32 toU32(const Color& c, float a = 1) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, c.a * a)); }
static const ImU32 kSelect = IM_COL32(90, 210, 255, 255);
static const ImU32 kSelectFill = IM_COL32(90, 210, 255, 90);

static float dist(ImVec2 a, ImVec2 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

static void dottedPolygon(ImDrawList* dl, const std::vector<ImVec2>& p, ImU32 col, float dash, float gap, float th);

int Editor::pickBone(ImVec2 s) {
    if (!showBones || !selectBones) return -1;
    int best = -1;
    float bestD = 8;
    for (int i = (int)doc.sk.bones.size() - 1; i >= 0; i--) {
        const Bone& b = doc.sk.bones[i];
        if (!b.active || !boneVisible(i) || !doc.data.bones[i].selectable) continue;
        ImVec2 o = toScreen({b.worldX, b.worldY});
        float len = doc.data.bones[i].length;
        bool iconBone = !isDefaultBoneIcon(doc.data.bones[i].icon);
        float d = dist(o, s) - (iconBone ? 6 * uiScale : 2); // origins win over segments; an icon is a larger target
        if (len > 0 && !iconBone) {
            ImVec2 t = toScreen(b.localToWorld({len, 0}));
            d = std::min(d, distToSegment({s.x, s.y}, {o.x, o.y}, {t.x, t.y}));
        }
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

// Whether a slot's image shows something at `at` or within a few pixels of it on the screen.
bool Editor::pixelNear(int si, const Attachment& a, const std::vector<float>& v, Vec2 at) {
    const Image* im = gfx.image(doc.imagePathFor(a, doc.sk.slots[si].sequenceIndex));
    if (!im || im->w <= 0 || im->h <= 0) return true; // no picture: its shape is all there is
    auto opaque = [&](float u, float w) {
        const int x = (int)std::floor(u * im->w), y = (int)std::floor(w * im->h);
        return x >= 0 && y >= 0 && x < im->w && y < im->h && im->rgba[((size_t)y * im->w + x) * 4 + 3] >= 16;
    };
    // The triangle p0 p1 p2 with these UVs: the UV at a point, by its share of each corner.
    auto lookup = [&](Vec2 p, const float* p0, const float* p1, const float* p2, const float* t0, const float* t1, const float* t2, bool inside) {
        const float d = (p1[0] - p0[0]) * (p2[1] - p0[1]) - (p2[0] - p0[0]) * (p1[1] - p0[1]);
        if (std::fabs(d) < 1e-9f) return false;
        const float b = ((p.x - p0[0]) * (p2[1] - p0[1]) - (p2[0] - p0[0]) * (p.y - p0[1])) / d;
        const float c = ((p1[0] - p0[0]) * (p.y - p0[1]) - (p.x - p0[0]) * (p1[1] - p0[1])) / d;
        if (inside && (b < 0 || c < 0 || b + c > 1)) return false;
        return opaque(t0[0] + b * (t1[0] - t0[0]) + c * (t2[0] - t0[0]), t0[1] + b * (t1[1] - t0[1]) + c * (t2[1] - t0[1]));
    };
    const Attachment* g = &a;
    if (a.type == AttachmentType::LinkedMesh) g = doc.data.findAttachment(doc.data.findSkin(a.parentSkin), si, a.parentMesh);
    const float r = 3 * uiScale / zoom; // thin art is easier to hit
    static const float around[9][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}, {-0.7f, -0.7f}};
    for (const float* o : around) {
        const Vec2 p{at.x + o[0] * r, at.y + o[1] * r};
        if (a.type == AttachmentType::Region) {
            static const float bl[2] = {0, 1}, tl[2] = {0, 0}, tr[2] = {1, 0};
            if (v.size() >= 8 && lookup(p, &v[2], &v[4], &v[0], tl, tr, bl, false)) return true;
        } else if (g) {
            for (size_t t = 0; t + 2 < g->triangles.size(); t += 3) {
                const size_t i = (size_t)g->triangles[t] * 2, j = (size_t)g->triangles[t + 1] * 2, k = (size_t)g->triangles[t + 2] * 2;
                if (std::max({i, j, k}) + 1 >= std::min(v.size(), g->uvs.size())) continue;
                if (lookup(p, &v[i], &v[j], &v[k], &g->uvs[i], &g->uvs[j], &g->uvs[k], true)) return true;
            }
        }
    }
    return false;
}

int Editor::pickSlot(ImVec2 s) {
    if (!showImages || !selectImages || doc.tool == Tool::Pose) return -1; // Pose only picks bones
    Vec2 w = toWorld(s);
    std::vector<float> v;
    int behind = -1; // the first image whose box is here, but see-through at this spot: taken only when nothing shows here
    for (int k = (int)doc.sk.drawOrder.size() - 1; k >= 0; k--) {
        int si = doc.sk.drawOrder[k];
        if (!slotVisible(si) || doc.data.slots[si].locked) continue;
        const Slot& slot = doc.sk.slots[si];
        const Attachment* a = doc.sk.attachmentFor(slot);
        if (!a || !a->selectable) continue; // Select unchecked: this attachment cannot be picked
        if (!doc.sk.worldVertices(slot, *a, v)) continue;
        bool hit = false;
        if (a->type == AttachmentType::Region) hit = pointInPolygon(w.x, w.y, v);
        else if (a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh) {
            const Attachment* g = a;
            if (a->type == AttachmentType::LinkedMesh) g = doc.data.findAttachment(doc.data.findSkin(a->parentSkin), si, a->parentMesh);
            for (size_t t = 0; g && !hit && t + 2 < g->triangles.size(); t += 3) {
                auto side = [&](int from, int to) {
                    const float *p = &v[(size_t)g->triangles[t + from] * 2], *q = &v[(size_t)g->triangles[t + to] * 2];
                    return (q[0] - p[0]) * (w.y - p[1]) - (q[1] - p[1]) * (w.x - p[0]);
                };
                const float x = side(0, 1), y = side(1, 2), z = side(2, 0);
                hit = (x >= 0 && y >= 0 && z >= 0) || (x <= 0 && y <= 0 && z <= 0);
            }
        } else if (showOthers && selectOthers && (a->type == AttachmentType::BoundingBox || a->type == AttachmentType::Clipping)) {
            if (pointInPolygon(w.x, w.y, v)) return si;
        }
        if (!hit) continue;
        if (pixelNear(si, *a, v, w)) return si;
        if (behind < 0) behind = si;
    }
    return behind;
}

void Editor::dropStaleHover() {
    if (hoverBone >= (int)std::min(doc.sk.bones.size(), doc.data.bones.size())) hoverBone = -1;
    if (hoverSlot >= (int)std::min(doc.sk.slots.size(), doc.data.slots.size())) hoverSlot = -1;
}

void Editor::viewport() {
    dropStaleHover();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    const bool shown = ImGui::Begin(trWindow("Viewport"), nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    if (!shown) { // another tab covers it: its tool panels are windows of their own and must not show on top of that tab
        vpHovered = false;
        drag = Drag();
        ImGui::End();
        return;
    }
    vpOrigin = ImGui::GetCursorScreenPos();
    vpSize = ImGui::GetContentRegionAvail();
    if (vpSize.x < 4 || vpSize.y < 4) { ImGui::End(); return; }
    // Wait until docking has settled the viewport size before fitting.
    static ImVec2 lastSize;
    // Setup and Animate give the canvas different room: a character that was in view whole stays so.
    static Mode seenMode = doc.mode;
    static int still = 0; // frames the size has not changed, after a switch
    static bool keepWhole = false;
    if (seenMode != doc.mode) { seenMode = doc.mode; keepWhole = wholeInView(lastSize); still = 0; }
    bool sizeStable = std::fabs(lastSize.x - vpSize.x) < 1 && std::fabs(lastSize.y - vpSize.y) < 1;
    lastSize = vpSize;
    if (fitRequested && sizeStable && ImGui::GetFrameCount() > 3) { zoomToFit(false); fitRequested = keepWhole = false; }
    still = sizeStable ? still + 1 : 0;
    if (keepWhole && still >= 4) { if (!wholeInView(vpSize)) zoomToFit(); keepWhole = false; }
    stepView();

    RenderOptions opt = renderOptions();
    auto imagePath = [this](const Attachment& a, int seq) { return doc.imagePathFor(a, seq); };
    // Pixel grid: the figure is drawn at one pixel for each unit, then enlarged as it is. Zoomed out there is nothing to enlarge.
    const bool pixels = gPrefs.pixelGrid && zoom > 1 && showImages;
    const float pxX = std::floor(camX), pxY = std::floor(camY);
    if (pixels) {
        gfx.ensureTarget(pixelRT, (int)std::ceil(vpSize.x / zoom / 2 + 2) * 2, (int)std::ceil(vpSize.y / zoom / 2 + 2) * 2);
        RenderOptions figure = opt;
        figure.background = false;
        gfx.begin(pixelRT, pxX, pxY, 1, figure);
        gfx.drawSkeleton(doc.sk, imagePath, figure);
        gfx.end();
        opt.smoothing = 0;
    }
    gfx.ensureTarget(viewRT, (int)vpSize.x, (int)vpSize.y, gPrefs.msaa);
    gfx.begin(viewRT, camX, camY, zoom, opt);
    if (showAxes) { // under everything: the images cover the lines
        const float light = (opt.bgA.r + opt.bgA.g + opt.bgA.b) / 3;
        const Color line = light > 0.1f ? Color(0, 0, 0, 0.8f) : Color(1, 1, 1, 0.3f); // black would not show on a black background
        const int wide = std::max(1, (int)uiScale);
        gfx.drawAxis(false, 0, wide, line);
        gfx.drawAxis(true, 0, wide, line);
    }
    drawReferences(false);
    if (ghosting && doc.mode == Mode::Animate && doc.currentAnimation()) {
        Skeleton ghost(doc.data);
        ghost.skin = doc.skin;
        ghost.updateCacheOrder();
        OnionOptions oo;
        oo.count = ghostFrames; oo.step = ghostStep; oo.atKeys = ghostAtKeys; oo.fps = doc.data.fps;
        oo.before = ghostSides != 2; oo.after = ghostSides != 1; oo.loop = doc.loop;
        std::vector<OnionGhost> ghosts = onionGhosts(*doc.currentAnimation(), doc.time, oo);
        // Farthest first, so the nearer (stronger) ghosts are drawn on top.
        std::stable_sort(ghosts.begin(), ghosts.end(), [](const OnionGhost& a, const OnionGhost& b) { return a.distance > b.distance; });
        for (const OnionGhost& gh : ghosts) {
            ghost.setToSetupPose();
            applyAnimation(*doc.currentAnimation(), ghost, gh.time, gh.time, false, nullptr, 1, MixBlend::Setup);
            ghost.updateWorldTransform(Physics::Pose);
            RenderOptions g = opt;
            g.alphaScale = ghostAlpha * (1 - (gh.distance - 1) / (float)std::max(1, ghostFrames));
            g.tint = gh.direction < 0 ? ghostBefore : ghostAfter;
            gfx.drawSkeleton(ghost, imagePath, g);
        }
    }
    if (pixels) {
        const float hw = pixelRT.w / 2.0f, hh = pixelRT.h / 2.0f;
        const float quad[8] = {pxX - hw, pxY - hh, pxX - hw, pxY + hh, pxX + hw, pxY + hh, pxX + hw, pxY - hh};
        gfx.drawImage(pixelRT.srv, quad, 1);
    } else if (showImages) gfx.drawSkeleton(doc.sk, imagePath, opt);
    drawReferences(true);
    drawImageOutlines();
    gfx.end();
    ImGui::Image((ImTextureID)viewRT.srv, vpSize);
    vpHovered = ImGui::IsItemHovered();

    // Accept images dragged from the tree's Images node.
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("OSTEON_IMAGE")) {
            std::string name((const char*)p->Data, p->DataSize);
            Vec2 w = toWorld(ImGui::GetMousePos());
            doc.checkpoint("New attachment");
            int bone = doc.selectedBones().empty() ? 0 : doc.selectedBones().back();
            int si = doc.createSlot(bone, fileName(name));
            doc.updatePose();
            doc.addRegionAttachment(si, name, w);
            doc.selection = {{SelType::Attachment, si, name}};
        }
        ImGui::EndDragDropTarget();
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(vpOrigin, ImVec2(vpOrigin.x + vpSize.x, vpOrigin.y + vpSize.y), true);
    const bool bonesOn = showBones;
    decltype(doc.selection) chosen;
    if (ragTest) { showBones = false; chosen.swap(doc.selection); } // only the character while it falls: no bones, no handles
    drawOverlay(dl);
    if (ragTest) chosen.swap(doc.selection);
    showBones = bonesOn;
    drawRagdoll(dl);
    drawReferenceBox(dl);
    viewportInput();
    settlePose();
    objectContextMenu();
    settlePose();
    // Mode label, top-left, as in Spine: a figure icon (standing for Setup, running for Animate) and the
    // mode name; a click toggles the mode (Ctrl+Tab too).
    {
        bool setup = doc.mode == Mode::Setup;
        ImVec4 tint = setup ? (gLightUi ? ImVec4(0.16f, 0.16f, 0.17f, 1) : ImVec4(0.78f, 0.79f, 0.82f, 1)) : uiVec(theme::kAccentSoft);
        ImGui::SetCursorScreenPos(ImVec2(vpOrigin.x + 10 * uiScale, vpOrigin.y + 8 * uiScale));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, uiRaisedHi());
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, gLightUi ? ImVec4(0, 0, 0, 0.14f) : theme::vec(theme::hex(theme::kPressed)));
        ImGui::PushStyleColor(ImGuiCol_Text, tint);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
        ImGui::SetWindowFontScale(1.35f);
        float iconSz = ImGui::GetTextLineHeight() * 1.1f;
        std::string label = std::string("      ") + (setup ? "SETUP" : "ANIMATE"); // room for the icon
        if (ImGui::Button(label.c_str())) doc.setMode(setup ? Mode::Animate : Mode::Setup);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(setup ? "Setup mode: click (or Ctrl+Tab) to animate" : "Animate mode: click (or Ctrl+Tab) for setup");
        ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        drawIcon(dl, setup ? Icon::Skeleton : Icon::Animations, ImVec2(mn.x + 8 * uiScale + iconSz / 2, (mn.y + mx.y) / 2), iconSz,
                 ImGui::ColorConvertFloat4ToU32(tint));
        ImGui::SetWindowFontScale(1);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(4);
    }
    if (doc.mode == Mode::Animate && doc.currentAnimation()) {
        ImGui::SetCursorScreenPos(ImVec2(vpOrigin.x + 18 * uiScale, vpOrigin.y + 44 * uiScale));
        ImGui::TextColored(uiVec(theme::kTextSecondary), "%s   frame %d", doc.currentAnimation()->name.c_str(), (int)std::round(doc.time * doc.data.fps));
    }
    // Compensation silently changes what a bone edit does (children or images stay behind), so while it is on
    // the viewport says so; a click turns it off.
    if (doc.mode == Mode::Setup && (doc.boneCompensation || doc.imageCompensation)) {
        std::string note = doc.boneCompensation && doc.imageCompensation ? "Bone + image compensation ON: child bones and this bone's images stay in place"
                         : doc.boneCompensation ? "Bone compensation ON: child bones stay in place"
                                                : "Image compensation ON: this bone's images stay in place";
        note += "  (click to turn off)";
        ImGui::SetCursorScreenPos(ImVec2(vpOrigin.x + 18 * uiScale, vpOrigin.y + 44 * uiScale));
        ImGui::PushStyleColor(ImGuiCol_Button, gLightUi ? ImVec4(1.0f, 0.86f, 0.62f, 1) : ImVec4(0.42f, 0.24f, 0.04f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, gLightUi ? ImVec4(1.0f, 0.80f, 0.50f, 1) : ImVec4(0.55f, 0.31f, 0.05f, 1));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, gLightUi ? ImVec4(0.95f, 0.72f, 0.40f, 1) : ImVec4(0.62f, 0.35f, 0.06f, 1));
        ImGui::PushStyleColor(ImGuiCol_Text, gLightUi ? ImVec4(0.45f, 0.22f, 0.0f, 1) : ImVec4(1.0f, 0.78f, 0.40f, 1));
        if (ImGui::Button(note.c_str())) doc.boneCompensation = doc.imageCompensation = false;
        ImGui::PopStyleColor(4);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Compensation is set with the Bone / Img buttons in the toolbar");
    }
    if (bindMode) {
        const char* msg = "Bind: click each bone to bind to the mesh (Space/Esc finishes)";
        ImGui::SetCursorScreenPos(ImVec2(vpOrigin.x + vpSize.x / 2 - ImGui::CalcTextSize(msg).x / 2, vpOrigin.y + 10 * uiScale));
        ImGui::TextColored(uiNote(ImVec4(1, 0.8f, 0.3f, 1)), "%s", msg);
    }
    if (picking()) {
        const char* msg = pickParent ? "Click the new parent bone (Esc cancels)"
                        : pickConstraint == 1 ? "Click the IK target bone, or empty space for a new target (Esc cancels)" : "Click the transform target bone (Esc cancels)";
        ImGui::SetCursorScreenPos(ImVec2(vpOrigin.x + vpSize.x / 2 - ImGui::CalcTextSize(msg).x / 2, vpOrigin.y + 10 * uiScale));
        ImGui::TextColored(uiNote(ImVec4(1, 0.8f, 0.3f, 1)), "%s", msg);
    }
    viewportToolbar();
    startHints();
    dropStaleHover(); // what was just clicked may have removed it
    drawHoverChip(dl);
    dl->PopClipRect();
    ImGui::End();
}

void Editor::drawOverlay(ImDrawList* dl) {
    const SkeletonData& d = doc.data;
    const Skeleton& sk = doc.sk;
    ImVec2 o = toScreen({0, 0});
    if (showRulers) {
        // Rulers along the top and left edges, in world units, with the mouse position marked in red.
        const float u = uiScale, rw = 18 * u;
        const ImU32 bg = uiG(theme::hex(theme::kPanel)), tick = uiCol(theme::kTick), text = uiG(theme::hex(theme::kTextSecondary)), edge = uiG(theme::hex(theme::kBorder));
        Vec2 a = toWorld(vpOrigin), b = toWorld(ImVec2(vpOrigin.x + vpSize.x, vpOrigin.y + vpSize.y));
        // A 1-2-5 step so the labelled ticks sit at least ~70 px apart.
        float major = 1;
        {
            static const float mult[3] = {1, 2, 5};
            float decade = 0.001f;
            bool found = false;
            for (int guard = 0; guard < 24 && !found; guard++, decade *= 10)
                for (float m : mult) if (decade * m * zoom >= 70 * u) { major = decade * m; found = true; break; }
        }
        float minor = major / (major / std::pow(10.0f, std::floor(std::log10(major))) == 2.0f ? 4.0f : 5.0f);
        dl->AddRectFilled(vpOrigin, ImVec2(vpOrigin.x + vpSize.x, vpOrigin.y + rw), bg);
        dl->AddRectFilled(vpOrigin, ImVec2(vpOrigin.x + rw, vpOrigin.y + vpSize.y), bg);
        dl->AddLine(ImVec2(vpOrigin.x, vpOrigin.y + rw), ImVec2(vpOrigin.x + vpSize.x, vpOrigin.y + rw), edge);
        dl->AddLine(ImVec2(vpOrigin.x + rw, vpOrigin.y), ImVec2(vpOrigin.x + rw, vpOrigin.y + vpSize.y), edge);
        auto label = [&](float val) { char s[32]; std::snprintf(s, sizeof s, "%g", std::round(val * 1000) / 1000); return std::string(s); };
        // Top ruler (x).
        for (float x = std::floor(a.x / minor) * minor; x <= b.x; x += minor) {
            float sx = toScreen({x, 0}).x;
            if (sx < vpOrigin.x + rw || sx > vpOrigin.x + vpSize.x) continue;
            bool isMajor = std::fabs(std::fmod(std::fabs(x) + major * 0.5f, major) - major * 0.5f) < minor * 0.01f;
            dl->AddLine(ImVec2(sx, vpOrigin.y + (isMajor ? 3 * u : 11 * u)), ImVec2(sx, vpOrigin.y + rw), tick);
            if (isMajor) dl->AddText(ImVec2(sx + 3 * u, vpOrigin.y + 1), text, label(x).c_str());
        }
        // Left ruler (y), its numbers turned to read upwards like Spine's.
        for (float y = std::floor(b.y / minor) * minor; y <= a.y; y += minor) {
            float sy = toScreen({0, y}).y;
            if (sy < vpOrigin.y + rw || sy > vpOrigin.y + vpSize.y) continue;
            bool isMajor = std::fabs(std::fmod(std::fabs(y) + major * 0.5f, major) - major * 0.5f) < minor * 0.01f;
            dl->AddLine(ImVec2(vpOrigin.x + (isMajor ? 3 * u : 11 * u), sy), ImVec2(vpOrigin.x + rw, sy), tick);
            if (isMajor) {
                std::string s = label(y);
                int v0 = dl->VtxBuffer.Size;
                const ImVec2 base(vpOrigin.x + 40 * u, vpOrigin.y + 40 * u); // drawn inside the clip rectangle, then turned
                dl->AddText(base, text, s.c_str());
                for (int k = v0; k < dl->VtxBuffer.Size; k++) { // a quarter turn, so the number reads from bottom to top
                    ImVec2 p = dl->VtxBuffer[k].pos;
                    dl->VtxBuffer[k].pos = ImVec2(vpOrigin.x + 1 + (p.y - base.y), sy - 3 * u - (p.x - base.x));
                }
            }
        }
        // The corner, and the mouse position.
        dl->AddRectFilled(vpOrigin, ImVec2(vpOrigin.x + rw, vpOrigin.y + rw), uiG(theme::hex(theme::kPanel)));
        ImVec2 m = ImGui::GetIO().MousePos;
        if (vpHovered) {
            dl->AddLine(ImVec2(m.x, vpOrigin.y), ImVec2(m.x, vpOrigin.y + rw), IM_COL32(235, 70, 70, 255), 1.5f);
            dl->AddLine(ImVec2(vpOrigin.x, m.y), ImVec2(vpOrigin.x + rw, m.y), IM_COL32(235, 70, 70, 255), 1.5f);
        }
    }

    std::vector<float> v;
    int selSlot = -1;
    Attachment* selAtt = selectedAttachment(&selSlot);
    // Weights heat map: shown on every weighted mesh the bones selected in the Bones list influence.
    const bool heatShown = doc.tool == Tool::Weights && showHeat && !weightBones.empty();
    const std::vector<int> heatBones(weightBones.begin(), weightBones.end());
    // Other attachments and the selected attachment's outline.
    for (int si : sk.drawOrder) {
        const Slot& slot = sk.slots[si];
        if (!sk.bones[slot.bone].active || !d.slots[si].visible) continue;
        const Attachment* a = sk.attachmentFor(slot);
        if (!a || !sk.worldVertices(slot, *a, v)) continue;
        bool slotSel = doc.isSelected({SelType::Slot, si, ""}) || (selSlot == si && selAtt && selAtt->name == a->name);
        auto poly = [&](ImU32 col, float th) {
            for (size_t i = 0; i + 1 < v.size(); i += 2) {
                size_t j = (i + 2) % v.size();
                dl->AddLine(toScreen({v[i], v[i + 1]}), toScreen({v[j], v[j + 1]}), col, th);
            }
        };
        switch (a->type) {
        case AttachmentType::Region:
            if (slotSel && v.size() >= 8) { // its box, with stronger corners
                poly(IM_COL32(90, 210, 255, 200), 1.2f);
                for (size_t i = 0; i < 4; i++) {
                    const ImVec2 c = toScreen({v[i * 2], v[i * 2 + 1]});
                    for (size_t j : {(i + 1) % 4, (i + 3) % 4}) {
                        const ImVec2 o = toScreen({v[j * 2], v[j * 2 + 1]});
                        const float len = dist(c, o), t = len > 0 ? std::min(14 * uiScale / len, 0.25f) : 0;
                        dl->AddLine(c, ImVec2(c.x + (o.x - c.x) * t, c.y + (o.y - c.y) * t), kSelect, 2.6f);
                    }
                }
            }
            break;
        case AttachmentType::Mesh:
        case AttachmentType::LinkedMesh: {
            const Attachment* g = a->type == AttachmentType::LinkedMesh ? d.findAttachment(d.findSkin(a->parentSkin), si, a->parentMesh) : a;
            const bool wireOnly = !slotSel && a->wireframe; // Wireframe: vertices and edges show even when the mesh is not selected
            if (heatShown && g && g->isWeighted() && v.size() >= (size_t)g->vertexCount() * 2) {
                // Heat map: every visible weighted mesh the selected bones influence, blue (none) to red (full).
                std::vector<float> heat = vertexWeightsFor(*g, heatBones, slot.bone);
                if (std::any_of(heat.begin(), heat.end(), [](float w) { return w > 1e-4f; })) {
                    const ImVec2 white = dl->_Data->TexUvWhitePixel;
                    for (size_t t = 0; t + 2 < g->triangles.size(); t += 3) {
                        int ids[3] = {g->triangles[t], g->triangles[t + 1], g->triangles[t + 2]};
                        if (ids[0] >= g->vertexCount() || ids[1] >= g->vertexCount() || ids[2] >= g->vertexCount()) continue;
                        dl->PrimReserve(3, 3);
                        unsigned base = dl->_VtxCurrentIdx;
                        for (int c = 0; c < 3; c++) dl->PrimWriteVtx(toScreen({v[ids[c] * 2], v[ids[c] * 2 + 1]}), white, weightHeatColor(heat[ids[c]], 0.7f));
                        dl->PrimWriteIdx((ImDrawIdx)base); dl->PrimWriteIdx((ImDrawIdx)(base + 1)); dl->PrimWriteIdx((ImDrawIdx)(base + 2));
                    }
                }
            }
            if (!g || (!slotSel && !wireOnly)) break;
            // A selected mesh always shows its dots; the Edit Mesh modes only change what a click does.
            bool editing = selSlot == si && (meshMode != MeshMode::Off || slotSel);
            ImU32 wire = editing ? ImGui::ColorConvertFloat4ToU32(meshTriColor) : IM_COL32(90, 210, 255, 90);
            // Inner triangle edges are dashed; the outer hull stays solid.
            auto isHullEdge = [&](int i0, int i1) {
                if (i0 >= g->hullLength || i1 >= g->hullLength) return false;
                int d = std::abs(i0 - i1);
                return d == 1 || d == g->hullLength - 1;
            };
            if (meshDim && editing && meshMode != MeshMode::Off) // Dim: darken the mesh image
                for (size_t t = 0; t + 2 < g->triangles.size(); t += 3)
                    dl->AddTriangleFilled(toScreen({v[g->triangles[t] * 2], v[g->triangles[t] * 2 + 1]}), toScreen({v[g->triangles[t + 1] * 2], v[g->triangles[t + 1] * 2 + 1]}),
                                          toScreen({v[g->triangles[t + 2] * 2], v[g->triangles[t + 2] * 2 + 1]}), IM_COL32(0, 0, 0, 130));
            for (size_t t = 0; meshTriangles && t + 2 < g->triangles.size(); t += 3)
                for (int e = 0; e < 3; e++) {
                    int i0 = g->triangles[t + e], i1 = g->triangles[t + (e + 1) % 3];
                    ImVec2 p0 = toScreen({v[i0 * 2], v[i0 * 2 + 1]}), p1 = toScreen({v[i1 * 2], v[i1 * 2 + 1]});
                    if (isHullEdge(i0, i1)) dl->AddLine(p0, p1, wire);
                    else dottedPolygon(dl, {p0, p1}, wire, 6 * uiScale, 4 * uiScale, 1.2f);
                }
            for (int h = 0; h < g->hullLength; h++) {
                int j = (h + 1) % g->hullLength;
                dl->AddLine(toScreen({v[h * 2], v[h * 2 + 1]}), toScreen({v[j * 2], v[j * 2 + 1]}), meshMode != MeshMode::Off ? ImGui::ColorConvertFloat4ToU32(meshHullColor) : (wireOnly ? wire : kSelect), 1.5f); // hull edges while editing
            }
            const bool weightsShown = doc.tool == Tool::Weights && g->isWeighted();
            if (weightsShown) {
                // ---- Weights view: overlay and pies, in each bone's colour (as in the Bones list). ----
                std::vector<int> bound = boundBones(*g);
                auto colorOf = [&](int bone) {
                    size_t idx = std::find(bound.begin(), bound.end(), bone) - bound.begin();
                    return weightPaletteColor(idx);
                };
                const bool hasBoneSel = !weightBones.empty();
                // Each vertex's influences: (bone, weight).
                std::vector<std::vector<std::pair<int, float>>> inf(g->vertexCount());
                {
                    size_t bi = 0, vi = 0;
                    for (int k = 0; k < g->vertexCount() && bi < g->bones.size(); k++) {
                        int n = g->bones[bi++];
                        for (int q = 0; q < n; q++, vi += 3) inf[k].push_back({g->bones[bi++], g->vertices[vi + 2]});
                    }
                }
                auto isSel = [&](int k) { return std::find(meshSelection.begin(), meshSelection.end(), k) != meshSelection.end(); };
                if (showOverlay && !heatShown) { // the heat map replaces the overlay
                    // Fill the mesh with the blend of its bones' colours; with Selected, unselected bones go black.
                    auto blend = [&](int k) {
                        float r = 0, gg = 0, b = 0;
                        for (auto& [bone, w] : inf[k]) {
                            ImU32 c = (showSelectedOnly && hasBoneSel && !weightBones.count(bone)) ? IM_COL32(0, 0, 0, 255) : colorOf(bone);
                            r += w * (float)(c & 0xFF); gg += w * (float)((c >> 8) & 0xFF); b += w * (float)((c >> 16) & 0xFF);
                        }
                        return IM_COL32((int)r, (int)gg, (int)b, 175);
                    };
                    const ImVec2 white = dl->_Data->TexUvWhitePixel;
                    for (size_t t = 0; t + 2 < g->triangles.size(); t += 3) {
                        int ids[3] = {g->triangles[t], g->triangles[t + 1], g->triangles[t + 2]};
                        if (ids[0] >= g->vertexCount() || ids[1] >= g->vertexCount() || ids[2] >= g->vertexCount()) continue;
                        dl->PrimReserve(3, 3);
                        unsigned base = dl->_VtxCurrentIdx;
                        for (int c = 0; c < 3; c++) dl->PrimWriteVtx(toScreen({v[ids[c] * 2], v[ids[c] * 2 + 1]}), white, blend(ids[c]));
                        dl->PrimWriteIdx((ImDrawIdx)base); dl->PrimWriteIdx((ImDrawIdx)(base + 1)); dl->PrimWriteIdx((ImDrawIdx)(base + 2));
                    }
                }
                for (int k = 0; k < g->vertexCount(); k++) {
                    ImVec2 p = toScreen({v[k * 2], v[k * 2 + 1]});
                    bool vs = isSel(k);
                    // Selected: only pies for the selected vertices and the vertices weighted to the selected bones.
                    bool pieShown = showPies;
                    if (pieShown && showSelectedOnly) {
                        bool onSelBone = false;
                        for (auto& [bone, w] : inf[k]) onSelBone |= weightBones.count(bone) && w > 0;
                        pieShown = vs || (hasBoneSel && onSelBone);
                    }
                    if (pieShown) {
                        float r = (vs ? 9.0f : 6.0f) * uiScale, a0 = -1.5707963f;
                        for (auto& [bone, w] : inf[k]) {
                            float span = 6.2831853f * w;
                            if (span < 1e-3f) continue;
                            // A slice wider than half a circle is drawn in two halves (the fill needs convex shapes).
                            for (float s = 0; s < span - 1e-4f; s += 3.1f) {
                                float s1 = std::min(span, s + 3.1f);
                                dl->PathClear();
                                dl->PathLineTo(p);
                                dl->PathArcTo(p, r, a0 + s, a0 + s1, 12);
                                dl->PathFillConvex(colorOf(bone));
                            }
                            a0 += span;
                        }
                        dl->AddCircle(p, r, IM_COL32(0, 0, 0, 200), 24);
                    } else dl->AddCircleFilled(p, 2.5f * uiScale, IM_COL32(255, 255, 255, 200));
                    if (vs) dl->AddCircle(p, 11 * uiScale, IM_COL32(255, 200, 40, 255), 24, 2.0f);
                    int nInf = 0; // influence limit: flag vertices with more bones than allowed
                    for (auto& [bone, w] : inf[k]) nInf += w > 1e-3f;
                    if (nInf > pruneMaxBones) dl->AddCircle(p, 8 * uiScale, IM_COL32(255, 50, 50, 255), 24, 2.5f);
                }
            } else if (wireOnly) {
                for (int k = 0; k < g->vertexCount(); k++) dl->AddCircleFilled(toScreen({v[k * 2], v[k * 2 + 1]}), 2.5f, IM_COL32(255, 255, 255, 140));
            } else if (editing) {
                // Soft move: a ring shows the radius and the dots that will follow take on the selected colour.
                std::vector<float> follow;
                if ((meshSoft || ImGui::GetIO().KeyShift) && selSlot == si && meshMode != MeshMode::Delete && meshMode != MeshMode::New) {
                    const bool dragging = drag.active && drag.kind == 5 && (int)drag.softWorld.size() >= g->vertexCount() * 2;
                    int c = dragging ? drag.grabbed : -1;
                    if (!drag.active && vpHovered)
                        for (int k = 0; k < g->vertexCount(); k++)
                            if (dist(toScreen({v[k * 2], v[k * 2 + 1]}), ImGui::GetMousePos()) < 7) c = k;
                    if (c >= 0 && c < g->vertexCount()) {
                        const std::vector<float>& from = dragging ? drag.softWorld : v;
                        const bool inSel = std::find(meshSelection.begin(), meshSelection.end(), c) != meshSelection.end();
                        follow = softFactors(from, inSel ? meshSelection : std::vector<int>{c});
                        dl->AddCircle(toScreen({v[c * 2], v[c * 2 + 1]}), softRadiusWorld(from) * zoom, ImGui::ColorConvertFloat4ToU32(ImVec4(meshSelColor.x, meshSelColor.y, meshSelColor.z, 0.55f)), 64, 1.5f);
                    }
                }
                auto blend = [&](float f) {
                    const ImVec4 &d0 = meshDotColor, &d1 = meshSelColor;
                    return ImGui::ColorConvertFloat4ToU32(ImVec4(d0.x + (d1.x - d0.x) * f, d0.y + (d1.y - d0.y) * f, d0.z + (d1.z - d0.z) * f, d0.w + (d1.w - d0.w) * f));
                };
                std::vector<char> chosen(g->vertexCount(), 0);
                for (int k : meshSelection) if (k >= 0 && k < (int)chosen.size()) chosen[k] = 1;
                const int hull = std::min(g->type == AttachmentType::Mesh ? g->hullLength : 0, g->vertexCount());
                for (int k = 0; k < g->vertexCount(); k++) {
                    ImVec2 p = toScreen({v[k * 2], v[k * 2 + 1]});
                    float size = 3.5f;
                    if (k < hull) { // a finely traced outline seen from far away: smaller dots, so they do not hide it
                        const int before = (k + hull - 1) % hull, after = (k + 1) % hull;
                        const float gap = std::min(dist(p, toScreen({v[before * 2], v[before * 2 + 1]})), dist(p, toScreen({v[after * 2], v[after * 2 + 1]})));
                        size = std::clamp(gap * 0.4f, 1.5f, 3.5f);
                    }
                    const float f = chosen[k] ? 1.0f : k < (int)follow.size() ? follow[k] : 0.0f, r = size + f * (4.5f - size);
                    dl->AddCircleFilled(p, r, blend(f));
                    dl->AddCircle(p, r, IM_COL32(0, 0, 0, 200));
                }
                if (meshMode == MeshMode::New && selSlot == si) { // the hull being placed
                    const Bone& sb = doc.sk.bones[d.slots[si].bone];
                    for (size_t k = 0; k < newHull.size(); k++) {
                        ImVec2 p = toScreen(sb.localToWorld(newHull[k]));
                        if (k > 0) dl->AddLine(toScreen(sb.localToWorld(newHull[k - 1])), p, IM_COL32(70, 210, 235, 255), 1.5f);
                        else if (newHull.size() >= 3) dl->AddCircle(p, 8 * uiScale, IM_COL32(255, 200, 40, 255), 16, 1.5f); // click it to close
                        dl->AddCircleFilled(p, 4.5f, k == 0 ? IM_COL32(255, 200, 40, 255) : IM_COL32(255, 255, 255, 240));
                    }
                    if (!newHull.empty() && vpHovered) dl->AddLine(toScreen(sb.localToWorld(newHull.back())), ImGui::GetIO().MousePos, IM_COL32(70, 210, 235, 120), 1.0f);
                }
            }
            break;
        }
        case AttachmentType::BoundingBox:
        case AttachmentType::Clipping:
            if (showOthers) poly(slotSel ? kSelect : toU32(a->color), slotSel ? 2.0f : 1.0f);
            // Boxes overlay: hitboxes / hurtboxes / pushboxes filled in their colour, whenever the slot shows them (any mode).
            if (showBoxes && a->type == AttachmentType::BoundingBox && v.size() >= 6 && boxKindOf(a->name, d.slots[si].name) != BoxKind::None) {
                std::vector<ImVec2> pts;
                for (size_t i = 0; i + 1 < v.size(); i += 2) pts.push_back(toScreen({v[i], v[i + 1]}));
                dl->AddConcavePolyFilled(pts.data(), (int)pts.size(), toU32(a->color, 0.28f));
                if (!showOthers) dl->AddPolyline(pts.data(), (int)pts.size(), toU32(a->color, 0.9f), ImDrawFlags_Closed, 1.5f);
            }
            break;
        case AttachmentType::Path:
            if (showOthers) {
                ImU32 col = slotSel ? kSelect : toU32(a->color);
                size_t n = v.size() / 2;
                // Vertices are [in, point, out] triples; draw each cubic between consecutive points.
                if (n < 3) break;
                size_t curves = a->closed ? n / 3 : n / 3 - 1;
                for (size_t c = 0; c < curves; c++) {
                    size_t p0 = c * 3 + 1, h0 = c * 3 + 2, h1 = (c * 3 + 3) % n, p1 = (c * 3 + 4) % n;
                    dl->AddBezierCubic(toScreen({v[p0 * 2], v[p0 * 2 + 1]}), toScreen({v[h0 * 2], v[h0 * 2 + 1]}),
                                       toScreen({v[h1 * 2], v[h1 * 2 + 1]}), toScreen({v[p1 * 2], v[p1 * 2 + 1]}), col, 2);
                }
                if (slotSel) {
                    // Points as squares, their handles as lines ending in small circles (the first point is green: click it to close the path).
                    ImU32 hcol = IM_COL32(255, 255, 255, 130);
                    for (size_t c = 0; c + 2 < n; c += 3) {
                        ImVec2 pin = toScreen({v[c * 2], v[c * 2 + 1]}), pt = toScreen({v[(c + 1) * 2], v[(c + 1) * 2 + 1]}), pout = toScreen({v[(c + 2) * 2], v[(c + 2) * 2 + 1]});
                        bool hasIn = a->closed || c > 0, hasOut = a->closed || c + 3 < n;
                        if (hasIn) { dl->AddLine(pt, pin, hcol, 1.0f); dl->AddCircle(pin, 3.5f, IM_COL32(255, 255, 255, 220), 12, 1.3f); }
                        if (hasOut) { dl->AddLine(pt, pout, hcol, 1.0f); dl->AddCircle(pout, 3.5f, IM_COL32(255, 255, 255, 220), 12, 1.3f); }
                        float r = 4.5f;
                        ImU32 fill = c == 0 ? IM_COL32(110, 230, 120, 255) : IM_COL32(255, 255, 255, 255);
                        dl->AddRectFilled(ImVec2(pt.x - r, pt.y - r), ImVec2(pt.x + r, pt.y + r), fill);
                        dl->AddRect(ImVec2(pt.x - r, pt.y - r), ImVec2(pt.x + r, pt.y + r), IM_COL32(0, 0, 0, 200));
                    }
                    // Create: a dot follows the mouse, and a preview of the next curve, before you click to place the point.
                    if (meshMode == MeshMode::Create && doc.mode == Mode::Setup && !a->isWeighted() && vpHovered && !drag.active && n >= 6) {
                        ImVec2 mouse = ImGui::GetIO().MousePos;
                        const int pts = (int)n / 3;
                        auto sp = [&](size_t k) { return toScreen({v[k * 2], v[k * 2 + 1]}); };
                        // Over the first point of an open path: a ring (clicking closes it). Over the curve: a dot on it (clicking inserts a point).
                        bool overFirst = !a->closed && pts >= 3 && dist(sp(1), mouse) < 9 * uiScale;
                        bool overPoint = false;
                        for (int k = 0; k < pts; k++) overPoint |= dist(sp(k * 3 + 1), mouse) < 9 * uiScale;
                        ImVec2 onCurve{0, 0};
                        bool overCurve = false;
                        if (!overPoint) {
                            float bestD = 8 * uiScale;
                            const int curves = a->closed ? pts : pts - 1;
                            for (int c = 0; c < curves && !overCurve; c++) {
                                int a0 = c, b0 = (c + 1) % pts;
                                for (int st = 1; st < 24; st++) {
                                    float t = st / 24.0f, uu = 1 - t;
                                    float w0 = uu * uu * uu, w1 = 3 * uu * uu * t, w2 = 3 * uu * t * t, w3 = t * t * t;
                                    size_t i0 = a0 * 3 + 1, i1 = a0 * 3 + 2, i2 = b0 * 3, i3 = b0 * 3 + 1;
                                    ImVec2 q = toScreen({w0 * v[i0 * 2] + w1 * v[i1 * 2] + w2 * v[i2 * 2] + w3 * v[i3 * 2], w0 * v[i0 * 2 + 1] + w1 * v[i1 * 2 + 1] + w2 * v[i2 * 2 + 1] + w3 * v[i3 * 2 + 1]});
                                    float d = dist(q, mouse);
                                    if (d < bestD) { bestD = d; onCurve = q; overCurve = true; }
                                }
                            }
                        }
                        if (overFirst) dl->AddCircle(sp(1), 9 * uiScale, IM_COL32(110, 230, 120, 255), 20, 2.0f);
                        else if (overCurve) {
                            dl->AddCircleFilled(onCurve, 5 * uiScale, IM_COL32(255, 190, 60, 255), 16);
                            dl->AddCircle(onCurve, 5 * uiScale, IM_COL32(0, 0, 0, 200), 16);
                        } else if (!overPoint) {
                            // The next curve, from the end of the path to the mouse, and the dot where the point will go.
                            if (!a->closed) {
                                size_t last = (size_t)(pts - 1) * 3;
                                dl->AddBezierCubic(sp(last + 1), sp(last + 2), mouse, mouse, IM_COL32(110, 200, 255, 150), 1.5f);
                            }
                            dl->AddCircleFilled(mouse, 4.5f * uiScale, IM_COL32(110, 200, 255, 230), 16);
                            dl->AddCircle(mouse, 4.5f * uiScale, IM_COL32(0, 0, 0, 200), 16);
                        }
                    }
                }
            }
            break;
        case AttachmentType::Point:
            if (showOthers) {
                ImVec2 p = toScreen({v[0], v[1]});
                ImU32 col = slotSel ? kSelect : toU32(a->color);
                dl->AddCircle(p, 6, col, 0, 2);
                float r = a->rotation;
                const Bone& b = sk.bones[slot.bone];
                Vec2 dir = b.localToWorld({a->x + cosDeg(r) * 20 / zoom, a->y + sinDeg(r) * 20 / zoom});
                dl->AddLine(p, toScreen(dir), col, 2);
            }
            break;
        }
        if (showOtherNames && showOthers && !v.empty() &&
            (a->type == AttachmentType::BoundingBox || a->type == AttachmentType::Clipping || a->type == AttachmentType::Path || a->type == AttachmentType::Point))
            dl->AddText(toScreen({v[0], v[1]}), IM_COL32(255, 255, 255, 210), a->name.c_str());
        if ((showImageNames || a->showName) && (a->type == AttachmentType::Region || a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh)) {
            float cx = 0, cy = 0;
            for (size_t i = 0; i + 1 < v.size(); i += 2) { cx += v[i]; cy += v[i + 1]; }
            int n = (int)v.size() / 2;
            if (n) dl->AddText(toScreen({cx / n, cy / n}), IM_COL32(255, 255, 255, 200), a->name.c_str());
        }
    }

    // IK constraint guides.
    for (size_t i = 0; i < d.ik.size(); i++) {
        if (!showBones) break;
        const auto& c = d.ik[i];
        const Bone& end = sk.bones[c.bones.back()];
        Vec2 tip = end.localToWorld({d.bones[c.bones.back()].length, 0});
        const Bone& t = sk.bones[c.target];
        bool sel = doc.isSelected({SelType::Ik, (int)i, ""});
        dl->AddLine(toScreen(tip), toScreen({t.worldX, t.worldY}), sel ? kSelect : IM_COL32(255, 90, 90, 160), 1);
        ImVec2 tp = toScreen({t.worldX, t.worldY});
        dl->AddCircle(tp, 9, sel ? kSelect : IM_COL32(255, 90, 90, 220), 0, 2);
        dl->AddLine(ImVec2(tp.x - 12, tp.y), ImVec2(tp.x + 12, tp.y), IM_COL32(255, 90, 90, 220));
        dl->AddLine(ImVec2(tp.x, tp.y - 12), ImVec2(tp.x, tp.y + 12), IM_COL32(255, 90, 90, 220));
    }

    // Shown only with the Create tool, so bones made from the tree's New... don't show it.
    // Parent guide, as in Spine: for each selected bone that has a parent, a dashed red line from the bone's origin to its
    // parent's origin (the bone itself is the child end) with an arrow pointing at the parent. A root bone, or no selection,
    // shows nothing. It is a drawing only: it reads the hierarchy and world transforms and changes nothing.
    if (showBones && doc.tool == Tool::Create) {
        const ImU32 gcol = IM_COL32(255, 90, 70, 220);
        for (auto [sb, par] : doc.selectedParentLinks()) {
            if (sb >= (int)sk.bones.size() || par >= (int)sk.bones.size()) continue;
            ImVec2 a = toScreen({sk.bones[sb].worldX, sk.bones[sb].worldY});
            ImVec2 b = toScreen({sk.bones[par].worldX, sk.bones[par].worldY});
            float len = dist(a, b);
            if (len < 1) continue;
            ImVec2 dir((b.x - a.x) / len, (b.y - a.y) / len);
            const float dash = 7 * uiScale, gap = 5 * uiScale; // screen-space, so it reads at any zoom
            for (float t = 0; t < len; t += dash + gap) {
                float t2 = std::min(t + dash, len);
                dl->AddLine(ImVec2(a.x + dir.x * t, a.y + dir.y * t), ImVec2(a.x + dir.x * t2, a.y + dir.y * t2), gcol, 1.5f);
            }
            if (len > 24 * uiScale) { // arrow at the middle, pointing from the child towards the parent
                ImVec2 m((a.x + b.x) / 2, (a.y + b.y) / 2);
                float h = 6 * uiScale;
                ImVec2 tip(m.x + dir.x * h, m.y + dir.y * h);
                ImVec2 l(m.x - dir.x * h + dir.y * h * 0.7f, m.y - dir.y * h - dir.x * h * 0.7f);
                ImVec2 r(m.x - dir.x * h - dir.y * h * 0.7f, m.y - dir.y * h + dir.x * h * 0.7f);
                dl->AddTriangleFilled(tip, l, r, gcol);
            }
        }
    }

    // With the Weights tool, the bones bound to the selected mesh are drawn in their colours from the Bones list.
    std::map<int, ImU32> weightBoneColors;
    if (doc.tool == Tool::Weights) {
        int wsi = -1;
        Attachment* wa = selectedAttachment(&wsi);
        if (wa && wa->type == AttachmentType::Mesh) {
            std::vector<int> bound = boundBones(*wa);
            for (size_t k = 0; k < bound.size(); k++) weightBoneColors[bound[k]] = weightPaletteColor(k);
            for (int b : bindPending) if (!weightBoneColors.count(b)) weightBoneColors[b] = IM_COL32(255, 200, 60, 255); // Bind mode: clicked so far
        }
    }

    // Bones. Bone icons are collected and drawn last, above the gizmos, so a selected icon is never hidden by its own gizmo.
    struct IconDraw { std::string name; ImVec2 p; float size; ImU32 col; };
    std::vector<IconDraw> iconDraws;
    const float bs = gPrefs.boneScale / 100.0f; // Settings > Viewport > Bone scale
    const std::vector<char> constrained = doc.constrainedBones();
    if (showBones) {
        for (size_t i = 0; i < sk.bones.size(); i++) {
            const Bone& b = sk.bones[i];
            if (!b.active || !boneVisible((int)i)) continue;
            const BoneData& bd = d.bones[i];
            bool sel = doc.isSelected({SelType::Bone, (int)i, ""});
            bool pend = doc.pending.count((int)i) > 0;
            // While picking a parent, the hovered bone is the candidate: amber, so it reads as a target.
            bool target = picking() && (int)i == hoverBone;
            bool hov = (int)i == hoverBone && (!sel || target);
            // Hover is a vibrant, sharp orange, so the bone under the pointer stands out from any artwork behind it.
            const ImU32 kHover = IM_COL32(255, 106, 0, 255), kHoverFill = IM_COL32(255, 106, 0, 110);
            ImU32 col = target ? IM_COL32(255, 190, 60, 255) : sel ? kSelect : hov ? kHover : pend ? IM_COL32(255, 150, 40, 255) : toU32(boneDrawColor(bd.color));
            ImU32 fill = target ? IM_COL32(255, 190, 60, 110) : kHoverFill; // the soft band round a line bone
            ImU32 body = col;
            if (auto wc = weightBoneColors.find((int)i); wc != weightBoneColors.end() && !target) {
                // Bound bones show their weight colour; the ones selected in the Weights view are drawn solid.
                ImU32 c = wc->second;
                col = c;
                fill = (c & 0x00FFFFFF) | 0x55000000u;
                body = (c & 0x00FFFFFF) | (weightBones.count((int)i) ? 0xFF000000u : 0x55000000u);
            }
            ImVec2 p0 = toScreen({b.worldX, b.worldY});
            // An empty (zero-length) child bone has no shape, so it is shown as its icon, the crosshair by default.
            const bool emptyBone = !(bd.length > 0);
            const bool iconBone = !isDefaultBoneIcon(bd.icon) || emptyBone;
            const std::string iconName = isDefaultBoneIcon(bd.icon) ? std::string("crosshair") : bd.icon;
            float ring = 0; // the joint's radius
            const float thick = clampf(bd.thickness, 20, 300) / 100 * bs; // the bone's "Thickness" slider
            if (iconBone) {
                // A bone with an icon is shown as that icon at its origin, in the bone's selection/hover colour.
                float isz = 26 * uiScale * thick;
                // Only the icon changes: brighter on hover, blue when selected (no disc behind it).
                ImU32 icol = (sel && !target) ? IM_COL32(120, 200, 255, 255) : col;
                iconDraws.push_back({iconName, p0, isz, icol});
            } else if (bd.length > 0) {
                ImVec2 p1 = toScreen(b.localToWorld({bd.length, 0}));
                float L = dist(p0, p1);
                if (L > 2 && (bd.line || lineBonesAll)) {
                    // Line bone: a plain line from the joint to the tip, in the usual selection/hover colour.
                    if (hov || target) dl->AddLine(p0, p1, fill, 7.0f * uiScale * thick);
                    dl->AddLine(p0, p1, col, (sel || hov ? 3.0f : 2.0f) * uiScale * thick);
                    dl->AddCircleFilled(p1, (sel || hov ? 3.2f : 2.4f) * uiScale * thick, col);
                } else if (L > 2) {
                    // A slim blade from the joint to the tip, solid; hollow when a constraint moves the bone.
                    const float u = uiScale * thick;
                    ring = std::min(4.4f * u, L * 0.16f);
                    const float w = std::min(5.6f * u, L * 0.13f), from = std::min(ring + 0.8f * uiScale, L * 0.2f), wide = from + std::min(13 * u, L * 0.2f);
                    const ImVec2 dir((p1.x - p0.x) / L, (p1.y - p0.y) / L), n(-dir.y, dir.x);
                    auto at = [&](float along, float side) { return ImVec2(p0.x + dir.x * along + n.x * side, p0.y + dir.y * along + n.y * side); };
                    // Outlines run open, from the tip round to the tip: a joined corner that sharp would shoot out past it.
                    const ImVec2 edge[5] = {p1, at(wide, -w), at(from, 0), at(wide, w), p1};
                    const ImU32 dark = IM_COL32(20, 20, 22, 130);
                    if (hov) dl->AddPolyline(edge, 5, IM_COL32(255, 106, 0, 120), 0, 5.0f * uiScale); // glow
                    // Pose tool: every bone shows its edges so it is clear what can be grabbed.
                    if (doc.tool == Tool::Pose && !sel && !hov) dl->AddPolyline(edge, 5, IM_COL32(255, 255, 255, 90), 0, 3.0f * uiScale);
                    const float line = std::min(1.8f * uiScale * std::max(1.0f, thick), w * 0.55f);
                    if (i < constrained.size() && constrained[i]) {
                        const float in = line / 2; // the line lies inside the blade's edge
                        const ImVec2 inner[5] = {p1, at(wide, in - w), at(from + in, 0), at(wide, w - in), p1};
                        if (!hov) dl->AddPolyline(inner, 5, dark, 0, line + 1.2f * uiScale);
                        dl->AddPolyline(inner, 5, col, 0, line);
                    } else {
                        const ImVec2 pts[4] = {at(from, 0), at(wide, w), p1, at(wide, -w)};
                        if (!hov) dl->AddPolyline(edge, 5, dark, 0, 1.2f * uiScale);
                        dl->AddConvexPolyFilled(pts, 4, body);
                        if (body != col) dl->AddPolyline(edge, 5, col, 0, 1.2f * uiScale);
                    }
                }
            } else {
                dl->AddCircle(p0, 7 * bs, col, 0, 1.5f);
                dl->AddLine(ImVec2(p0.x - 9 * bs, p0.y), ImVec2(p0.x + 9 * bs, p0.y), col);
                dl->AddLine(ImVec2(p0.x, p0.y - 9 * bs), ImVec2(p0.x, p0.y + 9 * bs), col);
            }
            if (ring > 0) { // the joint: an open ring
                const float line = std::min(1.8f * uiScale, ring * 0.5f);
                dl->AddCircleFilled(p0, ring, IM_COL32(24, 24, 28, 210));
                dl->AddCircle(p0, std::max(0.5f, ring - line / 2), col, 0, line);
            } else if (!iconBone) dl->AddCircleFilled(p0, 3.2f * bs, col);
            if (showBoneNames || sel || bd.showName) dl->AddText(ImVec2(p0.x + (iconBone ? 16 : 6) * uiScale, p0.y - 18), IM_COL32(230, 230, 230, 220), bd.name.c_str());
        }
    }
    drawGizmo(dl);
    drawHover(dl);
    for (const IconDraw& ic : iconDraws) drawBoneIcon(dl, ic.name, ic.p, ic.size, ic.col);

    // Create-tool preview and box selection.
    if (drag.active && drag.kind == 4) {
        ImVec2 a = toScreen(drag.startWorld), b = ImGui::GetMousePos();
        dl->AddLine(a, b, kSelect, 2);
        dl->AddCircleFilled(a, 3.5f, kSelect);
    }
    if (drag.active && drag.kind == 3) {
        ImVec2 a = drag.startScreen, b = ImGui::GetMousePos();
        dl->AddRectFilled(ImVec2(std::min(a.x, b.x), std::min(a.y, b.y)), ImVec2(std::max(a.x, b.x), std::max(a.y, b.y)), IM_COL32(90, 210, 255, 30));
        dl->AddRect(ImVec2(std::min(a.x, b.x), std::min(a.y, b.y)), ImVec2(std::max(a.x, b.x), std::max(a.y, b.y)), kSelect);
    }
    if (doc.tool == Tool::Weights && vpHovered && weightBrush && !bindMode) {
        // The brush: the outer ring is its size, the inner ring where the feathering begins.
        dl->AddCircle(ImGui::GetMousePos(), brushSize, IM_COL32(255, 255, 255, 160), 48);
        float inner = brushSize * (1 - clampf(brushFeather, 0, 100) / 100);
        if (inner > 2) dl->AddCircle(ImGui::GetMousePos(), inner, IM_COL32(255, 255, 255, 70), 48);
    }
    if (showAutoRig) drawAutoRigPreview(dl);
}

void Editor::drawAutoRigPreview(ImDrawList* dl) {
    std::vector<AutoRigPart> parts = doc.autoRigParts();
    if (parts.empty()) return;
    AutoRigPlan plan = planAutoRig(parts, autoRigOptions);
    const float u = uiScale;
    const ImU32 col = IM_COL32(255, 150, 40, 255), fill = IM_COL32(255, 150, 40, 110), box = IM_COL32(255, 150, 40, 60);
    for (auto& p : parts) {
        ImVec2 a = toScreen({p.x0, p.y0}), b = toScreen({p.x1, p.y1});
        dl->AddRect(ImVec2(std::min(a.x, b.x), std::min(a.y, b.y)), ImVec2(std::max(a.x, b.x), std::max(a.y, b.y)), box);
    }
    for (auto& b : plan.bones) { // a tapered bone shape from the joint to the tip
        ImVec2 a = toScreen(b.start), e = toScreen(b.end);
        float dx = e.x - a.x, dy = e.y - a.y, len = std::sqrt(dx * dx + dy * dy);
        if (len > 1) {
            float w = std::min(6 * u, len * 0.15f), nx = -dy / len * w, ny = dx / len * w;
            float bx = a.x + dx * 0.15f, by = a.y + dy * 0.15f;
            ImVec2 poly[4] = {a, ImVec2(bx + nx, by + ny), e, ImVec2(bx - nx, by - ny)};
            dl->AddConvexPolyFilled(poly, 4, fill);
            dl->AddPolyline(poly, 4, col, ImDrawFlags_Closed, 1.5f);
        }
        dl->AddCircleFilled(a, 3.5f * u, col);
    }
    for (auto& k : plan.ik) {
        ImVec2 t = toScreen(k.target);
        dl->AddCircle(t, 8 * u, IM_COL32(110, 200, 255, 255), 20, 2);
        dl->AddLine(ImVec2(t.x - 5 * u, t.y), ImVec2(t.x + 5 * u, t.y), IM_COL32(110, 200, 255, 255), 1.5f);
        dl->AddLine(ImVec2(t.x, t.y - 5 * u), ImVec2(t.x, t.y + 5 * u), IM_COL32(110, 200, 255, 255), 1.5f);
    }
}

// Returns the world-space positions of mesh vertices for the selected mesh (for editing).
static bool meshWorld(Document& doc, int slot, const Attachment& a, std::vector<float>& out) {
    return doc.sk.worldVertices(doc.sk.slots[slot], a, out);
}

// The radius is a share of the mesh's longer side, so one setting suits a small hand and a big cape alike.
float Editor::softRadiusWorld(const std::vector<float>& w) const {
    if (w.size() < 2) return 0;
    float x0 = w[0], x1 = w[0], y0 = w[1], y1 = w[1];
    for (size_t k = 2; k + 1 < w.size(); k += 2) {
        x0 = std::min(x0, w[k]); x1 = std::max(x1, w[k]);
        y0 = std::min(y0, w[k + 1]); y1 = std::max(y1, w[k + 1]);
    }
    return std::max(x1 - x0, y1 - y0) * meshSoftRadius / 100;
}

std::vector<float> Editor::softFactors(const std::vector<float>& w, const std::vector<int>& selected) const {
    return softMoveFactors(w, selected, softRadiusWorld(w));
}

void Editor::viewportInput() {
    if (doc.tool != Tool::Create || doc.mode != Mode::Setup) createPicks.clear();
    ImGuiIO& io = ImGui::GetIO();
    ImVec2 mouse = io.MousePos;
    Vec2 mw = toWorld(mouse);

    // Pan (right / middle drag, or Space or J + left drag) and zoom (wheel, or U + drag).
    static ImVec2 panSpeed;
    if (vpHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) || (gPrefs.middlePans && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) ||
                      (panKeyHeld() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)))) {
        drag = Drag();
        drag.active = true;
        drag.kind = 2;
        drag.startScreen = mouse;
        panSpeed = ImVec2(0, 0);
        drag.handle = ImGui::IsMouseClicked(ImGuiMouseButton_Right) ? 1 : 0; // a right press that does not move cycles the Edit Mesh tools
    }
    if (drag.active && drag.kind == 2) {
        stopGlides(); // the hand has it
        spaceTap = false;
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        camX -= io.MouseDelta.x / zoom;
        camY += io.MouseDelta.y / zoom;
        const float recent = 1 - std::exp(-io.DeltaTime * 25), per = 1 / std::max(io.DeltaTime, 1e-3f); // the speed over the last moments
        panSpeed.x += (io.MouseDelta.x * per - panSpeed.x) * recent;
        panSpeed.y += (io.MouseDelta.y * per - panSpeed.y) * recent;
        if (std::fabs(mouse.x - drag.startScreen.x) + std::fabs(mouse.y - drag.startScreen.y) > 4) drag.moved = true;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle) && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            drag.active = false;
            if (gPrefs.panMomentum && dist(mouse, drag.startScreen) > 40 * uiScale && std::hypot(panSpeed.x, panSpeed.y) > 350 * uiScale) { // let go while moving fast
                const float most = 4000 * uiScale, k = std::min(1.0f, most / std::hypot(panSpeed.x, panSpeed.y));
                fling = ImVec2(panSpeed.x * k, panSpeed.y * k);
                glideEnd = ImGui::GetTime() + 1.5;
            }
            if (drag.handle == 1 && !drag.moved && meshMode != MeshMode::Off && meshMode != MeshMode::New) {
                int sl = -1;
                Attachment* sa = selectedAttachment(&sl);
                bool mesh = sa && (sa->type == AttachmentType::Mesh || sa->type == AttachmentType::Path) && doc.mode == Mode::Setup;
                meshMode = meshMode == MeshMode::Modify ? (mesh ? MeshMode::Create : MeshMode::Modify)
                         : meshMode == MeshMode::Create ? MeshMode::Delete : MeshMode::Modify;
                meshSelection.clear();
            } else if (drag.handle == 1 && !drag.moved && !picking()) {
                openObjectMenu(mouse); // a right click that did not drag: the context menu for what is under the cursor
            }
        }
        return;
    }
    if (io.MouseWheel != 0 && drag.active && drag.kind == 5 && (meshSoft || io.KeyShift)) { // during a soft move the wheel sets the radius
        meshSoftRadius = clampf(meshSoftRadius * std::pow(1.15f, io.MouseWheel), 2, 150);
    } else if (vpHovered && io.MouseWheel != 0) wheelZoom(io.MouseWheel, mouse); // the point under the pointer stays put

    if (ragdollInput()) return; // the body parts of the Ragdoll window, and the limp character while its test runs
    if (referenceBoxInput()) return; // the box around a reference picture comes first while its Transform is on

    if (doc.tool == Tool::Rotate || doc.tool == Tool::Translate || doc.tool == Tool::Scale || doc.tool == Tool::Shear) lastTransformTool = doc.tool;
    int selSlot = -1;
    Attachment* selAtt = selectedAttachment(&selSlot);
    bool meshEditing = meshMode != MeshMode::Off && selAtt && selAtt->type == AttachmentType::Mesh;
    // Path editing: with the Mesh Tools Modify / Create / Delete tools on a selected path (Setup mode, unweighted).
    const bool pathEditing = meshMode != MeshMode::Off && meshMode != MeshMode::New && selAtt && selAtt->type == AttachmentType::Path &&
                             doc.mode == Mode::Setup && !selAtt->isWeighted();

    if (vpHovered && ImGui::IsAnyMouseDown()) fling = ImVec2(0, 0); // a press stops the canvas
    if (!gPrefs.middlePans && vpHovered && !drag.active && !picking() && !bindMode && !pathEditing && meshMode != MeshMode::New && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) { // the middle button always starts a selection box
        drag = Drag();
        drag.active = drag.middle = true;
        drag.kind = 3;
        drag.startScreen = mouse;
        drag.startWorld = drag.lastWorld = mw;
        if (!io.KeyCtrl && !io.KeyShift) {
            if (meshEditing || doc.tool == Tool::Weights) meshSelection.clear();
            else doc.clearSelection();
        }
        return;
    }

    // ---- mouse down ----
    if (vpHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !panKeyHeld()) {
        bool add = io.KeyCtrl || io.KeyShift;
        drag = Drag();
        drag.startScreen = mouse;
        drag.startWorld = drag.lastWorld = mw;

        if (pickConstraint) {
            // The clicked bone becomes the target of a new IK / transform constraint on the selected bone(s).
            int b = pickBone(mouse);
            int kind = pickConstraint;
            std::vector<int> bones = doc.selectedBones();
            if (kind == 1) {
                // Spine: click a bone to target it; click empty space to create a new target bone there; click one
                // of the constrained bones to create the target at its tip.
                if (bones.empty() || bones.size() > 2) { pickConstraint = 0; setStatus("An IK constraint needs 1 bone, or a parent and its child, selected"); return; }
                int res = -1;
                if (b >= 0 && std::find(bones.begin(), bones.end(), b) == bones.end()) {
                    res = doc.createIk("ik", bones, b);
                } else {
                    Vec2 at = mw;
                    if (b >= 0) { int last = bones.back(); at = doc.sk.bones[last].localToWorld({doc.data.bones[last].length, 0}); }
                    res = doc.createIk("ik", bones, -1, &at);
                }
                pickConstraint = 0;
                setStatus(res >= 0 ? "IK constraint created"
                                   : "Cannot create the IK constraint: the target cannot be a constrained bone or one of its children, and two bones must be parent and child");
                return;
            }
            if (b < 0) { setStatus("No bone under the cursor: click the target bone (Esc cancels)"); return; }
            pickConstraint = 0;
            bones.erase(std::remove(bones.begin(), bones.end(), b), bones.end()); // a bone cannot target itself
            setStatus(doc.createTransform("transform", bones, b) >= 0 ? "Transform constraint created" : "Select the bone(s) to constrain");
            return;
        }

        if (pickParent) {
            // A miss keeps the pick active so the user can aim again; Esc cancels.
            int b = pickBone(mouse);
            if (b < 0) { setStatus("No bone under the cursor: click a bone (Esc cancels)"); return; }
            pickParent = false;
            std::vector<int> bones = doc.selectedBones();
            std::vector<int> slots = doc.selectedSlots();
            std::string parentName = doc.data.bones[b].name;
            // Slots first: reparenting bones can re-sort the bone list and move index b.
            for (int s : slots) doc.reparentSlot(s, b);
            if (!bones.empty()) doc.reparentBones(bones, b);
            setStatus("Parent set to " + parentName);
            return;
        }

        // A double click on empty viewport leaves whatever mode is active (Weights, Create, mesh editing, Bind, parent
        // picking) for the transform tools and deselects everything.
        if (doubleClicked() && !add && !gizmoHit(mouse) && pickBone(mouse) < 0 && pickSlot(mouse) < 0 &&
            !(meshEditing && meshMode != MeshMode::Modify)) {
            bool onVertex = false;
            std::vector<float> wv;
            if (selAtt && selAtt->isVertex() && meshWorld(doc, selSlot, *selAtt, wv))
                for (size_t k = 0; k + 1 < wv.size() && !onVertex; k += 2) onVertex = dist(toScreen({wv[k], wv[k + 1]}), mouse) < 12 * uiScale;
            if (!onVertex) {
                if (doc.tool == Tool::Pose || doc.tool == Tool::Weights || doc.tool == Tool::Create) doc.tool = lastTransformTool;
                meshMode = MeshMode::Off;
                bindMode = false; bindPending.clear();
                pickParent = false;
                meshSelection.clear();
                doc.clearSelection();
                setStatus("Left the editing mode");
                drag.active = false;
                return;
            }
        }

        if (doc.tool == Tool::Weights && selAtt && selAtt->type == AttachmentType::Mesh) {
            if (bindMode) { // Bind: each bone clicked is bound to the mesh when binding finishes
                int b = pickBone(mouse);
                if (b < 0) { setStatus("Click a bone to bind (Space/Esc finishes)"); return; }
                if (std::find(bindPending.begin(), bindPending.end(), b) == bindPending.end()) bindPending.push_back(b);
                setStatus(doc.data.bones[b].name + " will be bound (" + std::to_string(bindPending.size()) + " bones)");
                return;
            }
            if (!selAtt->isWeighted()) { setStatus("Bind the mesh to bones first: use Bind in the Weights view, then click the bones"); return; }
            std::vector<float> wv;
            meshWorld(doc, selSlot, *selAtt, wv);
            int hit = -1;
            float hitD = 9 * uiScale;
            for (int k = 0; k < selAtt->vertexCount(); k++) {
                float dd = dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse);
                if (dd < hitD) { hitD = dd; hit = k; }
            }
            auto inSel = [&](int k) { return std::find(meshSelection.begin(), meshSelection.end(), k) != meshSelection.end(); };
            const bool ctrl = io.KeyCtrl;
            if (hit < 0) { // clicking a bound bone picks it, like clicking its row in the Bones list
                int pb = pickBone(mouse);
                std::vector<int> bound = boundBones(*selAtt);
                if (pb >= 0 && std::find(bound.begin(), bound.end(), pb) != bound.end()) {
                    if (ctrl && weightBones.count(pb)) weightBones.erase(pb);
                    else { if (!ctrl) weightBones.clear(); weightBones.insert(pb); }
                    weightBone = pb;
                    setStatus(doc.data.bones[pb].name + " selected for weights");
                    return;
                }
            }
            if (!weightBrush) {
                // Direct: click a vertex to select it, drag up/down to change the selected bones' weights on the
                // selected vertices; drag across empty space to box-select.
                if (hit >= 0) {
                    if (ctrl) { auto it = std::find(meshSelection.begin(), meshSelection.end(), hit); if (it == meshSelection.end()) meshSelection.push_back(hit); else meshSelection.erase(it); }
                    else if (!inSel(hit)) meshSelection = {hit};
                    if (inSel(hit) && !weightBones.empty()) {
                        drag.active = true;
                        drag.kind = 7;
                        drag.startAtt = *selAtt;
                        drag.adjustVertices = meshSelection;
                        drag.adjustBones.assign(weightBones.begin(), weightBones.end());
                        drag.adjustBase.clear();
                        for (int v : drag.adjustVertices) for (int b : drag.adjustBones) drag.adjustBase.push_back(boneWeightAt(*selAtt, v, b));
                        doc.beginEdit("Adjust weights");
                    } else if (weightBones.empty()) setStatus("Select a bone in the Bones list to adjust its weights");
                    return;
                }
                if (!ctrl) meshSelection.clear();
                drag.active = true;
                drag.kind = 3;
                return;
            }
            // Brush: paints with the selected bones on the selected vertices (all of them when none are selected).
            // Ctrl+drag box-selects; a click without dragging selects one vertex.
            if (ctrl) { drag.active = true; drag.kind = 3; return; }
            if (weightBones.empty()) setStatus("Select a bone in the Bones list to paint with it");
            doc.beginEdit("Paint weights");
            drag.active = true;
            drag.kind = 6;
            drag.startTime = ImGui::GetTime();
            return;
        }

        // Mesh dots are handles, as in Spine: on the selected mesh, or on the mesh under the cursor (whose dots
        // are showing), dragging a dot moves that vertex. Setup mode edits the mesh; Animate mode keys a deform.
        if (!meshEditing && !io.KeyCtrl && !io.KeyAlt) {
            int ms = -1;
            const Attachment* ma = nullptr;
            if (selAtt && selAtt->type == AttachmentType::Mesh && selSlot >= 0) { ms = selSlot; ma = selAtt; }
            else if (!add && hoverSlot >= 0 && hoverSlot < (int)doc.sk.slots.size()) {
                const Attachment* h = doc.sk.attachmentFor(doc.sk.slots[hoverSlot]);
                if (h && h->type == AttachmentType::Mesh) { ms = hoverSlot; ma = h; }
            }
            std::vector<float> wv;
            if (ma && meshWorld(doc, ms, *ma, wv)) {
                for (int k = 0; k < ma->vertexCount(); k++) {
                    if (dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse) >= 7) continue;
                    if (ma != selAtt) { // grab a hovered mesh: select it first
                        doc.select({SelType::Attachment, ms, ma->name});
                        selAtt = selectedAttachment(&selSlot);
                        if (!selAtt) break;
                    }
                    meshSelection = {k};
                    doc.beginEdit(doc.mode == Mode::Setup ? "Move vertices" : "Deform");
                    drag.active = true;
                    drag.kind = 5;
                    drag.grabbed = k;
                    drag.softWorld = wv;
                    drag.startAtt = *selAtt;
                    drag.attachment = doc.primary();
                    return;
                }
            }
        }

        if (pathEditing) {
            // Bezier path tools. A path is [handle in, point, handle out] per point.
            const int slotBone = doc.data.slots[selSlot].bone;
            const Bone& pb = doc.sk.bones[slotBone];
            std::vector<float> wv;
            doc.sk.worldVertices(doc.sk.slots[selSlot], *selAtt, wv);
            const int vc = (int)selAtt->vertices.size() / 2, pts = vc / 3;
            auto screenOf = [&](int k) { return toScreen({wv[k * 2], wv[k * 2 + 1]}); };
            int hit = -1;
            float best = 9 * uiScale;
            for (int k = 0; k < vc && k * 2 + 1 < (int)wv.size(); k++) {
                bool anchor = k % 3 == 1, usable = anchor || selAtt->closed || (k % 3 == 0 ? k > 0 : k + 2 < vc);
                if (!usable) continue;
                float d = dist(screenOf(k), mouse) - (anchor ? 2.0f : 0.0f); // a point wins over a handle lying on it
                if (d < best) { best = d; hit = k; }
            }
            auto finish = [&](Attachment& a) {
                a.worldVerticesLength = (int)a.vertices.size();
                a.lengths = computePathLengths(a.vertices, a.closed);
                doc.dirty = true;
            };
            Vec2 local = pb.worldToLocal(mw);
            if (meshMode == MeshMode::Delete) {
                if (hit >= 0) {
                    const int pk = hit / 3;
                    if (hit % 3 == 1) {
                        if (pts <= 2) { setStatus("A path needs at least 2 points"); return; }
                        doc.checkpoint("Delete path point");
                        Attachment* pa = selectedAttachment(&selSlot);
                        pa->vertices.erase(pa->vertices.begin() + pk * 6, pa->vertices.begin() + pk * 6 + 6);
                        finish(*pa);
                    } else { // a handle: back onto its point
                        doc.checkpoint("Reset path handle");
                        Attachment* pa = selectedAttachment(&selSlot);
                        pa->vertices[hit * 2] = pa->vertices[(pk * 3 + 1) * 2]; pa->vertices[hit * 2 + 1] = pa->vertices[(pk * 3 + 1) * 2 + 1];
                        finish(*pa);
                    }
                }
                return;
            }
            if (meshMode == MeshMode::Create) {
                if (hit == 1 && !selAtt->closed && pts >= 3) { // the first point closes the path
                    doc.checkpoint("Close path");
                    Attachment* pa = selectedAttachment(&selSlot);
                    pa->closed = true;
                    finish(*pa);
                    setStatus("Path closed");
                    return;
                }
                if (hit < 0) {
                    // Near the curve: a new point splits it. Elsewhere: a new point at the end (drag to pull its handles).
                    int segment = -1;
                    float segT = 0, segD = 8 * uiScale;
                    const int curves = selAtt->closed ? pts : pts - 1;
                    for (int c = 0; c < curves; c++) {
                        int a0 = c, b0 = (c + 1) % pts;
                        for (int s = 0; s <= 24; s++) {
                            float t = s / 24.0f, uu = 1 - t;
                            float w0 = uu * uu * uu, w1 = 3 * uu * uu * t, w2 = 3 * uu * t * t, w3 = t * t * t;
                            const float* P0 = &wv[(a0 * 3 + 1) * 2]; const float* P1 = &wv[(a0 * 3 + 2) * 2];
                            const float* P2 = &wv[(b0 * 3) * 2];     const float* P3 = &wv[(b0 * 3 + 1) * 2];
                            Vec2 q(w0 * P0[0] + w1 * P1[0] + w2 * P2[0] + w3 * P3[0], w0 * P0[1] + w1 * P1[1] + w2 * P2[1] + w3 * P3[1]);
                            float d = dist(toScreen(q), mouse);
                            if (d < segD) { segD = d; segment = c; segT = t; }
                        }
                    }
                    if (segment >= 0 && segT > 0.02f && segT < 0.98f) {
                        doc.checkpoint("Insert path point");
                        Attachment* pa = selectedAttachment(&selSlot);
                        splitPathCurve(pa->vertices, pa->closed, segment, segT);
                        finish(*pa);
                        return;
                    }
                    doc.beginEdit("Add path point");
                    Attachment* pa = selectedAttachment(&selSlot);
                    pa->vertices.insert(pa->vertices.end(), {local.x, local.y, local.x, local.y, local.x, local.y});
                    finish(*pa);
                    drag.active = true;
                    drag.kind = 10;
                    drag.pathVertex = (int)pa->vertices.size() / 2 - 3;
                    return;
                }
            }
            // Modify (and Create on a point or handle): drag a point with its handles, or a handle.
            if (hit >= 0) {
                int anchorK = (hit / 3) * 3 + 1;
                const auto& V = selAtt->vertices;
                bool symmetric = std::fabs(V[(anchorK - 1) * 2] + V[(anchorK + 1) * 2] - 2 * V[anchorK * 2]) < 0.5f &&
                                 std::fabs(V[(anchorK - 1) * 2 + 1] + V[(anchorK + 1) * 2 + 1] - 2 * V[anchorK * 2 + 1]) < 0.5f;
                doc.beginEdit("Edit path");
                drag.active = true;
                drag.kind = 9;
                drag.pathVertex = hit;
                drag.pathMirror = symmetric && !io.KeyAlt; // Alt moves a handle on its own
                drag.startAtt = *selAtt;
            }
            return;
        }

        if (meshEditing && meshMode == MeshMode::New) {
            // New: click places hull vertices, drag moves one, double-click deletes one; the first closes the hull.
            const Bone& sb = doc.sk.bones[doc.data.slots[selSlot].bone];
            int ph = -1;
            for (size_t k = 0; k < newHull.size(); k++)
                if (dist(toScreen(sb.localToWorld(newHull[k])), mouse) < 8 * uiScale) ph = (int)k;
            if (ph >= 0 && doubleClicked()) { hullStep(); newHull.erase(newHull.begin() + ph); return; }
            if (ph == 0 && newHull.size() >= 3) { meshFinishNew(true); return; }
            if (ph >= 0) { drag.active = true; drag.kind = 8; drag.newPoint = ph; return; }
            hullStep();
            newHull.push_back(sb.worldToLocal(mw));
            return;
        }

        if (meshEditing) {
            std::vector<float> wv;
            meshWorld(doc, selSlot, *selAtt, wv);
            int hit = -1;
            for (int k = 0; k < selAtt->vertexCount(); k++)
                if (dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse) < 7) hit = k;
            // Double-click a vertex (Modify or Create) deletes it.
            if (hit >= 0 && (meshMode == MeshMode::Modify || meshMode == MeshMode::Create) && doc.mode == Mode::Setup && doubleClicked()) {
                std::string an = selAtt->name;
                bool weighted = selAtt->isWeighted();
                if (!doc.deleteMeshVertices(selSlot, an, {hit})) setStatus(weighted ? "Unbind weights before deleting vertices" : "A mesh needs at least 3 vertices");
                meshSelection.clear();
                return;
            }
            if (meshMode == MeshMode::Delete) {
                if (hit >= 0) {
                    std::string an = selAtt->name;
                    bool weighted = selAtt->isWeighted();
                    if (!doc.deleteMeshVertices(selSlot, an, {hit})) setStatus(weighted ? "Unbind weights before deleting vertices" : "A mesh needs at least 3 vertices");
                    meshSelection.clear();
                    return;
                }
                meshSelection.clear();
                drag.active = true;
                drag.kind = 3; // drag a box to delete several (done on release)
                return;
            }
            if (meshMode == MeshMode::Create && hit < 0) {
                if (selAtt->isWeighted()) { setStatus("Unbind weights before adding vertices"); return; }
                Vec2 l = doc.sk.bones[doc.data.slots[selSlot].bone].worldToLocal(mw);
                // A click on (or just beside) the hull line puts the vertex on that edge, as part of the hull; outside it nothing is added.
                {
                    const Attachment& h = *selAtt;
                    int hl = h.hullLength;
                    int bestE = -1;
                    float bestD = 8 * uiScale, bestT = 0;
                    for (int k = 0; k < hl && hl >= 3; k++) {
                        int k2 = (k + 1) % hl;
                        ImVec2 ia = toScreen({wv[k * 2], wv[k * 2 + 1]}), ib = toScreen({wv[k2 * 2], wv[k2 * 2 + 1]});
                        Vec2 pa{ia.x, ia.y}, pb{ib.x, ib.y}, pm{mouse.x, mouse.y};
                        float d = distToSegment(pm, pa, pb);
                        if (d >= bestD) continue;
                        Vec2 e = pb - pa;
                        float l2 = e.dot(e);
                        bestD = d; bestE = k;
                        bestT = l2 > 0 ? clampf((pm - pa).dot(e) / l2, 0.02f, 0.98f) : 0.5f;
                    }
                    if (bestE >= 0) {
                        int k = bestE, k2 = (k + 1) % hl, at = k + 1;
                        float px = h.vertices[k * 2] + (h.vertices[k2 * 2] - h.vertices[k * 2]) * bestT;
                        float py = h.vertices[k * 2 + 1] + (h.vertices[k2 * 2 + 1] - h.vertices[k * 2 + 1]) * bestT;
                        float pu = h.uvs[k * 2] + (h.uvs[k2 * 2] - h.uvs[k * 2]) * bestT;
                        float pv = h.uvs[k * 2 + 1] + (h.uvs[k2 * 2 + 1] - h.uvs[k * 2 + 1]) * bestT;
                        doc.checkpoint("Add vertex");
                        selAtt = selectedAttachment(&selSlot);
                        Attachment& m = *selAtt;
                        m.vertices.insert(m.vertices.begin() + at * 2, {px, py});
                        m.uvs.insert(m.uvs.begin() + at * 2, {pu, pv});
                        m.worldVerticesLength += 2;
                        m.hullLength++;
                        for (int& ei : m.edges) if (ei >= at) ei++;
                        m.triangles = triangulateMesh(m.vertices, m.hullLength);
                        meshSelection = {at};
                        doc.dropDeformKeys(selSlot, m.name);
                        return;
                    }
                }
                // UV from the containing triangle (barycentric), so the texture stays put.
                const Attachment& a = *selAtt;
                int tri = -1;
                float u = 0, vv = 0;
                for (size_t t = 0; t + 2 < a.triangles.size(); t += 3) {
                    int i0 = a.triangles[t], i1 = a.triangles[t + 1], i2 = a.triangles[t + 2];
                    float x0 = a.vertices[i0 * 2], y0 = a.vertices[i0 * 2 + 1], x1 = a.vertices[i1 * 2], y1 = a.vertices[i1 * 2 + 1],
                          x2 = a.vertices[i2 * 2], y2 = a.vertices[i2 * 2 + 1];
                    float den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
                    if (std::fabs(den) < 1e-9f) continue;
                    float w0 = ((y1 - y2) * (l.x - x2) + (x2 - x1) * (l.y - y2)) / den;
                    float w1 = ((y2 - y0) * (l.x - x2) + (x0 - x2) * (l.y - y2)) / den;
                    float w2 = 1 - w0 - w1;
                    if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
                    tri = (int)t;
                    u = w0 * a.uvs[i0 * 2] + w1 * a.uvs[i1 * 2] + w2 * a.uvs[i2 * 2];
                    vv = w0 * a.uvs[i0 * 2 + 1] + w1 * a.uvs[i1 * 2 + 1] + w2 * a.uvs[i2 * 2 + 1];
                    break;
                }
                if (tri < 0) { setStatus("New vertices must be inside the mesh hull"); return; }
                doc.checkpoint("Add vertex");
                selAtt = selectedAttachment(&selSlot);
                Attachment& m = *selAtt;
                m.vertices.push_back(l.x); m.vertices.push_back(l.y);
                m.uvs.push_back(u); m.uvs.push_back(vv);
                m.worldVerticesLength += 2;
                m.triangles = triangulateMesh(m.vertices, m.hullLength);
                meshSelection = {m.vertexCount() - 1};
                // Deform keys no longer match the vertex count.
                doc.dropDeformKeys(selSlot, m.name);
                return;
            }
            if (hit >= 0) {
                if (io.KeyCtrl) {
                    auto it = std::find(meshSelection.begin(), meshSelection.end(), hit);
                    if (it == meshSelection.end()) meshSelection.push_back(hit); else meshSelection.erase(it);
                } else if (io.KeyShift) {
                    drag.shiftClick = true; // a click adds or removes it (on release); a drag moves it with its neighbours
                } else if (std::find(meshSelection.begin(), meshSelection.end(), hit) == meshSelection.end()) {
                    meshSelection = {hit};
                }
                doc.beginEdit(doc.mode == Mode::Setup ? "Move vertices" : "Deform");
                drag.active = true;
                drag.kind = 5;
                drag.grabbed = hit;
                drag.softWorld = wv;
                drag.editMeshMove = true; // inside Edit Mesh a moved vertex slides over the image
                drag.startAtt = *selAtt;
                drag.attachment = doc.primary();
                return;
            }
            if (!add) meshSelection.clear();
            drag.active = true;
            drag.kind = 3; // box select vertices
            return;
        }

        // A double click on empty viewport clears the selection (and with it the parent guide); nothing else changes.
        if (doubleClicked() && !add && !gizmoHit(mouse) && pickBone(mouse) < 0 && pickSlot(mouse) < 0) {
            doc.clearSelection();
            drag.active = false;
            return;
        }

        if (doc.tool == Tool::Create && doc.mode == Mode::Setup) {
            const int image = io.KeyCtrl ? pickSlot(mouse) : -1; // Ctrl: the image under the press goes with the new bone
            drag.createImage = image >= 0 ? doc.data.slots[image].name : std::string();
            int hitBone = pickBone(mouse);
            if (hitBone >= 0 && !add) { doc.select({SelType::Bone, hitBone, ""}); }
            drag.active = true;
            drag.kind = 4;
            std::vector<int> sb = doc.selectedBones();
            drag.createParent = sb.empty() ? 0 : sb.back();
            return;
        }

        // Alt: a drag moves whatever the tool is, so a bone can be rotated and moved without switching.
        const bool altMove = io.KeyAlt && doc.tool != Tool::Weights && doc.tool != Tool::Create;
        drag.tool = altMove ? Tool::Translate : doc.tool;
        int gh = altMove ? 0 : gizmoHit(mouse); // a gizmo handle wins over picking whatever is underneath
        int bone = gh ? -1 : pickBone(mouse);
        int slot = (bone < 0 && !gh) ? pickSlot(mouse) : -1;
        if (gh) {
            drag.handle = gh;
        } else if (bone >= 0) {
            Sel s{SelType::Bone, bone, ""};
            if (add) doc.select(s, true);
            else if (!doc.isSelected(s)) doc.select(s);
        } else if (slot >= 0) {
            const Attachment* a = doc.sk.attachmentFor(doc.sk.slots[slot]);
            // In setup mode clicking an image selects the attachment (so it can be moved); in animate mode its bone.
            Sel s = doc.mode == Mode::Setup && a ? Sel{SelType::Attachment, slot, a->name} : Sel{SelType::Bone, doc.data.slots[slot].bone, ""};
            if (add) doc.select(s, true);
            else if (!doc.isSelected(s)) doc.select(s);
            lastSlotClick = slot;
        } else {
            if (!add) doc.clearSelection();
            drag.active = true;
            drag.kind = 3;
            return;
        }
        // Start a tool drag on the selection.
        if (GizmoTarget gt = gizmoTarget(); gt.valid) { drag.axX = gt.x; drag.axY = gt.y; }
        drag.active = true;
        drag.kind = 1;
        std::vector<int> bones = doc.selectedBones();
        // With several objects selected, the images among them move with their bones: add those bones too.
        if (doc.selection.size() > 1)
            for (const Sel& s : doc.selection)
                if ((s.type == SelType::Attachment || s.type == SelType::Slot) && s.index < (int)doc.data.slots.size()) {
                    int sb = doc.data.slots[s.index].bone;
                    if (std::find(bones.begin(), bones.end(), sb) == bones.end()) bones.push_back(sb);
                }
        // A group moves its top-most selected bones; a selected child follows its selected parent instead of
        // being moved twice (once by itself, once through the parent).
        for (int b : bones) {
            bool ancestorSelected = false;
            for (int q : bones) if (q != b && doc.data.isDescendant(b, q)) ancestorSelected = true;
            if (ancestorSelected) continue;
            drag.bones.push_back(b);
            drag.startPose.push_back(doc.bonePose(b));
            const Bone& bb = doc.sk.bones[b];
            drag.startWorldPos.push_back({bb.worldX, bb.worldY});
            drag.startAngles.push_back(bb.worldRotationX());
        }
        // A group's pivot is the world origin: Rotate and Scale turn all selected objects about it.
        drag.pivot = {0, 0};
        if (drag.bones.empty()) {
            Attachment* a = selectedAttachment(&selSlot);
            if (a && doc.mode == Mode::Setup && (a->type == AttachmentType::Region || a->type == AttachmentType::Point)) {
                drag.attachment = doc.primary();
                drag.startAtt = *a;
            } else if (a && doc.mode == Mode::Setup && a->isVertex() && a->type != AttachmentType::LinkedMesh && (!a->isWeighted() || (a->type == AttachmentType::Mesh && drag.handle))) {
                drag.attachment = doc.primary();
                drag.startAtt = *a;
            } else drag.active = false;
        }
        if (drag.active) {
            static const char* names[] = {"Pose", "Weights", "Create", "Rotate", "Translate", "Scale", "Shear"};
            doc.beginEdit(names[(int)drag.tool]);
        }
        return;
    }

    // Direct weights: a tiny light-blue double arrow beside the pointer shows a drag adjusts the weights (70% opacity).
    if (doc.tool == Tool::Weights && !weightBrush && !bindMode && selAtt) {
        bool hint = drag.active && drag.kind == 7;
        if (!drag.active && vpHovered && !meshSelection.empty()) {
            std::vector<float> wv;
            if (meshWorld(doc, selSlot, *selAtt, wv))
                for (int k : meshSelection)
                    if (k * 2 + 1 < (int)wv.size() && dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse) < 9 * uiScale) { hint = true; break; }
        }
        if (hint) drawDoubleArrowIcon(ImGui::GetForegroundDrawList(), ImVec2(mouse.x + 9 * uiScale, mouse.y + 9 * uiScale), 0.52f * uiScale,
                                      IM_COL32(150, 210, 255, 178), IM_COL32(40, 100, 170, 178));
    }

    if (!drag.active) {
        // While the cursor is on a dot of the mesh already hovered, keep that mesh hovered (not a bone beneath).
        int prevSlot = hoverSlot;
        bool onMeshDot = false;
        if (vpHovered && !picking() && prevSlot >= 0 && prevSlot < (int)doc.sk.slots.size()) {
            const Attachment* h = doc.sk.attachmentFor(doc.sk.slots[prevSlot]);
            std::vector<float> wv;
            if (h && h->type == AttachmentType::Mesh && meshWorld(doc, prevSlot, *h, wv))
                for (size_t k = 0; k + 1 < wv.size() && !onMeshDot; k += 2) onMeshDot = dist(toScreen({wv[k], wv[k + 1]}), mouse) < 7;
        }
        hoverBone = hoverSlot = -1;
        hoverHandle = 0;
        if (onMeshDot && !io.KeyAlt) { hoverSlot = prevSlot; ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); return; }
        if (vpHovered && !meshEditing && doc.tool != Tool::Weights) {
            hoverHandle = picking() ? 0 : gizmoHit(mouse);
            if (!hoverHandle) {
                const bool images = doc.tool == Tool::Create && io.KeyCtrl; // Ctrl picks images, also under a bone
                hoverBone = images ? -1 : pickBone(mouse);
                if (hoverBone < 0 && !picking()) hoverSlot = pickSlot(mouse);
            }
            if (hoverHandle || hoverBone >= 0 || hoverSlot >= 0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        return;
    }

    // ---- dragging ----
    bool down = ImGui::IsMouseDown(drag.middle ? ImGuiMouseButton_Middle : ImGuiMouseButton_Left);
    if (dist(mouse, drag.startScreen) > 3) drag.moved = true;

    if (drag.kind == 7) { // direct weights: drag up/down to change the selected bones' weights on the selected vertices
        int si;
        Attachment* a = selectedAttachment(&si);
        if (a && a->isWeighted() && drag.moved) {
            float delta = -(mouse.y - drag.startScreen.y) / 150.0f; // up adds weight
            *a = drag.startAtt;                                     // always from the weights the drag began with
            std::vector<VertexWeightEdit> edits;
            for (size_t k = 0; k < drag.adjustVertices.size(); k++)
                for (size_t j = 0; j < drag.adjustBones.size(); j++)
                    edits.push_back({drag.adjustVertices[k], drag.adjustBones[j], clampf(drag.adjustBase[k * drag.adjustBones.size() + j] + delta, 0, 1)});
            setVertexWeights(*a, doc.sk, edits, lockedBonesFor(si, *a));
            doc.dirty = true;
        }
        if (!down) { drag.moved ? doc.commitEdit() : doc.cancelEdit(); drag.active = false; }
        return;
    }

    if (drag.kind == 6) { // weights brush
        int si;
        Attachment* a = selectedAttachment(&si);
        // The brush starts after a moment or a move, so a plain click can select a vertex instead.
        bool painting = drag.moved || ImGui::GetTime() - drag.startTime > 0.2;
        if (a && a->isWeighted() && !weightBones.empty() && painting && down) {
            std::vector<float> wv;
            meshWorld(doc, si, *a, wv);
            float dt = io.DeltaTime;
            float inner = brushSize * (1 - clampf(brushFeather, 0, 100) / 100); // full strength inside, falling to 0 at the edge
            std::vector<VertexWeightEdit> edits;
            for (int k = 0; k < a->vertexCount(); k++) {
                if (!meshSelection.empty() && std::find(meshSelection.begin(), meshSelection.end(), k) == meshSelection.end()) continue;
                float dd = dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse);
                if (dd > brushSize) continue;
                float fall = dd <= inner || brushSize - inner < 1e-3f ? 1.0f : 1 - (dd - inner) / (brushSize - inner);
                for (int bone : weightBones) {
                    float cur = boneWeightAt(*a, k, bone), amount = brushStrength * fall * dt * 8, nw = cur;
                    WeightMode wm = weightMode; // Alt reverses Add and Remove while painting, as in Spine
                    if (io.KeyAlt && wm == WeightMode::Add) wm = WeightMode::Remove;
                    else if (io.KeyAlt && wm == WeightMode::Remove) wm = WeightMode::Add;
                    switch (wm) {
                    case WeightMode::Add: nw = cur + amount; break;
                    case WeightMode::Remove: nw = cur - amount; break;
                    case WeightMode::Replace: nw = cur + (brushStrength - cur) * std::min(1.0f, fall * dt * 12); break;
                    }
                    edits.push_back({k, bone, clampf(nw, 0, 1)});
                }
            }
            setVertexWeights(*a, doc.sk, edits, lockedBonesFor(si, *a));
            doc.dirty = true;
        }
        if (!down) {
            if (!painting && a && a->isWeighted()) { // a click: select the vertex under the cursor, or clear the selection
                std::vector<float> wv;
                meshWorld(doc, si, *a, wv);
                int hit = -1;
                float hitD = 12 * uiScale;
                for (int k = 0; k < a->vertexCount(); k++) {
                    float dd = dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse);
                    if (dd < hitD) { hitD = dd; hit = k; }
                }
                // A click also applies the brush once: Strength percent in one step (a drag accumulates over time).
                if (!weightBones.empty() && weightBrush) {
                    float inner = brushSize * (1 - clampf(brushFeather, 0, 100) / 100);
                    std::vector<VertexWeightEdit> edits;
                    for (int k = 0; k < a->vertexCount(); k++) {
                        if (!meshSelection.empty() && std::find(meshSelection.begin(), meshSelection.end(), k) == meshSelection.end()) continue;
                        float dd = dist(toScreen({wv[k * 2], wv[k * 2 + 1]}), mouse);
                        if (dd > brushSize) continue;
                        float fall = dd <= inner || brushSize - inner < 1e-3f ? 1.0f : 1 - (dd - inner) / (brushSize - inner);
                        for (int bone : weightBones) {
                            float cur = boneWeightAt(*a, k, bone), amount = brushStrength * fall, nw = cur;
                            WeightMode wm = weightMode;
                            if (io.KeyAlt && wm == WeightMode::Add) wm = WeightMode::Remove;
                            else if (io.KeyAlt && wm == WeightMode::Remove) wm = WeightMode::Add;
                            if (wm == WeightMode::Add) nw = cur + amount;
                            else if (wm == WeightMode::Remove) nw = cur - amount;
                            else nw = cur + (brushStrength - cur) * fall;
                            edits.push_back({k, bone, clampf(nw, 0, 1)});
                        }
                    }
                    setVertexWeights(*a, doc.sk, edits, lockedBonesFor(si, *a));
                    doc.dirty = true;
                    doc.commitEdit();
                } else doc.cancelEdit();
                if (hit >= 0) meshSelection = {hit}; else meshSelection.clear();
            } else painting ? doc.commitEdit() : doc.cancelEdit();
            drag.active = false;
        }
        return;
    }

    if (drag.kind == 5) { // move mesh vertices
        int si;
        Attachment* a = selectedAttachment(&si);
        if (drag.shiftClick && (drag.moved || !down)) {
            auto it = std::find(meshSelection.begin(), meshSelection.end(), drag.grabbed);
            if (drag.moved) { if (it == meshSelection.end()) meshSelection = {drag.grabbed}; }
            else if (it == meshSelection.end()) meshSelection.push_back(drag.grabbed);
            else meshSelection.erase(it);
            drag.shiftClick = false;
        }
        if (a && drag.moved) {
            Vec2 delta = mw - drag.startWorld;
            // How far each vertex goes along: the selected ones all the way, their neighbours less and less with Soft move or Shift.
            std::map<int, float> follow;
            for (int k : meshSelection) follow[k] = 1;
            if ((meshSoft || io.KeyShift) && (int)drag.softWorld.size() == a->vertexCount() * 2) {
                const std::vector<float> f = softFactors(drag.softWorld, meshSelection);
                for (int k = 0; k < (int)f.size(); k++) if (f[k] > 0) follow[k] = f[k];
            }
            const Attachment& s = drag.startAtt;
            if (doc.mode == Mode::Setup) {
                *a = s;
                // Modify reshapes the mesh without stretching the image: a moved vertex takes the texture coordinate of
                // the image point it now sits on, so the picture stays where it is (limited to the image's bounds).
                const int slotBone = doc.data.slots[si].bone;
                if (!drag.uvFitted && drag.editMeshMove) {
                    drag.uvFitted = true;
                    drag.startWorld0 = meshWorldVertices(s, doc.sk, slotBone);
                    drag.uvFitOk = (int)drag.startWorld0.size() == s.vertexCount() * 2 && s.vertexCount() >= 3 &&
                                   fitAffine(drag.startWorld0, s.uvs, s.vertexCount(), drag.worldToUvX, drag.worldToUvY) &&
                                   fitAffine(s.uvs, drag.startWorld0, s.vertexCount(), drag.uvToWorldX, drag.uvToWorldY);
                    if (drag.uvFitOk) { // trust the fit only when the mesh really is the image under an affine map
                        float worst = 0, size = 1e-3f;
                        for (int k = 0; k < s.vertexCount(); k++) {
                            double ux = drag.worldToUvX[0] * drag.startWorld0[k * 2] + drag.worldToUvX[1] * drag.startWorld0[k * 2 + 1] + drag.worldToUvX[2];
                            double uy = drag.worldToUvY[0] * drag.startWorld0[k * 2] + drag.worldToUvY[1] * drag.startWorld0[k * 2 + 1] + drag.worldToUvY[2];
                            worst = std::max(worst, (float)std::hypot(ux - s.uvs[k * 2], uy - s.uvs[k * 2 + 1]));
                        }
                        (void)size;
                        drag.uvFitOk = worst < 0.02f;
                    }
                }
                // Where each selected vertex ends up (world), with its new UV.
                std::map<int, Vec2> moveBy;
                for (auto [k, f] : follow) {
                    Vec2 d = delta * f;
                    if (drag.uvFitOk && k < s.vertexCount()) {
                        double wx = drag.startWorld0[k * 2] + d.x, wy = drag.startWorld0[k * 2 + 1] + d.y;
                        float u = clampf((float)(drag.worldToUvX[0] * wx + drag.worldToUvX[1] * wy + drag.worldToUvX[2]), 0, 1);
                        float vv = clampf((float)(drag.worldToUvY[0] * wx + drag.worldToUvY[1] * wy + drag.worldToUvY[2]), 0, 1);
                        a->uvs[k * 2] = u; a->uvs[k * 2 + 1] = vv;
                        float nx = (float)(drag.uvToWorldX[0] * u + drag.uvToWorldX[1] * vv + drag.uvToWorldX[2]);
                        float ny = (float)(drag.uvToWorldY[0] * u + drag.uvToWorldY[1] * vv + drag.uvToWorldY[2]);
                        d = Vec2(nx - drag.startWorld0[k * 2], ny - drag.startWorld0[k * 2 + 1]);
                    }
                    moveBy[k] = d;
                }
                if (!a->isWeighted()) {
                    const Bone& b = doc.sk.bones[slotBone];
                    for (auto& [k, d] : moveBy) {
                        Vec2 w = b.localToWorld({s.vertices[k * 2], s.vertices[k * 2 + 1]});
                        Vec2 l = b.worldToLocal(w + d);
                        a->vertices[k * 2] = l.x; a->vertices[k * 2 + 1] = l.y;
                    }
                } else {
                    size_t bi = 0, vi = 0;
                    for (int k = 0; k < a->vertexCount(); k++) {
                        int n = a->bones[bi++];
                        auto mv = moveBy.find(k);
                        for (int q = 0; q < n; q++, bi++, vi += 3) {
                            if (mv == moveBy.end()) continue;
                            const Bone& b = doc.sk.bones[a->bones[bi]];
                            Vec2 o = b.worldToLocal({b.worldX, b.worldY}), d2 = b.worldToLocal(Vec2(b.worldX, b.worldY) + mv->second);
                            a->vertices[vi] = s.vertices[vi] + d2.x - o.x;
                            a->vertices[vi + 1] = s.vertices[vi + 1] + d2.y - o.y;
                        }
                    }
                }
            } else if (doc.currentAnimation()) {
                // Animate mode: the moved vertices become deform offsets at this frame, keyed with
                // Auto Key or left pending (orange) until keyed, as in Spine.
                const Slot& slot = doc.sk.slots[si];
                int len = a->deformLength();
                if (!drag.deformCaptured) { // the deform shown when the drag started
                    drag.deformBase = slot.deform.size() == (size_t)len && slot.deformFor == a->name ? slot.deform : std::vector<float>(len, 0.0f);
                    drag.deformCaptured = true;
                }
                std::vector<float> nd = drag.deformBase;
                if (!a->isWeighted()) {
                    const Bone& b = doc.sk.bones[slot.bone];
                    Vec2 o = b.worldToLocal({b.worldX, b.worldY}), d2 = b.worldToLocal(Vec2(b.worldX, b.worldY) + delta);
                    for (auto [v, f] : follow) { nd[v * 2] += (d2.x - o.x) * f; nd[v * 2 + 1] += (d2.y - o.y) * f; }
                } else {
                    size_t bi = 0, fi = 0;
                    for (int v = 0; v < a->vertexCount(); v++) {
                        int n = a->bones[bi++];
                        const auto fo = follow.find(v);
                        for (int q = 0; q < n; q++, bi++, fi += 2) {
                            if (fo == follow.end()) continue;
                            const Bone& b = doc.sk.bones[a->bones[bi]];
                            Vec2 o = b.worldToLocal({b.worldX, b.worldY}), d2 = b.worldToLocal(Vec2(b.worldX, b.worldY) + delta);
                            nd[fi] += (d2.x - o.x) * fo->second;
                            nd[fi + 1] += (d2.y - o.y) * fo->second;
                        }
                    }
                }
                doc.setDeform(si, a->name, nd);
            }
            doc.dirty = true;
        }
        if (!down) { drag.moved ? doc.commitEdit() : doc.cancelEdit(); drag.active = false; }
        return;
    }

    if (drag.kind == 9 || drag.kind == 10) { // Path editing: move a point / handle, or pull the handles of a point just added
        int si2 = -1;
        Attachment* a = selectedAttachment(&si2);
        if (a && a->type == AttachmentType::Path && si2 >= 0 && drag.pathVertex >= 0 && (drag.moved || drag.kind == 10)) {
            const Bone& b = doc.sk.bones[doc.data.slots[si2].bone];
            Vec2 delta = mw - drag.startWorld;
            if (drag.kind == 9) {
                const Attachment& s = drag.startAtt;
                *a = s;
                int k = drag.pathVertex, ak = (k / 3) * 3 + 1;
                auto moved = [&](int idx) { Vec2 w0 = b.localToWorld({s.vertices[idx * 2], s.vertices[idx * 2 + 1]}); return b.worldToLocal(w0 + delta); };
                if (k == ak) { // the point carries its handles
                    for (int idx : {ak - 1, ak, ak + 1}) { Vec2 l = moved(idx); a->vertices[idx * 2] = l.x; a->vertices[idx * 2 + 1] = l.y; }
                } else {
                    Vec2 l = moved(k);
                    a->vertices[k * 2] = l.x; a->vertices[k * 2 + 1] = l.y;
                    if (drag.pathMirror) {
                        int other = k == ak - 1 ? ak + 1 : ak - 1;
                        a->vertices[other * 2] = 2 * s.vertices[ak * 2] - l.x;
                        a->vertices[other * 2 + 1] = 2 * s.vertices[ak * 2 + 1] - l.y;
                    }
                }
            } else {
                int ak = drag.pathVertex + 1;
                Vec2 l = b.worldToLocal(mw);
                float ax = a->vertices[ak * 2], ay = a->vertices[ak * 2 + 1];
                a->vertices[(ak + 1) * 2] = l.x; a->vertices[(ak + 1) * 2 + 1] = l.y;
                a->vertices[(ak - 1) * 2] = 2 * ax - l.x; a->vertices[(ak - 1) * 2 + 1] = 2 * ay - l.y;
            }
            a->worldVerticesLength = (int)a->vertices.size();
            a->lengths = computePathLengths(a->vertices, a->closed);
            doc.dirty = true;
        }
        if (!down) {
            if (drag.kind == 9) { drag.moved ? doc.commitEdit() : doc.cancelEdit(); }
            else doc.commitEdit();
            drag.active = false;
        }
        return;
    }

    if (drag.kind == 8) { // New: move a hull vertex being placed
        if (down && drag.moved && selSlot >= 0 && drag.newPoint >= 0 && drag.newPoint < (int)newHull.size()) {
            if (!drag.hullMoved) { hullStep(); drag.hullMoved = true; }
            newHull[drag.newPoint] = doc.sk.bones[doc.data.slots[selSlot].bone].worldToLocal(mw);
        }
        if (!down) drag.active = false;
        return;
    }

    if (drag.kind == 3) { // box select
        if (!down) {
            ImVec2 a = drag.startScreen;
            float x0 = std::min(a.x, mouse.x), x1 = std::max(a.x, mouse.x), y0 = std::min(a.y, mouse.y), y1 = std::max(a.y, mouse.y);
            auto inBox = [&](ImVec2 p) { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; };
            // The Weights tool box-selects the selected mesh's vertices too (Direct mode, or Ctrl+drag in Brush mode).
            const bool weightVerts = doc.tool == Tool::Weights && selAtt && selAtt->type == AttachmentType::Mesh && selAtt->isWeighted();
            if (meshEditing || weightVerts) {
                std::vector<float> wv;
                meshWorld(doc, selSlot, *selAtt, wv);
                for (int k = 0; k < selAtt->vertexCount(); k++)
                    if (inBox(toScreen({wv[k * 2], wv[k * 2 + 1]})) && std::find(meshSelection.begin(), meshSelection.end(), k) == meshSelection.end())
                        meshSelection.push_back(k);
                if (meshEditing && meshMode == MeshMode::Delete && !meshSelection.empty()) { // Delete: the box removes what it holds
                    std::string an = selAtt->name;
                    bool weighted = selAtt->isWeighted();
                    if (!doc.deleteMeshVertices(selSlot, an, meshSelection)) setStatus(weighted ? "Unbind weights before deleting vertices" : "A mesh needs at least 3 vertices");
                    meshSelection.clear();
                }
            } else if (drag.moved) {
                // Marquee: bones whose origin is inside, and images whose outline touches the box.
                // Shift/Ctrl (the `add` the press saw) keeps the existing selection, otherwise it was cleared on press.
                auto addOnce = [&](const Sel& s) { if (!doc.isSelected(s)) doc.select(s, true); }; // a marquee adds, never toggles
                if (showBones && selectBones)
                    for (size_t i = 0; i < doc.sk.bones.size(); i++)
                        if (boneVisible((int)i) && inBox(toScreen({doc.sk.bones[i].worldX, doc.sk.bones[i].worldY})))
                            addOnce({SelType::Bone, (int)i, ""});
                if (showImages && selectImages && doc.tool != Tool::Pose) {
                    for (int si = 0; si < (int)doc.sk.slots.size(); si++) {
                        if (!slotVisible(si)) continue;
                        const Attachment* a = doc.sk.attachmentFor(doc.sk.slots[si]);
                        std::vector<float> wv;
                        if (!a || !doc.sk.worldVertices(doc.sk.slots[si], *a, wv)) continue;
                        float mx0 = 1e9f, my0 = 1e9f, mx1 = -1e9f, my1 = -1e9f;
                        for (size_t k = 0; k + 1 < wv.size(); k += 2) {
                            ImVec2 p = toScreen({wv[k], wv[k + 1]});
                            mx0 = std::min(mx0, p.x); my0 = std::min(my0, p.y);
                            mx1 = std::max(mx1, p.x); my1 = std::max(my1, p.y);
                        }
                        if (mx1 < x0 || mx0 > x1 || my1 < y0 || my0 > y1) continue;
                        // Same selection a click on the image makes: the attachment in Setup, its bone in Animate.
                        Sel s = doc.mode == Mode::Setup ? Sel{SelType::Attachment, si, a->name} : Sel{SelType::Bone, doc.data.slots[si].bone, ""};
                        addOnce(s);
                    }
                }
            }
            drag.active = false;
        }
        return;
    }

    if (drag.kind == 4) { // create bone
        if (!down) {
            if (drag.moved) {
                int parent = drag.createParent;
                doc.updatePose();
                std::vector<int> slots;
                for (const std::string& name : createPicks) slots.push_back(doc.data.findSlot(name));
                if (!drag.createImage.empty()) slots.push_back(doc.data.findSlot(drag.createImage));
                doc.createBoneForSlots(parent, drag.startWorld, mw, slots);
                createPicks.clear();
            } else if (!drag.createImage.empty()) { // Ctrl+click: pick the image, or let it go again
                auto it = std::find(createPicks.begin(), createPicks.end(), drag.createImage);
                if (it != createPicks.end()) createPicks.erase(it);
                else createPicks.push_back(drag.createImage);
                if (!createPicks.empty()) setStatus(createPicks.size() == 1 ? "1 image picked: drag to draw its bone" : std::to_string(createPicks.size()) + " images picked: drag to draw their bone");
            } else if (!io.KeyCtrl) {
                int b = pickBone(mouse);
                if (b < 0) { doc.clearSelection(); createPicks.clear(); }
            }
            drag.active = false;
        }
        return;
    }

    // Tool drag (kind 1).
    if (drag.moved) {
        Vec2 delta = mw - drag.startWorld;
        if (!drag.bones.empty() && drag.bones.size() > 1 && (drag.tool == Tool::Rotate || drag.tool == Tool::Scale)) {
            // Group rotate / scale about the pivot: every bone keeps its place relative to the pivot.
            Vec2 pv = drag.pivot;
            float d = 0, r = 1;
            if (drag.tool == Tool::Rotate) {
                d = wrapDeg(atan2Deg(mw.y - pv.y, mw.x - pv.x) - atan2Deg(drag.startWorld.y - pv.y, drag.startWorld.x - pv.x));
            } else {
                float d0 = (drag.startWorld - pv).len(), d1 = (mw - pv).len();
                r = d0 > 4 / zoom ? d1 / d0 : 1;
            }
            float rad = d * degRad, cs = std::cos(rad), sn = std::sin(rad);
            for (size_t i = 0; i < drag.bones.size(); i++) {
                int bi = drag.bones[i];
                const Bone& b = doc.sk.bones[bi];
                Vec2 q = drag.startWorldPos[i] - pv;
                Vec2 np = drag.tool == Tool::Rotate ? pv + Vec2(cs * q.x - sn * q.y, sn * q.x + cs * q.y) : pv + q * r;
                Vec2 l = b.worldToParent(doc.sk, np);
                Document::LocalPose p = drag.startPose[i];
                p.x = l.x; p.y = l.y;
                const WorldMatrix& pm = doc.sk.parentMatrix(bi);
                bool reflect = pm.a * pm.d - pm.b * pm.c < 0;
                if (drag.tool == Tool::Rotate) {
                    p.rotation = drag.startPose[i].rotation + (reflect ? -d : d);
                    doc.setBonePose(bi, p, (int)Channel::Rotate | (int)Channel::Translate);
                } else {
                    p.sx = drag.startPose[i].sx * r; p.sy = drag.startPose[i].sy * r;
                    doc.setBonePose(bi, p, (int)Channel::Scale | (int)Channel::Translate);
                }
            }
        } else if (!drag.bones.empty()) {
            for (size_t i = 0; i < drag.bones.size(); i++) {
                int bi = drag.bones[i];
                Document::LocalPose p = drag.startPose[i];
                const Bone& b = doc.sk.bones[bi];
                Vec2 origin = drag.startWorldPos[i];
                const WorldMatrix& pm = doc.sk.parentMatrix(bi);
                bool reflect = pm.a * pm.d - pm.b * pm.c < 0;
                switch (drag.tool) {
                case Tool::Rotate: {
                    float a0 = atan2Deg(drag.startWorld.y - origin.y, drag.startWorld.x - origin.x);
                    float a1 = atan2Deg(mw.y - origin.y, mw.x - origin.x);
                    float d = wrapDeg(a1 - a0);
                    p.rotation = drag.startPose[i].rotation + (reflect ? -d : d);
                    doc.setBonePose(bi, p, (int)Channel::Rotate);
                    break;
                }
                case Tool::Translate: {
                    Vec2 target = origin + delta;
                    if (drag.handle == 1) target = origin + drag.axX * delta.dot(drag.axX);
                    else if (drag.handle == 2) target = origin + drag.axY * delta.dot(drag.axY);
                    else if (io.KeyShift) { // constrain to the dominant axis
                        if (std::fabs(delta.x) > std::fabs(delta.y)) target.y = origin.y; else target.x = origin.x;
                    }
                    Vec2 l = b.worldToParent(doc.sk, target);
                    p.x = l.x; p.y = l.y;
                    doc.setBonePose(bi, p, (int)Channel::Translate);
                    break;
                }
                case Tool::Scale: {
                    float ang = drag.startAngles[i] * degRad;
                    Vec2 u(std::cos(ang), std::sin(ang)), vv(-std::sin(ang), std::cos(ang));
                    Vec2 d0 = drag.startWorld - origin, d1 = mw - origin;
                    float minD = 4 / zoom;
                    if (drag.handle != 2 && std::fabs(d0.dot(u)) > minD) p.sx = drag.startPose[i].sx * d1.dot(u) / d0.dot(u);
                    if (drag.handle != 1 && std::fabs(d0.dot(vv)) > minD) p.sy = drag.startPose[i].sy * d1.dot(vv) / d0.dot(vv);
                    if (drag.handle == 3 || (drag.handle == 0 && io.KeyShift)) { // uniform
                        float r = d1.len() / std::max(minD, d0.len());
                        p.sx = drag.startPose[i].sx * r;
                        p.sy = drag.startPose[i].sy * r;
                    }
                    doc.setBonePose(bi, p, (int)Channel::Scale);
                    break;
                }
                case Tool::Shear: {
                    // The grabbed axis follows the mouse round the origin; the turn is accumulated frame by frame so it
                    // keeps going past 180 degrees (the bone flips) instead of snapping back.
                    static double stamp = -1; static float acc = 0, prevA = 0;
                    float a1 = atan2Deg(mw.y - origin.y, mw.x - origin.x);
                    if (stamp != drag.startTime || i == 0) {
                        if (stamp != drag.startTime) { stamp = drag.startTime; acc = 0; prevA = atan2Deg(drag.startWorld.y - origin.y, drag.startWorld.x - origin.x); }
                        if (i == 0) { acc += wrapDeg(a1 - prevA); prevA = a1; }
                    }
                    float d = acc;
                    if (drag.handle == 2 || (drag.handle != 1 && io.KeyShift)) p.shy = drag.startPose[i].shy + d;
                    else p.shx = drag.startPose[i].shx + d;
                    doc.setBonePose(bi, p, (int)Channel::Shear);
                    break;
                }
                case Tool::Pose:
                    // The dragged bone itself turns about its joint (the root moves); its image and children follow.
                    doc.poseDrag(bi, drag.startPose[i], origin, drag.startWorld, mw);
                    break;
                default: break;
                }
            }
        } else if (drag.attachment.type == SelType::Attachment) {
            int si = drag.attachment.index;
            Attachment* a = selectedAttachment();
            const Bone& b = doc.sk.bones[doc.data.slots[si].bone];
            if (a) {
                const Attachment& s = drag.startAtt;
                if (s.type == AttachmentType::Region || s.type == AttachmentType::Point || s.type == AttachmentType::Mesh) {
                    Vec2 origin = b.localToWorld({s.x, s.y});
                    Document::ImagePlace to = Document::imagePlace(s);
                    // How far the mouse has gone round the origin; a mirrored bone turns the other way.
                    float turn = wrapDeg(atan2Deg(mw.y - origin.y, mw.x - origin.x) - atan2Deg(drag.startWorld.y - origin.y, drag.startWorld.x - origin.x));
                    if (b.a * b.d - b.b * b.c < 0) turn = -turn;
                    switch (drag.tool) {
                    case Tool::Translate: case Tool::Pose: {
                        Vec2 dd = delta;
                        if (drag.handle == 1) dd = drag.axX * delta.dot(drag.axX);
                        else if (drag.handle == 2) dd = drag.axY * delta.dot(drag.axY);
                        Vec2 l = b.worldToLocal(origin + dd);
                        to.x = l.x; to.y = l.y;
                        break;
                    }
                    case Tool::Rotate: to.rotation = s.rotation + turn; break;
                    case Tool::Scale: {
                        Vec2 v0 = drag.startWorld - origin, v1 = mw - origin;
                        float d0 = v0.len(), d1 = v1.len();
                        if (drag.handle == 1 || drag.handle == 2) {
                            Vec2 ax = drag.handle == 1 ? drag.axX : drag.axY;
                            if (std::fabs(v0.dot(ax)) > 2 / zoom) {
                                float r = v1.dot(ax) / v0.dot(ax);
                                if (drag.handle == 1) to.scaleX = s.scaleX * r; else to.scaleY = s.scaleY * r;
                            }
                        } else if (d0 > 2 / zoom) { to.scaleX = s.scaleX * d1 / d0; to.scaleY = s.scaleY * d1 / d0; }
                        break;
                    }
                    case Tool::Shear:
                        if (drag.handle == 2 || (drag.handle != 1 && io.KeyShift)) to.shearY = s.shearY + turn;
                        else to.shearX = s.shearX + turn;
                        break;
                    default: break;
                    }
                    if (s.type == AttachmentType::Point) { a->x = to.x; a->y = to.y; a->rotation = to.rotation; a->scaleX = to.scaleX; a->scaleY = to.scaleY; }
                    else {
                        const bool wasRegion = a->type == AttachmentType::Region;
                        if (doc.placeImage(si, *a, s, to) && wasRegion && a->type == AttachmentType::Mesh) setStatus(kShearMeshNote);
                    }
                } else if (a->isVertex()) { // translate whole unweighted vertex attachment
                    for (size_t k = 0; k + 1 < s.vertices.size(); k += 2) {
                        Vec2 l = b.worldToLocal(b.localToWorld({s.vertices[k], s.vertices[k + 1]}) + delta);
                        a->vertices[k] = l.x; a->vertices[k + 1] = l.y;
                    }
                }
                doc.dirty = true;
            }
        }
        doc.updatePose();
    }
    if (!down) {
        if (drag.moved && drag.attachment.type == SelType::Attachment)
            if (const Attachment* a = selectedAttachment()) doc.placeDeformKeys(drag.attachment.index, drag.startAtt, *a);
        if (drag.moved) doc.commitEdit(); else doc.cancelEdit();
        drag.active = false;
    }
}

// ---- gizmos ----

Editor::GizmoTarget Editor::gizmoTarget() {
    GizmoTarget g;
    if (doc.tool == Tool::Pose || doc.tool == Tool::Create || doc.tool == Tool::Weights) return g;
    // Several bones selected: the gizmo sits on the world origin, the pivot for group rotate and scale.
    if (doc.selectedBones().size() > 1) {
        g.valid = true;
        g.origin = {0, 0};
        return g;
    }
    Sel p = doc.primary();
    float rot = 0, rotY = 90; // rotY: direction of the Y axis (differs from rot + 90 once the bone is sheared)
    Vec2 origin;
    int parentBone = -1;
    // Where a local direction points in the world.
    auto side = [](const WorldMatrix& m, float deg) { return atan2Deg(m.c * cosDeg(deg) + m.d * sinDeg(deg), m.a * cosDeg(deg) + m.b * sinDeg(deg)); };
    if (p.type == SelType::Bone && p.index < (int)doc.sk.bones.size()) {
        const Bone& b = doc.sk.bones[p.index];
        origin = {b.worldX, b.worldY};
        rot = b.worldRotationX();
        rotY = b.worldRotationY();
        parentBone = b.parent;
        if (b.inherit == Inherit::Normal) {
            const WorldMatrix& pm = doc.sk.parentMatrix(p.index);
            g.restX = side(pm, b.arotation + (b.ascaleX < 0 ? 180 : 0));
            g.restY = side(pm, b.arotation + (b.ascaleY < 0 ? 270 : 90));
        } else { g.restX = rot - b.ashearX; g.restY = rotY - b.ashearY; }
        g.leans = true;
    } else if (p.type == SelType::Attachment && doc.mode == Mode::Setup && p.index < (int)doc.sk.slots.size()) {
        int si = -1;
        Attachment* a = selectedAttachment(&si);
        if (!a || si < 0) return g;
        const Bone& b = doc.sk.bones[doc.data.slots[si].bone];
        if (doc.tool == Tool::Shear && a->type != AttachmentType::Region && a->type != AttachmentType::Mesh) return g; // only images can lean
        if (a->type == AttachmentType::Region || a->type == AttachmentType::Point || a->type == AttachmentType::Mesh) {
            origin = b.localToWorld({a->x, a->y});
            rot = b.worldRotationX() + a->rotation;
            if (doc.tool == Tool::Shear || (doc.tool == Tool::Scale && a->type == AttachmentType::Mesh)) { // the image's real sides
                rot = side(b, a->rotation + a->shearX);
                rotY = side(b, a->rotation + 90 + a->shearY);
                g.restX = side(b, a->rotation);
                g.restY = side(b, a->rotation + 90);
                g.leans = true;
            } else rotY = rot + 90;
        } else if (a->isVertex() && !a->isWeighted()) {
            origin = {b.worldX, b.worldY};
            rot = b.worldRotationX();
        } else return g;
        parentBone = doc.data.slots[si].bone;
    } else return g;
    if (doc.tool == Tool::Translate) { // the Local / Parent / World toggle only affects translation
        if (doc.axes == Axes::World) rot = 0;
        else if (doc.axes == Axes::Parent) rot = parentBone >= 0 ? doc.sk.bones[parentBone].worldRotationX() : 0;
    }
    g.valid = true;
    g.origin = origin;
    g.x = {cosDeg(rot), sinDeg(rot)};
    g.y = {-sinDeg(rot), cosDeg(rot)};
    // The Shear gizmo follows the real axes: shearing X turns only the X axis, shearing Y only the Y axis, as in Spine.
    if (doc.tool == Tool::Shear) g.y = {cosDeg(rotY), sinDeg(rotY)};
    return g;
}

// Gizmo geometry in screen pixels (before DPI scale).
static const float kAxisLen = 56, kRingR = 22, kShearLen = 49, kHandleTol = 6, kShaftStart = 19; // kAxisLen: arrow tip / scale box end

int Editor::gizmoHit(ImVec2 m) {
    GizmoTarget g = gizmoTarget();
    if (!g.valid) return 0;
    const float u = uiScale * gizmoScale();
    ImVec2 c = toScreen(g.origin);
    Vec2 cp(c.x, c.y), mp(m.x, m.y);
    Vec2 ax(g.x.x, -g.x.y), ay(g.y.x, -g.y.y); // screen-space directions
    float tol = kHandleTol * u;
    auto seg = [&](Vec2 a, Vec2 b) { return distToSegment(mp, cp + a, cp + b) < tol; };
    switch (doc.tool) {
    case Tool::Rotate: return std::fabs((mp - cp).len() - kRingR * u) < tol ? 3 : 0;
    case Tool::Translate:
        if ((mp - cp).len() < 5 * u) return 3;
        if (seg(ax * (kShaftStart * u), ax * ((kAxisLen + 3) * u))) return 1;
        if (seg(ay * (kShaftStart * u), ay * ((kAxisLen + 3) * u))) return 2;
        return 0;
    case Tool::Scale:
        if ((mp - cp).len() < 6 * u) return 3;
        if ((mp - (cp + ax * ((kAxisLen - 5.5f) * u))).len() < 9 * u || seg(ax * (kShaftStart * u), ax * (kAxisLen * u))) return 1;
        if ((mp - (cp + ay * ((kAxisLen - 5.5f) * u))).len() < 9 * u || seg(ay * (kShaftStart * u), ay * (kAxisLen * u))) return 2;
        return 0;
    case Tool::Shear:
        // Four handles, one per direction: the X pair shears along X, the Y pair along Y.
        if ((mp - (cp + ax * (kShearLen * u))).len() < 9 * u || (mp - (cp - ax * (kShearLen * u))).len() < 9 * u ||
            seg(ax * (kShaftStart * u), ax * (kShearLen * u)) || seg(ax * (-kShaftStart * u), ax * (-kShearLen * u))) return 1;
        if ((mp - (cp + ay * (kShearLen * u))).len() < 9 * u || (mp - (cp - ay * (kShearLen * u))).len() < 9 * u ||
            seg(ay * (kShaftStart * u), ay * (kShearLen * u)) || seg(ay * (-kShaftStart * u), ay * (-kShearLen * u))) return 2;
        return 0;
    default: return 0;
    }
}

void Editor::drawGizmo(ImDrawList* dl) {
    GizmoTarget g = gizmoTarget();
    if (!g.valid) return;
    const float u = uiScale * gizmoScale();
    ImVec2 c = toScreen(g.origin);
    ImVec2 ax(g.x.x, -g.x.y), ay(g.y.x, -g.y.y);
    int active = drag.active && drag.kind == 1 ? drag.handle : hoverHandle;
    auto pick = [&](int handle, ImU32 normal, ImU32 lit) { return active == handle ? lit : normal; };
    ImU32 red = IM_COL32(225, 60, 60, 255), redLit = IM_COL32(255, 140, 130, 255);
    ImU32 green = IM_COL32(70, 200, 80, 255), greenLit = IM_COL32(150, 250, 150, 255);
    ImU32 white = IM_COL32(255, 255, 255, 255), yellow = IM_COL32(240, 200, 60, 255);
    auto at = [&](ImVec2 d, float len) { return ImVec2(c.x + d.x * len * u, c.y + d.y * len * u); };
    auto arrow = [&](ImVec2 d, ImU32 cc) {
        ImVec2 tip = at(d, kAxisLen + 7), base = at(d, kAxisLen - 3), n(-d.y, d.x);
        dl->AddTriangleFilled(tip, ImVec2(base.x + n.x * 5 * u, base.y + n.y * 5 * u), ImVec2(base.x - n.x * 5 * u, base.y - n.y * 5 * u), cc);
    };
    // Gizmos follow the reference artwork: tapered shafts that start clear of the origin, opaque red (X) and green (Y).
    ImU32 gRed = IM_COL32(228, 0, 0, 255), gGreen = IM_COL32(0, 228, 0, 255);
    auto shaft = [&](ImVec2 d, float from, float to, ImU32 cc) { // thin at the origin end, wider at the far end
        ImVec2 n(-d.y, d.x), s = at(d, from), e = at(d, to);
        const float w0 = 0.8f * u, w1 = 1.9f * u;
        ImVec2 q[4] = {ImVec2(s.x + n.x * w0, s.y + n.y * w0), ImVec2(e.x + n.x * w1, e.y + n.y * w1),
                       ImVec2(e.x - n.x * w1, e.y - n.y * w1), ImVec2(s.x - n.x * w0, s.y - n.y * w0)};
        dl->AddConvexPolyFilled(q, 4, cc);
    };
    switch (doc.tool) {
    case Tool::Rotate: {
        // An open ring (clockwise from 3 o'clock round to 12) ending in an arrowhead.
        ImU32 cc = pick(3, gRed, redLit);
        const float R = kRingR * u, th = (active == 3 ? 4.8f : 4.2f) * u, pi = 3.14159265f;
        dl->PathClear();
        dl->PathArcTo(c, R, 0.0f, 1.5f * pi - 0.02f, 48);
        dl->PathStroke(cc, 0, th);
        ImVec2 top(c.x, c.y - R);
        dl->AddTriangleFilled(ImVec2(top.x + 8.5f * u, top.y), ImVec2(top.x - 0.5f * u, top.y - 5 * u), ImVec2(top.x - 0.5f * u, top.y + 5 * u), cc);
        break;
    }
    case Tool::Translate: {
        ImU32 cx = pick(1, gRed, redLit), cy = pick(2, gGreen, greenLit);
        auto arrowDir = [&](ImVec2 d, ImU32 cc) {
            ImVec2 n(-d.y, d.x), base = at(d, kAxisLen * 0.78f), tip = at(d, kAxisLen);
            shaft(d, kShaftStart, kAxisLen * 0.78f, cc);
            dl->AddTriangleFilled(tip, ImVec2(base.x + n.x * 7.5f * u, base.y + n.y * 7.5f * u), ImVec2(base.x - n.x * 7.5f * u, base.y - n.y * 7.5f * u), cc);
        };
        arrowDir(ax, cx);
        arrowDir(ay, cy);
        break;
    }
    case Tool::Scale: {
        ImU32 cx = pick(1, gRed, redLit), cy = pick(2, gGreen, greenLit);
        auto boxDir = [&](ImVec2 d, ImU32 cc) {
            shaft(d, kShaftStart, kAxisLen * 0.78f, cc);
            ImVec2 m = at(d, kAxisLen - 5.5f);
            dl->AddRectFilled(ImVec2(m.x - 5.5f * u, m.y - 5.5f * u), ImVec2(m.x + 5.5f * u, m.y + 5.5f * u), cc, 1.0f * u);
        };
        boxDir(ax, cx);
        boxDir(ay, cy);
        break;
    }
    case Tool::Shear: {
        ImU32 cx = pick(1, gRed, redLit), cy = pick(2, gGreen, greenLit);
        if (g.leans) {
            // How far each axis leans: a wedge at both of its ends, from where the axis was to where it is, which grow into a
            // full circle at half a turn, and thin lines that stay where the axis was. Past half a turn the short way round is shown.
            const float R = kShearLen * 0.6f * u, d2r = 3.14159265f / 180.0f;
            auto wedges = [&](float rest, Vec2 now, int r, int gr) {
                const float sweep = wrapDeg(atan2Deg(now.y, now.x) - rest);
                if (std::fabs(sweep) < 0.05f) return;
                const ImU32 fill = IM_COL32(r, gr, 40, 80), rim = IM_COL32(r, gr, 40, 150), line = IM_COL32(r, gr, 40, 220);
                for (float end : {0.0f, 180.0f}) {
                    const float a0 = -(rest + end) * d2r, a1 = a0 - sweep * d2r;
                    const int segs = std::max(4, (int)(std::fabs(sweep) / 3));
                    // Two halves, each convex. Hard edges here, or they would overlap in a soft seam; the rim smooths the outside.
                    const ImDrawListFlags was = dl->Flags;
                    dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;
                    for (int s = 0; s < 2; s++) {
                        dl->PathClear();
                        dl->PathLineTo(c);
                        dl->PathArcTo(c, R, a0 + (a1 - a0) * s / 2, a0 + (a1 - a0) * (s + 1) / 2, segs);
                        dl->PathFillConvex(fill);
                    }
                    dl->Flags = was;
                    dl->PathClear();
                    dl->PathArcTo(c, R, a0, a1, segs * 2);
                    dl->PathStroke(rim, 0, 1.3f * u);
                    const ImVec2 d(std::cos(a0), std::sin(a0));
                    dl->AddLine(at(d, 14), at(d, kShearLen * 0.76f), line, 1.6f * u);
                }
            };
            wedges(g.restX, g.x, 228, 40);
            wedges(g.restY, g.y, 40, 228);
        }
        auto dotDir = [&](ImVec2 d, ImU32 cc) {
            shaft(d, kShaftStart, kShearLen - 3, cc);
            dl->AddCircleFilled(at(d, kShearLen), 4.6f * u, cc, 20);
        };
        dotDir(ax, cx); dotDir(ImVec2(-ax.x, -ax.y), cx);
        dotDir(ay, cy); dotDir(ImVec2(-ay.x, -ay.y), cy);
        break;
    }
    default: break;
    }
}

// ---- hover feedback ----

bool Editor::slotSelected(int si) {
    int selSlot = -1;
    const Attachment* sel = selectedAttachment(&selSlot);
    const Attachment* a = doc.sk.attachmentFor(doc.sk.slots[si]);
    if (a && std::find(createPicks.begin(), createPicks.end(), doc.data.slots[si].name) != createPicks.end()) return true;
    return a && (doc.isSelected({SelType::Slot, si, ""}) || (selSlot == si && sel && sel->name == a->name) || doc.isSelected({SelType::Attachment, si, a->name}));
}

void Editor::drawImageOutlines() {
    if (!showImages || !gPrefs.highlight) return;
    const bool smooth = gPrefs.highlightSmooth != 0;
    auto imagePath = [this](const Attachment& a, int seq) { return doc.imagePathFor(a, seq); };
    const float width = 1.6f * std::max(1.0f, uiScale);
    std::vector<int> selected;
    const bool editingMesh = meshMode != MeshMode::Off || doc.tool == Tool::Weights; // the mesh itself is what matters then
    for (int si : doc.sk.drawOrder) {
        const Attachment* a = doc.sk.attachmentFor(doc.sk.slots[si]);
        if (!a || !slotVisible(si) || !slotSelected(si)) continue;
        if (a->type == AttachmentType::Region || !editingMesh) selected.push_back(si);
    }
    const Color blue{90 / 255.0f, 210 / 255.0f, 1, 1}; // kSelect
    if (selected.size() > 24) gfx.drawOutline(doc.sk, selected, imagePath, blue, width, smooth); // very many: one outline round them all
    else for (int si : selected) gfx.drawOutline(doc.sk, {si}, imagePath, blue, width, smooth);
    if (hoverSlot >= 0 && hoverSlot < (int)doc.sk.slots.size() && slotVisible(hoverSlot) && !slotSelected(hoverSlot))
        gfx.drawOutline(doc.sk, {hoverSlot}, imagePath, Color(1, 1, 1, 1), width, smooth);
}

static void dottedPolygon(ImDrawList* dl, const std::vector<ImVec2>& p, ImU32 col, float dash, float gap, float th) {
    if (p.size() < 2) return;
    const ImVec2 lo = dl->GetClipRectMin(), hi = dl->GetClipRectMax();
    const double period = dash + gap;
    double along = 0; // how far round the outline the segment starts, so the dashes run on from one to the next
    for (size_t i = 0; i < p.size(); i++) {
        const ImVec2 a = p[i], b = p[(i + 1) % p.size()];
        const float len = dist(a, b);
        if (len < 0.001f) continue;
        const ImVec2 d((b.x - a.x) / len, (b.y - a.y) / len);
        // Only the part inside the view gets dashes: zoomed in, the rest would be thousands of them off the screen.
        float t0 = 0, t1 = len;
        auto clip = [&](float from, float dir, float min, float max) {
            if (std::fabs(dir) < 1e-6f) { if (from < min || from > max) t1 = -1; return; }
            const float u = (min - from) / dir, v = (max - from) / dir;
            t0 = std::max(t0, std::min(u, v));
            t1 = std::min(t1, std::max(u, v));
        };
        clip(a.x, d.x, lo.x - th, hi.x + th);
        clip(a.y, d.y, lo.y - th, hi.y + th);
        if (t1 > t0)
            for (double k = std::floor((along + t0) / period); k * period < along + t1; k++) {
                const float s = std::max(t0, (float)(k * period - along)), e = std::min(t1, (float)(k * period + dash - along));
                if (e > s) dl->AddLine(ImVec2(a.x + d.x * s, a.y + d.y * s), ImVec2(a.x + d.x * e, a.y + d.y * e), col, th);
            }
        along += len;
    }
}

void Editor::drawHover(ImDrawList* dl) {
    if (hoverSlot < 0 || hoverSlot >= (int)doc.sk.slots.size()) return;
    const Slot& slot = doc.sk.slots[hoverSlot];
    const Attachment* a = doc.sk.attachmentFor(slot);
    if (!a) return;
    std::vector<float> v;
    if (!doc.sk.worldVertices(slot, *a, v) || v.size() < 4) return;
    const bool isImage = a->type == AttachmentType::Region || a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh;
    if (slotSelected(hoverSlot) || (isImage && !gPrefs.highlight)) return; // it has its blue outline already
    if (!isImage || !gfx.image(doc.imagePathFor(*a, slot.sequenceIndex))) { // no picture to follow (drawImageOutlines): its shape
        const Attachment* gm = a;
        if (a->type == AttachmentType::LinkedMesh) gm = doc.data.findAttachment(doc.data.findSkin(a->parentSkin), hoverSlot, a->parentMesh);
        const bool mesh = a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh;
        const size_t n = mesh && gm && gm->hullLength > 0 ? std::min(v.size() / 2, (size_t)gm->hullLength) : v.size() / 2;
        std::vector<ImVec2> pts;
        for (size_t i = 0; i < n; i++) pts.push_back(toScreen({v[i * 2], v[i * 2 + 1]}));
        // White dashes over a dark under-stroke so they read on any art.
        dl->AddPolyline(pts.data(), (int)pts.size(), IM_COL32(0, 0, 0, 70), ImDrawFlags_Closed, 3.0f);
        dottedPolygon(dl, pts, IM_COL32(255, 255, 255, 240), 4 * uiScale, 3 * uiScale, 1.6f);
    }
    // Vertex dots, as in Spine's hover: every mesh vertex is a small handle on the traced shape.
    bool isMesh = a->type == AttachmentType::Mesh || a->type == AttachmentType::LinkedMesh;
    for (size_t i = 0; isMesh && i + 1 < v.size(); i += 2) {
        const ImVec2 p = toScreen({v[i], v[i + 1]});
        const size_t j = i + 3 < v.size() ? i + 2 : 0;
        const float r = std::clamp(dist(p, toScreen({v[j], v[j + 1]})) * 0.3f, 1.0f, 2.6f * uiScale); // close together: small, or they hide the outline
        dl->AddCircleFilled(p, r * 1.5f, IM_COL32(0, 0, 0, 150));
        dl->AddCircleFilled(p, r, IM_COL32(255, 255, 255, 255));
    }
}

// Name chip above the toolbar: the hovered bone/image, otherwise the selection's path through the hierarchy.
void Editor::drawHoverChip(ImDrawList* dl) {
    struct Item { Icon icon; ImU32 color; std::string text; };
    std::vector<Item> items;
    const SkeletonData& d = doc.data;
    const std::vector<char> constrained = doc.constrainedBones();
    auto boneItem = [&](int b) { return Item{b < (int)constrained.size() && constrained[b] ? Icon::BoneHollow : Icon::Bone, toU32(d.bones[b].color), d.bones[b].name}; };
    auto attIcon = [&](const Attachment* a) -> Icon {
        if (!a) return Icon::Region;
        switch (a->type) {
        case AttachmentType::Mesh: return Icon::Mesh;
        case AttachmentType::LinkedMesh: return Icon::LinkedMesh;
        case AttachmentType::BoundingBox: return Icon::BoundingBox;
        case AttachmentType::Path: return Icon::Path;
        case AttachmentType::Point: return Icon::Point;
        case AttachmentType::Clipping: return Icon::Clipping;
        default: return Icon::Region;
        }
    };
    auto chain = [&](int bone) {
        std::vector<int> c;
        for (int b = bone; b >= 0; b = d.bones[b].parent) c.push_back(b);
        if ((int)c.size() > gPrefs.breadcrumbs + 1) c.resize(gPrefs.breadcrumbs + 1); // Settings > Viewport > Breadcrumbs
        std::reverse(c.begin(), c.end());
        for (int b : c) items.push_back(boneItem(b));
    };
    bool hovering = hoverBone >= 0 || hoverSlot >= 0;
    if (hoverBone >= 0) items.push_back(boneItem(hoverBone));
    else if (hoverSlot >= 0) {
        const Attachment* a = doc.sk.attachmentFor(doc.sk.slots[hoverSlot]);
        items.push_back({attIcon(a), IM_COL32(120, 210, 220, 255), a ? a->name : d.slots[hoverSlot].name});
    } else {
        Sel p = doc.primary();
        if (p.type == SelType::Bone && p.index < (int)d.bones.size()) chain(p.index);
        else if ((p.type == SelType::Slot || p.type == SelType::Attachment) && p.index < (int)d.slots.size()) {
            chain(d.slots[p.index].bone);
            items.push_back({Icon::Slot, uiG(IM_COL32(230, 230, 230, 255)), d.slots[p.index].name});
            if (p.type == SelType::Attachment)
                items.push_back({attIcon(doc.data.findAttachment(doc.skin, p.index, p.name)), IM_COL32(120, 210, 220, 255), p.name});
        }
    }
    if (items.empty()) return;
    const float u = uiScale, isz = 15 * u, pad = 8 * u, sep = 14 * u;
    float w = pad * 2;
    for (size_t i = 0; i < items.size(); i++) w += isz + 4 * u + ImGui::CalcTextSize(items[i].text.c_str()).x + (i ? sep : 0);
    float h = 24 * u;
    float from, to;
    roomBesideTools(vpSize.x, from, to);
    ImVec2 mn(vpOrigin.x + std::max(from, (from + to - w) / 2), toolbarTop - h - 6 * u);
    ImVec2 mx(mn.x + w, mn.y + h);
    dl->AddRectFilled(mn, mx, hovering ? uiG(theme::hex(theme::kHover)) : uiG(theme::hex(theme::kPanel)), theme::kRoundS * uiScale);
    float x = mn.x + pad;
    for (size_t i = 0; i < items.size(); i++) {
        if (i) { drawIcon(dl, Icon::Chevron, ImVec2(x + sep / 2, (mn.y + mx.y) / 2), 10 * u, uiG(theme::hex(theme::kTextSecondary))); x += sep; }
        drawIcon(dl, items[i].icon, ImVec2(x + isz / 2, (mn.y + mx.y) / 2), isz, items[i].color);
        x += isz + 4 * u;
        dl->AddText(ImVec2(x, (mn.y + mx.y) / 2 - ImGui::GetTextLineHeight() / 2), uiTextColor(), items[i].text.c_str());
        x += ImGui::CalcTextSize(items[i].text.c_str()).x;
    }
}

// ---- toolbar ----

// A new, empty project says how to begin: a card with the first steps, then one line once there are images but no bones (or
// bones but no images). The x turns the hints off for good; Settings > General has the switch.
void Editor::startHints() {
    if (!showStartHints || doc.mode != Mode::Setup || showHome || splash.active()) return;
    const bool images = !doc.data.slots.empty(), bones = doc.data.bones.size() > 1;
    if (images && bones) return;
    const float u = uiScale;
    const bool card = !images && !bones && doc.tool != Tool::Create;
    if (vpSize.x < (card ? 380 : 300) * u || vpSize.y < (card ? 420 : 160) * u) return; // no room: it would cover the canvas
    ImGui::SetNextWindowPos(ImVec2(vpOrigin.x + vpSize.x / 2, vpOrigin.y + (card ? vpSize.y * 0.40f : 14 * u)), ImGuiCond_Always, ImVec2(0.5f, card ? 0.5f : 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(uiVec(theme::kPanel).x, uiVec(theme::kPanel).y, uiVec(theme::kPanel).z, 0.96f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, card ? ImVec2(20 * u, 16 * u) : ImVec2(14 * u, 8 * u));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, theme::kRoundL * u);
    ImGui::Begin(card ? "##tbStartHints" : "##tbNextHint", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                                          ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                                          ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar);
    auto hide = [&] {
        if (iconOnlyButton("##hidehints", Icon::Delete, false, 22 * u, tr("Hide the hints. Settings > General turns them back on."))) { showStartHints = false; saveSettingsFile(); }
    };
    if (card) {
        const float w = 320 * u, gap = ImGui::GetStyle().ItemSpacing.x, half = (w - gap) / 2, bh = 28 * u;
        auto text = [&](const char* s) { ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w); ImGui::TextDisabled("%s", s); ImGui::PopTextWrapPos(); };
        auto title = [&](const char* s) { ImGui::PushStyleColor(ImGuiCol_Text, uiVec(theme::kAccentSoft)); ImGui::TextUnformatted(s); ImGui::PopStyleColor(); };
        const float x0 = ImGui::GetCursorPosX();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(tr("Start your character"));
        ImGui::SameLine(x0 + w - 22 * u);
        hide();
        ImGui::Dummy(ImVec2(w, 4 * u));
        title(tr("1. Add images"));
        text(tr("Drag PNG files, a folder or a PSD into this window, or choose them here."));
        bool pick = iconButton("##hintimg", Icon::ImagesFolder, tr("Images..."), false, ImVec2(half, bh));
        ImGui::SameLine();
        bool psd = iconButton("##hintpsd", Icon::Psd, tr("Import PSD..."), false, ImVec2(half, bh));
        ImGui::Dummy(ImVec2(0, 6 * u));
        title(tr("2. Add bones"));
        text(tr("Press N, then drag in the canvas from one joint to the next."));
        if (iconButton("##hintbone", Icon::Bone, tr("Create bones"), false, ImVec2(half, bh))) doc.tool = Tool::Create;
        ImGui::Dummy(ImVec2(0, 6 * u));
        title(tr("3. Animate"));
        text(tr("Press Ctrl+Tab for Animate mode and add an animation."));
        ImGui::End();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor();
        if (pick) cmdImportImages(true);
        if (psd) cmdImportPsd();
        return;
    }
    const char* msg = doc.tool == Tool::Create ? tr("Drag from one joint to the next. A new bone joins the selected one.")
                    : images ? tr("Next: press N and drag from joint to joint to add bones")
                             : tr("Next: drag images or a PSD into this window");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(msg);
    ImGui::SameLine(0, 10 * u);
    hide();
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
}

void Editor::viewportToolbar() { viewportToolbarImpl(); }

void Editor::viewportToolbarImpl() {
    const float full = uiScale;
    float shrink = toolPanelSize <= 1 ? 0.74f : toolPanelSize == 2 ? 0.86f : 1.0f; // Settings > User interface > Tool panel size
    const bool stacked = toolsStacked();
    const int side = toolsSide(), panels = stacked ? 5 : 4;
    bool& custom = tbCustom[stacked];
    ImVec2* const tbPos = this->tbPos[stacked];
    // Names on the tool buttons: Automatic drops them when the panels would not fit in one row even at their smallest.
    const float wide = gPrefs.toolbarLabels == 2 ? 574.0f : 710.0f;
    const bool names = gPrefs.toolbarLabels == 1 || (gPrefs.toolbarLabels == 0 && (stacked ? vpSize.x >= 420 * full : custom || vpSize.x - 70 * full >= 710 * full * 0.74f));
    const float stackTop = 66 * full; // the stack stays below the mode and animation names
    if (stacked && !custom) shrink = std::min(shrink, std::max(0.74f, (vpSize.y - stackTop - 8 * full) / (538 * full))); // a low viewport: a little smaller, to stay one column
    else if (!custom) shrink = std::min(shrink, std::max(0.74f, (vpSize.x - 70 * full) / ((names ? wide : 574.0f) * full))); // a narrow viewport: a little smaller, to stay one row
    const float u = full * shrink;
    if (ImGui::GetTime() < weightsNoticeUntil) { // the Weights view is in the way of Edit Mesh
        const char* msg = "Leave the Weights view to edit the mesh: click Apply in Weights, or double-click empty space";
        ImVec2 ts = ImGui::CalcTextSize(msg);
        ImVec2 a(vpOrigin.x + (vpSize.x - ts.x) / 2 - 14 * full, vpOrigin.y + 44 * full), b(a.x + ts.x + 28 * full, a.y + ts.y + 16 * full);
        ImDrawList* fg = ImGui::GetForegroundDrawList();
        fg->AddRectFilled(a, b, IM_COL32(40, 34, 20, 235), 6 * full);
        fg->AddRect(a, b, IM_COL32(230, 170, 60, 255), 6 * full, 0, 1.2f);
        fg->AddText(ImVec2(a.x + 14 * full, a.y + 8 * full), IM_COL32(255, 225, 150, 255), msg);
    }
    const LeftButtons left;
    ImGuiStyle& st = ImGui::GetStyle();
    auto scaled = [&](const ImVec2& v) { return ImVec2(std::round(v.x * shrink), std::round(v.y * shrink)); };
    ImGui::PushFont(nullptr, st.FontSizeBase * shrink);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, scaled(stacked ? ImVec2(st.ItemSpacing.x, 3 * full) : st.ItemSpacing));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, scaled(st.ItemInnerSpacing));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, scaled(stacked ? ImVec2(5 * full, 5 * full) : st.WindowPadding));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, scaled(st.FramePadding));
    const float rowH = std::round(24 * u);
    // Separate panels (tools, transform fields, axes, visibility; in the stack also options), each its own window. Locked they stay
    // put; unlocked, drag the background of any of them anywhere over the viewport (they snap to its edges). Right-click the lock to reset.
    const float fw = 62 * u, toolsW = (names ? 92 : stacked ? 30 : 52) * u, tw = (names ? 100 : 30) * u, axesW = stacked ? toolsW : (names ? 82 : 56) * u, labelW = 52 * u, cellW = 24 * u;
    const float panelPadX = 2 * st.WindowPadding.x;
    const int panelRows[5] = {stacked ? 3 : 4, 4, stacked ? 3 : 4, 4, doc.mode == Mode::Setup ? 2 : 3};
    float panelH[5];
    for (int i = 0; i < 5; i++) panelH[i] = panelRows[i] * rowH + (panelRows[i] - 1) * st.ItemSpacing.y + 2 * st.WindowPadding.y;
    const float panelW[5] = {toolsW + panelPadX, tw + 4 * u + fw * 2 + st.ItemSpacing.x + 4 * u + 20 * u + panelPadX, axesW + panelPadX, labelW + 3 * (2 * u + cellW) + 2 * u + 46 * u + panelPadX, toolsW + panelPadX}; // 46: the Boxes toggle
    const float gap = 8 * u;
    static float lastRows[2] = {}, lastHeights[2][5] = {}, lastWidths[2][5] = {};
    float (&lastH)[5] = lastHeights[stacked], (&lastW)[5] = lastWidths[stacked];
    if (custom && lastRows[stacked] > 0 && (lastRows[stacked] != rowH || !std::equal(panelW, panelW + 5, lastW))) // another size: panels the user placed keep to the edge they were nearest
        for (int i = 0; i < panels; i++) {
            if (tbPos[i].y + lastH[i] / 2 > vpSize.y / 2) tbPos[i].y += lastH[i] - panelH[i];
            if (tbPos[i].x + lastW[i] / 2 > vpSize.x / 2) tbPos[i].x += lastW[i] - panelW[i];
        }
    lastRows[stacked] = rowH;
    std::copy(panelH, panelH + 5, lastH);
    std::copy(panelW, panelW + 5, lastW);
    if (resetToolbarPanels) { resetToolbarPanels = false; toolbarLocked = true; tbCustom[0] = tbCustom[1] = false; }
    static int dragPanel = -1;
    const ImVec2 zoomSize(70 * full, std::min(vpSize.y, 240 * full)); // the zoom controls, bottom-left; bottom-right when the stack is at the left
    const float zoomX = side == 0 ? vpSize.x - zoomSize.x : 0;
    const float rulers = showRulers ? 18 * full : 0;
    toolsLeft = toolsRight = 0;
    if (!custom && stacked) { // no places of the user's own: one column from the bottom up, at the chosen side. Too low for one: the rest beside it.
        const float base = vpSize.y - 8 * full;
        float in = 8 * full + (side == 0 ? rulers : 0), y = base, wide = 0;
        for (int i : {1, 3, 0, 2, 4}) {
            if (wide > 0 && y - panelH[i] < stackTop) { in += wide + gap; y = base; wide = 0; }
            y -= panelH[i];
            tbPos[i] = ImVec2(std::round(side == 0 ? in : vpSize.x - in - panelW[i]), std::round(y));
            y -= gap;
            wide = std::max(wide, panelW[i]);
        }
        (side == 0 ? toolsLeft : toolsRight) = in + wide + gap;
    } else if (!custom) { // centred along the bottom, worked out every frame. Too narrow for one row: several, beside the zoom controls.
        auto rowWidth = [&](int from, int to) { float w = -gap; for (int k = from; k < to; k++) w += panelW[k] + gap; return w; };
        const float left = (vpSize.x - rowWidth(0, 4)) / 2 >= zoomSize.x ? 0 : zoomSize.x, room = vpSize.x - left;
        int first[5] = {0}, rows = 0;
        for (int i = 1; i <= 4; i++)
            if (i == 4 || rowWidth(first[rows], i + 1) > room) first[++rows] = i;
        for (int r = 0; r < rows; r++)
            for (int i = first[r]; i < first[r + 1]; i++)
                tbPos[i] = ImVec2(left + std::max(0.0f, (room - rowWidth(first[r], first[r + 1])) / 2) + rowWidth(first[r], i) + gap, vpSize.y - (panelH[i] + gap) * (rows - r) + gap - 8);
    }
    for (int i = 0; i < panels; i++) {
        tbPos[i].x = clampf(tbPos[i].x, 0, std::max(0.0f, vpSize.x - panelW[i]));
        tbPos[i].y = clampf(tbPos[i].y, 0, std::max(0.0f, vpSize.y - panelH[i]));
    }
    // The panels never overlap each other or the zoom controls: a panel that would is pushed out to the nearest side.
    auto pushOut = [&](int i, const ImVec2& op, const ImVec2& os) {
        ImVec2& p = tbPos[i];
        float l = op.x - panelW[i], r = op.x + os.x, t = op.y - panelH[i], b = op.y + os.y; // the positions that just clear it
        if (p.x <= l || p.x >= r || p.y <= t || p.y >= b) return; // not overlapping
        float dl = p.x - l, dr = r - p.x, dt = p.y - t, db = b - p.y;
        float m = std::min(std::min(dl, dr), std::min(dt, db));
        if (m == dl) p.x = l; else if (m == dr) p.x = r; else if (m == dt) p.y = t; else p.y = b;
        p.x = clampf(p.x, 0, std::max(0.0f, vpSize.x - panelW[i]));
        p.y = clampf(p.y, 0, std::max(0.0f, vpSize.y - panelH[i]));
    };
    auto clearOthers = [&](int i, bool all) {
        pushOut(i, ImVec2(zoomX, vpSize.y - zoomSize.y), zoomSize);
        for (int j = 0; j < (all ? panels : i); j++) if (j != i) pushOut(i, tbPos[j], ImVec2(panelW[j], panelH[j]));
    };
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < panels; i++) if (i != dragPanel) clearOthers(i, false);
    toolbarTop = stacked ? vpOrigin.y + vpSize.y - 2 * full : std::max(vpOrigin.y + 40 * full, vpOrigin.y + tbPos[1].y);
    ImDrawList* cdl = nullptr;
    bool panelDimmed = false; // unlocked: the buttons are off, so the whole panel is a handle to drag
    static ImVec2 dragRaw;
    auto beginPanel = [&](int i, const char* name) {
        ImGui::SetNextWindowPos(ImVec2(vpOrigin.x + tbPos[i].x, vpOrigin.y + tbPos[i].y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(panelW[i], panelH[i]), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, gLightUi ? ImVec4(0.97f, 0.97f, 0.97f, panelOpacity / 100.0f) : ImVec4(theme::vec(theme::hex(theme::kPanel)).x, theme::vec(theme::hex(theme::kPanel)).y, theme::vec(theme::hex(theme::kPanel)).z, panelOpacity / 100.0f));
        ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus);
        cdl = ImGui::GetWindowDrawList();
        panelDimmed = !toolbarLocked;
        if (panelDimmed) ImGui::BeginDisabled();
    };
    auto endPanel = [&](int i) {
        if (panelDimmed) ImGui::EndDisabled();
        if (!toolbarLocked) {
            ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
            cdl->AddRect(wp, ImVec2(wp.x + ws.x, wp.y + ws.y), uiCol(theme::kAccentSoft, 200), 4 * u, 0, 1.4f);
            bool over = ImGui::IsWindowHovered() && (!ImGui::IsAnyItemHovered() || ImGui::GetCurrentContext()->HoveredIdIsDisabled); // the buttons that are off are part of the handle
            if (over) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { dragPanel = i; dragRaw = tbPos[i]; custom = true; }
        }
        if (dragPanel == i) {
            if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && !toolbarLocked) {
                dragRaw.x += ImGui::GetIO().MouseDelta.x;
                dragRaw.y += ImGui::GetIO().MouseDelta.y;
                float maxX = std::max(0.0f, vpSize.x - panelW[i]), maxY = std::max(0.0f, vpSize.y - panelH[i]), snap = 12 * u;
                float x = clampf(dragRaw.x, 0, maxX), y = clampf(dragRaw.y, 0, maxY);
                if (x < snap) x = 0; else if (maxX - x < snap) x = maxX;
                if (y < snap) y = 0; else if (maxY - y < snap) y = maxY;
                tbPos[i] = ImVec2(x, y);
                clearOthers(i, true);
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            } else dragPanel = -1;
        }
        ImGui::End();
        ImGui::PopStyleColor();
    };
    auto tbButton = [&](const char* id, Icon ic, const char* label, bool on, float w, const char* tip) {
        return iconButton(id, ic, names ? label : "", on, ImVec2(w, rowH), tip);
    };
    auto toolBtn = [&](const char* id, Icon ic, const char* label, Tool t, float w, bool enabled, const char* tip) {
        ImGui::BeginDisabled(!enabled);
        if (tbButton(id, ic, label, doc.tool == t, w, tip)) {
            doc.tool = t;
            if (t == Tool::Weights) { showWeights = true; ImGui::SetWindowFocus(trWindow("Weights")); } // the weights panel comes forward with the tool
        }
        ImGui::EndDisabled();
    };
    // The lock, and the arrow that moves all panels together: under the tools, or in the free cells of the visibility grid in the stack.
    auto lockButton = [&] {
        if (panelDimmed) ImGui::EndDisabled(); // the lock stays usable
        if (iconOnlyButton("##tbLock", Icon::Lock, !toolbarLocked, rowH,
                           toolbarLocked ? "Unlock the panels to drag them anywhere over the viewport (right-click: reset their places)" : "Lock the panels in place (right-click: reset their places)"))
            toolbarLocked = !toolbarLocked;
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) custom = false;
        if (panelDimmed) ImGui::BeginDisabled();
    };
    auto moveButton = [&] {
        if (panelDimmed) ImGui::EndDisabled();
        // Move all: drag this arrow left or right to slide the whole set of panels together (unlocked only).
        ImGui::BeginDisabled(toolbarLocked);
        ImGui::Button("##tbMove", ImVec2(rowH, rowH));
        ImGui::EndDisabled();
        {
            ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax(), c((mn.x + mx.x) / 2, (mn.y + mx.y) / 2);
            ImU32 ac = uiG(toolbarLocked ? IM_COL32(150, 150, 150, 110) : IM_COL32(230, 230, 230, 255));
            float a = 7 * u, hd = 3.5f * u;
            cdl->AddLine(ImVec2(c.x - a, c.y), ImVec2(c.x + a, c.y), ac, 1.8f);
            cdl->AddTriangleFilled(ImVec2(c.x - a - 2 * u, c.y), ImVec2(c.x - a + hd, c.y - hd), ImVec2(c.x - a + hd, c.y + hd), ac);
            cdl->AddTriangleFilled(ImVec2(c.x + a + 2 * u, c.y), ImVec2(c.x + a - hd, c.y - hd), ImVec2(c.x + a - hd, c.y + hd), ac);
            if (!toolbarLocked && (ImGui::IsItemHovered() || ImGui::IsItemActive())) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip(toolbarLocked ? "Unlock to slide all the panels left or right" : "Drag to slide all the panels left or right");
            if (!toolbarLocked && ImGui::IsItemActive()) {
                custom = true;
                float lo = -1e9f, hi = 1e9f;
                for (int k = 0; k < panels; k++) { lo = std::max(lo, -tbPos[k].x); hi = std::min(hi, vpSize.x - panelW[k] - tbPos[k].x); }
                float dx = clampf(ImGui::GetIO().MouseDelta.x, std::min(lo, 0.0f), std::max(hi, 0.0f));
                for (int k = 0; k < panels; k++) tbPos[k].x += dx;
            }
        }
        if (panelDimmed) ImGui::BeginDisabled();
    };
    // Tools column.
    beginPanel(0, "##tbTools");
    ImGui::BeginGroup();
    toolBtn("##pose", Icon::Pose, tr("Pose"), Tool::Pose, toolsW, true, "Pose (B): pose the skeleton by dragging bones");
    toolBtn("##weights", Icon::Weights, tr("Weights"), Tool::Weights, toolsW, true, "Weights (G): paint mesh weights");
    toolBtn("##create", Icon::Create, tr("Create"), Tool::Create, toolsW, doc.mode == Mode::Setup, "Create (N): drag to create bones. Ctrl+click images first, or Ctrl+drag on one, to put them on the new bone");
    if (!stacked) { lockButton(); ImGui::SameLine(0, 4 * u); moveButton(); }
    ImGui::EndGroup();
    endPanel(0);

    // Transform tools with numeric fields for the primary selected bone (or attachment, in Setup mode).
    Sel p = doc.primary();
    int bone = p.type == SelType::Bone ? p.index : -1;
    int attSlot = -1;
    Attachment* att = bone < 0 ? selectedAttachment(&attSlot) : nullptr;
    Document::LocalPose pose{};
    if (bone >= 0) pose = doc.bonePose(bone);
    auto keyButton = [&](const char* id, TimelineType t, int ch) {
        ImGui::SameLine(0, 4 * u);
        if (doc.mode != Mode::Animate || bone < 0) { ImGui::Dummy(ImVec2(20 * u, rowH)); return; }
        bool keyed = doc.hasKey(bone, t);
        bool pend = doc.pending.count(bone) && (doc.pending[bone].channels & ch);
        ImVec4 bg = pend ? ImVec4(0.95f, 0.55f, 0.15f, 1) : keyed ? ImVec4(0.85f, 0.25f, 0.25f, 1) : uiRaised();
        ImGui::PushStyleColor(ImGuiCol_Button, bg);
        if (ImGui::Button(id, ImVec2(20 * u, rowH))) { doc.checkpoint("Key"); doc.keyBone(bone, ch); }
        ImGui::PopStyleColor();
        ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax(), cc((mn.x + mx.x) / 2, (mn.y + mx.y) / 2);
        ImVec2 dia[4] = {ImVec2(cc.x, cc.y - 5 * u), ImVec2(cc.x + 5 * u, cc.y), ImVec2(cc.x, cc.y + 5 * u), ImVec2(cc.x - 5 * u, cc.y)};
        cdl->AddConvexPolyFilled(dia, 4, uiG(IM_COL32(245, 245, 245, 255)));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(keyed ? "Keyed at this frame (click to re-key)" : "Set key");
    };
    // An image's fields: every edit moves its shape from the place it has to the new one.
    const bool image = att && (att->type == AttachmentType::Region || (att->type == AttachmentType::Mesh && doc.mode == Mode::Setup));
    const bool placed = att && (image || att->type == AttachmentType::Point);
    Document::ImagePlace at = placed ? Document::imagePlace(*att) : Document::ImagePlace{};
    auto applyPlace = [&] {
        if (!image) { att->x = at.x; att->y = at.y; att->rotation = at.rotation; att->scaleX = at.scaleX; att->scaleY = at.scaleY; return; }
        const bool wasRegion = att->type == AttachmentType::Region;
        if (!doc.typeImagePlace(attSlot, *att, at)) return;
        if (wasRegion && att->type == AttachmentType::Mesh) setStatus(kShearMeshNote);
        doc.updatePose();
    };
    auto applyPose = [&](int ch) { if (bone >= 0) { doc.setBonePose(bone, pose, ch); doc.updatePose(); } };
    int emptyRow = 0;
    auto disabledFields = [&](int n) {
        float z[2] = {};
        ImGui::BeginDisabled();
        ImGui::PushID(emptyRow++); // each empty row needs its own ID
        // No selection: an empty, disabled bar with no numbers, as in Spine.
        if (n == 1) ImGui::DragFloat("##d", z, 0.1f, 0, 0, " "); else ImGui::DragFloat2("##d", z, 0.1f, 0, 0, " ");
        ImGui::PopID();
        ImGui::EndDisabled();
    };

    beginPanel(1, "##tbTransform");
    ImGui::BeginGroup();
    toolBtn("##tRot", Icon::Rotate, tr("Rotate"), Tool::Rotate, tw, true, "Rotate (C)");
    ImGui::SameLine(0, 4 * u);
    ImGui::SetNextItemWidth(fw * 2 + st.ItemSpacing.x);
    if (bone >= 0) { if (dragFloatEdit(doc, "##rot", &pose.rotation, 0.5f, "%.2f", "Rotate")) applyPose((int)Channel::Rotate); }
    else if (placed) { if (dragFloatEdit(doc, "##rot", &at.rotation, 0.5f, "%.2f", "Rotate")) applyPlace(); }
    else disabledFields(1);
    keyButton("##kr", TimelineType::Rotate, (int)Channel::Rotate);

    toolBtn("##tTr", Icon::Translate, tr("Translate"), Tool::Translate, tw, true, "Translate (V)");
    ImGui::SameLine(0, 4 * u);
    ImGui::SetNextItemWidth(fw * 2 + st.ItemSpacing.x);
    if (bone >= 0) {
        float v[2] = {pose.x, pose.y};
        if (doc.axes == Axes::World) { const Bone& b = doc.sk.bones[bone]; v[0] = b.worldX; v[1] = b.worldY; }
        if (dragFloat2Edit(doc, "##tr", v, 0.5f, "%.2f", "Translate")) {
            if (doc.axes == Axes::World) { Vec2 l = doc.sk.bones[bone].worldToParent(doc.sk, {v[0], v[1]}); pose.x = l.x; pose.y = l.y; }
            else { pose.x = v[0]; pose.y = v[1]; }
            applyPose((int)Channel::Translate);
        }
    } else if (placed) { float v[2] = {at.x, at.y}; if (dragFloat2Edit(doc, "##tr", v, 0.5f, "%.2f", "Move attachment")) { at.x = v[0]; at.y = v[1]; applyPlace(); } }
    else disabledFields(2);
    keyButton("##kt", TimelineType::Translate, (int)Channel::Translate);

    toolBtn("##tSc", Icon::Scale, tr("Scale"), Tool::Scale, tw, true, "Scale (X)");
    ImGui::SameLine(0, 4 * u);
    ImGui::SetNextItemWidth(fw * 2 + st.ItemSpacing.x);
    if (bone >= 0) { float v[2] = {pose.sx, pose.sy}; if (dragFloat2Edit(doc, "##sc", v, 0.01f, "%.3f", "Scale")) { pose.sx = v[0]; pose.sy = v[1]; applyPose((int)Channel::Scale); } }
    else if (placed) { float v[2] = {at.scaleX, at.scaleY}; if (dragFloat2Edit(doc, "##sc", v, 0.01f, "%.3f", "Scale attachment")) { at.scaleX = v[0]; at.scaleY = v[1]; applyPlace(); } }
    else disabledFields(2);
    keyButton("##ks", TimelineType::Scale, (int)Channel::Scale);

    toolBtn("##tSh", Icon::Shear, tr("Shear"), Tool::Shear, tw, true, "Shear (Z)");
    ImGui::SameLine(0, 4 * u);
    ImGui::SetNextItemWidth(fw * 2 + st.ItemSpacing.x);
    if (bone >= 0) { float v[2] = {pose.shx, pose.shy}; if (dragFloat2Edit(doc, "##sh", v, 0.5f, "%.2f", "Shear")) { pose.shx = v[0]; pose.shy = v[1]; applyPose((int)Channel::Shear); } }
    else if (image && doc.mode == Mode::Setup) { float v[2] = {at.shearX, at.shearY}; if (dragFloat2Edit(doc, "##sh", v, 0.5f, "%.2f", "Shear image")) { at.shearX = v[0]; at.shearY = v[1]; applyPlace(); } }
    else disabledFields(2);
    keyButton("##kh", TimelineType::Shear, (int)Channel::Shear);
    ImGui::EndGroup();
    endPanel(1);

    // Axes (and Auto Key in Animate mode).
    beginPanel(2, "##tbAxes");
    ImGui::BeginGroup();
    auto axisBtn = [&](const char* id, Icon ic, const char* label, Axes a, const char* tip) {
        if (tbButton(id, ic, label, doc.axes == a, axesW, tip)) doc.axes = a;
    };
    axisBtn("##aL", Icon::AxisLocal, tr("Local"), Axes::Local, "Local axes: gizmo follows the bone");
    axisBtn("##aP", Icon::AxisParent, tr("Parent"), Axes::Parent, "Parent axes: translate along the parent's axes");
    axisBtn("##aW", Icon::AxisWorld, tr("World"), Axes::World, "World axes: translate along the screen axes");
    if (stacked) { // its last row is a panel of its own there
    } else if (doc.mode == Mode::Animate) {
        ImGui::PushStyleColor(ImGuiCol_Button, doc.autoKey ? ImVec4(0.75f, 0.22f, 0.22f, 1) : uiRaised());
        if (ImGui::Button(names ? tr("Auto Key") : "##autokey", ImVec2(axesW, rowH))) doc.autoKey = !doc.autoKey;
        if (!names) {
            const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
            drawIcon(cdl, Icon::Key, ImVec2((mn.x + mx.x) / 2, (mn.y + mx.y) / 2), rowH * 0.66f, ImGui::GetColorU32(ImGuiCol_Text));
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Auto Key (Ctrl+Shift+A): record changes as keys"));
    } else {
        // Setup mode: compensation keeps children / images where they are while their bone is transformed.
        auto compBtn = [&](const char* label, Icon ic, bool& flag, const char* tip) {
            ImGui::PushStyleColor(ImGuiCol_Button, flag ? theme::vec(theme::hex(theme::kSelectedBg)) : uiRaised());
            if (ImGui::Button(names ? label : std::strchr(label, '#'), ImVec2((axesW - 2 * u) / 2, rowH))) flag = !flag;
            if (!names) {
                const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                drawIcon(cdl, ic, ImVec2((mn.x + mx.x) / 2, (mn.y + mx.y) / 2), rowH * 0.62f, ImGui::GetColorU32(ImGuiCol_Text));
            }
            ImGui::PopStyleColor();
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tip);
        };
        compBtn("Bone##bc", Icon::Bone, doc.boneCompensation, "Bone compensation: child bones keep their place while this bone is transformed");
        ImGui::SameLine(0, 2 * u);
        compBtn("Img##ic", Icon::Image, doc.imageCompensation, "Image compensation: this bone's images keep their place while it is transformed");
    }
    ImGui::EndGroup();
    endPanel(2);

    if (stacked) {
        beginPanel(4, "##tbOptions");
        ImGui::BeginGroup();
        ImGui::BeginDisabled(doc.mode != Mode::Setup);
        if (tbButton("##bc", Icon::Bone, tr("Bones"), doc.boneCompensation && doc.mode == Mode::Setup, toolsW, "Bone compensation (Setup mode): child bones keep their place while this bone is transformed")) doc.boneCompensation = !doc.boneCompensation;
        if (tbButton("##ic", Icon::Image, tr("Images"), doc.imageCompensation && doc.mode == Mode::Setup, toolsW, "Image compensation (Setup mode): this bone's images keep their place while it is transformed")) doc.imageCompensation = !doc.imageCompensation;
        ImGui::EndDisabled();
        if (doc.mode == Mode::Animate && tbButton("##autokey", Icon::Key, tr("Auto Key"), doc.autoKey, toolsW, tr("Auto Key (Ctrl+Shift+A): record changes as keys"))) doc.autoKey = !doc.autoKey;
        ImGui::EndGroup();
        endPanel(4);
    }

    // Visibility grid: select / visible / names for bones, images and others.
    beginPanel(3, "##tbView");
    ImGui::BeginGroup();
    auto gridLabel = [&](const char* text) {
        ImGui::InvisibleButton(text, ImVec2(labelW, rowH));
        ImVec2 mn = ImGui::GetItemRectMin();
        cdl->AddText(ImVec2(mn.x, mn.y + rowH / 2 - ImGui::GetTextLineHeight() / 2), uiG(theme::hex(theme::kTextSecondary)), text);
    };
    auto cell = [&](const char* id, bool& flag, const char* tip) {
        ImGui::SameLine(0, 2 * u);
        ImGui::InvisibleButton(id, ImVec2(cellW, rowH));
        ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax(), cc((mn.x + mx.x) / 2, (mn.y + mx.y) / 2);
        bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked()) flag = !flag;
        if (hovered) cdl->AddRectFilled(mn, mx, uiG(theme::hex(theme::kHover)), theme::kRoundS * u);
        cdl->AddCircleFilled(cc, 3.5f * u, flag ? uiG(theme::hex(theme::kText)) : uiG(theme::hex(theme::kTextDisabled)));
        if (hovered) ImGui::SetTooltip("%s: %s", tip, flag ? "on" : "off");
    };
    {   // Top-left of the grid: the line bones toggle (every bone drawn as a plain line), remembered between sessions.
        ImGui::PushStyleColor(ImGuiCol_Button, lineBonesAll ? theme::vec(theme::hex(theme::kSelectedBg)) : uiRaised());
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2 * u, ImGui::GetStyle().FramePadding.y));
        if (ImGui::Button(tr("Lines##linebones"), ImVec2(labelW, rowH))) { lineBonesAll = !lineBonesAll; saveSettingsFile(); }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s: %s", tr("Line bones: draw every bone as a plain line"), lineBonesAll ? tr("on") : tr("off"));
    }
    for (Icon ic : {Icon::Search, Icon::Eye, Icon::Key}) {
        ImGui::SameLine(0, 2 * u);
        ImGui::Dummy(ImVec2(cellW, rowH));
        ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax(), cc((mn.x + mx.x) / 2, (mn.y + mx.y) / 2);
        if (ic == Icon::Search) { // selectable: cursor arrow
            ImVec2 tri[3] = {ImVec2(cc.x - 4 * u, cc.y - 5 * u), ImVec2(cc.x - 4 * u, cc.y + 5 * u), ImVec2(cc.x + 4 * u, cc.y + 2 * u)};
            cdl->AddTriangleFilled(tri[0], tri[1], tri[2], uiG(theme::hex(theme::kTextSecondary)));
        } else if (ic == Icon::Eye) drawIcon(cdl, Icon::Eye, cc, 14 * u, uiG(theme::hex(theme::kTextSecondary)));
        else { // tag icon
            ImVec2 d[4] = {ImVec2(cc.x - 5 * u, cc.y), ImVec2(cc.x, cc.y - 5 * u), ImVec2(cc.x + 5 * u, cc.y), ImVec2(cc.x, cc.y + 5 * u)};
            cdl->AddConvexPolyFilled(d, 4, uiG(theme::hex(theme::kTextSecondary)));
            cdl->AddCircleFilled(ImVec2(cc.x - 2 * u, cc.y), 1.2f * u, uiG(theme::hex(theme::kPanel)));
        }
    }
    {   // Top-right of the grid: the Boxes toggle (hitboxes / hurtboxes / pushboxes drawn filled in their colour), remembered between sessions.
        ImGui::SameLine(0, 2 * u);
        ImGui::PushStyleColor(ImGuiCol_Button, showBoxes ? theme::vec(theme::hex(theme::kSelectedBg)) : uiRaised());
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2 * u, ImGui::GetStyle().FramePadding.y));
        ImGui::PushStyleColor(ImGuiCol_Text, showBoxes ? IM_COL32(255, 255, 255, 255) : uiTextColor()); // white on the accent
        const bool toggled = ImGui::Button(tr("Boxes##showboxes"), ImVec2(46 * u, rowH));
        ImGui::PopStyleColor();
        if (toggled) { showBoxes = !showBoxes; saveSettingsFile(); }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s: %s", tr("Boxes: fill hitboxes, hurtboxes and pushboxes with their colour"), showBoxes ? tr("on") : tr("off"));
    }
    gridLabel(tr("Bones"));
    cell("##bs", selectBones, "Select bones"); cell("##bv", showBones, "Show bones"); cell("##bn", showBoneNames, "Bone names");
    if (stacked) { ImGui::SameLine(0, 13 * u); lockButton(); }
    gridLabel(tr("Images"));
    cell("##is", selectImages, "Select images"); cell("##iv", showImages, "Show images"); cell("##in", showImageNames, "Image names");
    if (stacked) { ImGui::SameLine(0, 13 * u); moveButton(); }
    gridLabel(tr("Others"));
    cell("##os", selectOthers, "Select others"); cell("##ov", showOthers, "Show others"); cell("##on", showOtherNames, "Other names");
    ImGui::EndGroup();
    endPanel(3);
    ImGui::PopStyleVar(4);
    ImGui::PopFont();

    // Zoom controls, bottom-left (bottom-right when the tool panels are stacked at the left): + / a zoom slider / - / 100% / fit, with the zoom readout.
    {
        const float u = full;
        const float rw = showRulers ? 18 * u : 0;
        const float x0 = side == 0 ? vpOrigin.x + vpSize.x - 32 * u : vpOrigin.x + rw + 8 * u, bottom = vpOrigin.y + vpSize.y - 8 * u;
        ImDrawList* zl = ImGui::GetWindowDrawList();
        const float minZ = kMinZoom, maxZ = kMaxZoom;
        const ImVec2 centre(vpOrigin.x + vpSize.x / 2, vpOrigin.y + vpSize.y / 2); // stays put
        // Fit and 100% at the bottom.
        ImGui::SetCursorScreenPos(ImVec2(x0, bottom - 24 * u));
        if (iconOnlyButton("##fit", Icon::Fit, false, 24 * u, "Zoom to fit (Ctrl+Shift+F)")) zoomToFit();
        ImGui::SetCursorScreenPos(ImVec2(x0, bottom - 52 * u));
        if (iconOnlyButton("##z100", Icon::Zoom100, false, 24 * u, "Zoom to 100% (Ctrl+F)")) zoom100();
        char percent[16];
        ImFormatString(percent, sizeof percent, "%.0f%%", zoom * 100);
        ImGui::SetCursorScreenPos(ImVec2(side == 0 ? x0 - 6 * u - ImGui::CalcTextSize(percent).x : x0 + 30 * u, bottom - 46 * u));
        ImGui::TextColored(uiVec(theme::kTextSecondary), "%s", percent);
        // "-", the slider (log scale), "+".
        float trackH = std::min(96 * u, std::max(40 * u, vpSize.y - 230 * u));
        float yMinus = bottom - 74 * u, yTrackBottom = yMinus - 8 * u, yTrackTop = yTrackBottom - trackH, yPlus = yTrackTop - 22 * u;
        auto signButton = [&](const char* id, float y, bool plus) {
            ImGui::SetCursorScreenPos(ImVec2(x0, y));
            bool hit = ImGui::InvisibleButton(id, ImVec2(24 * u, 18 * u));
            ImVec2 mn = ImGui::GetItemRectMin(), c(mn.x + 12 * u, mn.y + 9 * u);
            ImU32 col = ImGui::IsItemHovered() ? uiG(theme::hex(theme::kText)) : uiG(theme::hex(theme::kTextSecondary));
            zl->AddLine(ImVec2(c.x - 5 * u, c.y), ImVec2(c.x + 5 * u, c.y), col, 1.6f);
            if (plus) zl->AddLine(ImVec2(c.x, c.y - 5 * u), ImVec2(c.x, c.y + 5 * u), col, 1.6f);
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(plus ? "Zoom in" : "Zoom out");
            return hit;
        };
        if (signButton("##zplus", yPlus, true)) wheelZoom(1.6f, centre);
        if (signButton("##zminus", yMinus, false)) wheelZoom(-1.6f, centre);
        ImGui::SetCursorScreenPos(ImVec2(x0, yTrackTop - 4 * u));
        ImGui::InvisibleButton("##zslider", ImVec2(24 * u, trackH + 8 * u));
        if (ImGui::IsItemActive()) {
            float t = clampf((yTrackBottom - ImGui::GetIO().MousePos.y) / trackH, 0, 1);
            stopGlides();
            zoom = clampf(std::exp(std::log(minZ) + t * (std::log(maxZ) - std::log(minZ))), minZ, maxZ);
        }
        {
            float t = clampf((std::log(zoom) - std::log(minZ)) / (std::log(maxZ) - std::log(minZ)), 0, 1);
            float cx = x0 + 12 * u, ky = yTrackBottom - t * trackH;
            zl->AddLine(ImVec2(cx, yTrackTop), ImVec2(cx, yTrackBottom), uiG(theme::hex(theme::kBorder)), 2.0f * u);
            zl->AddLine(ImVec2(cx, ky), ImVec2(cx, yTrackBottom), theme::hex(theme::kSelectedBg), 2.0f * u);
            drawKnob(zl, ImVec2(cx, ky), 5.5f * u, ImGui::IsItemActive());
            zl->AddCircle(ImVec2(cx, ky), 5.5f * u, theme::hex(theme::kSelectedBg), 20, 1.4f * u);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Zoom"));
    }
}

} // namespace osteon
