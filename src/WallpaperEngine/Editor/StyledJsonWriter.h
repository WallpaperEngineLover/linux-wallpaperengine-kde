#pragma once

#include <string>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// How the original editor's JsonCpp prints a double: older builds always used 17 digits (0.29999999999999999), newer
// ones the shortest of 15, 16 and 17 digits that reads back the same (0.3). The model compiler keeps 8 digits
enum class DoubleStyle { Digits17, Shortest, Digits8 };

// WE writes its files through a Windows text stream, so every line ends in CR LF
enum class LineEnding { CrLf, Lf };

// Text of a JSON document exactly as the original editor writes it (JsonCpp's StyledWriter with tabs): sorted keys,
// `"key" : value`, a container value starts on the line after its key, short arrays of plain values stay on one line as
// `[ a, b ]`, CR LF line ends, no newline at the end. Checked byte for byte against every scene.json of the installed
// Workshop items
std::string writeStyled (
    const nlohmann::json& document, DoubleStyle doubles = DoubleStyle::Shortest, LineEnding lines = LineEnding::CrLf
);

// the text the model compiler puts into a .mdl (a bone's constraints, a clip's events): one line without spaces
std::string writeCompact (const nlohmann::json& document);
}
