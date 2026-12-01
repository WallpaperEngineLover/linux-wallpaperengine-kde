#pragma once

#include <array>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace WallpaperEngine::Render::WeTransition {
/**
 * The 27 playlist transitions of Wallpaper Engine 2.8.42 (assets/shaders/HLSL/dx11playlisttransition.{vert,geom,frag},
 * FADEEFFECT is the id). They draw the old wallpaper's last frame over the new one with a premultiplied alpha,
 * wallpaper64.exe sub_140058770.
 */
constexpr int Count = 27;
constexpr int Bricks = 16;
constexpr int Crt = 21;
constexpr int GlassShatter = 23;
constexpr int Ice = 25;
constexpr int Boilover = 26;
constexpr double LeadInSeconds = 0.1;
/** the glass shatter mesh: position, uv, centre and normal, 11 floats */
constexpr int ShardVertexFloats = 11;

/** generated from WE's pixel shader (tools/reversing/hlsl_transition_to_glsl.py), compiled with #define FADEEFFECT <id>
 */
const char* vertexShaderSource ();
const char* fragmentShaderSource ();
[[nodiscard]] std::string withEffect (const char* source, int id);

[[nodiscard]] std::string label (int id);
[[nodiscard]] std::optional<int> parse (const std::string& value);
[[nodiscard]] bool isRandomLabel (const std::string& value);

/** linear after the lead in, as in WE (it has no easing of its own, the shaders shape it) */
[[nodiscard]] float progress (double elapsedSeconds, int durationMs);
[[nodiscard]] double totalSeconds (int durationMs);

/** what a playlist's `settings.transition` asks for (wallpaper64.exe sub_140075790) */
struct Choice {
    enum : int { Off = -1, Held = -2, Random = -3 };

    int id = Off;
    std::vector<int> pool;
};

/** true -> 0, false -> held, "none" -> none, "random" -> random with `transitionpool`, another string is read as a
 * number */
[[nodiscard]] Choice
parseChoice (const std::optional<nlohmann::json>& transition, const std::optional<nlohmann::json>& pool);
/** the effect for one switch: a random choice takes from the pool (all 27 when it is empty), ids are held to 0..26; -1
 * when none */
[[nodiscard]] int pick (const Choice& choice, int rand15);

[[nodiscard]] std::vector<std::vector<glm::vec2>> voronoiCells (const std::vector<glm::vec2>& sites);
/** a site and its cell, in the order CreateVoronoiFacets of cloneextensions64.dll returns them (jc_voronoi sorts the
 * sites by y, then x; checked against the original's DLL on 40 random site sets, tools/wecompare/probes/voronoi) and a
 * cell's corners start where the original's do */
struct VoronoiFacet {
    glm::vec2 site;
    std::vector<glm::vec2> corners;
};
[[nodiscard]] std::vector<VoronoiFacet> voronoiFacets (const std::vector<glm::vec2>& sites);
/** wallpaper64.exe sub_14005CD80: 35 to 45 random sites, their cells as prisms of two caps and side quads (stride 11
 * floats) */
[[nodiscard]] std::vector<float> glassShatterMesh (float aspect, const std::function<int ()>& rand15);
[[nodiscard]] std::array<float, 16> glassShatterViewProjection (float aspect);
}
