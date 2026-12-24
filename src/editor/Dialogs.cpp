// Texture Packer and Unpacker, Settings, Hotkeys and About dialogs (the Export dialog is in ExportDialog.cpp).
#include "App.h"
#include "CrashReport.h"
#include "Update.h"
#include "Geometry.h"
#include "Icons.h"

namespace osteon {

static bool inputPath(const char* label, std::string& s) {
    char buf[1024];
    strncpy_s(buf, s.c_str(), _TRUNCATE);
    bool r = ImGui::InputText(label, buf, sizeof buf);
    if (r) s = buf;
    return r;
}

// A path with its "..." button right beside it, then the name. True when the button was pressed.
static bool pathRow(const char* label, std::string& s) {
    const float bw = 32 * gUiScale, inner = ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::PushID(label);
    ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - bw - inner);
    inputPath("##path", s);
    ImGui::SameLine(0, inner);
    const bool pick = ImGui::Button("...", ImVec2(bw, 0));
    ImGui::SameLine(0, inner);
    ImGui::TextUnformatted(label);
    ImGui::PopID();
    return pick;
}

void Editor::packerDialog() {
    ImGui::SetNextWindowSize(ImVec2(520 * uiScale, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Texture Packer"), &showPacker, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    static std::string input, output, name = "skeleton";
    static int maxSize = 2048, padding = 2;
    static bool rotate = false, pow2 = true, trimNone = true;
    if (input.empty()) input = doc.imagesDir;
    if (output.empty() && !input.empty()) output = joinPath(parentDir(input), "export");
    ImGui::PushItemWidth(-140 * uiScale);
    if (pathRow(tr("Input folder"), input)) { std::string f = pickFolderDialog(hwnd, L"Images folder"); if (!f.empty()) input = f; }
    if (pathRow(tr("Output folder"), output)) { std::string f = pickFolderDialog(hwnd, L"Output folder"); if (!f.empty()) output = f; }
    char nb[128];
    strncpy_s(nb, name.c_str(), _TRUNCATE);
    if (ImGui::InputText("Atlas name", nb, sizeof nb)) name = nb;
    ImGui::DragInt("Max page size", &maxSize, 16, 64, 8192);
    ImGui::DragInt("Padding", &padding, 1, 0, 32);
    ImGui::Checkbox(tr("Allow rotation"), &rotate);
    ImGui::SameLine();
    ImGui::Checkbox(tr("Power of two"), &pow2);
    ImGui::PopItemWidth();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("Packs every image in the input folder into %s.atlas + PNG pages (libGDX/Spine atlas format).", name.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::Button(tr("Pack"), ImVec2(120 * uiScale, 0))) {
        std::vector<std::string> files = listFiles(input, {".png"});
        std::vector<std::string> names;
        std::vector<std::vector<uint8_t>> pixels;
        std::vector<std::pair<int, int>> sizes;
        for (auto& f : files) {
            int w, h;
            std::vector<uint8_t> px;
            if (!loadImageFile(joinPath(input, f), w, h, px)) continue;
            names.push_back(stripExtension(f));
            pixels.push_back(std::move(px));
            sizes.push_back({w, h});
        }
        if (names.empty()) setStatus("No PNG images in the input folder");
        else if (!makeDirs(output)) setStatus("Cannot create output folder");
        else {
            PackedAtlas packed = packImages(names, pixels, sizes, name, maxSize, padding, rotate, pow2);
            if (!packed.tooBig.empty()) setStatus("Some images are larger than the max page size");
            else {
                for (size_t p = 0; p < packed.pages.size(); p++)
                    savePngFile(joinPath(output, packed.pageFiles[p]), packed.pageSizes[p].first, packed.pageSizes[p].second, packed.pages[p].data());
                writeTextFile(joinPath(output, name + ".atlas"), packed.atlasText);
                setStatus("Packed " + std::to_string(names.size()) + " images into " + std::to_string(packed.pages.size()) + " page(s)");
                openInExplorer(output);
            }
        }
    }
    ImGui::End();
}

void Editor::unpackerDialog() {
    ImGui::SetNextWindowSize(ImVec2(520 * uiScale, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Texture Unpacker"), &showUnpacker, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    static std::string atlasPath, output;
    ImGui::PushItemWidth(-140 * uiScale);
    if (pathRow(tr("Atlas file"), atlasPath)) {
        std::string f = openFileDialog(hwnd, L"Atlas (*.atlas)\0*.atlas\0All files\0*.*\0", L"Open atlas");
        if (!f.empty()) { atlasPath = f; output = joinPath(parentDir(f), stripExtension(fileName(f)) + "_images"); }
    }
    if (pathRow(tr("Output folder"), output)) { std::string f = pickFolderDialog(hwnd, L"Output folder"); if (!f.empty()) output = f; }
    ImGui::PopItemWidth();
    ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled(tr("Cuts every region of a .atlas (libGDX / Spine) back out of its page PNGs into one PNG per region, named after the region."));
    ImGui::PopTextWrapPos();
    if (ImGui::Button(tr("Unpack"), ImVec2(120 * uiScale, 0))) {
        std::string text;
        std::vector<AtlasPage> pages;
        std::vector<AtlasRegion> regions;
        if (atlasPath.empty() || !readTextFile(atlasPath, text) || !parseAtlas(text, pages, regions)) setStatus("Cannot read an atlas from that file");
        else if (output.empty() || !makeDirs(output)) setStatus("Choose a valid output folder");
        else {
            std::vector<std::vector<uint8_t>> pageData(pages.size());
            std::vector<std::pair<int, int>> pageSize(pages.size());
            int written = 0, failed = 0;
            for (auto& r : regions) {
                if (r.page < 0 || r.page >= (int)pages.size()) { failed++; continue; }
                auto& pd = pageData[r.page];
                if (pd.empty()) {
                    int w = 0, h = 0;
                    if (!loadImageFile(joinPath(parentDir(atlasPath), pages[r.page].file), w, h, pd)) pd.clear();
                    pageSize[r.page] = {w, h};
                }
                int w = 0, h = 0;
                std::vector<uint8_t> px = pd.empty() ? std::vector<uint8_t>() : extractAtlasRegion(pd.data(), pageSize[r.page].first, pageSize[r.page].second, r, w, h);
                if (px.empty()) { failed++; continue; }
                std::string name = r.name;
                if (r.index >= 0) name += "_" + std::to_string(r.index);
                std::string file = joinPath(output, name + ".png");
                makeDirs(parentDir(file)); // names such as "arm/upper" become sub-folders
                if (savePngFile(file, w, h, px.data())) written++; else failed++;
            }
            setStatus("Unpacked " + std::to_string(written) + " image(s)" + (failed ? ", " + std::to_string(failed) + " failed" : "") + " to " + output);
            if (written) openInExplorer(output);
        }
    }
    ImGui::End();
}

void Editor::hotkeysDialog() {
    ImGui::SetNextWindowSize(ImVec2(520 * uiScale, 520 * uiScale), ImGuiCond_FirstUseEver);
    if (!beginDialog(trWindow("Hotkeys"), &showHotkeys, ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    static const char* rows[][2] = {
        {"Undo / Redo", "Ctrl+Z / Ctrl+Shift+Z, Ctrl+Y"}, {"Setup / Animate mode", "Ctrl+Tab"}, {"Rulers", "Ctrl+Shift+R"},
        {"Zoom to fit / 100%", "Ctrl+Shift+F / Ctrl+F"}, {"Zoom To Selection", "Alt+F"}, {"Pan / Zoom", "Right or middle drag, Space+drag / wheel"},
        {"Rotate / Translate / Scale / Shear", "C / V / X / Z"}, {"Pose / Create / Weights", "B / N / G"},
        {"Nudge (10px / 1px)", "Arrows / Shift+Arrows"}, {"Show / hide bones, images", "Ctrl+B / Ctrl+I"},
        {"Deselect", "Space, Esc"}, {"Rename / Duplicate / Delete", "F2 / Ctrl+D / Del"}, {"Visibility / Show all", "H / Ctrl+H"},
        {"Draw order up / down", "+ / -"}, {"Set parent", "P then click bone"}, {"Next / previous skin", ". / ,"},
        {"Next / previous image in its folder", "Page Down / Page Up"}, {"Move a bone with any tool", "Alt+drag"},
        {"Play / play backward", "D / A"}, {"First / last key", "Q / E"}, {"Next / previous key", "W / S"},
        {"Next / previous frame (x10)", "R / F (Shift)"}, {"Loop start / end", "[ / ]"}, {"Key edited / key active", "K / L"},
        {"Next / previous animation", "Y / T"}, {"Ghosting", "I"}, {"Views", "Alt+T/D/G/A/S/E/W/R/M/O/B"},
        {"New / Open / Save / Save As", "Ctrl+Shift+N / Ctrl+O / Ctrl+S / Ctrl+Shift+S"}, {"Export / Texture packer / Settings", "Ctrl+E / Ctrl+P / F12"},
    };
    if (ImGui::BeginTable("##hk", 2, ImGuiTableFlags_RowBg | ImGuiTableFlags_Borders)) {
        for (auto& r : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(tr(r[0]));
            ImGui::TableNextColumn(); ImGui::TextUnformatted(r[1]);
        }
        ImGui::EndTable();
    }
    // Remapping: pick a shortcut key above (as it is listed), then the key that should trigger it instead.
    ImGui::Separator();
    ImGui::TextUnformatted(tr("Remap a key"));
    static int capture = 0; // 1 = waiting for the key to replace, 2 = waiting for the new key
    static ImGuiKey fromKey = ImGuiKey_None, toKey = ImGuiKey_None;
    auto keyName = [](ImGuiKey k) { return k == ImGuiKey_None ? std::string("(none)") : std::string(ImGui::GetKeyName(k)); };
    if (capture) {
        for (int k = ImGuiKey_NamedKey_BEGIN; k < ImGuiKey_NamedKey_END; k++) {
            if (k >= ImGuiKey_LeftCtrl && k <= ImGuiKey_RightSuper) continue; // modifiers are not remappable
            if (k >= ImGuiKey_MouseLeft && k <= ImGuiKey_MouseWheelY) continue;
            if (ImGui::IsKeyPressed((ImGuiKey)k, false)) {
                if (k == ImGuiKey_Escape) { capture = 0; break; }
                if (capture == 1) { fromKey = (ImGuiKey)k; capture = 2; }
                else { toKey = (ImGuiKey)k; capture = 0; }
                break;
            }
        }
    }
    if (ImGui::Button((capture == 1 ? "Press the shortcut key..." : ("Shortcut key: " + keyName(fromKey)).c_str()))) { capture = 1; }
    ImGui::SameLine();
    if (ImGui::Button((capture == 2 ? "Press the new key..." : ("New key: " + keyName(toKey)).c_str()))) { capture = 2; }
    ImGui::SameLine();
    ImGui::BeginDisabled(fromKey == ImGuiKey_None || toKey == ImGuiKey_None || fromKey == toKey);
    if (ImGui::Button(tr("Apply"))) { keyRemap[fromKey] = toKey; saveKeyRemap(); fromKey = toKey = ImGuiKey_None; }
    ImGui::EndDisabled();
    ImGui::TextDisabled(tr("Esc cancels a capture. The original key keeps its own shortcut unless you remap it too, so swap two keys by remapping both."));
    ImGuiKey removeKey = ImGuiKey_None;
    for (auto& [from, to] : keyRemap) {
        ImGui::BulletText("%s acts as %s", ImGui::GetKeyName(to), ImGui::GetKeyName(from));
        ImGui::SameLine();
        if (ImGui::SmallButton(("Reset##" + std::to_string((int)from)).c_str())) removeKey = from;
    }
    if (removeKey != ImGuiKey_None) { keyRemap.erase(removeKey); saveKeyRemap(); }
    ImGui::End();
}

void Editor::aboutDialog() {
    if (!beginDialog(trWindow("About Osteon"), &showAbout, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking)) { ImGui::End(); return; }
    ImGui::Text("Osteon %s", kOsteonVersion);
    ImGui::TextUnformatted(tr("Native 2D skeletal animation editor (C++20, Direct3D 11, Dear ImGui)."));
    ImGui::TextUnformatted(tr("Reads and writes Spine-format JSON (reads 3.8 / 4.x, writes 4.2)."));
    ImGui::Separator();
    ImGui::TextUnformatted(tr("Made by Divyash"));
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("github.com/Divyash93"))) openUrl("https://github.com/Divyash93");
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr("Open the author's GitHub page"));
    ImGui::Separator();
    ImGui::TextDisabled(tr("Osteon 2D Community License (OCL) 1.0: free to use, share and modify; what you make with it is yours to sell, but Osteon itself may not be sold."));
    ImGui::TextDisabled(tr("Third-party: Dear ImGui (MIT), nlohmann/json (MIT)."));
    ImGui::TextDisabled(tr("Not affiliated with Esoteric Software. Spine is a trademark of Esoteric Software LLC."));
    ImGui::End();
}

void Editor::autoRigDialog() {
    ImGui::SetNextWindowSize(ImVec2(460 * uiScale, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Auto Rig"), &showAutoRig, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    std::vector<AutoRigPart> parts = doc.autoRigParts();
    if (parts.empty()) {
        ImGui::TextWrapped("%s", tr("Nothing to rig. Auto rig makes bones for images that sit on the root bone: import a PSD or images first."));
    } else {
        AutoRigPlan plan = planAutoRig(parts, autoRigOptions);
        ImGui::TextWrapped(tr("Makes bones for the %d images on the root bone. The skeleton is guessed from where the parts are and how they touch; layer names help (head, body, hair, eye...)."), (int)parts.size());
        ImGui::Spacing();
        ImGui::Checkbox(tr("IK on legs"), &autoRigOptions.legIk);
        ImGui::SameLine(0, 24 * uiScale);
        ImGui::Checkbox(tr("IK on arms"), &autoRigOptions.armIk);
        ImGui::Spacing();
        ImGui::TextDisabled(tr("Preview in the viewport: %d bones (orange), %d IK targets (blue). Torso: %s"), (int)plan.bones.size(), (int)plan.ik.size(),
                            plan.torso >= 0 ? parts[plan.torso].name.c_str() : "-");
    }
    ImGui::Spacing();
    ImGui::BeginDisabled(parts.empty());
    if (ImGui::Button(tr("Rig"), ImVec2(120 * uiScale, 0))) {
        if (doc.mode != Mode::Setup) doc.setMode(Mode::Setup);
        std::string err;
        int n = doc.autoRig(autoRigOptions, err);
        if (n < 0) setStatus(tr("Auto rig: ") + err);
        else {
            previewState = AnimationState(&doc.data);
            setStatus(std::to_string(n) + tr(" bones made. Ctrl+Z undoes the whole rig."));
            showAutoRig = false;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(parts.empty() ? tr("Close") : tr("Not now"), ImVec2(120 * uiScale, 0))) showAutoRig = false;
    ImGui::End();
}

void Editor::motionLibraryDialog() {
    ImGui::SetNextWindowSize(ImVec2(520 * uiScale, 0), ImGuiCond_Always);
    if (!beginDialog(trWindow("Motion Library"), &showMotionLibrary, ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) { ImGui::End(); return; }
    const RigRoles roles = detectRigRoles(doc.data);
    ImGui::TextWrapped("%s", tr("Ready-made motions, made for this rig: each one becomes a new animation you can edit like any other."));
    ImGui::Spacing();
    if (!roles.valid()) {
        ImGui::TextWrapped("%s", tr("No body found yet. Rig the character first (Edit > Auto Rig...)."));
    } else {
        ImGui::TextDisabled("%s", describeRigRoles(doc.data, roles).c_str());
    }
    ImGui::Separator();
    auto picked = [&](const char* id) { return std::find(motionPicked.begin(), motionPicked.end(), id) != motionPicked.end(); };
    if (ImGui::BeginTable("##motions", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("m", ImGuiTableColumnFlags_WidthFixed, 110 * uiScale);
        ImGui::TableSetupColumn("d", ImGuiTableColumnFlags_WidthStretch);
        for (const MotionInfo& m : motionLibrary()) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool on = picked(m.id);
            if (ImGui::Checkbox(tr(m.name), &on)) {
                if (on) motionPicked.push_back(m.id);
                else motionPicked.erase(std::remove(motionPicked.begin(), motionPicked.end(), m.id), motionPicked.end());
            }
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", tr(m.description));
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    ImGui::SetNextItemWidth(200 * uiScale);
    sliderFloat(tr("Speed"), &motionOptions.speed, 0.25f, 3);
    ImGui::SetNextItemWidth(200 * uiScale);
    sliderFloat(tr("Strength"), &motionOptions.strength, 0.25f, 2);
    static const char* facings[] = {"Auto", "Right", "Left", "Front"};
    int f = (int)motionOptions.facing;
    ImGui::SetNextItemWidth(200 * uiScale);
    if (ImGui::Combo(tr("Facing"), &f, facings, 4)) motionOptions.facing = (Facing)f;
    ImGui::Checkbox(tr("Capes, hair and tails follow through"), &motionOptions.followThrough);
    ImGui::Spacing();
    ImGui::BeginDisabled(!roles.valid() || motionPicked.empty());
    if (ImGui::Button(tr("Add"), ImVec2(120 * uiScale, 0))) {
        std::vector<std::string> ids; // in library order
        for (const MotionInfo& m : motionLibrary())
            if (picked(m.id)) ids.push_back(m.id);
        std::string err;
        int n = doc.addMotions(ids, motionOptions, err);
        if (n < 0) setStatus(tr("Motion library: ") + err);
        else {
            previewState = AnimationState(&doc.data);
            doc.setMode(Mode::Animate);
            doc.selection = {{SelType::Animation, doc.animation, ""}};
            doc.setTime(0);
            doc.playing = true;
            setStatus(std::to_string(n) + tr(" animations added. Ctrl+Z removes them."));
            showMotionLibrary = false;
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Close"), ImVec2(120 * uiScale, 0))) showMotionLibrary = false;
    ImGui::End();
}

// ---- crash report ----

void Editor::checkCrashReport() {
    std::string log;
    if (readTextFile(joinPath(appDataDir(), "crash.log"), log) && !log.empty()) {
        crashReport.pending = true;
        crashReport.log = log;
    }
}

// The crash files are kept as crash.prev.* once the question was answered, so they do not come up again but can still
// be attached to a report later.
static void retireCrashFiles() {
    const std::string dir = appDataDir();
    for (const char* ext : {"log", "dmp"})
        MoveFileExW(widen(joinPath(dir, std::string("crash.") + ext)).c_str(), widen(joinPath(dir, std::string("crash.prev.") + ext)).c_str(),
                    MOVEFILE_REPLACE_EXISTING);
}

void Editor::crashReportDialog() {
    if (!crashReport.pending || recovery.pending || splash.active()) return; // after the restore question
    const std::string title = std::string(tr("Osteon closed unexpectedly")) + "###crashreport";
    ImGui::OpenPopup(title.c_str());
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(470 * uiScale, 0), ImGuiCond_Always);
    if (ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("%s", tr("Sorry, Osteon crashed last time. A short report helps get it fixed: it opens a GitHub issue in your browser, filled in with the Osteon and Windows versions and where the crash happened. Nothing is sent until you submit it there."));
        ImGui::Spacing();
        bool close = false;
        if (ImGui::Button(tr("Report it"), ImVec2(140 * uiScale, 0))) {
            char home[MAX_PATH] = {};
            GetEnvironmentVariableA("USERPROFILE", home, MAX_PATH);
            openUrl(crashIssueUrl(kRepoUrl, crashIssueBody(crashReport.log, kOsteonVersion, windowsVersionText(), home)));
            openInExplorer(appDataDir()); // crash.dmp, to attach
            close = true;
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Show crash files"), ImVec2(140 * uiScale, 0))) openInExplorer(appDataDir());
        ImGui::SameLine();
        if (ImGui::Button(tr("Not now"), ImVec2(120 * uiScale, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) close = true;
        if (close) {
            crashReport.pending = false;
            retireCrashFiles();
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

} // namespace osteon
