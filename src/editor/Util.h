// Windows helpers: UTF-8/UTF-16, files, paths, native dialogs.
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <vector>

namespace osteon {

std::wstring widen(const std::string& s);
std::string narrow(const std::wstring& s);

bool readTextFile(const std::string& path, std::string& out);
bool writeTextFile(const std::string& path, const std::string& text);
bool fileExists(const std::string& path);
bool dirExists(const std::string& path);
bool makeDirs(const std::string& path);
/** The files in `dir` and its subfolders with one of the extensions (lowercase, with dot), sorted, relative to it. Stops after looking at
 *  maxEntries files and folders, or into maxFolders folders (then *partial is true), so a folder like the desktop or a whole drive stays quick. */
std::vector<std::string> listFiles(const std::string& dir, const std::vector<std::string>& exts, size_t maxEntries = SIZE_MAX, size_t maxFolders = SIZE_MAX, bool* partial = nullptr);

std::string normalizePath(std::string p);          // '/' separators, no trailing '/'
std::string joinPath(const std::string& a, const std::string& b);
std::string parentDir(const std::string& p);
std::string fileName(const std::string& p);
std::string stripExtension(const std::string& p);
std::string extension(const std::string& p);       // lowercase, with dot
std::string appDataDir();                          // %APPDATA%/Osteon
/** The preview image of a project for the Home window: <dataDir>/thumbs/<hash of the path>.png. The path is normalised and
    compared case-insensitively (Windows paths), so the same project always maps to the same file. */
std::string projectThumbPath(const std::string& projectPath, const std::string& dataDir);
/** A short stable name for a project path (16 hex digits), the same for any spelling of the same Windows path. */
std::string projectKey(const std::string& projectPath);

// Native dialogs; return empty string on cancel. Filter like L"Osteon project\0*.osteon\0All\0*.*\0".
std::string openFileDialog(HWND owner, const wchar_t* filter, const wchar_t* title);
/** Asks for a project file, starting in this folder. */
std::string openFileDialogIn(HWND owner, const std::string& folder, const wchar_t* title);
// Like openFileDialog but lets the user pick several files; returns them all (empty when cancelled).
std::vector<std::string> openFilesDialog(HWND owner, const wchar_t* filter, const wchar_t* title);
std::string saveFileDialog(HWND owner, const wchar_t* filter, const wchar_t* defExt, const std::string& suggested, const wchar_t* title);
std::string pickFolderDialog(HWND owner, const wchar_t* title);
void openInExplorer(const std::string& path);
/** Opens a web address in the default browser. */
void openUrl(const std::string& url);

} // namespace osteon
