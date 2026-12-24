#include "Util.h"
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace osteon {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

bool readTextFile(const std::string& path, std::string& out) {
    std::ifstream f(fs::path(widen(path)), std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    if (out.size() >= 3 && (uint8_t)out[0] == 0xEF && (uint8_t)out[1] == 0xBB && (uint8_t)out[2] == 0xBF) out = out.substr(3);
    return true;
}

bool writeTextFile(const std::string& path, const std::string& text) {
    // Write to a temp file then replace, so a failed save never corrupts the project.
    fs::path target(widen(path));
    fs::path tmp = target;
    tmp += L".tmp";
    {
        std::ofstream f(tmp, std::ios::binary);
        if (!f) return false;
        f << text;
        if (!f) return false;
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) { fs::remove(tmp, ec); return false; }
    return true;
}

bool fileExists(const std::string& p) { std::error_code ec; return fs::is_regular_file(fs::path(widen(p)), ec); }
bool dirExists(const std::string& p) { std::error_code ec; return fs::is_directory(fs::path(widen(p)), ec); }
bool makeDirs(const std::string& p) { std::error_code ec; fs::create_directories(fs::path(widen(p)), ec); return dirExists(p); }

std::vector<std::string> listFiles(const std::string& dir, const std::vector<std::string>& exts, size_t maxEntries, size_t maxFolders, bool* partial) {
    std::vector<std::string> out;
    if (partial) *partial = false;
    // One folder level after the other, so when the limit is reached the files nearest to `dir` are the ones found.
    // Folders that cannot be read are passed over; hidden ones (.git) and links to other places are not entered.
    std::vector<std::wstring> level{L""}, next;
    const std::wstring base = widen(normalizePath(dir)) + L"/";
    size_t seen = 0, folders = 0;
    while (!level.empty()) {
        for (const std::wstring& rel : level) {
            if (++folders > maxFolders) {
                if (partial) *partial = true;
                std::sort(out.begin(), out.end());
                return out;
            }
            WIN32_FIND_DATAW f;
            HANDLE h = FindFirstFileExW((base + rel + L"*").c_str(), FindExInfoBasic, &f, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                const std::wstring name = f.cFileName;
                if (name == L"." || name == L"..") continue;
                if (++seen > maxEntries) {
                    FindClose(h);
                    if (partial) *partial = true;
                    std::sort(out.begin(), out.end());
                    return out;
                }
                if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    const bool link = (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                                      (f.dwReserved0 == IO_REPARSE_TAG_SYMLINK || f.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT); // OneDrive folders are fine
                    if (!link && !(f.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) next.push_back(rel + name + L"/");
                    continue;
                }
                const size_t dot = name.find_last_of(L'.');
                if (dot == std::wstring::npos) continue;
                std::string e = narrow(name.substr(dot));
                std::transform(e.begin(), e.end(), e.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                if (std::find(exts.begin(), exts.end(), e) != exts.end()) out.push_back(narrow(rel + name));
            } while (FindNextFileW(h, &f));
            FindClose(h);
        }
        level = std::move(next);
        next.clear();
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string normalizePath(std::string p) {
    std::replace(p.begin(), p.end(), '\\', '/');
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::string joinPath(const std::string& a, const std::string& b) {
    if (a.empty()) return normalizePath(b);
    if (b.size() > 1 && (b[1] == ':' || b[0] == '/')) return normalizePath(b); // absolute
    return normalizePath(normalizePath(a) + "/" + b);
}

std::string parentDir(const std::string& p) {
    std::string n = normalizePath(p);
    size_t i = n.find_last_of('/');
    return i == std::string::npos ? std::string() : n.substr(0, i);
}

std::string fileName(const std::string& p) {
    std::string n = normalizePath(p);
    size_t i = n.find_last_of('/');
    return i == std::string::npos ? n : n.substr(i + 1);
}

std::string stripExtension(const std::string& p) {
    size_t slash = p.find_last_of("/\\"), dot = p.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return p;
    return p.substr(0, dot);
}

std::string extension(const std::string& p) {
    std::string base = fileName(p);
    size_t dot = base.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string e = base.substr(dot);
    std::transform(e.begin(), e.end(), e.begin(), ::tolower);
    return e;
}

std::string appDataDir() {
    PWSTR p = nullptr;
    std::string out;
    if (const wchar_t* over = _wgetenv(L"OSTEON_DATA_DIR")) out = narrow(over); // testing: a build kept apart from the real settings
    else if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) out = joinPath(narrow(p), "Osteon");
    CoTaskMemFree(p);
    static std::string made; // asked for many times a second: made only once
    if (made != out && makeDirs(out)) made = out;
    return out;
}

std::string openFileDialog(HWND owner, const wchar_t* filter, const wchar_t* title) {
    wchar_t buf[MAX_PATH * 4] = {};
    OPENFILENAMEW ofn = {sizeof ofn};
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) ? normalizePath(narrow(buf)) : std::string();
}

std::vector<std::string> openFilesDialog(HWND owner, const wchar_t* filter, const wchar_t* title) {
    std::vector<wchar_t> buf(65536, 0);
    OPENFILENAMEW ofn = {sizeof ofn};
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_ALLOWMULTISELECT | OFN_EXPLORER;
    std::vector<std::string> out;
    if (!GetOpenFileNameW(&ofn)) return out;
    // One file: the full path. Several: the folder, then each file name, separated by NULs.
    std::wstring first = buf.data();
    const wchar_t* next = buf.data() + first.size() + 1;
    if (*next == 0) { out.push_back(normalizePath(narrow(first))); return out; }
    while (*next) {
        std::wstring name = next;
        out.push_back(normalizePath(narrow(first + L"\\" + name)));
        next += name.size() + 1;
    }
    return out;
}

std::string saveFileDialog(HWND owner, const wchar_t* filter, const wchar_t* defExt, const std::string& suggested, const wchar_t* title) {
    wchar_t buf[MAX_PATH * 4] = {};
    std::wstring s = widen(suggested);
    std::replace(s.begin(), s.end(), L'/', L'\\');
    wcsncpy_s(buf, s.c_str(), _TRUNCATE);
    OPENFILENAMEW ofn = {sizeof ofn};
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 4;
    ofn.lpstrDefExt = defExt;
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetSaveFileNameW(&ofn) ? normalizePath(narrow(buf)) : std::string();
}

std::string openFileDialogIn(HWND owner, const std::string& folder, const wchar_t* title) {
    IFileOpenDialog* dlg = nullptr;
    std::string out;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) return out;
    const COMDLG_FILTERSPEC types[] = {{L"Osteon / Spine JSON", L"*.ost;*.osteon;*.json"}, {L"All files", L"*.*"}};
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_NOCHANGEDIR);
    dlg->SetFileTypes(2, types);
    dlg->SetTitle(title);
    std::wstring dir = widen(folder);
    std::replace(dir.begin(), dir.end(), L'/', L'\\');
    if (dir.size() == 2 && dir[1] == L':') dir += L'\\'; // a whole drive
    IShellItem* start = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_PPV_ARGS(&start)))) { dlg->SetFolder(start); start->Release(); }
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) out = normalizePath(narrow(p));
            CoTaskMemFree(p);
            item->Release();
        }
    }
    dlg->Release();
    return out;
}
std::string pickFolderDialog(HWND owner, const wchar_t* title) {
    IFileOpenDialog* dlg = nullptr;
    std::string out;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dlg)))) {
        DWORD opts = 0;
        dlg->GetOptions(&opts);
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dlg->SetTitle(title);
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item))) {
                PWSTR p = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &p))) out = normalizePath(narrow(p));
                CoTaskMemFree(p);
                item->Release();
            }
        }
        dlg->Release();
    }
    return out;
}

void openUrl(const std::string& url) { ShellExecuteW(nullptr, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void openInExplorer(const std::string& path) {
    std::wstring w = widen(path);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

std::string projectKey(const std::string& projectPath) {
    std::string p = normalizePath(projectPath);
    uint64_t h = 1469598103934665603ull; // FNV-1a over the lower-cased path
    for (unsigned char c : p) { h ^= (uint64_t)(c >= 'A' && c <= 'Z' ? c + 32 : c); h *= 1099511628211ull; }
    char name[24];
    snprintf(name, sizeof name, "%016llx", (unsigned long long)h);
    return name;
}

std::string projectThumbPath(const std::string& projectPath, const std::string& dataDir) {
    return joinPath(joinPath(dataDir, "thumbs"), projectKey(projectPath) + ".png");
}

} // namespace osteon
