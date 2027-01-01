#include "EditorDrawing.h"

#include <cmath>
#include <numbers>
#include <optional>

using namespace WallpaperEngine::Render;

namespace {
constexpr float TINY = 0.000001f;
constexpr float MITER_LIMIT = 4.0f;
constexpr float NEAREST = 0.0001f;

bool finite (const glm::vec3& v) { return std::isfinite (v.x) && std::isfinite (v.y) && std::isfinite (v.z); }

bool finite (const glm::vec4& v) { return finite (glm::vec3 (v)) && std::isfinite (v.w); }

bool subdivisions (const int count) { return count >= 3 && count <= 256; }

bool validSphere (const glm::vec3& center, const EditorDrawing::Sphere& sphere, const EditorDrawing::Style& style) {
    return subdivisions (sphere.longitudes) && subdivisions (sphere.latitudes) && finite (center)
	&& finite (style.color) && std::isfinite (sphere.radius) && sphere.radius > 0.0f;
}

glm::vec3 spherePoint (const int longitude, const int longitudes, const int latitude, const int latitudes) {
    if (latitude == 0 || latitude == latitudes) {
	return { 0.0f, latitude == 0 ? -1.0f : 1.0f, 0.0f };
    }

    const float height = std::numbers::pi_v<float> * static_cast<float> (latitude) / static_cast<float> (latitudes);
    const float turn = 2.0f * std::numbers::pi_v<float>
	* static_cast<float> (longitude % longitudes) / static_cast<float> (longitudes);

    return { std::cos (turn) * std::sin (height), -std::cos (height), std::sin (turn) * std::sin (height) };
}

struct Segment {
    glm::vec4 start;
    glm::vec4 end;
    glm::vec2 across;
    std::array<glm::vec2, 2> atStart;
    std::array<glm::vec2, 2> atEnd;
    bool startCut = false;
    bool endCut = false;
};

float turnOf (const glm::vec2& a, const glm::vec2& b) { return a.x * b.y - a.y * b.x; }

std::optional<Segment> segmentOf (glm::vec4 start, glm::vec4 end, const glm::vec2& viewport, const float half) {
    Segment out {};

    if (start.w < NEAREST && end.w < NEAREST) {
	return std::nullopt;
    }

    if (start.w < NEAREST || end.w < NEAREST) {
	const glm::vec4 cut = glm::mix (start, end, (NEAREST - start.w) / (end.w - start.w));

	out.startCut = start.w < NEAREST;
	out.endCut = !out.startCut;
	(out.startCut ? start : end) = cut;
    }

    const glm::vec2 along = (glm::vec2 (end) / end.w - glm::vec2 (start) / start.w) * viewport * 0.5f;
    const float length = glm::length (along);

    if (!std::isfinite (length) || length * length <= TINY) {
	return std::nullopt;
    }

    out.start = start;
    out.end = end;
    out.across = glm::vec2 (-along.y, along.x) / length;
    out.atStart = out.atEnd = { out.across * half, -out.across * half };

    return out;
}
}

void EditorDrawing::beginFrame (const View& view) {
    this->m_view = view;
    this->m_frameVertices = 0;

    for (auto& group : this->m_vertices) {
	for (auto& vertices : group) {
	    vertices.clear ();
	}
    }

    this->beginScript ();
}

void EditorDrawing::beginScript () {
    this->m_scriptVertices = 0;
    this->m_frameMark = this->m_frameVertices;

    for (size_t group = 0; group < GroupCount; group++) {
	for (size_t depth = 0; depth < 2; depth++) {
	    this->m_marks[group][depth] = this->m_vertices[group][depth].size ();
	}
    }
}

void EditorDrawing::discardScript () {
    this->m_frameVertices = this->m_frameMark;
    this->m_scriptVertices = 0;

    for (size_t group = 0; group < GroupCount; group++) {
	for (size_t depth = 0; depth < 2; depth++) {
	    this->m_vertices[group][depth].resize (this->m_marks[group][depth]);
	}
    }
}

EditorDrawing::Result EditorDrawing::reserve (const uint32_t count) {
    if (count > SCRIPT_BUDGET || this->m_scriptVertices > SCRIPT_BUDGET - count) {
	return Result::ScriptBudget;
    }

    if (this->m_frameVertices > FRAME_BUDGET - count) {
	return Result::FrameBudget;
    }

    this->m_scriptVertices += count;
    this->m_frameVertices += count;

    return Result::Done;
}

void EditorDrawing::add (const Group group, const Style& style, const glm::vec3& point, const glm::vec3& normal) {
    this->m_vertices[group][style.depthTest ? 1 : 0].push_back (
	{ this->m_view.viewProjection * glm::vec4 (point, 1.0f), style.color, point, normal }
    );
}

