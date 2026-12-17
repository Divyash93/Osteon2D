// The app version, and the background check for a newer release on GitHub.
#pragma once
#include <atomic>
#include <string>
#include <thread>

namespace osteon {

/** The version of this build. The About box, the splash and the update check all read it from here. */
inline constexpr const char* kOsteonVersion = "0.2.3";
/** The page with the newest installer. */
inline constexpr const char* kRepoUrl = "https://github.com/Divyash93/Osteon2D";
inline constexpr const char* kReleasesPage = "https://github.com/Divyash93/Osteon2D/releases/latest";

/** Compares two versions like "0.1.0", "v0.2" or "1.0.0-beta" by their numbers. Returns <0, 0 or >0. */
int compareVersions(const std::string& a, const std::string& b);
/** The "tag_name" of a GitHub "latest release" answer, or "" if there is none. */
std::string latestTagFromJson(const std::string& json);

/** Asks GitHub for the latest release on a background thread, so the editor never waits for the network. */
class UpdateChecker {
public:
    enum State { Idle, Running, Done, Failed };
    ~UpdateChecker();
    /** Starts a check unless one is running. */
    void start();
    State state() const { return state_.load(std::memory_order_acquire); }
    /** The newest released version (without the "v"); valid once state() is Done. */
    const std::string& latest() const { return latest_; }
    /** True once the check finished and found a version newer than this build. */
    bool newerAvailable() const;

private:
    std::thread thread_;
    std::atomic<State> state_{Idle};
    std::string latest_;
};

} // namespace osteon
