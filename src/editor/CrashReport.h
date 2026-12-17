// The crash report issue: the text and the GitHub "new issue" link Osteon offers after a crash.
#pragma once
#include <string>

namespace osteon {

/** Percent-encodes text for a URL query value (UTF-8 bytes, unreserved characters kept). */
std::string urlEncode(const std::string& text);

/** The issue body: what to describe, then the version, Windows version and crash.log. Anything that looks like the
 *  user's home folder is replaced by %USERPROFILE%, and the log is cut so the link stays under browser limits. */
std::string crashIssueBody(const std::string& crashLog, const std::string& appVersion, const std::string& windows,
                           const std::string& homeFolder);
/** https://github.com/<repo>/issues/new?title=...&body=... */
std::string crashIssueUrl(const std::string& repoUrl, const std::string& body);

/** "Windows 11 (10.0.26100)" from the running system. */
std::string windowsVersionText();

} // namespace osteon