bool EditorDrawing::facesEye (const glm::vec3& point, const glm::vec3& normal) const {
    return glm::dot (normal, this->m_view.perspective ? this->m_view.eye - point : -this->m_view.forward) > 0.0f;
}

void EditorDrawing::face (
    const Group group, const Style& style, const std::array<glm::vec3, 3>& points,
    const std::array<glm::vec3, 3>& normals
) {
    glm::vec3 outward = glm::cross (points[1] - points[0], points[2] - points[0]);

    if (glm::dot (outward, normals[0] + normals[1] + normals[2]) < 0.0f) {
	outward = -outward;
    }

    if (!this->facesEye (points[0], outward)) {
	return;
    }

    for (size_t i = 0; i < 3; i++) {
	this->add (group, style, points[i], group == Shaded ? normals[i] : glm::vec3 (0.0f));
    }
}

EditorDrawing::Result EditorDrawing::line (const glm::vec3& start, const glm::vec3& end, const Style& style) {
    return this->polyline (std::array { start, end }, false, style);
}

EditorDrawing::Result
EditorDrawing::polyline (const std::span<const glm::vec3> points, const bool closed, const Style& style) {
    if (points.size () < 2) {
	return Result::Done;
    }

    if (points.size () > SCRIPT_BUDGET) {
	return Result::ScriptBudget;
    }

    for (const auto& point : points) {
	if (!finite (point)) {
	    return Result::Invalid;
	}
    }

    if (!finite (style.color)) {
	return Result::Invalid;
    }

    const size_t segments = points.size () - (closed ? 0 : 1);

    if (const auto room = this->reserve (static_cast<uint32_t> (segments * 2)); room != Result::Done) {
	return room;
    }

    for (size_t i = 0; i < segments; i++) {
	this->add (Wires, style, points[i]);
	this->add (Wires, style, points[(i + 1) % points.size ()]);
    }

    return Result::Done;
}

EditorDrawing::Result EditorDrawing::wireBox (const glm::vec3& center, const glm::vec3& size, const Style& style) {
    if (!finite (center) || !finite (size) || !finite (style.color)) {
	return Result::Invalid;
    }

    if (const auto room = this->reserve (24); room != Result::Done) {
	return room;
    }

    const auto corner = [&] (const int index) {
	return center
	    + size * 0.5f
	    * glm::vec3 (
		  (index & 1) != 0 ? 1.0f : -1.0f, (index & 2) != 0 ? 1.0f : -1.0f, (index & 4) != 0 ? 1.0f : -1.0f
	    );
    };

    for (int from = 0; from < 8; from++) {
	for (const int axis : { 1, 2, 4 }) {
	    if ((from & axis) == 0) {
		this->add (Wires, style, corner (from));
		this->add (Wires, style, corner (from | axis));
	    }
	}
    }

    return Result::Done;
}

EditorDrawing::Result EditorDrawing::wireBox (const glm::vec3& center, const float pixels, const Style& style) {
    const glm::mat4& matrix = this->m_view.viewProjection;
    const float away = std::abs ((matrix * glm::vec4 (center, 1.0f)).w);
    const float scale = glm::length (glm::vec3 (matrix[0][1], matrix[1][1], matrix[2][1]));
    const float unit = 2.0f * away / (this->m_view.viewport.y * scale);

    if (!std::isfinite (unit) || unit <= 0.0f) {
	return Result::Done;
    }

    return this->wireBox (center, glm::vec3 (unit * pixels), style);
}

EditorDrawing::Result
EditorDrawing::wireCircle (const glm::vec3& center, const float radius, const int count, const Style& style) {
    const glm::vec3 up = this->m_view.up - this->m_view.forward * glm::dot (this->m_view.up, this->m_view.forward);

    if (!subdivisions (count) || !finite (center) || !finite (style.color) || !std::isfinite (radius) || radius <= 0.0f
	|| glm::length (up) <= TINY) {
	return Result::Invalid;
    }

    if (const auto room = this->reserve (static_cast<uint32_t> (count) * 2); room != Result::Done) {
	return room;
    }

    const glm::vec3 above = glm::normalize (up);
    const glm::vec3 right = glm::normalize (glm::cross (this->m_view.forward, above));
    const auto at = [&] (const int i) {
	const float turn
	    = 2.0f * std::numbers::pi_v<float> * static_cast<float> (i % count) / static_cast<float> (count);

	return center + (right * std::cos (turn) + above * std::sin (turn)) * radius;
    };

    for (int i = 0; i < count; i++) {
	this->add (Wires, style, at (i));
	this->add (Wires, style, at (i + 1));
    }

    return Result::Done;
}

