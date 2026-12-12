#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace WallpaperEngine::Editor::Ik {
struct Chain {
    uint32_t endBone = 0;
    std::vector<uint32_t> joints;
    // the end bone's constraints say `ikm` "rope"
    bool rope = false;
};

struct Subbase {
    uint32_t bone = 0;
    std::vector<Chain> chains;
};

struct Set {
    uint32_t bone = 0;
    std::vector<Subbase> subbases;
};

struct Controller {
    uint32_t bone = 0;
    uint32_t type = 0;
};

using BoneOf = std::function<uint32_t (const nlohmann::json& value, const char* what)>;
using KeyCheck
    = std::function<void (const nlohmann::json& object, std::initializer_list<const char*> keys, const char* what)>;

// an `iksets` list (a puppet's, or what addIkData makes for a model): bone turns each bone entry into its index (what
// names the entry, for a refusal), rope says whether a chain's end bone is a rope, keys (when given) checks the keys of
// every set, subbase and chain
std::vector<Set> readSets (
    const nlohmann::json& sets, const BoneOf& bone, const std::function<bool (uint32_t endBone)>& rope,
    const KeyCheck& keys = nullptr
);

// the bone lengths, the direction to each child, then the sets with their extra targets (type 0 controllers on a
// chain's end bone), reach and flags (1 targeted, 4 rope); without sets only two empty counts
void writeSections (
    std::vector<uint8_t>& out, const std::vector<int>& parents, const std::vector<float>& lengths,
    const std::function<std::array<float, 3> (size_t bone, size_t child)>& direction, const std::vector<Set>& sets,
    const std::vector<Controller>& controllers
);

// an `ikce` joint's ikrminl / ikrmaxl: turned by pi, the side being that of the child from the parent's z axis
std::pair<float, float> ikceLimits (float low, float high, float side);
}
