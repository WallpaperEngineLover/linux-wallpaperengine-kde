#include "AssetPack.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>

#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"
#include "UnusedAssets.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

namespace WallpaperEngine::Editor::AssetPack {
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {
    int intOf (const json& value, const char* key, int fallback) {
	if (!value.is_object () || !value.contains (key)) {
	    return fallback;
	}

	const json& field = value[key];

	if (field.is_number_integer ()) {
	    return field.get<int> ();
	}

	if (field.is_string ()) {
	    try {
		return std::stoi (field.get<std::string> ());
	    } catch (const std::exception&) { }
	}

	return fallback;
    }

    std::string kindOf (const json& object) {
	for (const char* key : { "image", "particle", "text", "light", "sound", "model", "camera" }) {
	    if (object.contains (key)) {
		return key;
	    }
	}

	return "group";
    }

    std::optional<json> readJson (const fs::path& file) {
	std::string text = readText (file);

	if (text.starts_with ("\xEF\xBB\xBF")) {
	    text.erase (0, 3);
	}

	const json parsed = json::parse (text, nullptr, false, true);

	if (parsed.is_discarded ()) {
	    return std::nullopt;
	}

	return parsed;
    }

    bool writeText (const fs::path& file, const std::string& text) {
	std::error_code ignored;

	fs::create_directories (file.parent_path (), ignored);

	return Editor::writeText (file, text);
    }

    std::string cleaned (const std::string& title) {
	std::string name = fileNameChars (title);

	while (!name.empty () && (name.front () == '.' || name.front () == ' ')) {
	    name.erase (name.begin ());
	}

	while (!name.empty () && (name.back () == ' ' || name.back () == '.')) {
	    name.pop_back ();
	}

	return name.empty () ? "assets" : name;
    }
}

std::vector<Layer> layers (const json& scene) {
    std::vector<Layer> out;

    if (!scene.is_object () || !scene.contains ("objects") || !scene["objects"].is_array ()) {
	return out;
    }

    for (const json& object : scene["objects"]) {
	if (!hasInteger (object, "id")) {
	    continue;
	}

	out.push_back (
	    { object["id"].get<int> (), intOf (object, "parent", -1), stringField (object, "name"), kindOf (object) }
	);
    }

    return out;
}

std::vector<int> withDescendants (const json& scene, const std::vector<int>& chosen) {
    const std::vector<Layer> all = layers (scene);
    std::set<int> picked (chosen.begin (), chosen.end ());
    bool grew = true;

    while (grew) {
	grew = false;

	for (const Layer& layer : all) {
	    if (layer.parent >= 0 && picked.count (layer.parent) > 0 && picked.insert (layer.id).second) {
		grew = true;
	    }
	}
    }

    std::vector<int> ordered;

    for (const Layer& layer : all) {
	if (picked.count (layer.id) > 0) {
	    ordered.push_back (layer.id);
	}
    }

    return ordered;
}

fs::path folderFor (const fs::path& workspace, const std::string& title) {
    return workspace / ".assets" / cleaned (title);
}

namespace {
    std::string requestProblem (const json& scene, const Request& request, std::vector<int>& ids) {
	if (request.title.empty ()) {
	    return "The item needs a title.";
	}

	const bool script = !request.script.empty ();
	const bool effect = !request.effect.empty ();

	if (!script && !effect && request.layers.empty ()) {
	    return "Nothing is chosen to share.";
	}

	if (!script && effect
	    && (request.effect.find ("..") != std::string::npos || !request.effect.starts_with ("effects/")
		|| !fs::exists (request.project / request.effect))) {
	    return "The effect " + request.effect + " is not in the project.";
	}

	ids = script || effect ? std::vector<int> () : withDescendants (scene, request.layers);

	if (!script && !effect && ids.empty ()) {
	    return "The chosen layers are not in the scene.";
	}

	return {};
    }

