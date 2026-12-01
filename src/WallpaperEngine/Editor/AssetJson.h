#pragma once

#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor {
// JSON the way Wallpaper Engine's loader reads it: comments and a comma before ] or } are allowed. Throws like
// nlohmann's parse
nlohmann::json parseAssetJson (const std::string& text);
nlohmann::json parseAssetJson (std::span<const uint8_t> bytes);

// A key read whatever JSON is stored under it: a scene can hold a user property object where a number or a name is
// expected, and nlohmann's value () throws on a type that does not match. The fallback is what a missing key or another
// type gives
inline std::string stringField (const nlohmann::json& value, const char* key, std::string fallback = {}) {
    if (value.is_object () && value.contains (key) && value[key].is_string ()) {
	return value[key].get<std::string> ();
    }

    return fallback;
}

inline int intField (const nlohmann::json& value, const char* key, const int fallback = 0) {
    if (value.is_object () && value.contains (key) && value[key].is_number_integer ()) {
	return value[key].get<int> ();
    }

    return fallback;
}

inline bool boolField (const nlohmann::json& value, const char* key, const bool fallback = false) {
    if (value.is_object () && value.contains (key) && value[key].is_boolean ()) {
	return value[key].get<bool> ();
    }

    return fallback;
}

inline const nlohmann::json* objectAt (const nlohmann::json& value, std::initializer_list<const char*> path) {
    const nlohmann::json* at = &value;

    for (const char* key : path) {
	if (!at->is_object () || !at->contains (key)) {
	    return nullptr;
	}

	at = &(*at)[key];
    }

    return at->is_object () ? at : nullptr;
}

inline bool hasString (const nlohmann::json& value, const char* key) {
    return value.is_object () && value.contains (key) && value[key].is_string ();
}

inline bool hasNumber (const nlohmann::json& value, const char* key) {
    return value.is_object () && value.contains (key) && value[key].is_number ();
}

inline bool hasInteger (const nlohmann::json& value, const char* key) {
    return value.is_object () && value.contains (key) && value[key].is_number_integer ();
}

inline bool hasBoolean (const nlohmann::json& value, const char* key) {
    return value.is_object () && value.contains (key) && value[key].is_boolean ();
}

template <typename T> T numberField (const nlohmann::json& value, const char* key, const T fallback) {
    if (value.is_object () && value.contains (key) && value[key].is_number ()) {
	return value[key].get<T> ();
    }

    return fallback;
}
}