EditorDrawing::Result EditorDrawing::wireSphere (const glm::vec3& center, const Sphere& sphere, const Style& style) {
    const int around = sphere.longitudes;
    const int rows = sphere.latitudes;

    if (!validSphere (center, sphere, style)) {
	return Result::Invalid;
    }

    if (const auto room = this->reserve (static_cast<uint32_t> (around * (4 * rows - 2))); room != Result::Done) {
	return room;
    }

    const auto at = [&] (const int longitude, const int latitude) {
	return center + spherePoint (longitude, around, latitude, rows) * sphere.radius;
    };

    for (int longitude = 0; longitude < around; longitude++) {
	for (int latitude = 0; latitude < rows; latitude++) {
	    if (latitude > 0) {
		this->add (Wires, style, at (longitude, latitude));
		this->add (Wires, style, at (longitude + 1, latitude));
	    }

	    this->add (Wires, style, at (longitude, latitude));
	    this->add (Wires, style, at (longitude, latitude + 1));
	}
    }

    return Result::Done;
}

EditorDrawing::Result
EditorDrawing::box (const glm::vec3& center, const glm::vec3& size, const bool shaded, const Style& style) {
    if (!finite (center) || !finite (size) || !finite (style.color)) {
	return Result::Invalid;
    }

    if (const auto room = this->reserve (36); room != Result::Done) {
	return room;
    }

    const glm::vec3 half = size * 0.5f;

    for (int axis = 0; axis < 3; axis++) {
	for (const float side : { -1.0f, 1.0f }) {
	    glm::vec3 normal (0.0f);
	    glm::vec3 across (0.0f);
	    glm::vec3 along (0.0f);

	    normal[axis] = side;
	    across[(axis + 1) % 3] = half[(axis + 1) % 3];
	    along[(axis + 2) % 3] = half[(axis + 2) % 3];

	    const glm::vec3 middle = center + normal * half;
	    const std::array normals { normal, normal, normal };

	    this->face (
		shaded ? Shaded : Filled, style,
		{ middle - across - along, middle + across - along, middle + across + along }, normals
	    );
	    this->face (
		shaded ? Shaded : Filled, style,
		{ middle - across - along, middle + across + along, middle - across + along }, normals
	    );
	}
    }

    return Result::Done;
}

EditorDrawing::Result
EditorDrawing::sphere (const glm::vec3& center, const Sphere& sphere, const bool shaded, const Style& style) {
    const int around = sphere.longitudes;
    const int rows = sphere.latitudes;

    if (!validSphere (center, sphere, style)) {
	return Result::Invalid;
    }

    if (const auto room = this->reserve (static_cast<uint32_t> (around * (6 * rows - 6))); room != Result::Done) {
	return room;
    }

    const auto triangle = [&] (const glm::vec3& a, const glm::vec3& b, const glm::vec3& c) {
	this->face (
	    shaded ? Shaded : Filled, style,
	    { center + a * sphere.radius, center + b * sphere.radius, center + c * sphere.radius }, { a, b, c }
	);
    };

    for (int longitude = 0; longitude < around; longitude++) {
	for (int latitude = 0; latitude < rows; latitude++) {
	    const glm::vec3 low = spherePoint (longitude, around, latitude, rows);
	    const glm::vec3 lowNext = spherePoint (longitude + 1, around, latitude, rows);
	    const glm::vec3 high = spherePoint (longitude, around, latitude + 1, rows);
	    const glm::vec3 highNext = spherePoint (longitude + 1, around, latitude + 1, rows);

	    if (latitude + 1 < rows) {
		triangle (low, high, highNext);
	    }

	    if (latitude > 0) {
		triangle (low, highNext, lowNext);
	    }
	}
    }

    return Result::Done;
}

