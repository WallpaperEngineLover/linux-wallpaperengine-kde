#include "WallpaperSource.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "AssetJson.h"
#include "FileIo.h"
#include "PackageWriter.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"
#include "UserProperty.h"
#include "VideoWallpaper.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace WallpaperEngine::Editor::WallpaperSource {
namespace {
    void writeBytes (const fs::path& path, const std::vector<uint8_t>& bytes) {
	fs::create_directories (path.parent_path ());

	if (!Editor::writeBytes (path, bytes)) {
	    throw std::runtime_error ("cannot write " + path.string ());
	}
    }

    // an earlier file stays whole when the disk is full
    void replaceBytes (const fs::path& path, const std::vector<uint8_t>& bytes) {
	if (!Data::Utils::writeFileAtomic (
		path, std::string_view (reinterpret_cast<const char*> (bytes.data ()), bytes.size ())
	    )) {
	    throw std::runtime_error ("cannot write " + path.string ());
	}
    }

    // a file name of a package must stay inside the folder it is unpacked into
    bool safeName (const std::string& name) { return staysInside (name) && name.find ('\\') == std::string::npos; }

    std::string sceneFileOf (const json& project) {
	if (const std::string file = stringField (project, "file"); safeName (file)) {
	    return file;
	}

	return "scene.json";
    }

    std::vector<fs::path> rootPackages (const fs::path& folder) {
	std::vector<fs::path> packages;
	std::error_code error, unreadable;

	for (const auto& entry : fs::directory_iterator (folder, error)) {
	    if (entry.is_regular_file (unreadable) && Data::Utils::lowerExtension (entry.path ()) == ".pkg") {
		packages.push_back (entry.path ());
	    }
	}

	std::sort (packages.begin (), packages.end ());

	return packages;
    }

    bool packageHasScene (const fs::path& package, const std::string& sceneFile) {
	try {
	    const auto names = readPackageNames (package);

	    return std::find (names.begin (), names.end (), sceneFile) != names.end ();
	} catch (const std::exception&) { }

	return false;
    }
}

Item describe (const fs::path& folder) {
    Item item;
    std::error_code error;

    // "library/123/" and "." name the same folder
    const fs::path place = fs::absolute (folder, error).lexically_normal ();

    item.folder = folder;
    item.id = (place.has_filename () ? place : place.parent_path ()).filename ().string ();

    if (!fs::is_regular_file (folder / "project.json", error)) {
	item.id.clear ();

	return item;
    }

    json project;

    try {
	const auto bytes = readBytes (folder / "project.json");

	project = parseAssetJson (bytes);
    } catch (const std::exception&) {
	item.id.clear ();

	return item;
    }

    if (!project.is_object ()) {
	item.id.clear ();

	return item;
    }

    item.title = stringField (project, "title", item.id);
    item.type = VideoWallpaper::projectType (project);

    if (const std::string previewName = stringField (project, "preview"); safeName (previewName)) {
	const fs::path preview = folder / previewName;

	if (fs::is_regular_file (preview, error)) {
	    item.preview = preview;
	}
    }

    if (item.type == "video" || item.type == "web" || item.type == "image") {
	const std::string target = sceneFileOf (project);

	if (hasString (project, "file") && staysInside (target) && fs::is_regular_file (folder / target, error)) {
	    item.editable = true;
	} else {
	    item.reason = item.type == "video" ? "the video file is missing"
		: item.type == "image"         ? "the picture is missing"
					       : "the web page is missing";
	}

	return item;
    }

    if (item.type != "scene") {
	item.reason = item.type.empty () ? "not a scene wallpaper" : item.type + " wallpapers are not edited here";

	return item;
    }

    const std::string sceneFile = sceneFileOf (project);

    if (fs::is_regular_file (folder / sceneFile, error)) {
	item.editable = true;

	return item;
    }

    for (const auto& package : rootPackages (folder)) {
	if (packageHasScene (package, sceneFile)) {
	    item.editable = true;

	    return item;
	}
    }

    item.reason = "no scene.json or scene package";

    return item;
}

