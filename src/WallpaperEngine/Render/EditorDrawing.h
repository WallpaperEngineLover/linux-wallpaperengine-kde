#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include <glm/glm.hpp>

namespace WallpaperEngine::Render {
/**
 * The shapes scripts draw into the editor's view with editorDraw (WE 2.9). A callback may take 32768 vertices, all of a
 * frame 65536. Shapes are split like WE draws them: shaded, filled, thick lines, wires, first the depth tested ones and
 * then the ones over everything
 */
class EditorDrawing {
public:
    static constexpr uint32_t SCRIPT_BUDGET = 0x8000;
    static constexpr uint32_t FRAME_BUDGET = 0x10000;

    enum class Result : uint8_t { Done, Invalid, ScriptBudget, FrameBudget };
    enum Group : uint8_t { Shaded, Filled, Ribbons, Wires, GroupCount };

    struct Vertex {
	glm::vec4 clip;
	glm::vec4 color;
	glm::vec3 world;
	/** zero for shapes without shading */
	glm::vec3 normal;
    };

    struct View {
	glm::mat4 viewProjection = glm::mat4 (1.0f);
	glm::vec3 eye {};
	glm::vec3 forward { 0.0f, 0.0f, -1.0f };
	glm::vec3 up { 0.0f, 1.0f, 0.0f };
	bool perspective = false;
	glm::vec2 viewport { 1.0f };
    };

    struct Style {
	glm::vec4 color { 1.0f };
	bool depthTest = true;
    };

    struct Sphere {
	float radius = 0.0f;
	int longitudes = 8;
	int latitudes = 4;
    };

    void beginFrame (const View& view);
    void beginScript ();
    void discardScript ();

    Result line (const glm::vec3& start, const glm::vec3& end, const Style& style);
    Result polyline (std::span<const glm::vec3> points, bool closed, const Style& style);
    Result wireBox (const glm::vec3& center, const glm::vec3& size, const Style& style);
    /** a box that keeps its size in pixels, nothing where it has none (in the plane of the eye) */
    Result wireBox (const glm::vec3& center, float pixels, const Style& style);
    Result wireCircle (const glm::vec3& center, float radius, int count, const Style& style);
    Result wireSphere (const glm::vec3& center, const Sphere& sphere, const Style& style);
    Result box (const glm::vec3& center, const glm::vec3& size, bool shaded, const Style& style);
    Result sphere (const glm::vec3& center, const Sphere& sphere, bool shaded, const Style& style);
    /** the lines of WE's floor: 61 each way through 62 steps about the eye, white on a dark background and black on a
     *  light one, fading into it. The steps grow with the height of the eye */
    static std::vector<Vertex> floorGrid (const View& view, const glm::vec3& background);
    /** 500 units of every axis each way, fading as well */
    static std::vector<Vertex> floorAxes (const View& view, const glm::vec3& background);
    /** joins are mitered up to four times half the thickness and beveled past that */
    Result ribbon (std::span<const glm::vec3> points, float thickness, bool closed, const Style& style);

    [[nodiscard]] const std::vector<Vertex>& vertices (Group group, bool depthTest) const {
	return this->m_vertices[group][depthTest ? 1 : 0];
    }
    [[nodiscard]] bool empty () const { return this->m_frameVertices == 0; }

private:
    [[nodiscard]] Result reserve (uint32_t count);
    void add (Group group, const Style& style, const glm::vec3& point, const glm::vec3& normal = {});
    void face (
	Group group, const Style& style, const std::array<glm::vec3, 3>& points, const std::array<glm::vec3, 3>& normals
    );
    [[nodiscard]] bool facesEye (const glm::vec3& point, const glm::vec3& normal) const;

    View m_view;
    std::array<std::array<std::vector<Vertex>, 2>, GroupCount> m_vertices;
    std::array<std::array<size_t, 2>, GroupCount> m_marks {};
    uint32_t m_frameVertices = 0;
    uint32_t m_scriptVertices = 0;
    uint32_t m_frameMark = 0;
};
}
