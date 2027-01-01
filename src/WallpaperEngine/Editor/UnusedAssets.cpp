#include "UnusedAssets.h"
#include "PackageWriter.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <unordered_set>

#include <nlohmann/json.hpp>

#include "FileIo.h"
#include "PathSafety.h"

namespace WallpaperEngine::Editor {
namespace {
    constexpr size_t LONGEST_NAME = 400;

    // The names in a shader or a script: what stands between two quotes of a kind, whichever of them open and close (an
    // apostrophe in a comment turns them round)
    void addNames (const std::string& code, std::vector<std::string>& out) {
	for (const char quote : { '"', '\'', '`' }) {
	    for (size_t from = code.find (quote); from != std::string::npos;) {
		const size_t to = code.find (quote, from + 1);

		if (to != std::string::npos && to - from > 1 && to - from <= LONGEST_NAME) {
		    out.push_back (code.substr (from + 1, to - from - 1));
		}

		from = to;
	    }
	}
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

	    // some tools write every letter that is not ASCII as \\u and four digits
	    if (const std::string raw = text.substr (at, end + 1 - at); raw.find ("\\u") != std::string::npos) {
		const auto decoded = nlohmann::json::parse (raw, nullptr, false);

		value = decoded.is_string () ? decoded.get<std::string> () : value;
	    }

	    addNames (value, out);

	    if (!value.empty () && value.size () < LONGEST_NAME) {
		out.push_back (std::move (value));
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
		if (run.size () >= 4 && run.size () < LONGEST_NAME) {
		    out.push_back (run);
		}

		run.clear ();
	    }
	}

	if (run.size () >= 4 && run.size () < LONGEST_NAME) {
	    out.push_back (run);
	}

	return out;
    }

    // The materials a model names stand right behind numbers, whose last bytes can look like letters
    std::vector<std::string> namesInModel (const std::string& bytes) {
	static const std::string FOLDER = "materials/";
	std::vector<std::string> out = printableRuns (bytes);

	for (size_t at = bytes.find (FOLDER); at != std::string::npos; at = bytes.find (FOLDER, at + 1)) {
	    if (const size_t end = bytes.find ('\0', at); end != std::string::npos && end - at < LONGEST_NAME) {
		out.push_back (bytes.substr (at, end - at));
	    }
	}

	return out;
    }

    // the names in a file, by the end of its lower case path; none for a file that names no other
    std::vector<std::string> namesIn (const std::filesystem::path& file, const std::string& path) {
	const auto ends = [&path] (const char* extension) { return path.ends_with (extension); };

	if (ends (".mdl")) {
	    return namesInModel (readText (file));
	}

	std::vector<std::string> names;

	if (ends (".json") || ends (".tex-json")) {
	    const std::string text = readText (file);

	    names = quoted (text);

	    // a quote in a comment turns the ones behind it round
	    if (!nlohmann::json::accept (text)) {
		addNames (text, names);
	    }

	    return names;
	}

	if (ends (".frag") || ends (".vert") || ends (".geom") || ends (".h") || ends (".js")) {
	    addNames (readText (file), names);
	}

	return names;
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

	std::unordered_set<std::string> asked;
	const auto useName = [&] (std::string name) {
	    // a scene names the same keys in every object
	    if (!asked.insert (name).second) {
		return;
	    }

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
	    use ("scripts/jsmodules/" + name);
	    use ("scripts/jsmodules/" + name + ".js");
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

	    const std::string path = lowerCase (current);

	    // the puppet of an image layer keeps its source
	    if (path.ends_with (".mdl")) {
		use (path.substr (0, path.size () - 4) + ".json");
	    }

	    if (path.ends_with (".tex")) {
		use (path + "-json");
	    }

	    for (const std::string& name : namesIn (folder / current, path)) {
		useName (name);
	    }
	}

	return used;
    }
}

std::vector<std::string> unusedAssets (const std::filesystem::path& folder) {
    const std::set<std::string> files = listFiles (folder);
    const std::set<std::string> used = closure (folder, files, { "scene.json", "project.json" }, {});
    std::set<std::string> textures, modelSources;
    std::vector<std::string> unused;

    for (const std::string& file : used) {
	const std::string name = lowerCase (file);

	if (name.ends_with (".tex")) {
	    textures.insert (name.substr (0, name.size () - 4));
	} else if (name.ends_with (".mdl")) {
	    for (const std::string& extension : modelSourceExtensions ()) {
		modelSources.insert (name.substr (0, name.size () - 4) + extension);
	    }
	}
    }

    // the file with the numbers of an OpenSpace model is named inside it
    for (const std::string& file : files) {
	if (const std::string name = lowerCase (file); name.ends_with (".osmodel") && modelSources.contains (name)) {
	    for (const std::string& other : quoted (readText (folder / file))) {
		modelSources.insert (name.substr (0, name.rfind ('/') + 1) + lowerCase (other));
	    }
	}
    }

    // what a used texture or model is made from
    const auto isSource = [&textures, &modelSources] (const std::string& file) {
	return modelSources.contains (lowerCase (file))
	    || (isPictureName (file) && textures.contains (lowerCase (file.substr (0, file.rfind ('.')))));
    };

    for (const std::string& file : files) {
	// the top level (project, scene, previews, notes), the generated shader caches and what is used stay
	if (used.count (file) > 0 || file.find ('/') == std::string::npos || isShaderCache (file) || isSource (file)) {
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
