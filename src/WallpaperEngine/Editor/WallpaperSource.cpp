#include "WallpaperSource.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <regex>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "AssetJson.h"
#include "FileIo.h"
#include "PackageWriter.h"
#include "PathSafety.h"
#include "VideoWallpaper.h"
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
	std::error_code error;

	for (const auto& entry : fs::directory_iterator (folder, error)) {
	    if (entry.is_regular_file () && Data::Utils::lowerExtension (entry.path ()) == ".pkg") {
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

    item.folder = folder;
    item.id = folder.filename ().string ();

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
    std::error_code error;

    for (const auto& entry : fs::directory_iterator (root, error)) {
	if (!entry.is_directory ()) {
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

fs::path workingCopyPath (const Item& item, const fs::path& workspace) { return workspace / item.id; }

fs::path createWorkingCopy (const Item& item, const fs::path& workspace, bool replace) {
    if (!item.editable) {
	throw std::runtime_error (item.reason.empty () ? "this wallpaper cannot be edited" : item.reason);
    }

    const fs::path target = workingCopyPath (item, workspace);
    std::error_code error;
    const bool existed = fs::exists (target, error);

    if (existed && !replace) {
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
	    if (relative.generic_string ().starts_with ("shaders/blobs")) {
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

	    if (item.type == "scene" && sceneFile != "scene.json" && fs::is_regular_file (partial / sceneFile, error)
		&& !fs::exists (partial / "scene.json", error)) {
		fs::rename (partial / sceneFile, partial / "scene.json");

		std::string text (projectBytes.begin (), projectBytes.end ());
		static const std::regex fileKey (R"re("file"\s*:\s*"[^"]*")re");

		text = std::regex_replace (
		    text, fileKey, R"("file" : "scene.json")", std::regex_constants::format_first_only
		);
		writeBytes (partial / "project.json", std::vector<uint8_t> (text.begin (), text.end ()));
	    }
	}

	writeBytes (partial / ".lwe-origin", [&item] {
	    const std::string text
		= json { { "source", item.folder.string () }, { "id", item.id }, { "title", item.title } }.dump (1);

	    return std::vector<uint8_t> (text.begin (), text.end ());
	}());

	// the old copy goes only now that the new one is whole
	if (existed) {
	    fs::remove_all (target, error);
	}

	fs::rename (partial, target);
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

    if (clean.empty ()) {
	clean = "wallpaper";
    }

    std::error_code error;
    fs::path path = workspace / clean;

    for (int i = 2; fs::exists (path, error); i++) {
	path = workspace / (clean + "-" + std::to_string (i));
    }

    return path;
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

    std::vector<PackedFile> packed;

    for (const auto& entry : fs::recursive_directory_iterator (projectFolder, error)) {
	if (!entry.is_regular_file ()) {
	    continue;
	}

	const std::string name = entry.path ().lexically_relative (projectFolder).generic_string ();

	if (name == "project.json" || name == preview || isHiddenPath (name)
	    || Data::Utils::lowerExtension (name) == ".pkg") {
	    continue;
	}

	packed.push_back ({ name, readBytes (entry.path ()) });
    }

    // sorted, so the same project always gives the same package
    std::sort (packed.begin (), packed.end (), [] (const PackedFile& a, const PackedFile& b) {
	return a.name < b.name;
    });

    fs::create_directories (outFolder);
    writeBytes (outFolder / "scene.pkg", writePackage (packed));
    // project.json as it is, the package carries the scene
    writeBytes (outFolder / "project.json", projectBytes);

    if (!preview.empty () && fs::is_regular_file (projectFolder / preview, error)) {
	writeBytes (outFolder / preview, readBytes (projectFolder / preview));
    }
}
}