    void writeContent (
	const json& scene, const Request& request, const std::vector<int>& ids, const fs::path& out, json& project,
	std::vector<std::string>& texts, std::vector<std::string>& seedFiles
    ) {
	if (!request.script.empty ()) {
	    project["file"] = "script.json";
	    writeText (
		out / "script.json",
		writeStyled (
		    json { { "script", request.script },
			   { "type", request.scriptType.empty () ? "Vec3" : request.scriptType } }
		)
	    );

	    return;
	}

	project["file"] = "assets.json";

	if (!request.effect.empty ()) {
	    // the effect shares as a pack without layers: its entry names the file (the importer adds it to the effects
	    // list)
	    writeText (
		out / "assets.json",
		writeStyled (json { { "effects", json::array ({ request.effect }) }, { "objects", json::array () } })
	    );
	    seedFiles.push_back (request.effect);

	    return;
	}

	json objects = json::array ();
	const std::set<int> wanted (ids.begin (), ids.end ());

	for (const json& object : scene["objects"]) {
	    if (hasInteger (object, "id") && wanted.count (object["id"].get<int> ()) > 0) {
		objects.push_back (object);
		texts.push_back (object.dump ());
	    }
	}

	project["variantsenabled"] = request.variants && request.layers.size () > 1;
	writeText (out / "assets.json", writeStyled (json { { "objects", objects } }));
    }

