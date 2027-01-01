#include "WebWallpaper.h"

#include <fstream>
#include <set>
#include <stdexcept>
#include <vector>

#include "AssetJson.h"
#include "FileIo.h"
#include "PathSafety.h"
#include "StyledJsonWriter.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperSource.h"

namespace fs = std::filesystem;
using nlohmann::json;

namespace WallpaperEngine::Editor::WebWallpaper {
namespace {
    json readProject (const fs::path& folder) {
	const auto text = tryReadText (folder / "project.json");

	if (!text) {
	    throw std::runtime_error ("there is no project.json in " + folder.string ());
	}

	json project = parseAssetJson (*text);

	if (!project.is_object ()) {
	    throw std::runtime_error ("project.json is not an object");
	}

	return project;
    }

    // the regular files of a page's folder, visit (path, path relative to the folder) returns false to stop. Hidden
    // files and folders are left out, links are not followed (a link out of the page's folder would show whatever it
    // points at), and so is the folder `except` (an export into the project's own folder would be copied into itself)
    template <class Visit> void forEachPageFile (const fs::path& folder, const fs::path& except, Visit visit) {
	std::error_code error;

	for (fs::recursive_directory_iterator it (folder, fs::directory_options::skip_permission_denied, error), end;
	     it != end; it.increment (error)) {
	    const fs::path relative = it->path ().lexically_relative (folder);

	    if (isHiddenPath (relative.generic_string ())) {
		if (it->is_directory (error)) {
		    it.disable_recursion_pending ();
		}

		continue;
	    }

	    if (!except.empty () && it->is_directory (error) && fs::equivalent (it->path (), except, error)) {
		it.disable_recursion_pending ();

		continue;
	    }

	    if (it->is_symlink (error) || !it->is_regular_file (error)) {
		continue;
	    }

	    if (!visit (it->path (), relative)) {
		break;
	    }
	}
    }

