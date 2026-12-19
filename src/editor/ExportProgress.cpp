// The window over an export: a bar that fills while the files are written, then "All files exported".
#include "App.h"
#include "Icons.h"
#include <algorithm>
#include <cstdio>

namespace osteon {

void Editor::runExport(std::function<void(ExportJob&)> work) {
    if (!exportJob.start(std::move(work))) return;
    doc.playing = false; // the export reads the same project and the same reference videos
    exportWindow = true;
    exportShown = 0;
}

void Editor::exportProgressWindow(float dt) {
    if (!exportWindow) return;
    const float u = uiScale;
    // At least a third of a second from empty to full, so that a quick export is seen to happen too.
    exportShown = std::min(exportJob.progress(), exportShown + dt * 3);
    const bool done = !exportJob.running() && exportShown >= 1;
    const ExportResult& r = exportJob.result;

    const char* id = trWindow("Exporting");
    if (!ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(460 * u, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20 * u, 16 * u));
    const bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    if (!open) return;

    const ImVec4 green = gLightUi ? ImVec4(0.10f, 0.50f, 0.22f, 1) : ImVec4(0.45f, 0.85f, 0.50f, 1);
    const ImVec4 red = gLightUi ? ImVec4(0.75f, 0.15f, 0.10f, 1) : ImVec4(1.0f, 0.55f, 0.45f, 1);
    if (!done) ImGui::TextUnformatted(tr("Exporting..."));
    else if (r.ok()) ImGui::TextColored(green, "%s", tr("All files exported"));
    else ImGui::TextColored(red, "%s", r.files ? tr("Some files could not be exported") : tr("Export failed"));
    ImGui::Dummy(ImVec2(0, 4 * u));

    char percent[16];
    std::snprintf(percent, sizeof percent, "%d%%", (int)(exportShown * 100));
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, done && !r.ok() ? ImVec4(0.62f, 0.20f, 0.17f, 1) : ImGui::GetStyleColorVec4(ImGuiCol_SliderGrab));
    ImGui::ProgressBar(exportShown, ImVec2(-1, 20 * u), "");
    ImGui::PopStyleColor();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), t = ImGui::CalcTextSize(percent);
    const bool onFill = exportShown > 0.55f; // white on the blue part, also in the light theme
    ImGui::GetWindowDrawList()->AddText(ImVec2((a.x + b.x - t.x) / 2, (a.y + b.y - t.y) / 2), onFill ? IM_COL32_WHITE : ImGui::GetColorU32(ImGuiCol_Text), percent);
    ImGui::Dummy(ImVec2(0, 4 * u));

    ImGui::PushTextWrapPos(0);
    if (!done) {
        ImGui::TextDisabled("%s", exportJob.now.empty() ? " " : exportJob.now.c_str());
    } else {
        if (r.files) ImGui::TextDisabled("%s %d", tr("Files:"), r.files);
        if (!r.folder.empty() && r.files) ImGui::TextDisabled("%s", r.folder.c_str());
        if (!r.note.empty()) ImGui::TextWrapped("%s", r.note.c_str());
    }
    ImGui::PopTextWrapPos();
    if (done) {
        ImGui::Dummy(ImVec2(0, 6 * u));
        if (r.files && !r.folder.empty()) {
            if (ImGui::Button(tr("Open folder"), ImVec2(140 * u, 0))) openInExplorer(r.folder);
            ImGui::SameLine();
        }
        if (ImGui::Button(tr("OK"), ImVec2(100 * u, 0)) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            exportWindow = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

} // namespace osteon