std::vector<Item> listWallpapers (const fs::path& root) {
    std::vector<Item> items;
    std::error_code error, unreadable;

    for (const auto& entry : fs::directory_iterator (root, error)) {
	if (!entry.is_directory (unreadable)) {
	    continue;
	}

	Item item = describe (entry.path ());

	if (!item.id.empty ()) {
	    items.push_back (std::move (item));
	}
    }

    std::sort (items.begin (), items.end (), [] (const Item& a, const Item& b) {
	const std::string left = Data::Utils::lowerCase (a.title);
	const std::string right = Data::Utils::lowerCase (b.title);

	return left == right ? a.id < b.id : left < right;
    });

    return items;
}

namespace {
    // a project of the user's own can have the same name
    bool belongsTo (const fs::path& folder, const Item& item) {
	std::error_code error;

	if (fs::equivalent (folder, item.folder, error)) {
	    return true;
	}

	const json origin = json::parse (readText (folder / ".lwe-origin"), nullptr, false);

	return stringField (origin, "id") == item.id;
    }
}

fs::path workingCopyPath (const Item& item, const fs::path& workspace) {
    fs::path path = workspace / item.id;
    std::error_code error;

    for (int i = 2; fs::exists (path, error) && !belongsTo (path, item); i++) {
	path = workspace / (item.id + "-" + std::to_string (i));
    }

    return path;
}

