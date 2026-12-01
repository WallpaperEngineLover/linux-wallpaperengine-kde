#include "UnusedAssets.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

#include "FileIo.h"
#include "PathSafety.h"

namespace WallpaperEngine::Editor {
namespace {
    bool readsAsText (const std::string& path) {
	for (const char* extension : { ".json", ".frag", ".vert", ".geom", ".h", ".tex-json", ".mdl" }) {
	    const std::string tail = extension;

	    if (path.size () >= tail.size () && path.ends_with (tail)) {
		return true;
	    }
	}

	return false;
    }

    std::vector<std::string> quoted (const std::string& text) {
	std::vector<std::string> out;
	size_t at = 0;

	while ((at = text.find ('"', at)) != std::string::npos) {
	    std::string value;
	    size_t end = at + 1;

	    while (end < text.size () && text[end] != '"') {
		if (text[end] == '\\' && end + 1 < text.size ()) {
		    end++;
		}

		value += text[end];
		end++;
	    }

	    if (end >= text.size ()) {
		break;
	    }

	    if (!value.empty () && value.size () < 400) {
		out.push_back (value);
	    }

	    at = end + 1;
	}

	return out;
    }

    std::vector<std::string> printableRuns (const std::string& bytes) {
	std::vector<std::string> out;
	std::string run;

	for (const char byte : bytes) {
	    if (static_cast<unsigned char> (byte) >= 0x20 && static_cast<unsigned char> (byte) != 0x7f) {
		run += byte;
	    } else {
		if (run.size () >= 4 && run.size () < 400) {
		    out.push_back (run);
		}

		run.clear ();
	    }
	}

	if (run.size () >= 4 && run.size () < 400) {
	    out.push_back (run);
	}

	return out;
    }
}

namespace {
    std::set<std::string> listFiles (const std::filesystem::path& folder) {
	std::error_code ignored;
	std::set<std::string> files;

	for (std::filesystem::recursive_directory_iterator
		 it (folder, std::filesystem::directory_options::skip_permission_denied, ignored),
	     end;
	     !ignored && it != end; it.increment (ignored)) {
	    if (!it->is_regular_file (ignored)) {
		continue;
	    }

	    std::string relative = it->path ().lexically_relative (folder).generic_string ();

	    if (!relative.empty () && !isHiddenPath (relative)) {
		files.insert (relative);
	    }
	}

	return files;
    }

    // Windows made these projects: names match without regard to case
    std::string lowerCase (std::string text) {
	std::transform (text.begin (), text.end (), text.begin (), [] (unsigned char c) {
	    return c < 0x80 ? static_cast<char> (std::tolower (c)) : static_cast<char> (c);
	});

	return text;
    }

    std::set<std::string> closure (
	const std::filesystem::path& folder, const std::set<std::string>& files,
	const std::vector<std::string>& seedFiles, const std::vector<std::string>& seedTexts
    ) {
	// files that differ only in case are all kept when a name matches one of them: a project from a case sensitive
	// disk can hold both
	std::map<std::string, std::vector<std::string>> byLowerCase;

	for (const std::string& file : files) {
	    byLowerCase[lowerCase (file)].push_back (file);
	}

	std::set<std::string> used;
	std::vector<std::string> queue;
	const auto use = [&] (const std::string& path) {
	    if (const auto found = byLowerCase.find (lowerCase (path)); found != byLowerCase.end ()) {
		for (const std::string& file : found->second) {
		    if (used.insert (file).second) {
			queue.push_back (file);
		    }
		}
	    }
	};

	const auto useName = [&] (std::string name) {
	    std::replace (name.begin (), name.end (), '\\', '/');

	    while (name.starts_with ("./")) {
		name.erase (0, 2);
	    }

	    for (const std::string& prefix : { std::string (), std::string ("materials/"), std::string ("models/"),
					       std::string ("particles/"), std::string ("scripts/") }) {
		for (const char* suffix : { "", ".tex", ".json", ".mdl" }) {
		    use (prefix + name + suffix);
		}
	    }

	    for (const char* suffix : { ".frag", ".vert", ".geom" }) {
		use ("shaders/" + name + suffix);
		use ("shaders/effects/" + name + suffix);
	    }

	    use ("shaders/" + name);
	};

	for (const std::string& file : seedFiles) {
	    use (file);
	}

	for (const std::string& text : seedTexts) {
	    for (const std::string& name : quoted (text)) {
		useName (name);
	    }
	}

	while (!queue.empty ()) {
	    const std::string current = queue.back ();

	    queue.pop_back ();

	    if (current.size () > 4 && current.ends_with (".tex")) {
		use (current + "-json");
	    }

	    if (!readsAsText (current)) {
		continue;
	    }

	    const bool binary = current.size () > 4 && current.ends_with (".mdl");
	    const std::string content = readText (folder / current);

	    for (const std::string& name : binary ? printableRuns (content) : quoted (content)) {
		useName (name);
	    }
	}

	return used;
    }
}

std::vector<std::string> unusedAssets (const std::filesystem::path& folder) {
    const std::set<std::string> files = listFiles (folder);
    const std::set<std::string> used = closure (folder, files, { "scene.json", "project.json" }, {});
    std::vector<std::string> unused;

    for (const std::string& file : files) {
	// the top level (project, scene, previews, notes), the generated shader caches and what is used stay
	if (used.count (file) > 0 || file.find ('/') == std::string::npos || file.starts_with ("shaders/blobs")) {
	    continue;
	}

	unused.push_back (file);
    }

    return unused;
}

std::vector<std::string> assetsUsedBy (
    const std::filesystem::path& folder, const std::vector<std::string>& texts, const std::vector<std::string>& files
) {
    const std::set<std::string> everything = listFiles (folder);
    const std::set<std::string> used = closure (folder, everything, files, texts);

    return { used.begin (), used.end () };
}
}
