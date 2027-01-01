#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace WallpaperEngine::Editor {
// A relative path from a package, a project.json or a dependency list that stays inside the folder it is joined to: not
// empty, not absolute and no component that is ".." (a name that merely contains two dots, "Pt..mp3", is fine).
// Backslashes are not separators here; a package written by the editor has none
inline bool staysInside (const std::string& path) {
    if (path.empty () || path[0] == '/') {
	return false;
    }

    size_t start = 0;

    while (start <= path.size ()) {
	const size_t end = path.find ('/', start);
	const std::string part = path.substr (start, end == std::string::npos ? std::string::npos : end - start);

	if (part == "..") {
	    return false;
	}

	if (end == std::string::npos) {
	    break;
	}

	start = end + 1;
    }

    return true;
}

inline bool isHiddenPath (const std::string& path) {
    return path.starts_with ('.') || path.find ("/.") != std::string::npos;
}

// The shader cache the original keeps in a project ("shaders/blobsSM40/..."), not a shader whose name starts like it
inline bool isShaderCache (const std::string& path) {
    static constexpr std::string_view CACHE = "shaders/blobs";

    return path.starts_with (CACHE) && path.find ('/', CACHE.size ()) != std::string::npos;
}

inline std::string fileNameChars (const std::string& text) {
    std::string name;

    for (const char c : text) {
	name += (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char> (c) < 0x20) ? '_' : c;
    }

    return name;
}

// Short enough for all that is put behind it ("_normal.tex-json", what a save adds while it writes) in the 255 bytes a
// file system has for a name
inline std::string shortName (std::string name) {
    constexpr size_t LONGEST = 160;

    if (name.size () > LONGEST) {
	size_t end = LONGEST;

	// not in the middle of a letter
	while (end > 0 && (static_cast<unsigned char> (name[end]) & 0xC0) == 0x80) {
	    end--;
	}

	name.resize (end);
    }

    return name;
}

// The name of an imported file without its ending: a hidden one would stay out of the preview and of every export
inline std::string assetName (std::string name) {
    if (name.starts_with ('.')) {
	name.front () = '_';
    }

    return shortName (std::move (name));
}

// The name WE's editor gives a file made from a title: no blanks or characters Windows refuses, no dot at the end and
// none of its device names
inline std::string windowsFileName (const std::string& text) {
    std::string name;

    for (const char c : text) {
	const bool refused = static_cast<unsigned char> (c) <= 0x20
	    || std::string_view ("\\/:<>*?|'\"").find (c) != std::string_view::npos;

	name += refused ? '_' : c;
    }

    if (name.ends_with ('.')) {
	name.back () = '_';
    }

    const size_t dot = std::min (name.find ('.'), name.size ());
    std::string device = name.substr (0, dot);

    for (char& c : device) {
	c = c >= 'A' && c <= 'Z' ? static_cast<char> (c - 'A' + 'a') : c;
    }

    const bool numbered = device.size () == 4 && (device.starts_with ("com") || device.starts_with ("lpt"))
	&& device[3] >= '1' && device[3] <= '9';

    if (numbered || device == "con" || device == "prn" || device == "aux" || device == "nul" || device == "clock$"
	|| device == "conin$" || device == "conout$") {
	name.insert (dot, "_");
    }

    return name.empty () ? "_" : name;
}

inline std::string fileStem (const std::string& file) {
    const auto slash = file.find_last_of ("/\\");
    std::string stem = file.substr (slash == std::string::npos ? 0 : slash + 1);

    if (const auto dot = stem.find_last_of ('.'); dot != std::string::npos && dot > 0) {
	stem.resize (dot);
    }

    return stem;
}

inline bool plainName (const std::string& name) {
    return !name.empty () && name != "." && name != ".." && name.find ('/') == std::string::npos
	&& name.find ('\\') == std::string::npos;
}
}
