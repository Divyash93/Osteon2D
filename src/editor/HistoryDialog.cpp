// File > Project History: the copies kept after each save, and bringing one back.
#include "App.h"
#include "Icons.h"
#include <ctime>

namespace osteon {

namespace {

std::string localTime(int64_t t) {
    time_t tt = (time_t)t;
    tm lt{};
    localtime_s(&lt, &tt);
    char buf[32];
    strftime(buf, sizeof buf, "%Y-%m-%d  %H:%M:%S", &lt);
    return buf;
}

std::string sinceText(int64_t seconds) {
    if (seconds < 60) return tr("just now");
    if (seconds < 3600) return std::to_string(seconds / 60) + " " + tr("min ago");
    if (seconds < 86400) return std::to_string(seconds / 3600) + " " + tr("h ago");
    return std::to_string(seconds / 86400) + " " + tr("days ago");
}

std::string sizeText(uint64_t bytes) {
    char buf[32];
    if (bytes < 1024 * 1024) snprintf(buf, sizeof buf, "%.1f KB", bytes / 1024.0);
    else snprintf(buf, sizeof buf, "%.2f MB", bytes / (1024.0 * 1024.0));
    return buf;
}

} // namespace

void Editor::snapshotHistory(const std::string& path) {
    addHistorySnapshot(path, appDataDir(), historyKeep, (int64_t)time(nullptr));
    if (showHistory) historyItems = listHistory(doc.projectPath, appDataDir());
}

void Editor::openHistory() {
    if (doc.projectPath.empty()) return;
    historyItems = listHistory(doc.projectPath, appDataDir());
    historySel = -1;
    showHistory = true;
}

void Editor::historyDialog() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(560 * u, 420 * u), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trWindow("Project History"), &showHistory, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    if (doc.projectPath.empty()) {
        ImGui::TextUnformatted(tr("Save the project first. Every save then keeps a copy here."));
        ImGui::End();
        return;
    }
    ImGui::Text("%s", fileName(doc.projectPath).c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("%s", historyKeep > 0 ? (std::string(tr("Each save keeps a copy of the project file. Versions kept:")) + " " + std::to_string(historyKeep) + ". " + tr("Images are not copied.")).c_str()
                                             : tr("Project history is off. Turn it on in Settings > Files."));
    ImGui::PopStyleColor();
    ImGui::Spacing();

    const int64_t now = (int64_t)time(nullptr);
    const float footer = ImGui::GetFrameHeightWithSpacing() + 8 * u;
    if (ImGui::BeginTable("##history", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersOuter, ImVec2(0, -footer))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(tr("Saved"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(tr("When"), ImGuiTableColumnFlags_WidthFixed, 110 * u);
        ImGui::TableSetupColumn(tr("Size"), ImGuiTableColumnFlags_WidthFixed, 90 * u);
        ImGui::TableHeadersRow();
        if (historyItems.empty()) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", tr("No saved versions yet."));
        }
        for (int i = 0; i < (int)historyItems.size(); i++) {
            const HistoryEntry& e = historyItems[i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            std::string label = localTime(e.time) + (i == 0 ? std::string("   (") + tr("latest save") + ")" : std::string()) + "##h" + std::to_string(i);
            if (ImGui::Selectable(label.c_str(), historySel == i, ImGuiSelectableFlags_SpanAllColumns))
                historySel = i;
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(sinceText(now - e.time).c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(sizeText(e.size).c_str());
        }
        ImGui::EndTable();
    }

    const bool canRestore = historySel >= 0 && historySel < (int)historyItems.size();
    ImGui::BeginDisabled(!canRestore);
    if (ImGui::Button(tr("Restore this version"), ImVec2(180 * u, 0)) && confirmDiscard()) {
        HistoryEntry e = historyItems[historySel];
        std::string original = doc.projectPath, images = doc.imagesDir, err;
        doc.keepRecent = false;
        bool ok = doc.restoreBackup(e.file, original, err);
        doc.keepRecent = true;
        if (ok && (doc.imagesDir.empty() || !dirExists(doc.imagesDir)) && !images.empty()) {
            doc.imagesDir = images; // a copy that does not name a usable images folder uses the project's own
            doc.scanImages();
        }
        if (ok) {
            gfx.reloadImages();
            previewState = AnimationState(&doc.data);
            fitRequested = true;
            setStatus(std::string(tr("Restored the version saved at")) + " " + localTime(e.time) + ". " + tr("Save it (Ctrl+S) to keep it."), 8);
            showHistory = false;
        } else setStatus(std::string(tr("Could not restore that version:")) + " " + err);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", tr("Opens the selected version as unsaved changes. Your project file only changes when you save."));
    ImGui::SameLine();
    if (ImGui::Button(tr("Open folder"), ImVec2(120 * u, 0))) {
        std::string dir = historyDir(doc.projectPath, appDataDir());
        makeDirs(dir);
        openInExplorer(dir);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Refresh"), ImVec2(90 * u, 0))) historyItems = listHistory(doc.projectPath, appDataDir());
    ImGui::End();
}

} // namespace osteon