EditorDrawing::Result EditorDrawing::ribbon (
    const std::span<const glm::vec3> points, const float thickness, const bool closed, const Style& style
) {
    if (points.size () < 2) {
	return Result::Done;
    }

    if (points.size () > SCRIPT_BUDGET) {
	return Result::ScriptBudget;
    }

    if (!std::isfinite (thickness) || thickness <= 0.0f || !finite (style.color)) {
	return Result::Invalid;
    }

    for (const auto& point : points) {
	if (!finite (point)) {
	    return Result::Invalid;
	}
    }

    // two points are one piece without joins, more are counted with a join each
    const bool single = points.size () == 2 && !closed;
    const auto cost = single ? 6 : 9 * (points.size () + (closed ? 1 : 0) - 1);

    if (const auto room = this->reserve (static_cast<uint32_t> (cost)); room != Result::Done) {
	return room;
    }

    const float half = thickness * 0.5f;
    const glm::vec2& viewport = this->m_view.viewport;
    const size_t count = points.size () - (closed ? 0 : 1);
    std::vector<std::optional<Segment>> segments;

    segments.reserve (count);
    for (size_t i = 0; i < count; i++) {
	segments.push_back (segmentOf (
	    this->m_view.viewProjection * glm::vec4 (points[i], 1.0f),
	    this->m_view.viewProjection * glm::vec4 (points[(i + 1) % points.size ()], 1.0f), viewport, half
	));
    }

    auto& out = this->m_vertices[Ribbons][style.depthTest ? 1 : 0];
    const auto put = [&] (const glm::vec4& clip, const glm::vec2& pixels) {
	const glm::vec2 moved = glm::vec2 (clip) + pixels * 2.0f / viewport * clip.w;

	out.push_back ({ glm::vec4 (moved, clip.z, clip.w), style.color, glm::vec3 (0.0f), glm::vec3 (0.0f) });
    };
    const auto join = [&] (Segment& before, Segment& after) {
	if (before.endCut || after.startCut) {
	    return;
	}

	const glm::vec2 sum = before.across + after.across;
	const float length = glm::length (sum);
	const glm::vec2 middle = length * length > TINY ? sum / length : glm::vec2 (0.0f);
	const float share = glm::dot (middle, after.across);

	if (share > TINY && half / share <= half * MITER_LIMIT) { //-V584
	    before.atEnd = after.atStart = { middle * (half / share), -middle * (half / share) };
	    return;
	}

	const float turn = turnOf (before.across, after.across);

	if (std::abs (turn) <= TINY) {
	    return;
	}

	const size_t inner = turn > 0.0f ? 0 : 1;

	before.atEnd[inner] = after.atStart[inner] = glm::vec2 (0.0f);
	put (before.end, glm::vec2 (0.0f));
	put (before.end, before.atEnd[1 - inner]);
	put (before.end, after.atStart[1 - inner]);
    };

    for (size_t i = 1; i < segments.size (); i++) {
	if (segments[i - 1] && segments[i]) {
	    join (*segments[i - 1], *segments[i]);
	}
    }

    if (closed && segments.size () > 1 && segments.back () && segments.front ()) {
	join (*segments.back (), *segments.front ());
    }

    for (const auto& segment : segments) {
	if (!segment) {
	    continue;
	}

	put (segment->start, segment->atStart[0]);
	put (segment->start, segment->atStart[1]);
	put (segment->end, segment->atEnd[0]);
	put (segment->end, segment->atEnd[0]);
	put (segment->start, segment->atStart[1]);
	put (segment->end, segment->atEnd[1]);
    }

    return Result::Done;
}

std::vector<EditorDrawing::Vertex> EditorDrawing::floorGrid (const View& view, const glm::vec3& background) {
    constexpr int REACH = 31;

    std::vector<Vertex> vertices;
    const glm::vec3 line (background.x + background.y + background.z >= 1.0f ? 0.0f : 1.0f);
    const float step = std::exp2 (std::floor (0.5f * std::sqrt (std::abs (view.eye.y))));
    const glm::vec3 middle (std::round (view.eye.x / step) * step, 0.0f, std::round (view.eye.z / step) * step);
    const auto add = [&] (const glm::vec3& point, const glm::vec4& color) {
	vertices.push_back ({ view.viewProjection * glm::vec4 (point, 1.0f), color, point, glm::vec3 (0.0f) });
    };

    for (int i = 1 - REACH; i < REACH; i++) {
	const float share = static_cast<float> (std::abs (i)) / REACH;
	const glm::vec4 shown (glm::mix (line, background, share), 1.0f);
	const glm::vec4 gone (background, 0.0f);

	for (const int along : { 0, 2 }) {
	    glm::vec3 at = middle;
	    glm::vec3 reach (0.0f);

	    at[2 - along] += static_cast<float> (i) * step;
	    reach[along] = REACH * step;
	    add (at - reach, gone);
	    add (at, shown);
	    add (at, shown);
	    add (at + reach, gone);
	}
    }

    return vertices;
}

std::vector<EditorDrawing::Vertex> EditorDrawing::floorAxes (const View& view, const glm::vec3& background) {
    constexpr float REACH = 500.0f;

    std::vector<Vertex> vertices;

    for (int axis = 0; axis < 3; axis++) {
	glm::vec3 end (0.0f);
	glm::vec4 color (0.0f, 0.0f, 0.0f, 1.0f);

	end[axis] = REACH;
	color[axis] = 1.0f;

	for (const auto& [point, shown] :
	     { std::pair { -end, glm::vec4 (background, 1.0f) }, std::pair { glm::vec3 (0.0f), color },
	       std::pair { glm::vec3 (0.0f), color }, std::pair { end, glm::vec4 (background, 1.0f) } }) {
	    vertices.push_back ({ view.viewProjection * glm::vec4 (point, 1.0f), shown, point, glm::vec3 (0.0f) });
	}
    }

    return vertices;
}
