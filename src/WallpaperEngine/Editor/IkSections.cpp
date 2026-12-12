#include "IkSections.h"

#include <algorithm>

#include <glm/gtc/constants.hpp>

#include "ByteOut.h"

namespace WallpaperEngine::Editor::Ik {
std::vector<Set> readSets (
    const nlohmann::json& sets, const BoneOf& bone, const std::function<bool (uint32_t endBone)>& rope,
    const KeyCheck& keys
) {
    const auto check
	= [&keys] (const nlohmann::json& object, std::initializer_list<const char*> allowed, const char* what) {
	      if (keys) {
		  keys (object, allowed, what);
	      }
	  };
    std::vector<Set> result;

    for (const auto& setEntry : sets) {
	check (setEntry, { "bone", "subbases" }, "an ik set");

	Set& set = result.emplace_back ();

	set.bone = bone (setEntry.value ("bone", nlohmann::json ()), "an ik set");

	for (const auto& subEntry : setEntry.value ("subbases", nlohmann::json::array ())) {
	    check (subEntry, { "bone", "chains" }, "an ik subbase");

	    Subbase& sub = set.subbases.emplace_back ();

	    sub.bone = bone (subEntry.value ("bone", nlohmann::json ()), "an ik subbase");

	    for (const auto& chainEntry : subEntry.value ("chains", nlohmann::json::array ())) {
		check (chainEntry, { "endbone", "joints" }, "an ik chain");

		Chain& chain = sub.chains.emplace_back ();

		chain.endBone = bone (chainEntry.value ("endbone", nlohmann::json ()), "an ik chain");

		for (const auto& joint : chainEntry.value ("joints", nlohmann::json::array ())) {
		    chain.joints.push_back (bone (joint, "an ik chain"));
		}

		chain.rope = rope (chain.endBone);
	    }
	}
    }

    return result;
}

void writeSections (
    std::vector<uint8_t>& out, const std::vector<int>& parents, const std::vector<float>& lengths,
    const std::function<std::array<float, 3> (size_t bone, size_t child)>& direction, const std::vector<Set>& sets,
    const std::vector<Controller>& controllers
) {
    if (sets.empty ()) {
	put16 (out, 0);
	put16 (out, 0);
	return;
    }

    put16 (out, static_cast<uint16_t> (parents.size ()));

    for (const float value : lengths) {
	putFloat (out, value);
    }

    for (size_t i = 0; i < parents.size (); i++) {
	std::vector<size_t> children;

	for (size_t k = 0; k < parents.size (); k++) {
	    if (parents[k] == static_cast<int> (i)) {
		children.push_back (k);
	    }
	}

	put16 (out, static_cast<uint16_t> (children.size ()));

	for (const size_t child : children) {
	    const auto to = direction (i, child);

	    put32 (out, static_cast<uint32_t> (child));
	    putFloat (out, to[0]);
	    putFloat (out, to[1]);
	    putFloat (out, to[2]);
	}
    }

    const auto targets = [&controllers] (uint32_t endBone) {
	std::vector<uint32_t> found;

	for (size_t k = 0; k < controllers.size (); k++) {
	    if (controllers[k].bone == endBone && controllers[k].type == 0) {
		found.push_back (static_cast<uint32_t> (k));
	    }
	}

	return found;
    };

    put16 (out, static_cast<uint16_t> (sets.size ()));

    for (const Set& set : sets) {
	std::vector<uint32_t> extras;

	for (const Subbase& sub : set.subbases) {
	    for (const Chain& chain : sub.chains) {
		const auto found = targets (chain.endBone);

		extras.insert (extras.end (), found.begin (), found.end ());
	    }
	}

	put32 (out, set.bone);
	put32 (out, static_cast<uint32_t> (extras.size ()));

	for (const uint32_t extra : extras) {
	    put32 (out, extra);
	}

	put16 (out, static_cast<uint16_t> (set.subbases.size ()));

	for (const Subbase& sub : set.subbases) {
	    put32 (out, sub.bone);
	    put16 (out, static_cast<uint16_t> (sub.chains.size ()));

	    for (const Chain& chain : sub.chains) {
		float reach = 0.0f;

		for (size_t k = 1; k < chain.joints.size (); k++) {
		    reach += lengths[chain.joints[k]];
		}

		uint32_t flags = 0;

		if (!targets (chain.endBone).empty ()) {
		    flags = chain.rope ? 5u : 1u;
		}

		put32 (out, chain.endBone);
		put32 (out, flags);
		putFloat (out, reach);
		putFloat (out, 0.0f);
		put16 (out, static_cast<uint16_t> (chain.joints.size ()));

		for (const uint32_t joint : chain.joints) {
		    put32 (out, joint);
		}
	    }
	}
    }
}

std::pair<float, float> ikceLimits (float low, float high, float side) {
    const float pi = glm::pi<float> ();

    if (side >= 0.0f) {
	return { pi - high, pi - low };
    }

    return { low - pi, high - pi };
}
}
