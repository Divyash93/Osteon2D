// Reference layers, animation layers and the audio track of an animation.
#include "App.h"
#include "imgui_internal.h"
#include "Icons.h"
#include "Audio.h"
#include <algorithm>
#include <cmath>

namespace osteon {

using RefKind = Document::ReferenceLayer::Kind;

Editor::RefView& Editor::refView(const Document::ReferenceLayer& r) {
    auto& v = refViews[std::to_string((int)r.kind) + "|" + r.path];
    if (!v) {
        v = std::make_unique<RefView>();
        if (r.kind == RefKind::Sequence) v->sequence = Document::imageSequence(r.path);
    }
    return *v;
}

void Editor::addReference(RefKind kind) {
    const wchar_t* filter = kind == RefKind::Video ? L"Videos\0*.mp4;*.mov;*.m4v;*.avi;*.wmv;*.mkv;*.webm\0All files\0*.*\0"
                                                   : L"Images\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp\0All files\0*.*\0";
    const wchar_t* title = kind == RefKind::Video ? L"Add Reference Video" : kind == RefKind::Sequence ? L"Add Reference Image Sequence (pick any frame)" : L"Add Reference Image";
    std::string p = openFileDialog(hwnd, filter, title);
    if (p.empty()) return;
    Document::ReferenceLayer r;
    r.kind = kind;
    r.path = p;
    doc.checkpoint("Add reference");
    doc.references.push_back(r);
    refSelected = (int)doc.references.size() - 1;
    RefView& v = refView(doc.references.back());
    if (kind == RefKind::Video) {
        v.videoTried = true;
        if (!v.video.open(p, v.error)) setStatus(v.error);
    }
    if (kind == RefKind::Sequence) setStatus(std::to_string(v.sequence.size()) + " " + tr("images in the sequence"));
    placeReference(doc.references.back());
    doc.dirty = true;
}

void Editor::placeReference(Document::ReferenceLayer& r) {
    RefView& v = refView(r);
    r.x = camX;
    r.y = camY;
    r.rotation = 0;
    r.scale = r.stretch = 1;
    int w = 0, h = 0;
    if (r.kind == RefKind::Video) { w = v.video.width(); h = v.video.height(); }
    else if (Image* img = gfx.image(r.kind == RefKind::Sequence && !v.sequence.empty() ? v.sequence.front() : r.path)) { w = img->w; h = img->h; }
    if (w > 0 && h > 0 && zoom > 0) r.scale = std::min(1.0f, 0.8f * std::min(vpSize.x / zoom / w, vpSize.y / zoom / h));
}

void Editor::drawReferences(bool front) { drawReferencesAt(front, doc.mode == Mode::Animate ? doc.time : 0); }

void Editor::drawReferencesAt(bool front, float now) {
    for (const Document::ReferenceLayer& r : doc.references) {
        if (!r.visible || r.front != front || r.opacity <= 0) continue;
        ID3D11ShaderResourceView* srv = nullptr;
        float world[8];
        if (referenceQuad(r, now, srv, world)) gfx.drawImage(srv, world, r.opacity);
    }
}

bool Editor::referenceQuad(const Document::ReferenceLayer& r, float now, ID3D11ShaderResourceView*& srv, float world[8]) {
    const float fps = std::max(1.0f, doc.data.fps);
    RefView& v = refView(r);
    srv = nullptr;
    int w = 0, h = 0;
    v.w = v.h = 0;
    const float local = now - r.startFrame / fps; // seconds into the sequence or video
    if (r.kind == RefKind::Video) {
        if (!v.videoTried) { v.videoTried = true; v.video.open(r.path, v.error); }
        if (!v.video.isOpen()) return false;
        bool changed = false;
        if (v.video.frameAt(std::max(0.0f, local), v.frame, changed) && (changed || !v.srv)) {
            if (v.srv) v.srv->Release();
            v.srv = gfx.createTexture(v.video.width(), v.video.height(), v.frame.data());
        }
        srv = v.srv; w = v.video.width(); h = v.video.height();
    } else {
        std::string path = r.path;
        if (r.kind == RefKind::Sequence && !v.sequence.empty()) {
            const float rate = r.rate > 0 ? r.rate : fps;
            const int i = std::clamp((int)std::floor(std::max(0.0f, local) * rate + 1e-4f), 0, (int)v.sequence.size() - 1);
            path = v.sequence[i];
        }
        if (Image* img = gfx.image(path)) { srv = img->srv; w = img->w; h = img->h; }
    }
    if (!srv || w <= 0 || h <= 0) return false;
    v.w = w; v.h = h;
    const float hw = w * r.scale / 2, hh = h * r.scale * r.stretch / 2;
    const float c = std::cos(r.rotation * 3.14159265f / 180), s = std::sin(r.rotation * 3.14159265f / 180);
    const float corners[8] = {-hw, -hh, -hw, hh, hw, hh, hw, -hh};
    for (int i = 0; i < 4; i++) {
        world[i * 2] = r.x + corners[i * 2] * c - corners[i * 2 + 1] * s;
        world[i * 2 + 1] = r.y + corners[i * 2] * s + corners[i * 2 + 1] * c;
    }
    return true;
}

// ---- The transform box on the canvas ----

Document::ReferenceLayer* Editor::transformedReference(float& w, float& h) {
    if (!refTransform || !showReferences || refSelected < 0 || refSelected >= (int)doc.references.size()) return nullptr;
    Document::ReferenceLayer& r = doc.references[refSelected];
    const RefView& v = refView(r); // its size, from when it was last drawn
    if (!r.visible || r.opacity <= 0 || v.w <= 0 || v.h <= 0) return nullptr;
    w = (float)v.w;
    h = (float)v.h;
    return &r;
}

namespace {
constexpr float kRefKnob = 24; // the turning knob, this far above the top side
ImVec2 refKnob(ImVec2 top, ImVec2 centre, float u) { // on the line from the centre through the middle of the top side
    const float dx = top.x - centre.x, dy = top.y - centre.y, l = std::max(1e-3f, std::sqrt(dx * dx + dy * dy));
    return ImVec2(top.x + dx / l * kRefKnob * u, top.y + dy / l * kRefKnob * u);
}
float dist(ImVec2 a, ImVec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }
} // namespace

RefHandle Editor::refHandleAt(const Document::ReferenceLayer& r, float w, float h, ImVec2 mouse) {
    using K = RefHandle::Kind;
    const float u = uiScale, grab = 8 * u;
    auto at = [&](float sx, float sy) { return toScreen(refPoint(r, w, h, sx, sy)); };
    if (dist(mouse, refKnob(at(0, 1), at(0, 0), u)) <= grab + 1) return {K::Rotate};
    for (int sx : {-1, 1}) // corners before sides: on a tiny picture they lie close together
        for (int sy : {-1, 1}) if (dist(mouse, at((float)sx, (float)sy)) <= grab) return {K::Resize, sx, sy};
    // The sides can be held anywhere along their length.
    const float a = r.rotation * 3.14159265f / 180, c = std::cos(a), s = std::sin(a);
    const Vec2 m = toWorld(mouse);
    const float lx = ((m.x - r.x) * c + (m.y - r.y) * s) * zoom, ly = (-(m.x - r.x) * s + (m.y - r.y) * c) * zoom; // pixels from the centre, unturned
    const float hw = w * r.scale * zoom / 2, hh = h * r.scale * r.stretch * zoom / 2, edge = 5 * u;
    const bool inX = std::fabs(lx) <= hw, inY = std::fabs(ly) <= hh;
    if (inY && std::fabs(std::fabs(lx) - hw) <= edge) return {K::Resize, lx < 0 ? -1 : 1, 0};
    if (inX && std::fabs(std::fabs(ly) - hh) <= edge) return {K::Resize, 0, ly < 0 ? -1 : 1};
    if (inX && inY) return {K::Move};
    for (int sx : {-1, 1}) // just outside a corner turns, as in picture editors
        for (int sy : {-1, 1}) if (dist(mouse, at((float)sx, (float)sy)) <= 24 * u) return {K::Rotate};
    return {};
}

void Editor::drawReferenceBox(ImDrawList* dl) {
    float w, h;
    const Document::ReferenceLayer* r = transformedReference(w, h);
    if (!r) return;
    const float u = uiScale;
    const ImU32 line = theme::hex(theme::kAccentSoft), shade = IM_COL32(0, 0, 0, 130), fill = IM_COL32(255, 255, 255, 255);
    auto at = [&](float sx, float sy) { return toScreen(refPoint(*r, w, h, sx, sy)); };
    const ImVec2 q[4] = {at(-1, -1), at(-1, 1), at(1, 1), at(1, -1)}, top = at(0, 1), knob = refKnob(top, at(0, 0), u);
    // A thin line on a soft dark one: it shows on light and dark pictures alike.
    dl->AddPolyline(q, 4, shade, ImDrawFlags_Closed, 2.5f * u);
    dl->AddLine(top, knob, shade, 2.5f * u);
    dl->AddPolyline(q, 4, line, ImDrawFlags_Closed, 1.0f * u);
    dl->AddLine(top, knob, line, 1.0f * u);
    const RefHandle hot = refDrag.part.kind != RefHandle::Kind::None ? refDrag.part : vpHovered ? refHandleAt(*r, w, h, ImGui::GetMousePos()) : RefHandle{};
    const float a = r->rotation * 3.14159265f / 180, c = std::cos(a), s = std::sin(a);
    auto square = [&](ImVec2 p, bool on) { // turned with the picture
        auto quad = [&](float d, ImU32 col) {
            auto corner = [&](float x, float y) { return ImVec2(p.x + (x * c - y * s) * d, p.y - (x * s + y * c) * d); };
            dl->AddQuadFilled(corner(-1, -1), corner(-1, 1), corner(1, 1), corner(1, -1), col);
        };
        quad(4.5f * u, line);
        if (!on) quad(3.3f * u, fill);
    };
    for (int sx = -1; sx <= 1; sx++)
        for (int sy = -1; sy <= 1; sy++)
            if (sx || sy) square(at((float)sx, (float)sy), hot.kind == RefHandle::Kind::Resize && hot.sx == sx && hot.sy == sy);
    dl->AddCircleFilled(knob, 4.8f * u, line);
    if (hot.kind != RefHandle::Kind::Rotate) dl->AddCircleFilled(knob, 3.6f * u, fill);
    const ImVec2 mid = at(0, 0); // the centre it turns about
    dl->AddLine(ImVec2(mid.x - 4 * u, mid.y), ImVec2(mid.x + 4 * u, mid.y), line, 1.0f * u);
    dl->AddLine(ImVec2(mid.x, mid.y - 4 * u), ImVec2(mid.x, mid.y + 4 * u), line, 1.0f * u);
}

void Editor::cancelReferenceDrag() {
    if (refDrag.part.kind == RefHandle::Kind::None) return;
    if (refDrag.layer >= 0 && refDrag.layer < (int)doc.references.size()) doc.references[refDrag.layer] = refDrag.start;
    refDrag = {};
    doc.commitEdit(); // back where it was: leaves no undo step
}

bool Editor::referenceBoxInput() {
    using K = RefHandle::Kind;
    float w, h;
    Document::ReferenceLayer* r = transformedReference(w, h);
    const bool held = refDrag.part.kind != K::None;
    if (held && (!r || refDrag.layer != refSelected || !ImGui::IsMouseDown(ImGuiMouseButton_Left))) { // let go
        refDrag = {};
        doc.commitEdit();
        return true;
    }
    if (!r || drag.active || picking() || bindMode) return false;
    const ImGuiIO& io = ImGui::GetIO();
    RefHandle part = refDrag.part;
    if (held) {
        const Document::ReferenceLayer now = dragReference(refDrag.start, w, h, part, refDrag.from, toWorld(io.MousePos), {io.KeyShift, io.KeyAlt}, 8 * uiScale / zoom);
        if (!(now == *r)) {
            doc.beginExtrasEdit("Transform reference", refDrag.before);
            *r = now;
            doc.dirty = true;
        }
    } else {
        if (!vpHovered || panKeyHeld()) return false;
        part = refHandleAt(*r, w, h, io.MousePos);
        if (part.kind == K::None) return false;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) refDrag = {part, *r, doc.extras(), toWorld(io.MousePos), refSelected};
    }
    hoverBone = hoverSlot = -1; // a click here takes the picture, not the bone under it
    hoverHandle = 0;
    if (part.kind == K::Move) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
    else if (part.kind == K::Rotate) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    else {
        // The arrow that points most nearly the way this side or corner moves on screen.
        const ImVec2 p = toScreen(refPoint(*r, w, h, (float)part.sx, (float)part.sy)), m = toScreen({r->x, r->y});
        float deg = part.sx && part.sy ? r->rotation + (part.sx == part.sy ? 45.0f : -45.0f) : std::atan2(m.y - p.y, p.x - m.x) * 180 / 3.14159265f;
        const int way = (((int)std::lround(deg / 45) % 4) + 4) % 4;
        static const ImGuiMouseCursor arrows[4] = {ImGuiMouseCursor_ResizeEW, ImGuiMouseCursor_ResizeNESW, ImGuiMouseCursor_ResizeNS, ImGuiMouseCursor_ResizeNWSE};
        ImGui::SetMouseCursor(arrows[way]);
    }
    return true;
}

