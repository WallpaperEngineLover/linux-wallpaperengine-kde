#include "WebCompat.h"

#include <fstream>
#include <nlohmann/json.hpp>

namespace WallpaperEngine::WebBrowser::CEF {
std::vector<CompatAction>
loadCompatActions (const std::filesystem::path& assetsDirectory, const std::filesystem::path& projectDirectory) {
    std::vector<CompatAction> actions;

    if (projectDirectory.parent_path ().filename () != "431960" || projectDirectory.filename ().empty ()) {
	return actions;
    }

    std::ifstream stream (assetsDirectory / "zcompat" / "web" / (projectDirectory.filename ().string () + ".json"));

    if (!stream) {
	return actions;
    }

    const auto document = nlohmann::json::parse (stream, nullptr, false);

    if (!document.is_object () || !document.contains ("actions") || !document["actions"].is_array ()) {
	return actions;
    }

    for (const auto& entry : document["actions"]) {
	if (!entry.is_object () || !entry.value ("file", nlohmann::json ()).is_string ()
	    || !entry.value ("replace", nlohmann::json ()).is_string ()
	    || !entry.value ("insert", nlohmann::json ()).is_string ()) {
	    continue;
	}

	actions.push_back (
	    { std::filesystem::path (entry["file"].get<std::string> ()).lexically_normal (),
	      entry["replace"].get<std::string> (), entry["insert"].get<std::string> () }
	);
    }

    return actions;
}

std::string applyCompatAction (std::string content, const CompatAction& action) {
    if (action.replace.empty ()) {
	return content;
    }

    size_t at = 0;

    while ((at = content.find (action.replace, at)) != std::string::npos) {
	content.replace (at, action.replace.size (), action.insert);
	at += action.insert.size ();
    }

    return content;
}

bool shouldRetryLoad (const int errorCode, const std::string& pageUrl, const std::string& failedUrl) {
    if (errorCode != -7 && errorCode != -105 && errorCode != -106) {
	return false;
    }

    if (failedUrl.compare (0, pageUrl.size (), pageUrl) != 0) {
	return false;
    }

    return failedUrl.size () == pageUrl.size ()
	|| (failedUrl.size () == pageUrl.size () + 1 && failedUrl.back () == '/');
}
}
