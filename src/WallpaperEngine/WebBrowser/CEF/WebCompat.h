#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace WallpaperEngine::WebBrowser::CEF {
/** webwallpaper64.exe 2.8.42 (sub_14000BD80) patches a few old workshop pages as it loads them: for a project folder
 * <...>/431960/<id> it reads assets/zcompat/web/<id>.json, {"actions": [{"file", "replace", "insert"}]}, and every
 * "replace" in "file" becomes "insert". WE rewrites the files on disk, the scheme handler does it on the way to the
 * page */
struct CompatAction {
    std::filesystem::path file;
    std::string replace;
    std::string insert;
};

[[nodiscard]] std::vector<CompatAction>
loadCompatActions (const std::filesystem::path& assetsDirectory, const std::filesystem::path& projectDirectory);

[[nodiscard]] std::string applyCompatAction (std::string content, const CompatAction& action);

/** webwallpaper64.exe's load error handler (sub_140012E00) retries the wallpaper's own address after 5 s when it
 * timed out (-7), could not resolve the name (-105) or has no connection (-106); the failed address is the page's or
 * the page's plus a trailing slash */
[[nodiscard]] bool shouldRetryLoad (int errorCode, const std::string& pageUrl, const std::string& failedUrl);
constexpr int PageLoadRetrySeconds = 5;
}
