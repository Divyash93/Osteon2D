// File > Open Project: recent projects and folders with stars, a filter, and the Windows file window behind Browse.
#include "App.h"
#include "Icons.h"
#include "Theme.h"
#include "imgui_internal.h"

namespace osteon {

static const wchar_t* kProjectFilter = L"Osteon / Spine JSON\0*.ost;*.osteon;*.json\0All files\0*.*\0";

void Editor::cmdOpen() {
    refreshOpenDialog();
    if (ImGui::GetIO().KeyShift || (openFiles.empty() && openFolders.empty())) { // Shift, or nothing to list yet: straight to the Windows window
        const std::string p = openFileDialog(hwnd, kProjectFilter, L"Open Project");
        if (!p.empty()) openChosen(p);
        return;
    }
    openState = 1;
}

// Opens a project the user picked. The Home window closes, unless nothing was opened after all.
void Editor::openChosen(const std::string& path) {
    const bool home = showHome;
    showHome = openedProject = false;
    openPath(path);
    if (openedProject) { openList.opened(path); saveOpenList(); }
    else if (home) openHome();
}

void Editor::saveOpenList() const { writeTextFile(joinPath(appDataDir(), "open_dialog.txt"), openList.save()); }

void Editor::refreshOpenDialog() {
    std::string text;
    if (readTextFile(joinPath(appDataDir(), "open_dialog.txt"), text)) openList.load(text);
    openFiles = openList.files(doc.recentFiles);
    openFolders = openList.folders(doc.recentFiles);
    for (OpenEntry& e : openFiles) e.exists = fileExists(e.path);
    for (OpenEntry& e : openFolders) e.exists = dirExists(e.path);
}

// The .ost file icon out of the program itself (app.rc, icon 2), in the size nearest to what is drawn.
void Editor::loadProjectIcon() {
    if (projectIcon) return;
    auto bytes = [](HRSRC r, DWORD& size) -> uint8_t* {
        HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        size = g ? SizeofResource(nullptr, r) : 0;
        return g ? (uint8_t*)LockResource(g) : nullptr;
    };
    DWORD size = 0;
    uint8_t* group = bytes(FindResourceW(nullptr, MAKEINTRESOURCEW(2), RT_GROUP_ICON), size);
    const int want = (int)std::ceil(19 * uiScale);
    const int id = group ? LookupIconIdFromDirectoryEx(group, TRUE, want, want, LR_DEFAULTCOLOR) : 0;
    uint8_t* png = id ? bytes(FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_ICON), size) : nullptr;
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    if (png && decodeImageMemory(png, size, w, h, px)) projectIcon = gfx.createTexture(w, h, px.data());
}

