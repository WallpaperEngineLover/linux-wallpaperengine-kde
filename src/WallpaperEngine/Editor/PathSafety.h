#pragma once

#include <string>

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

inline std::string fileNameChars (const std::string& text) {
    std::string name;

    for (const char c : text) {
	name += (c == '/' || c == '\\' || c == ':' || static_cast<unsigned char> (c) < 0x20) ? '_' : c;
    }

    return name;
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
