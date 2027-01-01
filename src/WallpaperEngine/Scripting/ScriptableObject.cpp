#include "ScriptableObject.h"

#include "ScriptEngine.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"

#include <cstdint>

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Scripting;

ScriptableObject::ScriptableObject (Wallpapers::CScene& scene, const Object& object) : CObject (scene, object) {
    this->registerProperty ("origin", *object.origin->value);
    this->registerProperty ("scale", *object.groupScale->value);
    this->registerProperty ("angles", *object.groupAngles->value);
    this->registerProperty ("visible", *object.visible->value);
    this->registerProperty ("solid", *object.solid->value);
    this->registerProperty ("disablepropagation", *object.disablePropagation->value);
    // typed objects register their own parallaxDepth
    this->registerProperty ("parallaxDepth", *object.groupParallaxDepth->value);
    this->registerProperty ("sortorder", *object.sortOrderValue->value);
    if (object.pathProgress != nullptr && object.pathAlign != nullptr && object.pathFollow != nullptr) {
	this->registerProperty ("pathfollow", *object.pathFollow->value);
	this->registerProperty ("pathprogress", *object.pathProgress->value);
	this->registerProperty ("pathalign", *object.pathAlign->value);
    }

    if (object.path != nullptr) {
	this->registerProperty ("pathquality", *object.pathQuality->value);
    }

    // a copy of the layer starts from the points of the file again (live WE 2.9.74), so these are no keys to write
    for (const auto& value : object.pathValues) {
	this->registerProperty (value.key, *value.value->value, "obj" + std::to_string (this->getId ()), value.key);
    }
}

void ScriptableObject::registerRenderableProperties (
    const RenderableSettings& renderable, const UserSetting& colorBlendMode, const UserSetting& brightness
) {
    this->registerProperty ("colorBlendMode", *colorBlendMode.value);
    this->registerProperty ("brightness", *brightness.value);
    this->registerProperty ("perspective", *this->getObject ().perspective->value);
    this->registerProperty ("ledsource", *renderable.ledSource->value);
    this->registerProperty ("nointerpolation", *renderable.noInterpolation->value);
    this->registerProperty ("clampuvs", *renderable.clampUVs->value);
    this->registerProperty ("clampu", *renderable.clampU->value);
    this->registerProperty ("clampv", *renderable.clampV->value);
    this->registerProperty ("castshadow", *renderable.castShadow->value);
}

void ScriptableObject::registerPathDeformProperties (const Data::Model::PathDeformData& deform) {
    this->registerProperty ("pathdeform", *deform.enabled->value);
    this->registerProperty ("pathdeformmode", *deform.mode->value);
    this->registerProperty ("pathdeformorientation", *deform.orientation->value);
    this->registerProperty ("pathdeformprogress", *deform.progress->value);
    this->registerProperty ("pathdeformalignstart", *deform.alignStart->value);
    this->registerProperty ("pathdeformalignend", *deform.alignEnd->value);
    this->registerProperty ("pathdeformwidth", *deform.width->value);
    this->registerProperty ("pathdeformlength", *deform.length->value);
    this->registerProperty ("pathdeformfeather", *deform.feather->value);
}

DynamicValue* ScriptableObject::tryGetProperty (const std::string& name) {
    const auto it = this->m_properties.find (name);

    return it == this->m_properties.end () ? nullptr : &it->second.value;
}

const std::map<std::string, ScriptableObject::PropertyEntry>& ScriptableObject::getProperties () const {
    return this->m_properties;
}

std::vector<std::string> ScriptableObject::registerPassConstants (
    const std::string& prefix, const ShaderConstantMap& constants,
    const std::function<void (const std::string& property)>& configure
) {
    std::vector<std::string> registered;

    for (const auto& [constant, setting] : constants) {
	if (!setting->value->getScriptSource ().has_value () && setting->value->getAnimation () == nullptr) {
	    continue;
	}

	this->registerProperty (
	    prefix + constant, *setting->value, "obj" + std::to_string (this->getId ()) + "/" + prefix, constant
	);
	registered.push_back (prefix + constant);

	if (configure) {
	    configure (prefix + constant);
	}
    }

    return registered;
}