void Editor::openProjectDialog() {
    if (openState == 0) return;
    const char* id = "###openproject";
    const std::string title = std::string(tr("Open Project")) + id;
    const float u = uiScale;
    if (openState == 1) {
        ImGui::OpenPopup(id);
        openState = 2;
        openFilter[0] = 0;
        openPick = 0;
        openFocus = true;
        openShown = 0;
        openMenuShown = false;
        loadProjectIcon();
    }
    // Osteon's blue marks what is picked or starred.
    const ImU32 blue = gLightUi ? IM_COL32(18, 77, 173, 255) : IM_COL32(97, 168, 255, 255);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    openShown = gPrefs.uiAnimations ? std::min(1.0f, openShown + std::min(ImGui::GetIO().DeltaTime, 0.03f) / 0.16f) : 1;
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(620 * u, vp->Size.x - 20 * u), std::min(400 * u, vp->Size.y - 20 * u)), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1 - (1 - openShown) * (1 - openShown));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * u, 10 * u));
    bool keep = true;
    const bool open = ImGui::BeginPopupModal(title.c_str(), &keep, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoDocking);
    ImGui::PopStyleVar();
    if (!open) { ImGui::PopStyleVar(); openState = 0; return; }

    std::string chosen, browse;      // a project to open; a folder to look in
    bool browseAny = false, close = false, refresh = false, menuShown = false;
    const std::string typed = openFilter;
    std::vector<int> rows[2];        // the entries that match what was typed
    for (int side = 0; side < 2; side++) {
        const std::vector<OpenEntry>& list = side ? openFolders : openFiles;
        for (int i = 0; i < (int)list.size(); i++) if (openEntryMatches(list[i], typed)) rows[side].push_back(i);
    }
    const int count = (int)(rows[0].size() + rows[1].size());
    int step = 0;
    if (!openMenuShown) {
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) step = 1;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) step = -1;
        for (ImGuiKey k : {ImGuiKey_DownArrow, ImGuiKey_UpArrow}) ImGui::SetKeyOwner(k, ImGui::GetID("pick")); // they pick a row, and the filter keeps the keyboard
    }
    openPick = std::clamp(openPick + step, 0, std::max(0, count - 1));

    auto choose = [&](int side, const OpenEntry& e) {
        if (!e.exists) setStatus((side ? tr("Folder not found") : tr("File not found")) + std::string(": ") + e.path);
        else (side ? browse : chosen) = e.path;
    };
    const float gap = 8 * u, colW = std::floor((ImGui::GetContentRegionAvail().x - gap) / 2), rowH = std::round(24 * u);
    const float listH = ImGui::GetContentRegionAvail().y - 3 * ImGui::GetFrameHeight() - 34 * u;
    const ImU32 textCol = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    for (int side = 0; side < 2; side++) {
        if (side) ImGui::SameLine(0, gap);
        ImGui::PushID(side);
        ImGui::BeginGroup();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(side ? tr("Folders") : tr("Files"));
        if (side) {
            ImGui::SameLine(colW - ImGui::GetFrameHeight());
            if (iconOnlyButton("##addfolder", Icon::New, false, ImGui::GetFrameHeight(), tr("Add a folder to the list"))) {
                const std::string dir = pickFolderDialog(hwnd, L"Add a folder");
                if (!dir.empty()) { OpenList::setStar(openList.starFolders, dir, true); OpenList::setStar(openList.hiddenFolders, dir, false); refresh = true; }
                openFocus = true;
            }
        }
        ImGui::PushStyleColor(ImGuiCol_ChildBg, gLightUi ? IM_COL32(0, 0, 0, 14) : IM_COL32(0, 0, 0, 60));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4 * u, 5 * u));
        ImGui::BeginChild("##list", ImVec2(colW, listH), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        std::vector<OpenEntry>& list = side ? openFolders : openFiles;
        if (rows[side].empty()) ImGui::TextDisabled("%s", typed.empty() ? (side ? tr("No folders yet") : tr("No recent projects yet")) : tr("Nothing matches the filter"));
        for (size_t r = 0; r < rows[side].size(); r++) {
            const OpenEntry& e = list[rows[side][r]];
            const bool picked = openPick == (int)r + (side ? (int)rows[0].size() : 0);
            ImGui::PushID(e.path.c_str());
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x;
            if (ImGui::InvisibleButton("##row", ImVec2(w - rowH, rowH))) choose(side, e);
            const bool hot = ImGui::IsItemHovered();
            if (hot) ImGui::SetTooltip("%s", e.path.c_str());
            if (picked && step) ImGui::SetScrollHereY(0.5f);
            if (ImGui::BeginPopupContextItem("##entrymenu")) {
                menuShown = true;
                if (ImGui::MenuItem(tr("Show in Explorer"), nullptr, false, e.exists)) openInExplorer(e.path);
                if (ImGui::MenuItem(tr("Remove from list"))) {
                    if (side) openList.hideFolder(e.path);
                    else {
                        OpenList::setStar(openList.starFiles, e.path, false);
                        OpenList::setStar(doc.recentFiles, e.path, false);
                        doc.saveRecent();
                        homeDirty = true;
                    }
                    refresh = true;
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine(0, 0);
            const bool star = ImGui::InvisibleButton("##star", ImVec2(rowH, rowH));
            const bool starHot = ImGui::IsItemHovered();
            if (starHot) ImGui::SetTooltip("%s", e.star ? tr("Remove the star") : tr("Star: always at the top of the list"));
            if (star) { OpenList::setStar(side ? openList.starFolders : openList.starFiles, e.path, !e.star); refresh = true; }
            if (hot || starHot || picked) dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH), picked ? IM_COL32(18, 77, 173, 255) : ImGui::GetColorU32(ImGuiCol_HeaderHovered, 0.6f), 3 * u);
            const ImU32 rowText = picked ? IM_COL32(255, 255, 255, 255) : textCol, rowDim = picked ? IM_COL32(200, 218, 245, 255) : dim, rowBlue = picked ? IM_COL32(170, 208, 255, 255) : blue;
            const float mid = p.y + rowH / 2, textX = p.x + 26 * u, textY = mid - ImGui::GetTextLineHeight() / 2, right = p.x + w - rowH - 4 * u;
            const float half = 9.5f * u;
            if (!side && projectIcon && extension(e.path) != ".json")
                dl->AddImage((ImTextureID)projectIcon, ImVec2(p.x + 13 * u - half, mid - half), ImVec2(p.x + 13 * u + half, mid + half), ImVec2(0, 0), ImVec2(1, 1), ImGui::GetColorU32(ImVec4(1, 1, 1, e.exists ? 1 : 0.4f)));
            else drawIcon(dl, side ? Icon::Folder : Icon::Skeleton, ImVec2(p.x + 13 * u, mid), 14 * u, e.exists ? rowBlue : rowDim);
            dl->PushClipRect(ImVec2(textX, p.y), ImVec2(right, p.y + rowH), true);
            dl->AddText(ImVec2(textX, textY), e.exists ? rowText : rowDim, e.name.c_str());
            if (!e.note.empty()) dl->AddText(ImVec2(textX + ImGui::CalcTextSize(e.name.c_str()).x + 8 * u, textY), rowDim, e.note.c_str());
            dl->PopClipRect();
            drawIcon(dl, Icon::Star, ImVec2(p.x + w - rowH / 2, mid), 13 * u, e.star ? rowBlue : starHot ? rowText : picked ? IM_COL32(200, 218, 245, 110) : ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.55f));
            ImGui::PopID();
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        ImGui::EndGroup();
        ImGui::PopID();
    }

    // The filter: typing goes there right away.
    ImGui::Dummy(ImVec2(1, 2 * u));
    const float filterW = std::min(200 * u, colW), labelW = ImGui::CalcTextSize(tr("Filter")).x + 8 * u, full = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (full - filterW - labelW) / 2);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Filter"));
    ImGui::SameLine(0, 8 * u);
    ImGui::SetNextItemWidth(filterW);
    if (openFocus) { ImGui::SetKeyboardFocusHere(); openFocus = false; }
    const bool enter = ImGui::InputText("##openfilter", openFilter, sizeof openFilter, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride)) ImGui::SetTooltip("%s", tr("Type to filter both lists, arrow keys to pick, Enter to open. You can also paste the path of a project here."));
    if (typed != openFilter) openPick = 0;
    if (enter) {
        std::string path = openFilter;
        if (path.size() > 1 && path.front() == '"' && path.back() == '"') path = path.substr(1, path.size() - 2); // as Explorer copies it
        if (path.find_first_of("/\\") != std::string::npos && fileExists(path)) chosen = normalizePath(path);
        else if (path.find_first_of("/\\") != std::string::npos && dirExists(path)) browse = normalizePath(path);
        else if (typed == openFilter && openPick < count) {
            const bool side = openPick >= (int)rows[0].size();
            choose(side, side ? openFolders[rows[1][openPick - rows[0].size()]] : openFiles[rows[0][openPick]]);
        }
        openFocus = true;
    }

    ImGui::Dummy(ImVec2(1, 2 * u));
    const ImVec2 button(110 * u, 26 * u);
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (full - 2 * button.x - 8 * u) / 2);
    if (iconButton("##openbrowse", Icon::Folder, tr("Browse"), false, button, tr("Look for a project in the Windows file window"))) browseAny = true;
    ImGui::SameLine(0, 8 * u);
    if (iconButton("##opencancel", Icon::Delete, tr("Cancel"), false, button)) close = true;
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !openMenuShown) close = true;
    if (openMenuShown && !menuShown) openFocus = true;
    openMenuShown = menuShown;
    if (ImGui::IsMouseReleased(0) && !menuShown) openFocus = true; // after a click too

    if (!browse.empty() || browseAny) {
        const std::string p = browseAny ? openFileDialog(hwnd, kProjectFilter, L"Open Project") : openFileDialogIn(hwnd, browse, L"Open Project");
        if (!p.empty()) chosen = p;
        openFocus = true;
    }
    if (refresh) { saveOpenList(); refreshOpenDialog(); }
    if (!chosen.empty() || close) {
        ImGui::CloseCurrentPopup();
        ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("esc"), ImGuiInputFlags_LockThisFrame); // this Esc is used up: Home stays open
    }
    ImGui::EndPopup();
    ImGui::PopStyleVar();
    if (!chosen.empty() || close) openState = 0;
    if (!chosen.empty()) openChosen(chosen);
}

} // namespace osteon
