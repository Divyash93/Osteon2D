// File > Share Link: makes a link that plays the animation in any browser, with nothing uploaded.
#include "App.h"
#include "Icons.h"
#include "Util.h"
#include <algorithm>
#include <cstdio>
#include <windows.h>

namespace osteon {

namespace {

std::string sizeText(size_t n) {
    char b[32];
    if (n < 1024 * 1024) std::snprintf(b, sizeof b, "%.0f KB", n / 1024.0);
    else std::snprintf(b, sizeof b, "%.1f MB", n / (1024.0 * 1024.0));
    return b;
}

/** Windows cannot hand a browser an address this long, so a small local page forwards to it. */
bool openLongUrl(const std::string& url) {
    char tmp[MAX_PATH];
    if (!GetTempPathA(MAX_PATH, tmp)) return false;
    const std::string file = std::string(tmp) + "osteon-share.html";
    std::string page = "<!DOCTYPE html><meta charset=\"utf-8\"><title>Osteon2D</title><script>location.replace(";
    page += "\"" + url + "\""; // the link only has URL-safe characters
    page += ");</script>";
    if (!writeTextFile(file, page)) return false;
    openUrl(file);
    return true;
}

} // namespace

void Editor::shareLinkDialog() {
    const float u = uiScale;
    ImGui::SetNextWindowSize(ImVec2(500 * u, 0), ImGuiCond_Always);
    if (!ImGui::Begin(trWindow("Share Link"), &showShareLink, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    ImGui::TextWrapped("%s", tr("A link that plays this animation in any browser. Everything is inside the link itself: nothing is uploaded, and anyone with the link can watch it."));
    ImGui::Spacing();
    bool changed = false;
    // Animation played first.
    std::string& anim = shareOpt.animation;
    if (doc.data.findAnimation(anim) < 0)
        anim = doc.animation >= 0 && doc.animation < (int)doc.data.animations.size() ? doc.data.animations[doc.animation].name
               : doc.data.animations.empty() ? std::string() : doc.data.animations[0].name;
    ImGui::SetNextItemWidth(220 * u);
    if (ImGui::BeginCombo(tr("Animation"), anim.empty() ? tr("(none)") : anim.c_str())) {
        for (const Animation& a : doc.data.animations)
            if (ImGui::Selectable(a.name.c_str(), a.name == anim)) { anim = a.name; changed = true; }
        ImGui::EndCombo();
    }
    changed |= ImGui::Checkbox(tr("Loop"), &shareOpt.loop);
    ImGui::SameLine(0, 16 * u);
    changed |= ImGui::Checkbox(tr("Controls"), &shareOpt.controls);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Animation and skin pickers and a play button under the character"));
    ImGui::SameLine(0, 16 * u);
    changed |= ImGui::Checkbox(tr("Transparent"), &shareOpt.transparent);
    if (!shareOpt.transparent) { ImGui::SameLine(); changed |= ImGui::ColorEdit3("##sharebg", shareOpt.background, ImGuiColorEditFlags_NoInputs); }
    int scalePct = (int)std::lround(shareOpt.imageScale * 100);
    ImGui::SetNextItemWidth(220 * u);
    if (ImGui::SliderInt(tr("Image size"), &scalePct, 10, 100, "%d%%")) { shareOpt.imageScale = scalePct / 100.0f; changed = true; }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Smaller images make a much shorter link"));
    ImGui::SetNextItemWidth(220 * u);
    changed |= ImGui::SliderInt(tr("Image quality"), &shareOpt.jpegQuality, 30, 100, "%d");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tr("Colour is stored as JPEG; transparency is kept exactly"));
    if (changed) shareLink.clear();
    ImGui::Separator();

    if (shareLink.empty()) {
        if (iconButton("##sharemake", Icon::Globe, tr("Make Link"), false, ImVec2(130 * u, 26 * u))) {
            shareOpt.title = doc.projectPath.empty() ? std::string("Osteon2D animation") : stripExtension(fileName(doc.projectPath));
            shareOpt.skin = doc.skin >= 0 && doc.skin < (int)doc.data.skins.size() ? doc.data.skins[doc.skin].name : std::string();
            std::string err;
            std::vector<std::string> warnings;
            if (!doc.buildShareLink(shareOpt, shareLink, err, &warnings)) { shareLink.clear(); setStatus(err); }
            else shareNote = warnings.empty() ? std::string() : std::to_string(warnings.size()) + " warning(s): " + warnings[0];
        }
    } else {
        const size_t n = shareLink.size();
        ImGui::Text(tr("Link length: %s"), sizeText(n).c_str());
        if (n > kShareLinkMaxBrowser) ImGui::TextColored(ImVec4(1, 0.45f, 0.4f, 1), "%s", tr("Too long for browsers: lower the image size."));
        else if (n > kShareLinkLongForChat) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(ImVec4(1, 0.75f, 0.3f, 1), "%s", tr("A long link: it works in browsers and email, but some chat apps cut long links. Lower the image size for a shorter one."));
            ImGui::PopTextWrapPos();
        }
        if (!shareNote.empty()) ImGui::TextDisabled("%s", shareNote.c_str());
        ImGui::BeginDisabled(n > kShareLinkMaxBrowser);
        if (iconButton("##sharecopy", Icon::Copy, tr("Copy Link"), false, ImVec2(130 * u, 26 * u))) {
            ImGui::SetClipboardText(shareLink.c_str());
            setStatus(tr("Share link copied"));
        }
        ImGui::SameLine();
        if (iconButton("##shareopen", Icon::Globe, tr("Open in Browser"), false, ImVec2(150 * u, 26 * u)) && !openLongUrl(shareLink))
            setStatus("Cannot open the browser");
        ImGui::EndDisabled();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("For a website or a file to send, use Export > HTML instead."));
    ImGui::End();
}

} // namespace osteon
