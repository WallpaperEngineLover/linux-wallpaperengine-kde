#pragma once

#include <cstddef>
#include <string_view>

namespace WallpaperEngine::Data::Utils {
// JSON that nests deeper than Wallpaper Engine's own reader takes ("Exceeded stackLimit in readValue().", measured with
// resourcecompiler64). The library here reads it, but copies and writes a value with a call per level: a small file
// could use up the stack
inline bool nestsTooDeep (std::string_view text) {
    constexpr int DEEPEST = 256;
    int depth = 0;

    for (size_t i = 0; i < text.size (); i++) {
	const char c = text[i];

	if (c == '"') {
	    for (i++; i < text.size () && text[i] != '"'; i++) {
		i += text[i] == '\\' ? 1 : 0;
	    }
	} else if (c == '/' && i + 1 < text.size () && (text[i + 1] == '/' || text[i + 1] == '*')) {
	    // a quote in a comment starts no text. A line ends where the library ends it, at a zero too
	    const bool block = text[i + 1] == '*';
	    const size_t end = block ? text.find ("*/", i + 2) : text.find_first_of (std::string_view ("\n\r\0", 3), i);

	    if (end == std::string_view::npos) {
		break;
	    }

	    i = block ? end + 1 : end;
	} else if (c == '[' || c == '{') {
	    if (++depth > DEEPEST) {
		return true;
	    }
	} else if (c == ']' || c == '}') {
	    depth--;
	}
    }

    return false;
}
}