void ScriptableObject::registerEffectConstants (const std::vector<ImageEffectUniquePtr>& effects) {
    for (size_t effectIndex = 0; effectIndex < effects.size (); effectIndex++) {
	// an effect's own visible can carry a script too (3151551777's night / sunset LUT effects follow
	// shared.shownight)
	if (auto& visible = *effects[effectIndex]->visible->value;
	    visible.getScriptSource ().has_value () || visible.getAnimation () != nullptr) {
	    const std::string name = "fx" + std::to_string (effectIndex) + ".visible";

	    this->registerProperty (name, visible, "obj" + std::to_string (this->getId ()) + "/" + name, "visible");
	    this->getScene ().getScriptEngine ().setThisObjectFactory (
		this->m_properties.at (name).key, [&effect = *effects[effectIndex]] (ScriptEngine& engine) {
		    return engine.getAdapters ().object->effect (effect);
		}
	    );
	}

	const auto& passes = effects[effectIndex]->passOverrides;

	for (size_t passIndex = 0; passIndex < passes.size (); passIndex++) {
	    const std::string prefix = "fx" + std::to_string (effectIndex) + ".p" + std::to_string (passIndex) + ".";

	    this->registerPassConstants (prefix, passes[passIndex]->constants, [&] (const std::string& property) {
		const std::string constant = property.substr (prefix.size ());

		this->getScene ().getScriptEngine ().setPropertyDegreesProbe (
		    this->m_properties.at (property).key, [this, &effect = *effects[effectIndex], passIndex, constant] {
			const auto* pass = this->getScene ().findEffectMaterial (effect, passIndex);

			return pass == nullptr ? std::nullopt
					       : std::optional<bool> (pass->isMaterialConstantInDegrees (constant));
		    }
		);

		// live WE: an effect constant's script gets the pass's IMaterial as thisObject
		this->getScene ().getScriptEngine ().setThisObjectFactory (
		    this->m_properties.at (property).key,
		    [&effect = *effects[effectIndex], passIndex] (ScriptEngine& engine) {
			return engine.getAdapters ().object->material (effect, passIndex);
		    }
		);
	    });
	}
    }
}

void ScriptableObject::registerProperty (
    const std::string& name, DynamicValue& value, const std::string& animationGroup, const std::string& animationKey
) {
    const auto addAnimation = [&] {
	this->getScene ().getScriptEngine ().getAnimations ().add (
	    animationGroup.empty () ? "obj" + std::to_string (this->getId ()) : animationGroup,
	    animationKey.empty () ? name : animationKey, value
	);
    };

    if (const auto existing = this->m_properties.find (name); existing != this->m_properties.end ()) {
	if (&existing->second.value == &value) {
	    return;
	}

	this->m_replacedValues.push_back (&existing->second.value);

	this->getScene ().getScriptEngine ().getAnimations ().remove (existing->second.value);

	// the derived class parses the same key as the base's group* fallback, so this may queue the same script again;
	// rebind in place so init() doesn't run twice
	if (this->getScene ().getScriptEngine ().rebindScript (existing->second.key, value)) {
	    const std::string key = existing->second.key;
	    this->m_properties.erase (existing);
	    this->m_properties.emplace (
		name, PropertyEntry { .key = key, .value = value, .sceneKey = animationGroup.empty () }
	    );
	    addAnimation ();
	    return;
	}

	// different script, nothing to rebind - retire the stale lookup
	this->getScene ().getScriptEngine ().dropScript (existing->second.key);
	this->m_properties.erase (existing);
    }

    // the DynamicValue's address keeps two registrations of one name apart
    const std::string key
	= name + "_" + std::to_string (this->getId ()) + "_" + std::to_string (reinterpret_cast<uintptr_t> (&value));

    const auto inserted = this->m_properties.emplace (
	name, PropertyEntry { .key = key, .value = value, .sceneKey = animationGroup.empty () }
    );

    this->getScene ().getScriptEngine ().queueScript (
	inserted.first->second.key, inserted.first->second.value, *this, animationKey.empty () ? name : animationKey
    );

    addAnimation ();
}

void ScriptableObject::dropScriptSources () {
    for (auto& entry : this->m_properties) {
	entry.second.value.clearScriptSource ();
    }

    for (auto* value : this->m_replacedValues) {
	value->clearScriptSource ();
    }
}

namespace {
std::string animationLayerPrefix (size_t serial) { return "animationlayers[" + std::to_string (serial) + "]."; }
}

void ScriptableObject::registerAnimationLayerProperties (size_t serial, const ImageAnimationLayer& layer) {
    const std::string prefix = animationLayerPrefix (serial);

    for (const auto& [name, setting] : { std::pair { "visible", &layer.visible }, std::pair { "rate", &layer.rate },
					 std::pair { "blend", &layer.blend } }) {
	if (*setting == nullptr) {
	    continue;
	}

	this->registerProperty (
	    prefix + name, *(*setting)->value, Adapters::animationLayerGroup (this->getId (), serial), name
	);
	this->getScene ().getScriptEngine ().setThisObjectFactory (
	    this->m_properties.at (prefix + name).key,
	    [this, serial] (ScriptEngine& engine) { return Adapters::makeAnimationLayerHandle (engine, *this, serial); }
	);
    }
}

void ScriptableObject::unregisterProperty (const std::string& name) {
    const auto entry = this->m_properties.find (name);

    if (entry == this->m_properties.end ()) {
	return;
    }

    this->getScene ().getScriptEngine ().getAnimations ().remove (entry->second.value);
    this->getScene ().getScriptEngine ().dropScript (entry->second.key);
    this->m_properties.erase (entry);
}

void ScriptableObject::unregisterAnimationLayerProperties (size_t serial) {
    const std::string prefix = animationLayerPrefix (serial);

    for (const char* name : { "visible", "rate", "blend" }) {
	this->unregisterProperty (prefix + name);
    }
}
