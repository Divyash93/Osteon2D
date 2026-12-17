#include "Update.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>
#include "json.hpp"
#include <algorithm>
#include <cctype>
#include <vector>

namespace osteon {

static std::vector<long> versionNumbers(const std::string& v) {
    std::vector<long> out;
    size_t i = 0;
    while (i < v.size() && !isdigit((unsigned char)v[i])) i++; // skip a leading "v"
    while (i < v.size()) {
        if (!isdigit((unsigned char)v[i])) break;               // "-beta" and the like end the numbers
        long n = 0;
        while (i < v.size() && isdigit((unsigned char)v[i])) n = n * 10 + (v[i++] - '0');
        out.push_back(n);
        if (i < v.size() && v[i] == '.') i++; else break;
    }
    return out;
}

int compareVersions(const std::string& a, const std::string& b) {
    std::vector<long> x = versionNumbers(a), y = versionNumbers(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); i++) {
        long p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

std::string latestTagFromJson(const std::string& json) {
    nlohmann::json j = nlohmann::json::parse(json, nullptr, false);
    if (!j.is_object()) return {};
    auto it = j.find("tag_name");
    if (it == j.end() || !it->is_string()) return {};
    std::string tag = it->get<std::string>();
    if (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) tag.erase(0, 1);
    return tag;
}

// One HTTPS GET with short timeouts. Returns false on any network or HTTP error.
static bool httpsGet(const wchar_t* host, const wchar_t* path, std::string& body) {
    bool ok = false;
    HINTERNET s = WinHttpOpen(L"Osteon-update-check", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return false;
    WinHttpSetTimeouts(s, 5000, 5000, 5000, 5000);
    static const wchar_t kAcceptHeader[] = L"Accept: application/vnd.github+json\r\n";
    HINTERNET c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr;
    if (r && WinHttpSendRequest(r, kAcceptHeader, (DWORD)wcslen(kAcceptHeader), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
        DWORD status = 0, len = sizeof status;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            ok = true;
            for (;;) {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(r, &avail)) { ok = false; break; }
                if (avail == 0 || body.size() > (1u << 20)) break; // the answer is a few KB; stop at 1 MB
                std::string chunk(avail, '\0');
                DWORD got = 0;
                if (!WinHttpReadData(r, chunk.data(), avail, &got)) { ok = false; break; }
                body.append(chunk.data(), got);
            }
        }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}

UpdateChecker::~UpdateChecker() {
    if (thread_.joinable()) thread_.join(); // at most the 5 s timeouts
}

void UpdateChecker::start() {
    if (state() == Running) return;
    if (thread_.joinable()) thread_.join();
    state_.store(Running, std::memory_order_release);
    thread_ = std::thread([this] {
        std::string body;
        std::string tag;
        if (httpsGet(L"api.github.com", L"/repos/Divyash93/Osteon2D/releases/latest", body)) tag = latestTagFromJson(body);
        latest_ = tag;
        state_.store(tag.empty() ? Failed : Done, std::memory_order_release);
    });
}

bool UpdateChecker::newerAvailable() const {
    return state() == Done && compareVersions(latest_, kOsteonVersion) > 0;
}

} // namespace osteon
