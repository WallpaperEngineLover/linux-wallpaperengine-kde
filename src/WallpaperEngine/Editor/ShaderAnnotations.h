#pragma once

#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Data/Utils/JsonDepth.h"

namespace WallpaperEngine::Editor {
inline std::vector<std::string> sourceLines (const std::string& source) {
    std::istringstream stream (source);
    std::vector<std::string> lines;
    std::string line;

    while (std::getline (stream, line)) {
	if (!line.empty () && line.back () == '\r') {
	    line.pop_back ();
	}

	lines.push_back (std::move (line));
    }

    return lines;
}

inline std::string insertAt (const std::vector<std::string>& lines, size_t line, const std::string& text) {
    std::string out;

    for (size_t i = 0; i < lines.size (); i++) {
	out += (i == line ? text : std::string ()) + lines[i] + (i + 1 < lines.size () ? "\n" : "");
    }

    return line < lines.size () ? out : out + "\n" + text;
}

struct UniformAnnotation {
    std::string type;
    std::string name;
    nlohmann::json annotation;
};

struct AnnotatedLine {
    std::vector<std::string> head;
    nlohmann::json annotation;
};

// A line of `head` with a JSON object behind it. Only the head goes through the expression: the library needs some call
// stack for every character it repeats over, and the lines of a downloaded shader are as long as its author likes
inline std::optional<AnnotatedLine> annotatedLine (const std::string& line, const std::regex& head) {
    constexpr size_t LONGEST_HEAD = 1000;
    const size_t open = line.find ('{'), close = line.find_last_not_of (" \t");

    if (open == std::string::npos || open > LONGEST_HEAD || line[close] != '}') {
	return std::nullopt;
    }

    const std::string front = line.substr (0, open);
    const std::string object = line.substr (open, close + 1 - open);
    std::smatch match;

    if (!std::regex_match (front, match, head) || Data::Utils::nestsTooDeep (object)) {
	return std::nullopt;
    }

    AnnotatedLine found { {}, nlohmann::json::parse (object, nullptr, false) };

    for (const auto& group : match) {
	found.head.push_back (group.str ());
    }

    return found.annotation.is_object () ? std::optional (std::move (found)) : std::nullopt;
}

inline std::optional<UniformAnnotation> uniformAnnotation (const std::string& line) {
    static const std::regex declaration (
	R"(^[ \t]*uniform[ \t]+(\w+)[ \t]+(\w+)[ \t]*(?:\[[^\]]*\])?[ \t]*;[ \t]*//[ \t]*$)"
    );

    if (line.find ("uniform") == std::string::npos) {
	return std::nullopt;
    }

    auto found = annotatedLine (line, declaration);

    if (!found) {
	return std::nullopt;
    }

    return UniformAnnotation { found->head[1], found->head[2], std::move (found->annotation) };
}
}
