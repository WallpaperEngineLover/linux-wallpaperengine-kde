#pragma once

#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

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

struct UniformAnnotation {
    std::string type;
    std::string name;
    nlohmann::json annotation;
};

inline std::optional<UniformAnnotation> uniformAnnotation (const std::string& line) {
    static const std::regex declaration (
	R"(^[ \t]*uniform[ \t]+(\w+)[ \t]+(\w+)[ \t]*(?:\[[^\]]*\])?[ \t]*;[ \t]*//[ \t]*(\{.*\})[ \t]*$)"
    );
    std::smatch match;

    if (line.find ("uniform") == std::string::npos || line.find ("//") == std::string::npos
	|| !std::regex_match (line, match, declaration)) {
	return std::nullopt;
    }

    nlohmann::json annotation = nlohmann::json::parse (match[3].str (), nullptr, false);

    if (!annotation.is_object ()) {
	return std::nullopt;
    }

    return UniformAnnotation { match[1].str (), match[2].str (), std::move (annotation) };
}
}
