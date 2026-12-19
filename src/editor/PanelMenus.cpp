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
    std::vector<ImRect> keep{ImRect(vp.Min.x, vp.Max.y - std::min(vp.GetHeight(), 240 * u), vp.Min.x + 70 * u, vp.Max.y)};
    for (const char* name : {"##tbTools", "##tbTransform", "##tbAxes", "##tbView"})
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
bool Editor::timelinePopup(const char* id) {
    if (!ImGui::IsPopupOpen(id)) return false;
    const ImRect button = ImGui::GetCurrentContext()->LastItemData.Rect;
    char name[24];
    ImFormatString(name, sizeof name, "##Popup_%08x", ImGui::GetID(id));
    const ImGuiWindow* w = ImGui::FindWindowByName(name); // its size is known once it has been laid out, before it first shows
    ImVec2 pos;
    if (placeOverViewport(w ? w->Size : ImVec2(200 * uiScale, 200 * uiScale), button.GetCenter().x, button.Min.y, pos)) ImGui::SetNextWindowPos(pos);
    return ImGui::BeginPopup(id);
}

// The windows opened from the timeline (Animation Layers, Root Motion) come up there too, unless they are docked.
void Editor::openFromTimeline(const char* window) {
    const ImRect button = ImGui::GetCurrentContext()->LastItemData.Rect;
    placeWindow = window;
    placeAt = ImVec2(button.GetCenter().x, button.Min.y);
}

void Editor::placeOpenedWindow(const char* window, ImVec2 size) {
    if (placeWindow != window) return;
    placeWindow.clear();
    const char* name = trWindow(window);
    const ImGuiWindow* w = ImGui::FindWindowByName(name);
    const ImGuiWindowSettings* saved = w ? nullptr : ImGui::FindWindowSettingsByID(ImHashStr(name));
    if ((w && w->DockId) || (saved && saved->DockId)) return;
    ImVec2 pos;
    if (!placeOverViewport(size, placeAt.x, placeAt.y, pos)) return;
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
}

} // namespace osteon
