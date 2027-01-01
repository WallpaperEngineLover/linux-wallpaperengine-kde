#pragma once

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <locale>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Data/Utils/JsonDepth.h"

namespace WallpaperEngine::Editor {
// JSON the way Wallpaper Engine's loader reads it: comments and a comma before ] or } are allowed. Throws like
// nlohmann's parse
nlohmann::json parseAssetJson (const std::string& text);
nlohmann::json parseAssetJson (std::span<const uint8_t> bytes);

// a discarded value for text that is no JSON or nests too deep to be copied
inline nlohmann::json parseOrDiscard (const std::string& text, const bool comments = true) {
    return Data::Utils::nestsTooDeep (text) ? nlohmann::json (nlohmann::json::value_t::discarded)
					    : nlohmann::json::parse (text, nullptr, false, comments);
}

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

// refers into `value`, which has to outlive it
inline const nlohmann::json& listField (const nlohmann::json& value, const char* key) {
    static const nlohmann::json none = nlohmann::json::array ();

    return value.is_object () && value.contains (key) && value[key].is_array () ? value[key] : none;
}

const nlohmann::json& listField (const nlohmann::json&& value, const char* key) = delete;

inline const nlohmann::json* firstPass (const nlohmann::json& material) {
    const nlohmann::json& passes = listField (material, "passes");

    return !passes.empty () && passes[0].is_object () ? &passes[0] : nullptr;
}

inline nlohmann::json* firstPass (nlohmann::json& material) { //-V659 //-V669
    return const_cast<nlohmann::json*> (firstPass (std::as_const (material)));
}

template <typename T> std::vector<T> numbersField (const nlohmann::json& value, const char* key) {
    std::istringstream text (stringField (value, key));
    std::vector<T> numbers;

    text.imbue (std::locale::classic ());

    for (T number {}; text >> number;) {
	numbers.push_back (number);
    }

    return numbers;
}

// a number without a fraction and sign, however it is written (1.0)
inline std::optional<uint64_t> wholeNumber (const nlohmann::json& value) {
    if (value.is_number_float ()) {
	const double number = value.get<double> ();

	return number >= 0.0 && number < 0x1p64 && number == std::floor (number)
	    ? std::optional (static_cast<uint64_t> (number))
	    : std::nullopt;
    }

    return value.is_number_unsigned () || (value.is_number_integer () && value.get<int64_t> () >= 0)
	? std::optional (value.get<uint64_t> ())
	: std::nullopt;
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
