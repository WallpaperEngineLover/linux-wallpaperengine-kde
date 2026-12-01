#include "PublishFolder.h"

#include <algorithm>
#include <fstream>

#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace WallpaperEngine::Editor::PublishFolder {
namespace {
    std::optional<json> readProject (const fs::path& folder) {
	const auto text = tryReadText (folder / "project.json");

	if (!text) {
	    return std::nullopt;
	}

	try {
	    json project = parseAssetJson (*text);

	    if (project.is_object ()) {
		return project;
	    }
	} catch (const std::exception&) { }

	return std::nullopt;
    }

    bool digitsOnly (const std::string& text) {
	return !text.empty () && std::all_of (text.begin (), text.end (), [] (char c) { return c >= '0' && c <= '9'; });
    }
}

fs::path pathFor (const fs::path& workspace, const std::string& projectName) {
    std::string name = fileNameChars (projectName);

    // a name that is nothing, or only dots, would leave the folder
    if (name.empty () || name.find_first_not_of ('.') == std::string::npos) {
	name = "wallpaper";
    }

    return workspace / ".publish" / name;
}

fs::path applyPathFor (const fs::path& library, const std::string& projectName) {
    return library / pathFor (fs::path (), projectName).filename ();
}

std::optional<ItemId> readItemId (const fs::path& folder) {
    const auto project = readProject (folder);

    if (!project || !project->contains ("workshopid")) {
	return std::nullopt;
    }

    // the library has it as a string, an editor may have written a number
    const json& value = (*project)["workshopid"];
    const std::string id = value.is_string () ? value.get<std::string> ()
	: value.is_number_unsigned ()         ? std::to_string (value.get<unsigned long long> ())
					      : "";

    if (!digitsOnly (id)) {
	return std::nullopt;
    }

    ItemId item { id, "steam://url/CommunityFilePage/" + id };

    item.url = stringField (*project, "workshopurl", item.url);

    return item;
}

bool carryItemId (const fs::path& folder, const ItemId& item) {
    auto project = readProject (folder);

    if (!project || !digitsOnly (item.id)) {
	return false;
    }

    (*project)["workshopid"] = item.id;
    (*project)["workshopurl"] = item.url;

    return writeText (folder / "project.json", writeStyled (*project));
}

void writeUpdateMarker (const fs::path& folder, const std::string& id) { writeText (folder / ".lwe-update-item", id); }

std::string readUpdateMarker (const fs::path& folder) {
    std::ifstream marker (folder / ".lwe-update-item");
    std::string id;

    marker >> id;

    return id;
}

bool dropItemId (const fs::path& folder) {
    auto project = readProject (folder);

    if (!project) {
	return false;
    }

    if (!project->contains ("workshopid") && !project->contains ("workshopurl")) {
	return true;
    }

    project->erase ("workshopid");
    project->erase ("workshopurl");

    return writeText (folder / "project.json", writeStyled (*project));
}
}
