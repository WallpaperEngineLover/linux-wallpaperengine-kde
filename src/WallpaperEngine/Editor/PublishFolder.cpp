#include "PublishFolder.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <vector>

#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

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
    std::string name = shortName (fileNameChars (projectName));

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

    return Data::Utils::writeFileAtomic (folder / "project.json", writeStyled (*project));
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

    return Data::Utils::writeFileAtomic (folder / "project.json", writeStyled (*project));
}

namespace {
    const std::vector<std::string> GENRES {
	"Abstract",   "Animal",     "Anime",     "Cartoon",     "CGI",      "Cyberpunk", "Fantasy",
	"Game",       "Girls",      "Guys",      "Landscape",   "Medieval", "Memes",     "MMD",
	"Music",      "Nature",     "Pixel art", "Relaxing",    "Retro",    "Sci-Fi",    "Sports",
	"Technology", "Television", "Vehicle",   "Unspecified",
    };
}

bool hasGenre (const json& project) {
    return std::ranges::any_of (listField (project, "tags"), [] (const json& tag) {
	return tag.is_string () && std::any_of (GENRES.begin (), GENRES.end (), [&tag] (const std::string& genre) {
		   return Data::Utils::lowerCase (genre) == Data::Utils::lowerCase (tag.get<std::string> ());
	       });
    });
}

std::string genreList () {
    std::string out;

    for (const auto& genre : GENRES) {
	out += (out.empty () ? "" : ", ") + genre;
    }

    return out;
}

std::string ratingFor (const std::string& sexualContent) {
    if (sexualContent == "mild") {
	return "Questionable";
    }

    return sexualContent == "full" || sexualContent == "adult" ? "Mature" : "Everyone";
}

std::optional<std::string> refusedRating (const json& project) {
    static const std::vector<std::pair<const char*, std::vector<std::string>>> KNOWN = {
	{ "contentrating", { "everyone", "questionable", "mature" } },
	{ "ratingviolence", { "none", "included" } },
	{ "ratingsex", { "none", "mild", "full", "adult" } },
    };
    std::map<std::string, std::string> set;

    for (const auto& [key, values] : KNOWN) {
	if (!project.contains (key) || project[key].is_null ()) {
	    continue;
	}

	if (!project[key].is_string ()) {
	    return key;
	}

	const std::string value = project[key].get<std::string> ();

	set[key] = Data::Utils::lowerCase (value);

	if (!value.empty () && std::ranges::find (values, set[key]) == values.end ()) {
	    return value;
	}
    }

    const std::string& age = set["contentrating"];
    const std::string& sex = set["ratingsex"];

    if ((sex == "mild" && age == "everyone")
	|| ((sex == "full" || sex == "adult") && !age.empty () && age != "mature")) {
	return project["contentrating"].get<std::string> ();
    }

    return std::nullopt;
}
}
