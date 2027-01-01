#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

// The definitions of a wallpaper's own properties (project.json `general.properties`) the way the original's Add / Edit
// Property window leaves them
namespace WallpaperEngine::Editor::UserProperty {
struct DividerStyle {
    const char* id = nullptr;
    const char* label = nullptr;
    bool coloured = false;
    // the hue its picture is drawn with, a line whose hue can be turned
    std::optional<double> hue;
};

constexpr std::uintmax_t PICTURE_BYTES = 1048576;
constexpr int PICTURE_SIDE = 1000;

const std::vector<DividerStyle>& dividerStyles ();

// lower case letters, digits and _ only, never a digit first
std::string keyOf (std::string_view title);

// what is left of the type before goes away, the new type gets its first values
void setType (nlohmann::json& property, const std::string& type);
// a divider keeps only the colour or hue its style has; `restyled`: the style was just chosen, its own hue counts
void fitDivider (nlohmann::json& property, bool restyled = false);
void finish (nlohmann::json& property);

// a property's text as the wallpaper's settings show it, as HTML: *italic*, **bold**, ~~struck~~, [name](address) and
// the plain tags wallpapers use; anything else of HTML is shown as text
std::string richText (const std::string& text);

bool isPictureFile (std::string_view name);
// "assets/<name>" of the project, nothing that leaves the folder
bool isPicturePath (std::string_view path);
// where the project keeps the picture (over one of the same name) and what is in it; throws std::runtime_error
std::pair<std::string, std::vector<uint8_t>> loadPicture (const std::filesystem::path& picture);
}
