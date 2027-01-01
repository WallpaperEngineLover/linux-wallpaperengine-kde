#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// what a value of a layer or of one of its effects is bound to: {"value": v, "user": ..., "animation": ..., "script":
// ...}
namespace WallpaperEngine::Editor::PropertyBinding {
struct Target {
    std::string key;
    int effect = -1;
    // a pass of that effect, whose constant the key is; -1 for the effect's own (visible)
    int pass = -1;
    int clip = -1;
    // an object of the layer the key is in ("instanceoverride"), or "general" for the scene's settings
    std::string section = {};
    nlohmann::json fallback = {};
};

// "alpha", "instanceoverride.size", "general.bloom" and "animationlayers.<id>.rate", the names of the form's rows
Target targetOf (const std::string& row);

const nlohmann::json* find (const nlohmann::json& object, const Target& target);
// false when the effect or pass is not there; a null value takes the key away
bool store (nlohmann::json& object, const Target& target, nlohmann::json value);

nlohmann::json plain (const nlohmann::json& value);
bool has (const nlohmann::json& value, const char* part);

nlohmann::json withValue (const nlohmann::json& current, nlohmann::json value);
// with the part "user", "animation" or "script" set, or taken away when it is null. A user property and an animation
// exclude each other; without any part the plain value is left
nlohmann::json withPart (const nlohmann::json& current, const std::string& part, nlohmann::json content);

std::vector<std::string> typesFor (const nlohmann::json& plain, bool color);
// what "user" holds for a property: its name, for a combo with the option that has to be chosen
nlohmann::json link (const std::string& name, const nlohmann::json& definition, const std::string& condition);

// an entry of a pass's list with a place per texture slot; empty places at the end go, an empty list goes too
void setSlot (nlohmann::json& pass, const char* key, size_t slot, nlohmann::json value);

// a texture slot of an effect pass (or of a material's): a user property by name, or an album cover
// ("$mediaThumbnail", "$mediaPreviousThumbnail"); null for none
nlohmann::json userTexture (const nlohmann::json& pass, size_t slot);
void setUserTexture (nlohmann::json& pass, size_t slot, const std::string& name);
}
