#include "CrashReport.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace osteon {

std::string urlEncode(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out += (char)c;
        else {
            char b[4];
            snprintf(b, sizeof b, "%%%02X", c);
            out += b;
        }
    }
    return out;
}

static void replaceAllNoCase(std::string& s, const std::string& what, const std::string& with) {
    if (what.empty()) return;
    auto lower = [](std::string t) {
        for (char& c : t) c = (char)std::tolower((unsigned char)c);
        return t;
    };
    std::string ls = lower(s);
    const std::string lw = lower(what);
    for (size_t at = ls.find(lw); at != std::string::npos; at = ls.find(lw, at + with.size())) {
        s.replace(at, what.size(), with);
        ls.replace(at, what.size(), with);
    }
}

std::string crashIssueBody(const std::string& crashLog, const std::string& appVersion, const std::string& windows,
                           const std::string& homeFolder) {
    std::string log = crashLog;
    if (!homeFolder.empty()) {
        std::string back = homeFolder, fwd = homeFolder;
        std::replace(back.begin(), back.end(), '/', '\\');
        std::replace(fwd.begin(), fwd.end(), '\\', '/');
        replaceAllNoCase(log, back, "%USERPROFILE%");
        replaceAllNoCase(log, fwd, "%USERPROFILE%");
    }
    const size_t kMaxLog = 3500; // the whole link must stay well under ~8000 characters
    if (log.size() > kMaxLog) log = log.substr(0, kMaxLog) + "\n... (cut)";
    std::string body;
    body += "**What were you doing when Osteon crashed?**\n\n(Please describe the last few things you did.)\n\n";
    body += "**Osteon:** " + appVersion + "\n**Windows:** " + windows + "\n\n";
    body += "<details><summary>crash.log</summary>\n\n```\n" + log + "\n```\n</details>\n\n";
    body += "If you can, drag crash.dmp from the folder Osteon opened into this box: it shows exactly where the crash happened.\n";
    return body;
}

std::string crashIssueUrl(const std::string& repoUrl, const std::string& body) {
    return repoUrl + "/issues/new?labels=crash&title=" + urlEncode("Crash report") + "&body=" + urlEncode(body);
}

std::string windowsVersionText() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW v = {sizeof v};
    if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (auto fn = (RtlGetVersionFn)(void*)GetProcAddress(ntdll, "RtlGetVersion")) fn(&v);
    char b[96];
    snprintf(b, sizeof b, "Windows %s (%lu.%lu.%lu)", v.dwBuildNumber >= 22000 ? "11" : "10", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    return b;
}

} // namespace osteon
