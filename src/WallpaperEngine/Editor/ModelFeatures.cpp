#include "ModelFeatures.h"

#include "AssetJson.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>

using nlohmann::json;

namespace WallpaperEngine::Editor {
namespace {
    bool isNumber (const json& value) { return value.is_number (); }

    bool hasFeature (const json& list, const std::string& name) {
	if (!list.is_array ()) {
	    return false;
	}

	return std::any_of (list.begin (), list.end (), [&name] (const json& entry) {
	    return entry.is_string () && entry.get<std::string> () == name;
	});
    }

    const json& memberOf (const json& object, const char* key) {
	static const json none;

	if (!object.is_object ()) {
	    return none;
	}

	const auto found = object.find (key);

	return found != object.end () ? *found : none;
    }

    MaterialFeatures materialEntry (const json& entry) {
	MaterialFeatures out;
	const json& required = memberOf (entry, "required_features");

	out.alphaBlending = hasFeature (required, "alpha_blending");
	out.lightBlending = hasFeature (required, "light_blending");
	out.alphaTesting = hasFeature (required, "alpha_testing");
	out.twoSided = hasFeature (required, "two_sided_geometry");

	const json& scroll = memberOf (entry, "texture_scroll");
	const json& delta = memberOf (scroll, "uv_delta_per_second_at_60_hz");
	const json& enabled = memberOf (scroll, "enabled");

	if (enabled.is_boolean () && enabled.get<bool> () && delta.is_array () && delta.size () >= 2
	    && isNumber (delta[0]) && isNumber (delta[1])) {
	    out.scroll = true;
	    out.scrollSpeed = { delta[0].get<float> (), delta[1].get<float> () };
	}

	const json& fog = memberOf (entry, "sector_fog");
	const json& colour = memberOf (fog, "color");

	if (fog.is_object () && colour.is_array () && colour.size () >= 4
	    && std::all_of (colour.begin (), colour.begin () + 4, isNumber) && isNumber (memberOf (fog, "blend_near"))
	    && isNumber (memberOf (fog, "blend_far")) && isNumber (memberOf (fog, "near"))
	    && isNumber (memberOf (fog, "far"))) {
	    out.fog = true;

	    for (size_t k = 0; k < 4; k++) {
		out.fogColor[k] = colour[k].get<float> ();
	    }

	    out.fogParams = { fog["blend_near"].get<float> (), fog["blend_far"].get<float> (),
			      fog["near"].get<float> (), fog["far"].get<float> () };
	}

	return out;
    }

    // a second entry for the same key adds its flags; scroll and fog stay with the first that has them
    void merge (MaterialFeatures& into, const MaterialFeatures& from) {
	into.alphaBlending = into.alphaBlending || from.alphaBlending;
	into.lightBlending = into.lightBlending || from.lightBlending;
	into.alphaTesting = into.alphaTesting || from.alphaTesting;
	into.twoSided = into.twoSided || from.twoSided;

	if (from.scroll && !into.scroll) {
	    into.scroll = true;
	    into.scrollSpeed = from.scrollSpeed;
	}

	if (from.fog && !into.fog) {
	    into.fog = true;
	    into.fogColor = from.fogColor;
	    into.fogParams = from.fogParams;
	}
    }

    std::string number (float value) {
	char digits[64];
	std::string text = value < 0.0f || (value == 0.0f && std::signbit (value)) ? "-" : "";
	const auto written
	    = std::to_chars (digits, digits + sizeof (digits), std::fabs (value), std::chars_format::fixed, 6);

	text.append (digits, written.ptr);

	if (text.find ('.') != std::string::npos) {
	    while (text.size () > 1 && text.back () == '0') {
		text.pop_back ();
	    }

	    if (text.size () > 1 && text.back () == '.') {
		text.pop_back ();
	    }
	}

	return text;
    }