    std::string copyUsedFiles (
	const Request& request, const std::vector<std::string>& texts, const std::vector<std::string>& seedFiles,
	const fs::path& out, std::vector<std::string>& copied
    ) {
	std::error_code failure;

	for (const std::string& file : assetsUsedBy (request.project, texts, seedFiles)) {
	    if (file == "scene.json" || file == "project.json" || file.starts_with (".")) {
		continue;
	    }

	    if (!request.assets.empty () && fs::exists (request.assets / file, failure)) {
		failure.clear ();

		continue;
	    }

	    failure.clear ();

	    const fs::path target = out / "contents" / file;

	    fs::create_directories (target.parent_path (), failure);
	    fs::copy_file (request.project / file, target, fs::copy_options::overwrite_existing, failure);

	    if (failure) {
		return "Cannot copy " + file + ": " + failure.message ();
	    }

	    copied.push_back (file);
	}

	return {};
    }
}

Result write (const json& scene, const Request& request, const fs::path& out) {
    Result result;
    std::vector<int> ids;

    result.error = requestProblem (scene, request, ids);

    if (!result.error.empty ()) {
	return result;
    }

    std::error_code failure;
    // an earlier share of this item: the id it got stays
    std::string workshopId;

    if (const auto earlier = readJson (out / "project.json"); earlier && earlier->is_object ()) {
	workshopId = stringField (*earlier, "workshopid");
    }

    fs::remove_all (out, failure);
    fs::create_directories (out, failure);

    if (failure) {
	result.error = "Cannot make " + out.string () + ": " + failure.message ();

	return result;
    }

    json project = json::object ();
    std::vector<std::string> texts;
    std::vector<std::string> seedFiles;

    project["category"] = "Asset";
    project["contentrating"] = request.contentRating;

    if (!request.description.empty ()) {
	project["description"] = request.description;
    }

    writeContent (scene, request, ids, out, project, texts, seedFiles);
    result.error = copyUsedFiles (request, texts, seedFiles, out, result.files);

    if (!result.error.empty ()) {
	return result;
    }

    if (!request.preview.empty () && fs::exists (request.preview)) {
	const std::string previewName = "preview" + request.preview.extension ().string ();

	fs::copy_file (request.preview, out / previewName, fs::copy_options::overwrite_existing, failure);

	if (failure) {
	    result.error = "Cannot copy the preview picture: " + failure.message ();

	    return result;
	}

	project["preview"] = previewName;
    }

    project["tags"] = request.tags.empty () ? json::array ({ "Unspecified" }) : json (request.tags);
    project["title"] = request.title;
    project["visibility"] = "private";

    if (!workshopId.empty ()) {
	project["workshopid"] = workshopId;
    }

    if (!writeText (out / "project.json", writeStyled (project))) {
	result.error = "Cannot write project.json.";

	return result;
    }

    result.ok = true;

    return result;
}

std::optional<Pack> read (const fs::path& folder) {
    const auto project = readJson (folder / "project.json");

    if (!project || !project->is_object ()) {
	return std::nullopt;
    }

    const std::string category = Data::Utils::lowerCase (stringField (*project, "category"));

    if (category != "asset") {
	return std::nullopt;
    }

    const std::string file = stringField (*project, "file");

    if (file.empty () || file.find ("..") != std::string::npos || file.front () == '/') {
	return std::nullopt;
    }

    const auto content = readJson (folder / file);

    if (!content || !content->is_object ()) {
	return std::nullopt;
    }

    Pack pack;

    pack.folder = folder;
    pack.title = stringField (*project, "title");
    pack.workshopId = stringField (*project, "workshopid");
    pack.variants = boolField (*project, "variantsenabled");

    if (const std::string preview = stringField (*project, "preview");
	!preview.empty () && preview.find ("..") == std::string::npos) {
	pack.preview = folder / preview;
    }

    if (content->contains ("script")) {
	pack.kind = "script";
	pack.script = stringField (*content, "script");
	pack.scriptType = stringField (*content, "type");
    } else if (content->contains ("objects") && (*content)["objects"].is_array ()) {
	pack.kind = "assets";
	pack.objects = (*content)["objects"];
    } else {
	return std::nullopt;
    }

    return pack;
}

std::vector<Pack> find (const std::vector<fs::path>& folders) {
    std::vector<Pack> packs;
    std::error_code ignored;

    for (const fs::path& root : folders) {
	if (const auto itself = read (root)) {
	    packs.push_back (*itself);

	    continue;
	}

	for (fs::directory_iterator it (root, ignored), end; !ignored && it != end; it.increment (ignored)) {
	    if (it->is_directory (ignored) && !it->path ().filename ().string ().starts_with (".")
		&& fs::exists (it->path () / "project.json", ignored)) {
		if (auto pack = read (it->path ())) {
		    packs.push_back (std::move (*pack));
		}
	    }
	}
    }

    std::sort (packs.begin (), packs.end (), [] (const Pack& a, const Pack& b) { return a.title < b.title; });

    return packs;
}

std::vector<Layer> topLevel (const Pack& pack) {
    json scene = json::object ();

    scene["objects"] = pack.objects;

    std::vector<Layer> out;

    for (const Layer& layer : layers (scene)) {
	if (layer.parent < 0) {
	    out.push_back (layer);
	}
    }

    return out;
}

Taken take (const Pack& pack, const std::vector<int>& roots) {
    Taken taken;
    json scene = json::object ();

    scene["objects"] = pack.objects;

    std::vector<int> ids;

    if (roots.empty ()) {
	for (const Layer& layer : layers (scene)) {
	    ids.push_back (layer.id);
	}
    } else {
	ids = withDescendants (scene, roots);
    }

    const std::set<int> wanted (ids.begin (), ids.end ());
    std::vector<json> pending;

    for (const json& object : pack.objects) {
	if (hasInteger (object, "id") && wanted.count (object["id"].get<int> ()) > 0) {
	    pending.push_back (object);
	}
    }

    // parents first: a pass over what is left until nothing more can be placed, whatever cannot is placed without its
    // parent
    std::map<int, int> position;
    std::vector<json> left = pending;

    while (!left.empty ()) {
	std::vector<json> next;

	for (const json& object : left) {
	    const int parent = intOf (object, "parent", -1);

	    if (parent >= 0 && wanted.count (parent) > 0 && position.count (parent) == 0) {
		next.push_back (object);

		continue;
	    }

	    position[object["id"].get<int> ()] = static_cast<int> (taken.objects.size ());
	    taken.parents.push_back (parent >= 0 && position.count (parent) > 0 ? position[parent] : -1);
	    taken.oldIds.push_back (object["id"].get<int> ());

	    json copy = object;

	    copy.erase ("id");
	    copy.erase ("parent");

	    // the ids inside the object belong to the pack's scene
	    if (copy.contains ("effects") && copy["effects"].is_array ()) {
		for (json& entry : copy["effects"]) {
		    if (entry.is_object ()) {
			entry.erase ("id");

			if (entry.contains ("passes") && entry["passes"].is_array ()) {
			    for (json& pass : entry["passes"]) {
				if (pass.is_object ()) {
				    pass.erase ("id");
				}
			    }
			}
		    }
		}
	    }

	    taken.objects.push_back (std::move (copy));
	}

	if (next.size () == left.size ()) {
	    // a cycle or a parent that is missing: they go in as they are
	    for (const json& object : next) {
		taken.parents.push_back (-1);
		taken.oldIds.push_back (object["id"].get<int> ());

		json copy = object;

		copy.erase ("id");
		copy.erase ("parent");
		taken.objects.push_back (std::move (copy));
	    }

	    break;
	}

	left = std::move (next);
    }

    std::vector<std::string> texts;

    texts.reserve (taken.objects.size ());
    for (const json& object : taken.objects) {
	texts.push_back (object.dump ());
    }

    const fs::path contents = pack.folder / "contents";

    for (const std::string& file : assetsUsedBy (contents, texts)) {
	taken.files.emplace_back (file, contents / file);
    }

    return taken;
}
}