void Editor::extrasEdited(const char* label, const Document::Extras& before) {
    doc.beginExtrasEdit(label, before);
    doc.dirty = true;
    extrasEditOpen = true;
    extrasEditItem = ImGui::GetActiveID();
}

void Editor::finishExtrasEdit() {
    if (!extrasEditOpen || (extrasEditItem != 0 && ImGui::GetActiveID() == extrasEditItem)) return;
    extrasEditOpen = false;
    doc.commitEdit();
}

void Editor::referencesWindow() {
    ImGui::SetNextWindowSize(ImVec2(380 * uiScale, 460 * uiScale), ImGuiCond_FirstUseEver);
    minPanelSize(uiScale);
    if (!ImGui::Begin(trWindow("Reference Layers"), &showReferences, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::TextWrapped("%s", tr("Pictures, image sequences and videos to animate over. Exports leave them out unless you pick Reference layers as the export background."));
    if (ImGui::Button(tr("Add Image..."))) addReference(RefKind::Image);
    ImGui::SameLine();
    if (ImGui::Button(tr("Add Image Sequence..."))) addReference(RefKind::Sequence);
    ImGui::SameLine();
    if (ImGui::Button(tr("Add Video..."))) addReference(RefKind::Video);
    ImGui::Separator();
    const Document::Extras before = doc.extras();
    bool ch = false;
    auto& refs = doc.references;
    if (refs.empty()) ImGui::TextDisabled("%s", tr("No reference layers yet."));
    int removeAt = -1, moveUp = -1;
    for (int i = 0; i < (int)refs.size(); i++) {
        ImGui::PushID(i);
        if (ImGui::Checkbox("##vis", &refs[i].visible)) ch = true;
        ImGui::SameLine();
        const char* kind = refs[i].kind == RefKind::Video ? tr("Video") : refs[i].kind == RefKind::Sequence ? tr("Sequence") : tr("Image");
        std::string label = std::string(kind) + ": " + fileName(refs[i].path);
        if (listRow(label.c_str(), refSelected == i)) refSelected = i;
        if (ImGui::IsItemHovered() && !refView(refs[i]).error.empty()) ImGui::SetTooltip("%s", refView(refs[i]).error.c_str());
        if (MenuStyle roomy; ImGui::BeginPopupContextItem("##refmenu")) {
            if (ImGui::MenuItem(tr("Move Up"), nullptr, false, i > 0)) moveUp = i;
            if (ImGui::MenuItem(tr("Remove"))) removeAt = i;
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (moveUp > 0) { std::swap(refs[moveUp], refs[moveUp - 1]); if (refSelected == moveUp) refSelected--; ch = true; }
    if (removeAt >= 0) { refs.erase(refs.begin() + removeAt); refSelected = -1; ch = true; }
    if (refSelected >= (int)refs.size()) refSelected = -1;
    if (refSelected >= 0) {
        Document::ReferenceLayer& r = refs[refSelected];
        ImGui::Separator();
        const float w = 200 * uiScale;
        ImGui::Checkbox(tr("Transform on the canvas"), &refTransform);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", tr("Shows a box around the picture in the viewport.\nDrag inside it to move, a corner or side to resize, the round knob to turn.\nShift: free corner, straight move, 15 degree steps. Alt: resize about the centre. Esc: cancel."));
        ImGui::SetNextItemWidth(w); ch |= ImGui::DragFloat2(tr("Position"), &r.x, 1);
        ImGui::SetNextItemWidth(w); ch |= ImGui::DragFloat(tr("Scale"), &r.scale, 0.005f, 0.01f, 100, "%.3f");
        ImGui::SetNextItemWidth(w); ch |= ImGui::DragFloat(tr("Stretch"), &r.stretch, 0.005f, 0.01f, 100, "%.3f");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("The height against the width. 1 keeps the picture's own proportions."));
        ImGui::SetNextItemWidth(w); ch |= ImGui::DragFloat(tr("Rotation"), &r.rotation, 0.5f, -360, 360, "%.1f");
        ImGui::SetNextItemWidth(w); ch |= sliderFloat(tr("Opacity"), &r.opacity, 0, 1);
        ch |= ImGui::Checkbox(tr("In front of the character"), &r.front);
        if (r.kind != RefKind::Image) {
            ImGui::SetNextItemWidth(w); ch |= ImGui::DragFloat(tr("Starts at frame"), &r.startFrame, 0.25f, -100000, 100000, "%.0f");
            if (r.kind == RefKind::Sequence) {
                ImGui::SetNextItemWidth(w); ch |= ImGui::DragFloat(tr("Images per second"), &r.rate, 0.25f, 0, 240, r.rate > 0 ? "%.1f" : tr("project fps"));
                ImGui::TextDisabled("%d %s", (int)refView(r).sequence.size(), tr("images"));
            } else if (refView(r).video.isOpen()) {
                RefView& v = refView(r);
                ImGui::TextDisabled("%dx%d, %.2f s, %.2f fps", v.video.width(), v.video.height(), v.video.duration(), v.video.frameRate());
            }
        }
        r.scale = std::max(0.001f, r.scale);
        r.stretch = std::max(0.001f, r.stretch);
        if (ImGui::Button(tr("Centre in the view"))) { r.x = camX; r.y = camY; ch = true; }
        ImGui::SameLine();
        if (ImGui::Button(tr("Reset Position"))) { placeReference(r); ch = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Puts the picture back as when it was added: in the middle of the view, upright and at a size that fits."));
        ImGui::SameLine();
        if (ImGui::Button(tr("Remove"))) { refs.erase(refs.begin() + refSelected); refSelected = -1; ch = true; }
    }
    if (ch) extrasEdited("Reference layers", before);
    ImGui::End();
}

// ---- Animation layers ----

void Editor::layersWindow() {
    ImGui::SetNextWindowSize(ImVec2(420 * uiScale, 360 * uiScale), ImGuiCond_FirstUseEver);
    minPanelSize(uiScale);
    if (!ImGui::Begin(trWindow("Animation Layers"), &showAnimLayers, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    Animation* an = doc.currentAnimation();
    ImGui::TextWrapped("%s", tr("Other animations played under the one you edit (Animate mode): the bones you key follow your animation, the rest follow the layers. Example: walk as a layer, wave on top."));
    const Document::Extras before = doc.extras();
    auto& layers = doc.previewLayers;
    int removeAt = -1, moveUp = -1;
    bool changed = false;
    for (int i = 0; i < (int)layers.size(); i++) {
        auto& l = layers[i];
        ImGui::PushID(i);
        // Two lines: what plays, then how much of it and on which bones.
        const float fh = ImGui::GetFrameHeight(), sp = ImGui::GetStyle().ItemSpacing.x;
        changed |= ImGui::Checkbox("##on", &l.on);
        ImGui::SameLine();
        const float inX = ImGui::GetCursorPosX();
        const bool missing = doc.data.findAnimation(l.animation) < 0;
        ImGui::SetNextItemWidth(std::max(60 * uiScale, ImGui::GetContentRegionAvail().x - 2 * (fh + sp)));
        if (missing) ImGui::PushStyleColor(ImGuiCol_Text, uiNote(ImVec4(1, 0.5f, 0.4f, 1)));
        const bool animOpen = ImGui::BeginCombo("##anim", l.animation.c_str());
        if (missing) ImGui::PopStyleColor();
        if (missing && !animOpen && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("This animation was deleted. Choose another."));
        if (animOpen) {
            for (auto& a : doc.data.animations)
                if (&a != an && ImGui::Selectable(a.name.c_str(), a.name == l.animation)) { l.animation = a.name; changed = true; }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(i == 0);
        if (ImGui::ArrowButton("##up", ImGuiDir_Up)) moveUp = i;
        ImGui::EndDisabled();
        ImGui::SameLine();
        const ImVec2 bin = ImGui::GetCursorScreenPos();
        const bool binHot = ImGui::IsMouseHoveringRect(bin, ImVec2(bin.x + fh, bin.y + fh));
        if (iconOnlyButton("##del", Icon::Trash, false, fh, tr("Remove"), binHot ? uiCol(theme::kDanger) : uiDimTextColor())) removeAt = i;
        ImGui::SetCursorPosX(inX);
        ImGui::SetNextItemWidth(70 * uiScale);
        changed |= ImGui::DragFloat("##alpha", &l.alpha, 0.005f, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("How much of the layer shows"));
        ImGui::SameLine();
        changed |= ImGui::Checkbox(tr("Add"), &l.additive);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Added on top of the layers below instead of replacing them (for small offsets like breathing)."));
        ImGui::SameLine();
        // The mask: only these bones, and the ones below them, follow the layer.
        const std::string mask = l.bones.empty() ? tr("All bones") : l.bones.size() == 1 ? l.bones[0] : l.bones[0] + " +" + std::to_string(l.bones.size() - 1);
        ImGui::SetNextItemWidth(-1);
        const bool maskOpen = ImGui::BeginCombo("##mask", mask.c_str(), ImGuiComboFlags_HeightLarge);
        if (!maskOpen && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Which bones follow this layer. Pick the upper body to wave while walking."));
        if (maskOpen) {
            if (ImGui::Selectable(tr("All bones"), l.bones.empty(), ImGuiSelectableFlags_NoAutoClosePopups)) { l.bones.clear(); changed = true; }
            const std::vector<int> sel = doc.selectedBones();
            ImGui::BeginDisabled(sel.empty());
            if (ImGui::Selectable(tr("Use the selected bones"), false, ImGuiSelectableFlags_NoAutoClosePopups)) {
                l.bones.clear();
                for (int b : sel) l.bones.push_back(doc.data.bones[b].name);
                changed = true;
            }
            ImGui::EndDisabled();
            ImGui::Separator();
            const std::vector<char> in = boneMask(doc.data, l.bones); // a bone below a chosen one is in with it
            for (int b = 0; b < (int)doc.data.bones.size(); b++) {
                const BoneData& bd = doc.data.bones[b];
                int depth = 0;
                for (int p = bd.parent; p >= 0; p = doc.data.bones[p].parent) depth++;
                ImGui::PushID(b);
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + depth * 10 * uiScale);
                const auto at = std::find(l.bones.begin(), l.bones.end(), bd.name);
                const bool byParent = bd.parent >= 0 && in[bd.parent];
                bool on = in[b] != 0;
                ImGui::BeginDisabled(byParent);
                if (ImGui::Checkbox(bd.name.c_str(), &on)) {
                    if (at != l.bones.end()) l.bones.erase(at);
                    else l.bones.push_back(bd.name);
                    changed = true;
                }
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::Spacing();
        ImGui::PopID();
    }
    if (moveUp > 0) { std::swap(layers[moveUp], layers[moveUp - 1]); changed = true; }
    if (removeAt >= 0) { layers.erase(layers.begin() + removeAt); changed = true; }
    if (layers.empty()) ImGui::TextDisabled("%s", tr("No layers yet."));
    ImGui::BeginDisabled(doc.data.animations.size() < 2);
    if (ImGui::Button(tr("+ Add Layer"))) {
        Document::PreviewLayer l;
        for (auto& a : doc.data.animations)
            if (&a != an) { l.animation = a.name; break; }
        layers.push_back(l);
        changed = true;
    }
    ImGui::EndDisabled();
    ImGui::Separator();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s", tr("Bake: a new animation with what you see, keyed every frame and then simplified."));
    ImGui::PopTextWrapPos();
    if (changed) { extrasEdited("Animation layers", before); doc.updatePose(); }
    if (an && (bakeFor != an->name || (!bakeName[0] && !ImGui::IsAnyItemActive()))) { // a suggestion for this animation
        bakeFor = an->name;
        snprintf(bakeName, sizeof bakeName, "%s baked", an->name.c_str());
    }
    ImGui::SetNextItemWidth(150 * uiScale);
    ImGui::InputText("##bakename", bakeName, sizeof bakeName);
    sameLineIfFits(ImGui::CalcTextSize(tr("Bake to New Animation")).x + 2 * ImGui::GetStyle().FramePadding.x);
    bool anyOn = false;
    for (auto& l : layers) anyOn |= l.on && doc.data.findAnimation(l.animation) >= 0;
    ImGui::BeginDisabled(!an || !anyOn || !bakeName[0]);
    if (ImGui::Button(tr("Bake to New Animation"))) {
        const std::string name = bakeName;
        if (doc.bakeLayers(name) >= 0) {
            selKeys.clear();
            previewState = AnimationState(&doc.data);
            setStatus(std::string(tr("Baked to")) + " " + doc.currentAnimation()->name);
            bakeName[0] = 0;
        }
    }
    ImGui::EndDisabled();
    ImGui::End();
}

// ---- Pose library ----

void Editor::poseLibraryWindow() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(300 * u, 360 * u), ImGuiCond_FirstUseEver);
    minPanelSize(uiScale);
    if (!ImGui::Begin(trWindow("Pose Library"), &showPoses, ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    const bool ready = doc.mode == Mode::Animate && doc.currentAnimation();
    const bool noBones = poseSelectedOnly && doc.selectedBones().empty();
    const float sp = ImGui::GetStyle().ItemSpacing.x, fh = ImGui::GetFrameHeight();
    if (!ready) { // say why nothing can be saved, with the button that gets there
        const bool setup = doc.mode != Mode::Animate;
        ImGui::TextWrapped("%s", tr(setup ? "Poses are saved and used in Animate mode." : "No animation. Create one to start keying."));
        if (ImGui::Button(tr(setup ? "Animate mode" : "New animation"))) { if (setup) doc.setMode(Mode::Animate); else newAnimation(); }
        ImGui::Separator();
    }
    // Save: a name and one button.
    const float saveW = ImGui::CalcTextSize(tr("Save Pose")).x + 2 * ImGui::GetStyle().FramePadding.x;
    ImGui::SetNextItemWidth(std::max(60 * u, ImGui::GetContentRegionAvail().x - saveW - sp));
    const bool enter = ImGui::InputTextWithHint("##posename", tr("Pose name"), poseName, sizeof poseName, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::BeginDisabled(!ready || noBones);
    if ((ImGui::Button(tr("Save Pose")) || enter) && ready && !noBones) {
        const int i = doc.savePose(poseName[0] ? poseName : "pose", poseSelectedOnly);
        if (i >= 0) { setStatus(std::string(tr("Pose saved:")) + " " + doc.poses[i].name); poseName[0] = 0; }
    }
    ImGui::EndDisabled();
    if (ready && noBones && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Select the bones first"));
    ImGui::Checkbox(tr("Selected bones only"), &poseSelectedOnly);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Saves and applies only the selected bones, a hand or a face for example"));
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", tr("Strength"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    float pct = poseAmount * 100;
    if (sliderFloat("##poseamount", &pct, 0, 100, "%.0f%%")) poseAmount = std::clamp(pct / 100, 0.0f, 1.0f);
    if (sliderHovered()) ImGui::SetTooltip("%s", tr("How far the character moves towards the pose: 50% is halfway"));
    ImGui::Separator();

    // A pose that is not keyed is lost when the time changes: said here, under the list so that the list stays in place.
    const bool unkeyed = ready && !doc.pending.empty();
    const char* warn = tr("Not keyed yet: it goes away when you move the playhead.");
    const float warnH = unkeyed ? ImGui::CalcTextSize(warn, nullptr, false, ImGui::GetContentRegionAvail().x).y + fh + 5 * ImGui::GetStyle().ItemSpacing.y : 0;
    ImGui::BeginChild("##poselist", ImVec2(0, unkeyed ? std::max(fh, ImGui::GetContentRegionAvail().y - warnH) : 0));
    if (doc.poses.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", tr("No poses yet. Pose the character, type a name and press Save Pose. Click a pose to use it at the current frame."));
        ImGui::PopStyleColor();
    }
    int remove = -1;
    for (int i = 0; i < (int)doc.poses.size(); i++) {
        ImGui::PushID(i);
        ImGui::BeginDisabled(!ready || noBones);
        ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(0, 0.5f));
        const bool use = ImGui::Button(doc.poses[i].name.c_str(), ImVec2(std::max(40 * u, ImGui::GetContentRegionAvail().x - fh - sp), fh));
        ImGui::PopStyleVar();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", tr("Click: use it at the current frame. Right-click: rename or update it."));
        bool rename = false;
        if (MenuStyle roomy; ImGui::BeginPopupContextItem("##posemenu")) {
            if (ImGui::MenuItem(tr("Rename..."))) rename = true;
            if (ImGui::MenuItem(tr("Update from the Current Pose"), nullptr, false, ready) && doc.updateSavedPose(i)) setStatus(std::string(tr("Pose updated:")) + " " + doc.poses[i].name);
            ImGui::EndPopup();
        }
        if (rename) { snprintf(poseRename, sizeof poseRename, "%s", doc.poses[i].name.c_str()); ImGui::OpenPopup("##poserename"); }
        if (ImGui::BeginPopup("##poserename")) {
            if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(180 * u);
            if (ImGui::InputText("##newname", poseRename, sizeof poseRename, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
                const bool taken = std::any_of(doc.poses.begin(), doc.poses.end(), [&](const Document::SavedPose& p) { return &p != &doc.poses[i] && p.name == poseRename; });
                if (taken) setStatus(std::string(tr("Another pose already has this name:")) + " " + poseRename);
                else doc.renamePose(i, poseRename);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool hot = ImGui::IsMouseHoveringRect(at, ImVec2(at.x + fh, at.y + fh));
        if (iconOnlyButton("##delpose", Icon::Trash, false, fh, tr("Delete"), hot ? uiCol(theme::kDanger) : uiDimTextColor())) remove = i;
        if (use) {
            if (doc.applySavedPose(i, poseAmount, poseSelectedOnly) == 0) setStatus(tr("None of this pose's bones could be set"));
            else if (!doc.autoKey) setStatus(tr("Pose applied, not keyed yet: press K to key it, or turn on Auto Key"));
        }
        ImGui::PopID();
    }
    if (remove >= 0) doc.deletePose(remove);
    ImGui::EndChild();
    if (unkeyed) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", warn);
        if (ImGui::Button(tr("Key Pose"), ImVec2(-1, 0)) && doc.keyPending()) setStatus(tr("Pose keyed at this frame"));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Keeps the pose at this frame (K)"));
    }
    ImGui::End();
}

// ---- Audio track ----

const AudioSummary* Editor::currentWaveform() {
    const Document::AudioTrack* t = doc.audioTrack();
    if (!t) return nullptr;
    if (t->path != waveformPath) {
        waveformPath = t->path;
        waveformError.clear();
        if (!readAudioSummary(t->path, waveform, waveformError)) waveform = AudioSummary();
    }
    return waveform.peaks.empty() ? nullptr : &waveform;
}

void Editor::chooseAudioTrack() {
    Animation* an = doc.currentAnimation();
    if (!an) return;
    std::string p = openFileDialog(hwnd, L"Audio\0*.wav;*.mp3;*.m4a;*.aac;*.wma;*.flac;*.ogg;*.mp4\0All files\0*.*\0", L"Audio Track");
    if (p.empty()) return;
    AudioSummary s;
    std::string err;
    if (!readAudioSummary(p, s, err)) { setStatus(err); return; }
    doc.checkpoint("Audio track");
    an = doc.currentAnimation();
    Document::AudioTrack& t = doc.audioTracks[an->name];
    t.path = p;
    waveformPath = p;
    waveform = std::move(s);
    waveformError.clear();
    doc.dirty = true;
    setStatus(std::string(tr("Audio track:")) + " " + fileName(p));
}

void Editor::audioPopup() {
    Animation* an = doc.currentAnimation();
    if (!an) { ImGui::CloseCurrentPopup(); return; }
    ImGui::TextUnformatted(tr("Audio track"));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 300 * uiScale);
    ImGui::TextDisabled("%s", tr("Plays with this animation and shows as a waveform behind the keys, for lip sync and timing to music."));
    ImGui::PopTextWrapPos();
    Document::AudioTrack* t = doc.audioTrack();
    if (!t) {
        if (ImGui::Button(tr("Choose Audio File..."))) { ImGui::CloseCurrentPopup(); chooseAudioTrack(); }
        return;
    }
    ImGui::Text("%s", fileName(t->path).c_str());
    if (const AudioSummary* w = currentWaveform()) ImGui::TextDisabled("%.2f s", w->duration);
    else if (!waveformError.empty()) ImGui::TextColored(uiNote(ImVec4(1, 0.5f, 0.4f, 1)), "%s", waveformError.c_str());
    bool ch = false;
    const Document::Extras before = doc.extras();
    const float fps = std::max(1.0f, doc.data.fps);
    float offFrames = t->offset * fps;
    ImGui::SetNextItemWidth(220 * uiScale);
    if (ImGui::DragFloat(tr("Starts at frame"), &offFrames, 0.25f, -100000, 100000, "%.1f")) { t->offset = offFrames / fps; ch = true; }
    ImGui::SetNextItemWidth(220 * uiScale);
    ch |= sliderFloat(tr("Volume"), &t->volume, 0, 1);
    ch |= ImGui::Checkbox(tr("Mute"), &t->mute);
    if (const AudioSummary* w = currentWaveform())
        ImGui::TextDisabled("%s %d", tr("The sound ends at frame"), (int)std::ceil((t->offset + (float)w->duration) * fps));
    if (ImGui::Button(tr("Change File..."))) { ImGui::CloseCurrentPopup(); chooseAudioTrack(); }
    ImGui::SameLine();
    if (ImGui::Button(tr("Remove"))) {
        doc.audioTracks.erase(an->name);
        stopTrack();
        trackOn = false;
        ch = true;
        ImGui::CloseCurrentPopup();
    }
    if (ch) { extrasEdited("Audio track", before); if (trackOn) { stopTrack(); trackOn = false; } }
}

// Starts, restarts and stops the audio track with playback. newTime: the time this frame moves to.
void Editor::audioTrackTick(float newTime) {
    const Document::AudioTrack* t = doc.mode == Mode::Animate ? doc.audioTrack() : nullptr;
    const bool want = doc.playing && !doc.playBackward && audioEnabled && t && !t->mute;
    if (!want) {
        if (trackOn) { stopTrack(); trackOn = false; }
        return;
    }
    const float local = newTime - t->offset;
    const bool jumped = trackOn && (newTime < trackLast - 1e-4f || doc.animation != trackAnim); // looped or switched
    if (jumped) { stopTrack(); trackOn = false; }
    if (!trackOn && local >= 0) {
        playTrack(t->path, local, t->volume, doc.speed);
        trackOn = true;
        trackAnim = doc.animation;
    }
    trackLast = newTime;
}

} // namespace osteon