fs::path createWorkingCopy (const Item& item, const fs::path& workspace, bool replace) {
    if (!item.editable) {
	throw std::runtime_error (item.reason.empty () ? "this wallpaper cannot be edited" : item.reason);
    }

    const fs::path target = workingCopyPath (item, workspace);
    std::error_code error;

    if (fs::exists (target, error) && !replace) {
	throw std::runtime_error ("there is already a working copy in " + target.string ());
    }

    // built next to the target and moved in, so a failure leaves nothing half made
    const fs::path partial = workspace / ("." + item.id + ".partial");

    fs::remove_all (partial, error);
    fs::create_directories (partial);

    try {
	for (const auto& entry : fs::recursive_directory_iterator (item.folder, error)) {
	    const fs::path relative = entry.path ().lexically_relative (item.folder);

	    if (!entry.is_regular_file ()
		|| (Data::Utils::lowerExtension (entry.path ()) == ".pkg" && relative.parent_path ().empty ())) {
		continue;
	    }

	    // the shader cache the real Wallpaper Engine leaves in its folders is not part of the wallpaper
	    if (isShaderCache (relative.generic_string ())) {
		continue;
	    }

	    fs::create_directories ((partial / relative).parent_path ());

	    fs::copy_file (entry.path (), partial / relative, fs::copy_options::overwrite_existing);

	    // a Workshop folder can be read-only (we_manager locks it), the copy is the user's to edit
	    fs::permissions (partial / relative, fs::perms::owner_write, fs::perm_options::add, error);
	}

	for (const auto& package : rootPackages (item.folder)) {
	    for (const auto& file : readPackage (readBytes (package))) {
		if (!safeName (file.name)) {
		    throw std::runtime_error ("the package holds a file name that leaves its folder: " + file.name);
		}

		writeBytes (partial / file.name, file.data);
	    }
	}

	// the editor works on scene.json: a scene file under another name (the library has gifscene.json) is renamed in
	// the copy, which says so in its project.json
	{
	    const auto projectBytes = readBytes (partial / "project.json");
	    const json project = parseAssetJson (projectBytes);
	    const std::string sceneFile = sceneFileOf (project);

	    // a scene.json next to it is one that the wallpaper does not show
	    if (item.type == "scene" && sceneFile != "scene.json" && fs::is_regular_file (partial / sceneFile, error)
		&& (Data::Utils::lowerExtension (sceneFile) == ".json"
		    || !fs::exists (partial / "scene.json", error))) {
		fs::rename (partial / sceneFile, partial / "scene.json");

		std::string text (projectBytes.begin (), projectBytes.end ());
		static const std::regex fileKey (R"re("file"\s*:\s*"[^"]*")re");

		text = std::regex_replace (
		    text, fileKey, R"("file" : "scene.json")", std::regex_constants::format_first_only
		);

		// that was a "file" of something else, a property's say
		if (stringField (parseAssetJson (text), "file") != "scene.json") {
		    json renamed = project;

		    renamed["file"] = "scene.json";
		    text = writeStyled (renamed);
		}

		writeBytes (partial / "project.json", std::vector<uint8_t> (text.begin (), text.end ()));
	    }
	}

	writeBytes (partial / ".lwe-origin", [&item] {
	    const std::string text
		= json { { "source", item.folder.string () }, { "id", item.id }, { "title", item.title } }.dump (1);

	    return std::vector<uint8_t> (text.begin (), text.end ());
	}());

	replaceFolder (partial, target);
    } catch (...) {
	fs::remove_all (partial, error);

	throw;
    }

    return target;
}

fs::path newProjectPath (const std::string& name, const fs::path& workspace) {
    std::string clean;

    for (const char c : name) {
	if (std::isalnum (static_cast<unsigned char> (c)) || c == '-' || c == '_') {
	    clean += c;
	} else if (c == ' ' && !clean.empty () && clean.back () != '-') {
	    clean += '-';
	}
    }

    clean = clean.empty () ? "wallpaper" : shortName (clean);

    std::error_code error;
    fs::path path = workspace / clean;

    for (int i = 2; fs::exists (path, error); i++) {
	path = workspace / (clean + "-" + std::to_string (i));
    }

    return path;
}

std::set<std::string> propertyPictures (const json& project) {
    std::set<std::string> pictures;

    if (const json* properties = objectAt (project, { "general", "properties" })) {
	for (const json& property : *properties) {
	    const std::string path = packedName (stringField (property, "image"));

	    if (stringField (property, "type") == "image" && UserProperty::isPicturePath (path)) {
		pictures.insert (path);
	    }
	}
    }

    return pictures;
}

std::map<std::string, std::vector<uint8_t>> packageFiles (const fs::path& projectFolder) {
    std::map<std::string, std::vector<uint8_t>> files;
    std::error_code error;

    for (const auto& entry : fs::recursive_directory_iterator (projectFolder, error)) {
	const std::string name = entry.path ().lexically_relative (projectFolder).generic_string ();

	if (entry.is_regular_file () && name != "project.json" && !isHiddenPath (name) && !isTextureSource (name)
	    && Data::Utils::lowerExtension (name) != ".pkg") {
	    files[name] = readBytes (entry.path ());
	}
    }

    return files;
}

void exportWallpaper (const fs::path& projectFolder, const fs::path& outFolder) {
    std::error_code error;

    if (!fs::is_regular_file (projectFolder / "scene.json", error)
	|| !fs::is_regular_file (projectFolder / "project.json", error)) {
	throw std::runtime_error ("the project has no scene.json or project.json");
    }

    const auto projectBytes = readBytes (projectFolder / "project.json");
    json project = parseAssetJson (projectBytes);
    std::string preview = stringField (project, "preview");

    if (!safeName (preview)) {
	preview.clear ();
    }

    auto files = packageFiles (projectFolder);

    files.erase (preview);

    const bool made = fs::create_directories (outFolder);

    try {
	replaceBytes (outFolder / "scene.pkg", writeProjectPackage (std::move (files)));
	// project.json as it is, the package carries the scene
	replaceBytes (outFolder / "project.json", projectBytes);

	if (!preview.empty () && fs::is_regular_file (projectFolder / preview, error)) {
	    writeBytes (outFolder / preview, readBytes (projectFolder / preview));
	}

	for (const std::string& picture : propertyPictures (project)) {
	    if (fs::is_regular_file (projectFolder / picture, error)) {
		writeBytes (outFolder / picture, readBytes (projectFolder / picture));
	    }
	}
    } catch (...) {
	// half a wallpaper would have the name the next try wants
	if (made) {
	    fs::remove_all (outFolder, error);
	}

	throw;
    }
}
}