    template <size_t N> std::string numbers (const std::array<float, N>& values) {
	std::string out;

	for (const float value : values) {
	    out += (out.empty () ? "" : " ") + number (value);
	}

	return out;
    }
}

std::string ModelFeatures::keyOf (const std::string& path) {
    const size_t slash = path.find_last_of ("/\\");
    return Data::Utils::lowerCase (slash == std::string::npos ? path : path.substr (slash + 1));
}

ModelFeatures ModelFeatures::parse (const std::string& text) {
    const json document = json::parse (text, nullptr, false);

    if (document.is_discarded () || !document.is_object ()) {
	throw std::runtime_error ("The document root must be an object.");
    }

    if (stringField (document, "schema") != "raymap.engine_features.v1") {
	throw std::runtime_error ("Unsupported or missing schema.");
    }

    ModelFeatures out;

    if (const json& materials = memberOf (document, "materials"); materials.is_array ()) {
	for (const json& entry : materials) {
	    if (!entry.is_object ()) {
		continue;
	    }

	    const MaterialFeatures features = materialEntry (entry);

	    if (const std::string name = stringField (entry, "obj_material"); !name.empty ()) {
		merge (out.m_byName[keyOf (name)], features);
	    }

	    if (const std::string file = stringField (memberOf (entry, "base_texture"), "exported_png");
		!file.empty ()) {
		merge (out.m_byTexture[keyOf (file)], features);
	    }
	}
    }

    if (const json& textures = memberOf (document, "textures"); textures.is_array ()) {
	for (const json& entry : textures) {
	    const std::string file = stringField (entry, "exported_png");

	    if (file.empty ()) {
		continue;
	    }

	    TextureFeatures features;
	    const json& sampler = memberOf (entry, "sampler");

	    features.binaryAlpha
		= stringField (memberOf (memberOf (entry, "signals"), "decoded_alpha"), "mode") == "binary";

	    if (sampler.is_object ()) {
		features.clampU = stringField (sampler, "u") == "clamp";
		features.clampV = stringField (sampler, "v") == "clamp";
		features.mirrorU = stringField (sampler, "u") == "mirror";
		features.mirrorV = stringField (sampler, "v") == "mirror";
	    } else if (hasFeature (memberOf (entry, "required_features"), "sampler_clamp")) {
		features.clampU = features.clampV = true;
	    }

	    out.m_textures[keyOf (file)] = features;
	}
    }

    return out;
}

MaterialFeatures ModelFeatures::material (const std::string& name, const std::string& textureFile) const {
    MaterialFeatures out;
    const auto named = m_byName.find (keyOf (name));

    if (named != m_byName.end ()) {
	merge (out, named->second);
    }

    if (const auto textured = m_byTexture.find (keyOf (textureFile)); textured != m_byTexture.end ()) {
	MaterialFeatures flags = textured->second;

	// the texture's scroll and fog count only for a material its name did not find
	if (named != m_byName.end ()) {
	    flags.scroll = flags.fog = false;
	}

	merge (out, flags);
    }

    if (const auto texture = m_textures.find (keyOf (textureFile));
	texture != m_textures.end () && texture->second.binaryAlpha && out.alphaTesting) {
	out.alphaBlending = false;
    }

    return out;
}

TextureFeatures ModelFeatures::texture (const std::string& file) const {
    const auto found = m_textures.find (keyOf (file));

    return found != m_textures.end () ? found->second : TextureFeatures {};
}

void ModelFeatures::apply (const MaterialFeatures& features, json& pass, json& constants) {
    if (features.lightBlending) {
	pass["blending"] = "additive";
	pass["combos"]["FOG"] = 0;
	pass["combos"]["LIGHTING"] = 0;
    } else if (features.alphaBlending) {
	pass["blending"] = "translucent";
    } else if (features.alphaTesting) {
	pass["blending"] = "alphatocoverage";
    }

    if (features.twoSided) {
	pass["cullmode"] = "nocull";
    }

    if (features.fog) {
	pass["combos"]["FOG"] = 0;
	pass["combos"]["MATERIALFOG"] = 1;
	constants["materialfogcolor"] = numbers (features.fogColor);
	constants["materialfogparams"] = numbers (features.fogParams);
    }

    if (features.scroll) {
	pass["combos"]["UVSCROLLING"] = 1;
	constants["uvscrollspeed"] = numbers (features.scrollSpeed);
    }
}
}
