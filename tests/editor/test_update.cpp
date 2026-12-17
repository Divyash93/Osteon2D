// The update check: comparing versions and reading GitHub's "latest release" answer (no network here).
#include "../Test.h"
#include "Update.h"

using namespace osteon;

TEST(versions_compare_by_their_numbers) {
    CHECK(compareVersions("0.1.0", "0.1.0") == 0);
    CHECK(compareVersions("v0.2.0", "0.1.0") > 0);      // the "v" of a git tag is ignored
    CHECK(compareVersions("0.1.0", "0.1.1") < 0);
    CHECK(compareVersions("0.10.0", "0.9.0") > 0);      // numbers, not text: 10 > 9
    CHECK(compareVersions("1.0", "1.0.0") == 0);        // missing parts count as 0
    CHECK(compareVersions("1.0.0-beta", "1.0.0") == 0); // a suffix does not make it newer
    CHECK(compareVersions("", "0.1.0") < 0);
}

TEST(latest_tag_is_read_from_the_release_json) {
    CHECK(latestTagFromJson(R"({"tag_name":"v0.2.0","name":"Osteon2D 0.2.0"})") == "0.2.0");
    CHECK(latestTagFromJson(R"({"tag_name":"1.0.0"})") == "1.0.0");
    CHECK(latestTagFromJson(R"({"message":"Not Found"})").empty()); // no release yet
    CHECK(latestTagFromJson("<html>rate limited</html>").empty());  // not JSON at all
    CHECK(latestTagFromJson(R"({"tag_name":5})").empty());
}

TEST(this_build_is_not_newer_than_itself) {
    UpdateChecker u;                // never started: nothing to offer
    CHECK(!u.newerAvailable());
    CHECK(u.state() == UpdateChecker::Idle);
    CHECK(compareVersions(kOsteonVersion, kOsteonVersion) == 0);
}
