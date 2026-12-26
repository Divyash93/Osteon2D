// The custom title bar: the window has no native caption, so this bar carries the logo, the menus, quick icons and the
// minimize / maximize / close buttons, and the empty parts of it drag the window (see WM_NCHITTEST in main.cpp).
#include "App.h"
#include "Icons.h"
#include "Util.h"
#include "imgui_internal.h"

namespace osteon {


void Editor::headerMarkHot() {
    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    headerHot.push_back(RECT{(LONG)a.x, (LONG)a.y, (LONG)b.x, (LONG)b.y});
}

bool Editor::headerInteractiveAt(int x, int y) const {
    for (const RECT& r : headerHot) if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return true;
    return false;
}

void Editor::headerMenuEnd() {
    ImGui::PopStyleVar(2);
    ImGui::EndMenu();
}

bool Editor::headerMenu(const char* name) {
    // Tall enough for the bar while the title is drawn; the menu's own items keep the normal compact padding.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9 * uiScale, (headerHeight - ImGui::GetFontSize()) / 2));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * uiScale, 8 * uiScale));
    bool open = ImGui::BeginMenu(name);
    ImGui::PopStyleVar(2);
    headerMarkHot();
    if (open) { // the dropdown: 8% larger text and roomier rows than the bar's tight spacing
        ImGui::SetWindowFontScale(1.08f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10 * uiScale, 5 * uiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(16 * uiScale, 5 * uiScale));
    }
    return open;
}

void Editor::headerSeparator() {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    const float u = uiScale;
    ImGui::Dummy(ImVec2(8 * u, 1));
    ImGui::SameLine(0, 0);
    float x = p.x + 4 * u, top = ImGui::GetMainViewport()->Pos.y;
    dl->AddLine(ImVec2(x, top + 7 * u), ImVec2(x, top + headerHeight - 7 * u), ImGui::GetColorU32(ImGuiCol_Separator), 1.0f);
}

bool Editor::headerIcon(const char* id, Icon icon, const char* tooltip) {
    const float u = uiScale, size = 20 * u;
    ImGui::SetCursorPosY((headerHeight - size) / 2);
    const ImU32 ic = ImGui::GetColorU32(ImGuiCol_Text);
    setIconMono(true, ImGui::GetStyle().Alpha < 0.99f ? theme::hex(theme::kTextDisabled) : ic);
    bool clicked = iconOnlyButton(id, icon, false, size, tooltip, ic);
    setIconMono(false);
    headerMarkHot();
    ImGui::SameLine(0, 2 * u);
    return clicked;
}

static Icon panelIcon(const std::string& name) {
    static const std::pair<const char*, Icon> icons[] = {{"Mesh Tools", Icon::Mesh}, {"Skins", Icon::Skins}, {"Weights", Icon::Weights}, {"Animations", Icon::Animations},
        {"Events", Icon::Events}, {"Dopesheet", Icon::Key}, {"Graph", Icon::CurveBezier}, {"Animation Layers", Icon::Onion}, {"Pose Library", Icon::Pose},
        {"State Machine", Icon::Constraints}, {"Root Motion", Icon::Translate}, {"Ragdoll", Icon::PhysicsCon}, {"Metrics", Icon::Metrics}, {"Problems", Icon::Problems}, {"Outline", Icon::Image},
        {"Preview", Icon::Play}, {"Reference Layers", Icon::ImagesFolder}, {"Tree", Icon::Skeleton}};
    for (const auto& [panel, icon] : icons) if (name == panel) return icon;
    return Icon::Adjust; // Properties
}

void Editor::hidePanels() {
    endPanelSlide();
    hiddenPanels.clear();
    panelsInFront.clear();
    for (const auto& [name, shown] : closablePanels()) {
        if (!*shown) continue;
        const ImGuiWindow* w = ImGui::FindWindowByName(trWindow(name));
        if (w && w->DockIsActive && w->DockTabIsVisible) panelsInFront.push_back(name);
        hiddenPanels.push_back({name, shown});
        *shown = false;
    }
    hiddenPop = 0;
}

void Editor::showHiddenPanels() {
    if (hiddenPanels.empty()) return;
    for (const auto& hidden : hiddenPanels) *hidden.second = true;
    hiddenPanels.clear();
    keepPanelPlaces = true; // each where it was, all at once
    frontIn = 3;
}

void Editor::tickHiddenPanels() {
    if (hideAgain && settleFrames <= 1) { // the layout of this mode is complete: put its panels away before it is seen
        hideAgain = false;
        hidePanels();
        settleFrames = 4;
    }
    // One opened some other way (the Views list, a key, a tool) is no longer away.
    hiddenPanels.erase(std::remove_if(hiddenPanels.begin(), hiddenPanels.end(), [](const auto& hidden) { return *hidden.second; }), hiddenPanels.end());
    if (frontIn > 0 && --frontIn == 0) {
        for (const char* name : panelsInFront) ImGui::SetWindowFocus(trWindow(name));
        ImGui::SetWindowFocus(trWindow("Viewport"));
    }
}

void Editor::headerPanelsAway(float right) {
    const float u = uiScale, size = 20 * u, step = 24 * u, left = ImGui::GetCursorPosX(), y = ImGui::GetCursorPosY();
    headerRight = right;
    if (right - step < left) return; // no room in a very narrow window
    const bool away = !hiddenPanels.empty();
    headerRight = right - step;
    ImGui::SetCursorPosX(headerRight);
    const bool clicked = headerIcon("##panelsaway", Icon::PanelsAway, away ? tr("Show the hidden panels again") : tr("Hide all panels: only the viewport stays"));
    if (away) { // their icons, in the order of the Views list from the right
        hiddenPop = gPrefs.uiAnimations ? std::min(1.0f, hiddenPop + std::min(ImGui::GetIO().DeltaTime, 0.03f) / 0.16f) : 1;
        const float rest = (1 - hiddenPop) * (1 - hiddenPop) * (1 - hiddenPop), grown = 1 - 0.4f * rest;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        bool* open = nullptr;
        for (const auto& [name, shown] : hiddenPanels) {
            if (headerRight - step < left) break; // the rest come back with the button
            headerRight -= step;
            ImGui::SetCursorPos(ImVec2(headerRight, (headerHeight - size) / 2));
            ImGui::PushID(name);
            if (ImGui::InvisibleButton("##hidden", ImVec2(size, size))) open = shown;
            ImGui::PopID();
            const bool hot = ImGui::IsItemHovered();
            const ImVec2 a = ImGui::GetItemRectMin(), c(a.x + size / 2, a.y + size / 2);
            const float half = size / 2 * grown;
            dl->AddRectFilled(ImVec2(c.x - half, c.y - half), ImVec2(c.x + half, c.y + half), hot ? ImGui::GetColorU32(ImGuiCol_ButtonHovered, 1 - rest) : IM_COL32(0, 0, 0, (int)((gLightUi ? 34 : 110) * (1 - rest))), 3 * u);
            drawIcon(dl, panelIcon(name), c, 13 * u * grown, ImGui::GetColorU32(ImGuiCol_Text, 1 - rest));
            headerMarkHot();
            if (hot) ImGui::SetTooltip("%s", tr(name));
            ImGui::SameLine(0, 0);
        }
        if (open) *open = true; // only this one
    }
    if (clicked) { if (away) showHiddenPanels(); else hidePanels(); }
    ImGui::SetCursorPosY(y);
}

void Editor::headerViewsMenu() {
    const float u = uiScale, icon = 14 * u;
    ImDrawList* bar = ImGui::GetWindowDrawList();
    const float space = std::max(1.0f, ImGui::CalcTextSize(" ").x);
    const std::string label = std::string((size_t)std::ceil((icon + 6 * u) / space), ' ') + tr("Views") + "##views"; // room for the icon
    const float w = ImGui::CalcTextSize(label.c_str(), nullptr, true).x + 18 * u;
    const float x = ImGui::GetMainViewport()->Size.x - 3 * 40 * u - w - 10 * u;
    headerRight = ImGui::GetMainViewport()->Size.x - 3 * 40 * u;
    if (ImGui::GetCursorPosX() > x) return; // no room in a very narrow window: the Window menu has them all
    headerPanelsAway(x - 2 * u);
    ImGui::SetCursorPosX(x);
    const bool open = headerMenu(label.c_str());
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    setIconMono(true, ImGui::GetColorU32(ImGuiCol_Text));
    drawIcon(bar, Icon::Views, ImVec2(a.x + 4 * u + icon / 2, (a.y + b.y) / 2), icon, ImGui::GetColorU32(ImGuiCol_Text));
    setIconMono(false);
    if (!open) { viewsPop = 0; return; }
    auto view = [&](const char* name, const char* keys, bool& shown) {
        if (!iconMenuItem(panelIcon(name), tr(name), keys, shown)) return;
        const ImGuiWindow* win = ImGui::FindWindowByName(trWindow(name));
        if (shown && win && win->DockIsActive && !win->DockTabIsVisible) ImGui::SetWindowFocus(trWindow(name)); // open behind another tab: to the front
        else shown = !shown;
    };
    view("Mesh Tools", "Alt+E", showMeshTools);
    view("Skins", "Alt+S", showSkins);
    view("Weights", "Alt+W", showWeights);
    view("Animations", "Alt+A", showAnimations);
    view("Events", nullptr, showEvents);
    ImGui::Separator();
    view("Dopesheet", "Alt+D", showDopesheet);
    view("Graph", "Alt+G", showGraph);
    view("Animation Layers", nullptr, showAnimLayers);
    view("Pose Library", nullptr, showPoses);
    view("State Machine", nullptr, showStateMachine);
    view("Root Motion", nullptr, showRootMotion);
    view("Ragdoll", nullptr, showRagdoll);
    ImGui::Separator();
    view("Metrics", "Alt+M", showMetrics);
    view("Problems", "Alt+B", showProblems);
    ImGui::Separator();
    view("Outline", "Alt+O", showOutline);
    view("Preview", "Alt+R", showPreview);
    view("Reference Layers", nullptr, showReferences);
    view("Tree", "Alt+T", showTree);
    view("Properties", nullptr, showProps);
    // It pops open: grows a little out of the button while it fades in. Everything drawn so far is moved, so icons, text and frame go together.
    const ImGuiWindow* list = ImGui::GetCurrentWindow();
    if (!gPrefs.uiAnimations) viewsPop = 1;
    else if (!list->Hidden) viewsPop = std::min(1.0f, viewsPop + std::min(ImGui::GetIO().DeltaTime, 0.03f) / 0.16f);
    if (viewsPop < 1) {
        const float left = (1 - viewsPop) * (1 - viewsPop) * (1 - viewsPop), size = 1 - 0.08f * left; // slows down as it arrives
        const ImVec2 from((a.x + b.x) / 2, list->Pos.y);
        for (ImDrawVert& v : list->DrawList->VtxBuffer) {
            v.pos = ImVec2(from.x + (v.pos.x - from.x) * size, from.y + (v.pos.y - from.y) * size);
            const ImU32 alpha = (ImU32)((float)(v.col >> IM_COL32_A_SHIFT) * (1 - left));
            v.col = (v.col & ~IM_COL32_A_MASK) | (alpha << IM_COL32_A_SHIFT);
        }
    }
    headerMenuEnd();
}

void Editor::headerWindowButtons() {
    const float u = uiScale, bw = 40 * u, h = headerHeight;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    float x0 = vp->Pos.x + vp->Size.x - 3 * bw, y0 = vp->Pos.y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool maximized = IsZoomed(hwnd) != 0;
    for (int i = 0; i < 3; i++) {
        ImVec2 a(x0 + i * bw, y0), b(a.x + bw, y0 + h);
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        ImGui::InvisibleButton("##wb", ImVec2(bw, h));
        bool hov = ImGui::IsItemHovered(), down = ImGui::IsItemActive(), clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        ImGui::PopID();
        headerMarkHot();
        ImU32 fill = i == 2 ? (down ? IM_COL32(180, 30, 40, 255) : hov ? IM_COL32(232, 17, 35, 255) : 0) : (down ? ImGui::GetColorU32(ImGuiCol_ButtonActive) : hov ? ImGui::GetColorU32(ImGuiCol_ButtonHovered) : 0);
        if (fill) dl->AddRectFilled(a, b, fill);
            ImVec2 c((a.x + b.x) / 2, (a.y + b.y) / 2);
        const float s = 4.5f * u, t = 1.6f * std::max(1.0f, u);
        ImU32 white = ImGui::GetColorU32(ImGuiCol_Text);
        if (i == 2 && (hov || down)) white = IM_COL32(255, 255, 255, 255);
        if (i == 0) dl->AddLine(ImVec2(c.x - s, c.y + s * 0.6f), ImVec2(c.x + s, c.y + s * 0.6f), white, t * 1.4f);
        else if (i == 1) {
            if (maximized) { // restore: two overlapping squares
                dl->AddRect(ImVec2(c.x - s, c.y - s * 0.4f), ImVec2(c.x + s * 0.5f, c.y + s), white, 0, 0, t);
                dl->AddLine(ImVec2(c.x - s * 0.4f, c.y - s * 0.4f), ImVec2(c.x - s * 0.4f, c.y - s), white, t);
                dl->AddLine(ImVec2(c.x - s * 0.4f, c.y - s), ImVec2(c.x + s, c.y - s), white, t);
                dl->AddLine(ImVec2(c.x + s, c.y - s), ImVec2(c.x + s, c.y + s * 0.5f), white, t);
                dl->AddLine(ImVec2(c.x + s, c.y + s * 0.5f), ImVec2(c.x + s * 0.5f, c.y + s * 0.5f), white, t);
            } else dl->AddRect(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), white, 0, 0, t);
        } else {
            dl->AddLine(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), white, t * 1.3f);
            dl->AddLine(ImVec2(c.x - s, c.y + s), ImVec2(c.x + s, c.y - s), white, t * 1.3f);
        }
        if (clicked) {
            if (i == 0) ShowWindow(hwnd, SW_MINIMIZE);
            else if (i == 1) ShowWindow(hwnd, maximized ? SW_RESTORE : SW_MAXIMIZE);
            else PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
    }
}

} // namespace osteon
