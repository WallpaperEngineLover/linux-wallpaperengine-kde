#pragma once

#include "Builders/ColorBuilder.h"

#include <algorithm>
#include <glm/detail/qualifier.hpp>
#include <glm/detail/type_vec1.hpp>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <utility>

#include "WallpaperEngine/Data/Builders/UserSettingBuilder.h"
#include "WallpaperEngine/Data/Builders/VectorBuilder.h"
#include "WallpaperEngine/Data/Model/Types.h"
#include "WallpaperEngine/Data/Utils/SFINAE.h"
#include "WallpaperEngine/Logging/Log.h"

namespace WallpaperEngine::Data::JSON {
using namespace WallpaperEngine::Data::Builders;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Data::Utils::SFINAE;

class JsonExtensions;

using JSON = nlohmann::basic_json<
    std::map, std::vector, std::string, bool, std::int64_t, std::uint64_t, double, std::allocator,
    nlohmann::adl_serializer, std::vector<std::uint8_t>, JsonExtensions>;

class JsonExtensions {
public:
    using base_type = JSON;

    template <typename T, typename std::enable_if_t<is_glm_vec<T>::value, int> = 0> [[nodiscard]] T get () const {
	constexpr int length = GlmVecTraits<T>::length;
	constexpr glm::qualifier qualifier = GlmVecTraits<T>::qualifier;

	return get<length, typename GlmVecTraits<T>::type, qualifier> ();
    }
    template <int length, typename type, glm::qualifier qualifier>
    [[nodiscard]] glm::vec<length, type, qualifier> get () const {
	const auto& node = this->base ();

	// vectors are usually "x y z" strings, but text "size"/"padding" can be a number or array; callers need
	// noexcept, so log and fall back to zero
	try {
	    if (node.is_array ()) {
		glm::vec<length, type, qualifier> result (static_cast<type> (0));
		const auto count = std::min<std::size_t> (node.size (), static_cast<std::size_t> (length));

		for (std::size_t i = 0; i < count; i++) {
		    result[static_cast<int> (i)] = static_cast<type> (node.at (i).template get<double> ());
		}

		return result;
	    }

	    if (node.is_number ()) {
		return glm::vec<length, type, qualifier> (static_cast<type> (node.template get<double> ()));
	    }

	    return VectorBuilder::parse<length, type, qualifier> (node.template get<std::string> ());
	} catch (const std::exception& e) {
	    sLog.error ("Cannot parse vector value (", node.dump (), "): ", e.what ());
	    return glm::vec<length, type, qualifier> (static_cast<type> (0));
	}
    }
    [[nodiscard]] Model::Color get () const {
	try {
	    return ColorBuilder::parse (this->base ().get<std::string> ());
	} catch (const std::exception& e) {
	    sLog.error ("Cannot parse color value (", this->base ().dump (), "): ", e.what ());
	    return ColorBuilder::White;
	}
    }
    [[nodiscard]] base_type require (const std::string& key, const std::string& message) const {
	const auto& base = this->base ();
	const auto it = base.find (key);

	if (it == base.end ()) {
	    sLog.exception (message, ". Contents: ", base.dump ());
	}

	return *it;
    }
    template <typename T> [[nodiscard]] T require (const std::string& key, const std::string& message) const {
	const auto& base = this->base ();
	const auto it = base.find (key);

	if (it == base.end ()) {
	    sLog.exception (message, ". Contents: ", base.dump ());
	}

	try {
	    return (*it);
	} catch (const std::exception& e) {
	    reportMistyped (key, *it, e, true);
	    throw;
	}
    }
    [[nodiscard]] std::optional<base_type> optional (const std::string& key) const noexcept {
	const auto& base = this->base ();
	const auto it = base.find (key);
	auto result = std::optional<base_type> {};

	if (it != base.end () && !it->is_null ()) {
	    result.emplace (*it);
	}

	return result;
    }
    // a value of the wrong type (a bool written as 1, a number where text goes) counts as missing: these are noexcept,
    // the conversion's type_error used to end the process
    template <typename T> [[nodiscard]] std::optional<T> optional (const std::string& key) const noexcept {
	const auto& base = this->base ();
	const auto it = base.find (key);

	if (it == base.end () || it->is_null ()) {
	    return std::nullopt;
	}

	try {
	    return *it;
	} catch (const std::exception& e) {
	    reportMistyped (key, *it, e);
	    return std::nullopt;
	}
    }
    template <typename T> [[nodiscard]] T optional (const std::string& key, T defaultValue) const noexcept {
	const auto& base = this->base ();
	const auto it = base.find (key);

	if (it == base.end () || it->is_null ()) {
	    return defaultValue;
	}

	try {
	    return (*it);
	} catch (const std::exception& e) {
	    reportMistyped (key, *it, e);
	    return defaultValue;
	}
    }
    [[nodiscard]] UserSettingUniquePtr user (const std::string& key, const Properties& properties) const;
    template <typename T>
    [[nodiscard]] UserSettingUniquePtr
    user (const std::string& key, const Properties& properties, const T& defaultValue) const {
	static_assert (std::is_same_v<T, Color> == false, "Use color() for color properties");
	const auto value = this->optional (key);

	if (!value.has_value ()) {
	    return UserSettingBuilder::fromValue<T> (defaultValue);
	}

	// second lookup, but the actual UserSettingParser call lives outside this header to avoid an include loop
	auto result = this->user (key, properties);

	// a binding without a value and without a matching property leaves the default in place
	if (result->value->getType () == DynamicValue::UnderlyingType::Null && result->property == nullptr) {
	    return UserSettingBuilder::fromValue<T> (defaultValue);
	}

	// a vec2 descriptor filled by a JSON number takes it in both components (sub_1401A3FC0 in wallpaper64.exe), and
	// stays a vec2 for scripts
	if constexpr (std::is_same_v<T, glm::vec2>) {
	    const auto type = result->value->getType ();

	    if (result->property == nullptr && (type == DynamicValue::Float || type == DynamicValue::Int)
		&& !result->value->getScriptSource ().has_value () && result->value->getAnimation () == nullptr) {
		return UserSettingBuilder::fromValue<glm::vec2> (glm::vec2 (result->value->getFloat ()));
	    }
	}

	return result;
    }
    [[nodiscard]] UserSettingUniquePtr color (const std::string& key, const Properties& properties) const;
    /** the default is what the original keeps when the key is absent; a Color stays one (four components), a vec3
     * stays three (live WE: text background, outline and drop shadow colors read back as Vec3) */
    template <typename T>
    [[nodiscard]] UserSettingUniquePtr
    color (const std::string& key, const Properties& properties, T defaultValue) const {
	static_assert (std::is_same_v<T, Color> || std::is_same_v<T, glm::vec3>);

	if (!this->optional (key).has_value ()) {
	    return UserSettingBuilder::fromValue<T> (defaultValue);
	}

	// second lookup, but the actual UserSettingParser call lives outside this header to avoid an include loop
	return this->color (key, properties);
    }

    template <int length, typename type, glm::qualifier qualifier> operator glm::vec<length, type, qualifier> () const {
	return get<length, type, qualifier> ();
    }
    template <typename T, typename std::enable_if_t<is_glm_vec<T>::value> = 0> operator T () const {
	constexpr int length = GlmVecTraits<T>::length;
	constexpr glm::qualifier qualifier = GlmVecTraits<T>::qualifier;

	return operator glm::vec<length, typename GlmVecTraits<T>::type, qualifier> ();
    }

    // parses like WE's loader: trailing commas before ] or } and comments are allowed
    [[nodiscard]] static base_type parseAsset (const std::string& content);

private:
    [[nodiscard]] const base_type& base () const { return *static_cast<const base_type*> (this); }

    static void reportMistyped (
	const std::string& key, const base_type& value, const std::exception& error, bool required = false
    ) noexcept {
	try {
	    auto text = value.dump ();

	    if (text.size () > 80) {
		text.resize (80);
		text += "...";
	    }

	    sLog.error (required ? "Cannot use required '" : "Ignoring '", key, "' (", text, "): ", error.what ());
	} catch (...) {
	    std::cerr << "Cannot report a JSON type error for '" << key << "'\n";
	}
    }
};

}
