// The crash report issue: home folder removed, short enough for a link, every character encoded.
#include "../Test.h"
#include "CrashReport.h"

using namespace osteon;

TEST(crash_report_issue_hides_the_home_folder_and_fits_in_a_link) {
    std::string log = "Osteon crash report\nexception: 0xc0000005 at Osteon.exe+0x2266fd\n"
                      "opened C:\\Users\\Someone\\Desktop\\hero.ost and c:/users/someone/art\n";
    for (int i = 0; i < 400; i++) log += "  +0x1d7d2c\n";
    const std::string body = crashIssueBody(log, "0.1.0", "Windows 11 (10.0.26100)", "C:\\Users\\Someone");
    CHECK(body.find("Someone") == std::string::npos);
    CHECK(body.find("%USERPROFILE%\\Desktop\\hero.ost") != std::string::npos);
    CHECK(body.find("%USERPROFILE%/art") != std::string::npos);
    CHECK(body.find("0.1.0") != std::string::npos && body.find("Windows 11") != std::string::npos);
    CHECK(body.find("(cut)") != std::string::npos);
    const std::string url = crashIssueUrl("https://github.com/x/y", body);
    CHECK(url.rfind("https://github.com/x/y/issues/new?labels=crash&title=Crash%20report&body=", 0) == 0);
    CHECK(url.size() < 16000);
    CHECK(url.find(' ') == std::string::npos && url.find('\n') == std::string::npos && url.find('#') == std::string::npos);
    CHECK(urlEncode("a b&c=d/é") == "a%20b%26c%3Dd%2F%C3%A9");
    CHECK(windowsVersionText().rfind("Windows ", 0) == 0);
}

#include "Update.h"
#include "Util.h"
#include <filesystem>

// One version everywhere: the update check, the About box and crash reports read kOsteonVersion; the exe's file
// properties and the release tag read app.rc.
TEST(version_in_update_h_matches_app_rc) {
    std::string rc;
    CHECK(readTextFile((std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "src" / "editor" / "app.rc").string(), rc));
    const std::string want = std::string("VALUE \"ProductVersion\", \"") + kOsteonVersion + "\"";
    CHECK(rc.find(want) != std::string::npos);
}
