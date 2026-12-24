// The menu on panel headers (right-click, or the triangle at the left) and the placing of the timeline's small panels.
#include "App.h"
#include "I18n.h"
#include "Icons.h"
#include "imgui_internal.h"
#include <algorithm>

namespace osteon {

// Every panel that can be closed, with the switch that shows it.
std::vector<std::pair<const char*, bool*>> Editor::closablePanels() {
    return {{"Tree", &showTree}, {"Properties", &showProps}, {"Dopesheet", &showDopesheet}, {"Graph", &showGraph}, {"Animations", &showAnimations},
            {"Skins", &showSkins}, {"Events", &showEvents}, {"Mesh Tools", &showMeshTools}, {"Weights", &showWeights}, {"Preview", &showPreview},
            {"Metrics", &showMetrics}, {"Outline", &showOutline}, {"Problems", &showProblems}, {"Reference Layers", &showReferences},
            {"Animation Layers", &showAnimLayers}, {"Pose Library", &showPoses}, {"State Machine", &showStateMachine}, {"Root Motion", &showRootMotion}};
}

static bool dockedLeaf(const ImGuiDockNode* n) { return n && n->IsLeafNode() && n->IsVisible && n->HostWindow && n->Windows.Size > 0; }

static void setTabBarHidden(ImGuiDockNode* n, bool hidden) {
    n->SetLocalFlags(hidden ? n->LocalFlags | ImGuiDockNodeFlags_HiddenTabBar : n->LocalFlags & ~ImGuiDockNodeFlags_HiddenTabBar);
    n->WantHiddenTabBarToggle = false;
    ImGui::MarkIniSettingsDirty();
}

bool Editor::anyHiddenTabBar() const {
    const ImGuiStorage& nodes = ImGui::GetCurrentContext()->DockContext.Nodes;
    for (const auto& e : nodes.Data)
        if (const auto* n = (const ImGuiDockNode*)e.val_p; dockedLeaf(n) && n->IsHiddenTabBar()) return true;
    return false;
}

void Editor::showHiddenTabBars() {
    for (const auto& e : ImGui::GetCurrentContext()->DockContext.Nodes.Data)
        if (auto* n = (ImGuiDockNode*)e.val_p; dockedLeaf(n) && n->IsHiddenTabBar()) setTabBarHidden(n, false);
}

// Called after all the panels are drawn. ImGui has a menu of its own on the triangle; this one takes its place.
void Editor::panelHeaderMenu() {
    ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImGuiIO& io = g.IO;
    static ImGuiID menuNode = 0, menuWindow = 0;
    auto clicked = [&](ImGuiMouseButton b) { return ImGui::IsMouseReleased(b) && io.MouseDragMaxDistanceSqr[b] < io.MouseDragThreshold * io.MouseDragThreshold; };
    const bool left = clicked(ImGuiMouseButton_Left), right = clicked(ImGuiMouseButton_Right);
    const float headerH = ImGui::GetFrameHeight();
    if ((left || right) && g.HoveredWindow) {
        const ImVec2 m = io.MousePos, down = io.MouseClickedPos[left ? 0 : 1];
        auto hit = [&](const ImRect& r) { return r.Contains(m) && r.Contains(down); };
        bool open = false;
        for (const auto& e : g.DockContext.Nodes.Data) {
            auto* n = (ImGuiDockNode*)e.val_p;
            if (!dockedLeaf(n)) continue;
            if (n->IsHiddenTabBar()) { // the small triangle in the corner
                if (g.HoveredWindow->RootWindow != n->Windows[0] || !hit(ImRect(n->Pos, ImVec2(n->Pos.x + g.FontSize, n->Pos.y + g.FontSize)))) continue;
                if (left) setTabBarHidden(n, false);
                else { open = true; menuNode = n->ID; menuWindow = n->Windows[0]->ID; }
                break;
            }
            const float w = left ? g.Style.FramePadding.x + g.FontSize + 2 : n->Size.x;
            if (g.HoveredWindow != n->HostWindow || !n->TabBar || !hit(ImRect(n->Pos, ImVec2(n->Pos.x + w, n->Pos.y + headerH)))) continue;
            const ImGuiWindow* target = n->VisibleWindow ? n->VisibleWindow : n->Windows[0];
            if (right) // the tab under the mouse, not only the one in front
                for (const ImGuiTabItem& t : n->TabBar->Tabs) {
                    const float x = n->TabBar->BarRect.Min.x + t.Offset - n->TabBar->ScrollingAnim;
                    if (t.Window && m.x >= x && m.x < x + t.Width) target = t.Window;
                }
            open = true;
            menuNode = n->ID;
            menuWindow = target->ID;
            break;
        }
        // A floating panel with a title bar of its own.
        if (!open && right && !g.HoveredWindow->DockNode && !(g.HoveredWindow->Flags & ImGuiWindowFlags_NoTitleBar) && hit(g.HoveredWindow->TitleBarRect()))
            for (const auto& [name, shown] : closablePanels())
                if (ImGui::FindWindowByName(trWindow(name)) == g.HoveredWindow) { open = true; menuNode = 0; menuWindow = g.HoveredWindow->ID; }
        if (open) ImGui::OpenPopup("##panelheader");
    }
    if (!ImGui::BeginPopup("##panelheader")) return;
    ImGuiDockNode* node = menuNode ? ImGui::DockBuilderGetNode(menuNode) : nullptr;
    bool* mine = nullptr;
    std::vector<bool*> others;
    for (const auto& [name, shown] : closablePanels()) {
        const ImGuiWindow* w = ImGui::FindWindowByName(trWindow(name));
        if (!w) continue;
        if (w->ID == menuWindow) mine = shown;
        else if (node && *shown && w->DockNode == node) others.push_back(shown);
    }
    const int tabs = node ? node->Windows.Size : 1;
    if (tabs > 1) {
        for (ImGuiWindow* w : node->Windows) {
            const std::string label(w->Name, (size_t)(ImGui::FindRenderedTextEnd(w->Name) - w->Name));
            if (ImGui::MenuItem((label + "##" + std::to_string(w->ID)).c_str(), nullptr, w == node->VisibleWindow)) ImGui::FocusWindow(w);
        }
        ImGui::Separator();
    }
    if (ImGui::MenuItem(tr("Close tab"), nullptr, false, mine != nullptr) && mine) *mine = false;
    if (tabs > 1 && ImGui::MenuItem(tr("Close other tabs"), nullptr, false, !others.empty())) for (bool* shown : others) *shown = false;
    if (node) {
        if (ImGui::MenuItem(tr("Hide tab bar"), nullptr, node->IsHiddenTabBar(), tabs == 1)) {
            const bool hide = !node->IsHiddenTabBar();
            setTabBarHidden(node, hide);
            if (hide) setStatus(tr("Tab bar hidden. Click the small triangle in the panel's corner to bring it back."));
        }
        if (tabs > 1 && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s", tr("Only a panel with a single tab can hide its tab bar"));
    }
    ImGui::EndPopup();
}

// Where a small panel of the timeline goes: at the bottom of the viewport, as near to its button as it can be without
// covering the tool panels or the zoom controls; above them when there is no room beside them.
bool Editor::placeOverViewport(ImVec2 size, float centreX, float timelineY, ImVec2& pos) const {
    const ImGuiWindow* vw = ImGui::FindWindowByName(trWindow("Viewport"));
    const float u = uiScale, gap = 8 * u;
    const ImRect vp(vpOrigin, ImVec2(vpOrigin.x + vpSize.x, vpOrigin.y + vpSize.y));
    if (!vw || !vw->Active || vw->Hidden || vp.Max.y > timelineY || size.x + 2 * gap > vp.GetWidth() || size.y + 2 * gap > vp.GetHeight()) return false;
    const bool zoomRight = toolsSide() == 0;
    std::vector<ImRect> keep{ImRect(zoomRight ? vp.Max.x - 70 * u : vp.Min.x, vp.Max.y - std::min(vp.GetHeight(), 240 * u), zoomRight ? vp.Max.x : vp.Min.x + 70 * u, vp.Max.y)};
    for (const char* name : {"##tbTools", "##tbTransform", "##tbAxes", "##tbView", "##tbOptions"})
        if (const ImGuiWindow* w = ImGui::FindWindowByName(name); w && w->WasActive) keep.push_back(w->Rect());
    const float lo = vp.Min.x + gap, hi = vp.Max.x - gap - size.x, want = std::clamp(centreX - size.x / 2, lo, hi);
    auto best = [&](float y, float& x) {
        std::vector<float> tries{want};
        for (const ImRect& k : keep) { tries.push_back(k.Min.x - gap - size.x); tries.push_back(k.Max.x + gap); }
        bool found = false;
        for (float t : tries) {
            if (t < lo || t > hi || (found && std::fabs(t - want) >= std::fabs(x - want))) continue;
            const ImRect r(t, y, t + size.x, y + size.y);
            if (std::any_of(keep.begin(), keep.end(), [&](const ImRect& k) { return k.Overlaps(r); })) continue;
            x = t;
            found = true;
        }
        return found;
    };
    float x = want, y = vp.Max.y - gap - size.y;
    if (!best(y, x)) {
        float top = vp.Max.y;
        for (const ImRect& k : keep) if (&k != &keep[0] && k.Max.y > vp.GetCenter().y) top = std::min(top, k.Min.y);
        y = std::max(vp.Min.y + gap, top - gap - size.y);
        if (!best(y, x)) x = want;
    }
    pos = ImVec2(std::floor(x), std::floor(y));
    return true;
}

// BeginPopup() for a panel opened by the timeline button drawn just before.
bool Editor::timelinePopup(const char* id, bool atButton) {
    if (!ImGui::IsPopupOpen(id)) { if (atButton) popupRise = 0; return false; }
    const ImRect button = ImGui::GetCurrentContext()->LastItemData.Rect;
    char name[24];
    ImFormatString(name, sizeof name, "##Popup_%08x", ImGui::GetID(id));
    const ImGuiWindow* w = ImGui::FindWindowByName(name); // its size is known once it has been laid out, before it first shows
    ImVec2 pos;
    if (atButton) {
        if (!gPrefs.uiAnimations) popupRise = 1;
        popupRise = std::min(1.0f, popupRise + std::min(ImGui::GetIO().DeltaTime, 0.03f) / 0.16f);
        const float left = (1 - popupRise) * (1 - popupRise) * (1 - popupRise); // slows down as it arrives
        const ImGuiViewport* mv = ImGui::GetMainViewport();
        const ImVec2 size = w ? w->Size : ImVec2(0, 0);
        const float gap = 2 * uiScale, right = mv->WorkPos.x + mv->WorkSize.x - size.x - gap;
        pos = ImVec2(std::max(mv->WorkPos.x + gap, std::min(button.Min.x - 10 * uiScale, right)), button.Min.y - gap + std::round(10 * uiScale * left));
        if (pos.y - size.y > mv->WorkPos.y) ImGui::SetNextWindowPos(pos, ImGuiCond_Always, ImVec2(0, 1)); // its bottom left corner; no room above: ImGui finds a place
        ImGui::PushStyleVar(ImGuiStyleVar_Alpha, std::max(0.05f, 1 - left));
        const bool open = ImGui::BeginPopup(id);
        ImGui::PopStyleVar();
        return open;
    }
    if (placeOverViewport(w ? w->Size : ImVec2(200 * uiScale, 200 * uiScale), button.GetCenter().x, button.Min.y, pos)) ImGui::SetNextWindowPos(pos);
    return ImGui::BeginPopup(id);
}

// The windows opened from the timeline (Animation Layers, Root Motion) come up there too, unless they are docked.
std::vector<std::pair<const char*, bool*>> Editor::toolPanels() {
    return {{"Reference Layers", &showReferences}, {"Animation Layers", &showAnimLayers}, {"Pose Library", &showPoses}, {"Root Motion", &showRootMotion}};
}

namespace {
ImGuiID panelDockId(const char* name) {
    const char* id = trWindow(name);
    if (const ImGuiWindow* w = ImGui::FindWindowByName(id)) return w->DockId;
    const ImGuiWindowSettings* saved = ImGui::FindWindowSettingsByID(ImHashStr(id)); // not opened yet since the program started
    return saved ? saved->DockId : 0;
}

ImGuiDockNode* panelDockNode(const char* name) {
    const ImGuiID id = panelDockId(name);
    return id ? ImGui::DockBuilderGetNode(id) : nullptr;
}

bool rightOf(const ImGuiDockNode* n, const ImGuiDockNode* other) {
    for (; n->ParentNode; n = n->ParentNode)
        if (n->ParentNode->SplitAxis == ImGuiAxis_X && n->ParentNode->ChildNodes[1] == n)
            for (const ImGuiDockNode* o = other; o; o = o->ParentNode)
                if (o == n->ParentNode->ChildNodes[0]) return true;
    return false;
}
} // namespace

// Docks a panel in the column at the right of the viewport, as a tab when other tool panels are there already.
void Editor::dockOnRight(const char* name) {
    ImGuiDockNode* view = panelDockNode("Viewport");
    if (!view) return;
    const float want = std::min(340 * uiScale, 0.5f * view->Size.x);
    const auto tools = toolPanels();
    auto toolsOnly = [&](const ImGuiDockNode* n) { // a tab added to the Tree would hide the Tree
        for (const auto& [panel, shown] : closablePanels())
            if (panelDockId(panel) == n->ID && std::none_of(tools.begin(), tools.end(), [&](const auto& t) { return t.second == shown; })) return false;
        return true;
    };
    for (const auto& [tool, shown] : tools) {
        ImGuiDockNode* n = panelDockNode(tool);
        if (shown == nullptr || !n || n == view || !n->IsLeafNode() || !rightOf(n, view) || !toolsOnly(n)) continue;
        ImGui::DockBuilderDockWindow(trWindow(name), n->ID);
        return;
    }
    const float share = std::clamp(want / std::max(1.0f, view->Size.x), 0.15f, 0.5f);
    const ImGuiID column = ImGui::DockBuilderSplitNode(view->ID, ImGuiDir_Right, share, nullptr, nullptr);
    ImGui::DockBuilderDockWindow(trWindow(name), column);
}

namespace {
constexpr float kSlideSeconds = 0.22f;
float easeOut(float t) { const float r = 1 - std::clamp(t, 0.0f, 1.0f); return 1 - r * r * r; }

void setColumnWidth(ImGuiDockNode* n, float w) {
    n->SizeRef.x = w;
    if (n->ParentNode) n->ParentNode->ChildNodes[0]->SizeRef.x = std::max(1.0f, n->ParentNode->Size.x - ImGui::GetStyle().DockingSeparatorSize - w);
}
} // namespace

void Editor::slidePanelOpen(const bool* shown, const char* name, bool widen) {
    endPanelSlide(); // two opened at once: the first is at its full width straight away
    slidePanel = shown;
    slideTime = 0;
    ImGuiDockNode* n = panelDockNode(name);
    const ImGuiDockNode* view = panelDockNode("Viewport");
    if (!gPrefs.uiAnimations || !widen || !n || !view || !n->ParentNode || n->ParentNode->SplitAxis != ImGuiAxis_X || n->ParentNode->ChildNodes[1] != n || !rightOf(n, view)) return;
    slideNode = n->ID;
    slideWidth = n->SizeRef.x;
    setColumnWidth(n, 32);
}

void Editor::tickPanelSlide(float dt) {
    if (!slidePanel) return;
    // In a column with many tabs, keep the opened panel's own tab in view.
    for (const auto& [name, shown] : closablePanels())
        if (const ImGuiWindow* w = shown == slidePanel ? ImGui::FindWindowByName(trWindow(name)) : nullptr)
            if (w->DockNode && w->DockNode->TabBar) w->DockNode->TabBar->NextScrollToTabId = w->TabId;
    slideTime += std::min(dt, 1 / 30.0f) / kSlideSeconds; // a slow frame does not make it jump
    if (slideTime >= 1 || !*slidePanel) { endPanelSlide(); return; }
    ImGuiDockNode* n = slideNode ? ImGui::DockBuilderGetNode(slideNode) : nullptr;
    if (n) setColumnWidth(n, std::floor(32 + (slideWidth - 32) * easeOut(slideTime)));
}

void Editor::endPanelSlide() {
    if (ImGuiDockNode* n = slideNode ? ImGui::DockBuilderGetNode(slideNode) : nullptr) setColumnWidth(n, slideWidth);
    slideNode = 0;
    slidePanel = nullptr;
    slideTime = 1;
}

void Editor::drawPanel(const bool& shown, void (Editor::*draw)()) {
    if (!shown || !panelsOpen.count(&shown)) return;
    // Dragged out of its column, a panel becomes a compact window (or as tall as it was the last time it floated).
    for (const auto& [name, flag] : toolPanels()) {
        const ImGuiWindow* w = flag == &shown ? ImGui::FindWindowByName(trWindow(name)) : nullptr;
        if (!w) continue;
        float& tall = floatHeight[flag];
        if (w->DockId) panelsDocked.insert(flag);
        else if (panelsDocked.erase(flag)) ImGui::SetWindowSize(trWindow(name), ImVec2(w->SizeFull.x, std::min(w->SizeFull.y, tall > 0 ? tall : 340 * uiScale)));
        else tall = w->SizeFull.y;
    }
    (this->*draw)();
    if (slidePanel != &shown) return;
    // The fade: a sheet in the panel's own colour that clears. It covers everything alike, whatever the panel draws.
    for (const auto& [name, flag] : toolPanels())
        if (const ImGuiDockNode* n = flag == &shown ? panelDockNode(name) : nullptr) {
            const float top = n->Pos.y + (n->IsHiddenTabBar() ? 0 : ImGui::GetFrameHeight());
            ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(n->Pos.x, top), ImVec2(n->Pos.x + n->Size.x, n->Pos.y + n->Size.y), ImGui::GetColorU32(ImGuiCol_WindowBg, 1 - slideTime * slideTime));
        }
}

void Editor::shrinkDraggedOut() {
    // A wide panel (the Graph, the Dopesheet) dragged out would keep its full width and hang over the edge, its cross out of reach.
    const ImVec2 most(ImGui::GetMainViewport()->WorkSize.x * 0.6f, ImGui::GetMainViewport()->WorkSize.y * 0.6f);
    for (const auto& [name, shown] : closablePanels()) {
        if (shown == &showStateMachine) continue;
        const ImGuiWindow* w = ImGui::FindWindowByName(trWindow(name));
        if (!w || !*shown) continue;
        if (w->DockId) widePanels.insert(shown);
        else if (widePanels.erase(shown)) ImGui::SetWindowSize(trWindow(name), ImVec2(std::min(w->SizeFull.x, most.x), std::min(w->SizeFull.y, most.y)));
    }
}

void Editor::drawPanelEdges() {
    const ImGuiContext& g = *ImGui::GetCurrentContext();
    const ImU32 edge = gLightUi ? IM_COL32(0, 0, 0, 110) : theme::hex(theme::kEdge);
    const float line = std::max(1.0f, std::floor(uiScale));
    auto onTop = [](ImGuiWindow* w, auto draw) {
        w->DrawList->PushClipRectFullScreen();
        draw(w->DrawList);
        w->DrawList->PopClipRect();
    };
    // The gap between docked panels. It stays blue while its splitter is under the mouse or dragged.
    for (const ImGuiStoragePair& p : g.DockContext.Nodes.Data) {
        const ImGuiDockNode* n = (const ImGuiDockNode*)p.val_p;
        if (!n || !n->IsSplitNode() || !n->HostWindow || !n->HostWindow->Active) continue;
        const ImGuiDockNode *a = n->ChildNodes[0], *b = n->ChildNodes[1];
        if (!a->IsVisible || !b->IsVisible) continue;
        const int key = (int)n->ID;
        const ImGuiID splitter = ImHashStr("##Splitter", 0, ImHashData(&key, sizeof key, n->HostWindow->ID));
        if (g.HoveredId == splitter || g.ActiveId == splitter) continue;
        ImVec2 lo = b->Pos, hi(b->Pos.x + b->Size.x, b->Pos.y + b->Size.y);
        hi[n->SplitAxis] = b->Pos[n->SplitAxis];
        lo[n->SplitAxis] = a->Pos[n->SplitAxis] + a->Size[n->SplitAxis];
        onTop(n->HostWindow, [&](ImDrawList* dl) { dl->AddRectFilled(lo, hi, edge); });
    }
    // Floating panels and dialogs: the line runs just outside, so it never covers their content.
    for (ImGuiWindow* w : g.Windows) {
        if (!w->Active || w->Hidden || w->RootWindow != w || w->DockIsActive || (w->Flags & (ImGuiWindowFlags_ChildWindow | ImGuiWindowFlags_Tooltip | ImGuiWindowFlags_NoBackground))) continue;
        const bool dockHost = w->DockNodeAsHost && !w->DockNodeAsHost->IsDockSpace(); // several panels floating as one window
        if (!dockHost && (w->DockNodeAsHost || std::strncmp(w->Name, "##", 2) == 0 || std::strncmp(w->Name, "WindowOverViewport", 18) == 0 || std::strncmp(w->Name, "Debug##", 7) == 0)) continue;
        if ((w->Flags & ImGuiWindowFlags_Popup) && !(w->Flags & ImGuiWindowFlags_Modal)) continue; // menus have their own outline
        onTop(w, [&](ImDrawList* dl) {
            dl->AddRect(ImVec2(w->Pos.x - line, w->Pos.y - line), ImVec2(w->Pos.x + w->Size.x + line, w->Pos.y + w->Size.y + line), edge, w->WindowRounding + line, line);
        });
    }
}

void Editor::dockOpenedPanels() {
    for (const auto& [name, shown] : closablePanels()) {
        if (!*shown || keepPanelPlaces || panelsOpen.count(shown) || shown == &showStateMachine) continue;
        ImGuiDockNode* n = panelDockNode(name);
        if (!n || !ImGui::DockNodeGetRootNode(n)->IsDockSpace()) { dockOnRight(name); n = panelDockNode(name); }
        if (n) slidePanelOpen(shown, name, !n->IsVisible);
    }
    keepPanelPlaces = false;
    panelsOpen.clear();
    for (const auto& [name, shown] : closablePanels()) if (*shown) panelsOpen.insert(shown);
}

} // namespace osteon