    void copyAll (const fs::path& from, const fs::path& to) {
	forEachPageFile (from, to, [&to] (const fs::path& file, const fs::path& relative) {
	    VideoWallpaper::copyFile (file, to / relative);

	    return true;
	});
    }
}

PageFiles scan (const fs::path& folder) {
    PageFiles found;

    forEachPageFile (folder, {}, [&found] (const fs::path& file, const fs::path&) {
	std::error_code error;

	found.count++;
	found.bytes += fs::file_size (file, error);

	// no need to count a disk
	return found.count <= MAX_FILES && found.bytes <= MAX_BYTES;
    });

    return found;
}

fs::path createProject (const fs::path& workspace, const fs::path& page, VideoWallpaper::Settings settings) {
    std::error_code error;

    if (!fs::is_regular_file (page, error)) {
	throw std::runtime_error ("there is no page " + page.string ());
    }

    const std::string extension = Data::Utils::lowerExtension (page);

    if (extension != ".html" && extension != ".htm") {
	throw std::runtime_error ("a web wallpaper starts from an .html file");
    }

    // a bare "index.html" has no parent path of its own, the folder it sits in is the working directory
    const fs::path source = fs::canonical (fs::absolute (page, error).parent_path (), error);

    // a page lives in a folder of its own, these would copy a disk or a home folder
    std::error_code homeError;
    const fs::path home
	= std::getenv ("HOME") != nullptr ? fs::canonical (std::getenv ("HOME"), homeError) : fs::path ();

    if (error || source == source.root_path () || (!homeError && !home.empty () && source == home)) {
	throw std::runtime_error (
	    "the page is in a folder that is not its own (" + page.parent_path ().string ()
	    + "), put the page and its files in a folder first"
	);
    }

    const PageFiles files = scan (source);

    if (files.count > MAX_FILES || files.bytes > MAX_BYTES) {
	throw std::runtime_error (
	    "the folder of the page holds too much (more than " + std::to_string (MAX_FILES)
	    + " files or 2 GB), put the page and its files in a folder of their own"
	);
    }

    const std::string name = page.filename ().string ();

    if (!plainName (name)) {
	throw std::runtime_error ("the page's file name is not usable");
    }

    settings.type = VideoWallpaper::ProjectType::Web;
    settings.file = name;

    // a page's folder may be a web wallpaper already (a Workshop download, an earlier export): what it says about
    // itself stays unless the caller gave something of its own, and every other key of its project.json (the user
    // properties) is kept by writeSettings
    auto existing = VideoWallpaper::readSettings (source);

    if (existing && existing->type != VideoWallpaper::ProjectType::Web) {
	existing.reset ();
    }

    if (settings.title.empty ()) {
	settings.title = existing && !existing->title.empty () ? existing->title : page.stem ().string ();
    }

    fs::create_directories (workspace);

    const fs::path folder = WallpaperSource::newProjectPath (settings.title, workspace);

    fs::create_directories (folder);

    try {
	copyAll (source, folder);

	if (existing) {
	    if (settings.description.empty ()) {
		settings.description = existing->description;
	    }

	    if (settings.tags.empty ()) {
		settings.tags = existing->tags;
	    }

	    if (settings.preview.empty ()) {
		settings.preview = existing->preview;
	    }

	    settings.contentRating = existing->contentRating;
	    settings.violence = existing->violence;
	    settings.sexualContent = existing->sexualContent;
	    settings.schemeColor = existing->schemeColor;
	}

	VideoWallpaper::writeSettings (folder, settings);
    } catch (...) {
	fs::remove_all (folder, error);

	throw;
    }

    return folder;
}

void exportFolder (const fs::path& projectFolder, const fs::path& outFolder) {
    std::error_code error;

    if (fs::exists (outFolder, error)) {
	throw std::runtime_error (outFolder.string () + " exists already");
    }

    const auto settings = VideoWallpaper::readSettings (projectFolder);

    if (!settings || settings->type != VideoWallpaper::ProjectType::Web || !staysInside (settings->file)
	|| !fs::is_regular_file (projectFolder / settings->file, error)) {
	throw std::runtime_error ("the project has no web page");
    }

    fs::create_directories (outFolder);

    try {
	copyAll (projectFolder, outFolder);
    } catch (...) {
	fs::remove_all (outFolder, error);

	throw;
    }
}

json readProperties (const fs::path& folder) {
    const json project = readProject (folder);

    if (const json* properties = objectAt (project, { "general", "properties" })) {
	return *properties;
    }

    return json::object ();
}

std::string propertiesProblem (const json& properties) {
    if (!properties.is_object ()) {
	return "the properties are not an object";
    }

    for (const auto& item : properties.items ()) {
	if (item.key ().empty ()) {
	    return "a property has no name";
	}
    }

    return {};
}

std::vector<std::string> propertiesHints (const json& properties) {
    // the types of the library's properties; a few more spellings exist in the wild and work, these are what the
    // property panel of the engine's own UI offers
    static const std::set<std::string> kinds
	= { "bool",         "slider",       "color", "combo",    "text",  "textinput", "file",   "directory",
	    "scenetexture", "usershortcut", "group", "groupend", "title", "image",     "divider" };
    std::vector<std::string> hints;

    if (!properties.is_object ()) {
	return hints;
    }

    for (const auto& [key, entry] : properties.items ()) {
	if (!hasString (entry, "type")) {
	    hints.push_back ("\"" + key + "\" has no type, Wallpaper Engine will not show it");

	    continue;
	}

	const std::string type = Data::Utils::lowerCase (entry["type"].get<std::string> ());

	if (kinds.find (type) == kinds.end ()) {
	    hints.push_back (
		"\"" + key + "\" has the type \"" + entry["type"].get<std::string> ()
		+ "\", which Wallpaper Engine's property panel does not know"
	    );
	} else if (
	    type == "combo"
	    && (!entry.contains ("options") || !entry["options"].is_array () || entry["options"].empty ())
	) {
	    hints.push_back ("the combo \"" + key + "\" has no options");
	} else if (
	    type == "slider"
	    && (!entry.contains ("min") || !entry.contains ("max") || !entry["min"].is_number ()
		|| !entry["max"].is_number () || entry["min"] >= entry["max"])
	) {
	    hints.push_back ("the slider \"" + key + "\" needs a min below its max");
	} else if (
	    (type == "bool" || type == "slider" || type == "color" || type == "combo") && !entry.contains ("value")
	) {
	    hints.push_back ("\"" + key + "\" has no value");
	}
    }

    return hints;
}

void writeProperties (const fs::path& folder, const json& properties) {
    if (const std::string problem = propertiesProblem (properties); !problem.empty ()) {
	throw std::runtime_error (problem);
    }

    json project = readProject (folder);

    if (!project.contains ("general") || !project["general"].is_object ()) {
	project["general"] = json::object ();
    }

    project["general"]["properties"] = properties;

    if (!Data::Utils::writeFileAtomic (folder / "project.json", writeStyled (project))) {
	throw std::runtime_error ("project.json could not be written");
    }
}
}
