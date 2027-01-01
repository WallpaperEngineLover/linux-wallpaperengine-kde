#pragma once

#include <optional>
#include <set>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace WallpaperEngine::Editor::SceneView {
struct Camera {
    glm::dvec3 eye;
    glm::dvec3 centre;
    glm::dvec3 up;
};

// looking around by a mouse movement in pixels (y down): the centre goes about the eye, up is upright again (a roll
// ends here) and the view keeps one degree away from straight up and down
Camera turned (const Camera& camera, double x, double y);
Camera rolled (const Camera& camera, double x);

struct Ray {
    glm::dvec3 from;
    glm::dvec3 along;
};

// what a layer takes of the scene, in its own coordinates
struct Box {
    int id = -1;
    glm::dmat4 place { 1.0 };
    glm::dvec3 low;
    glm::dvec3 high;
};

struct Hit {
    int id = -1;
    double distance = 0.0;
    // the ray starts inside of the box
    bool around = false;
};

std::vector<Hit> hitBoxes (const Ray& ray, const std::vector<Box>& boxes);
// the layers of `hits` (in the order of the scene) as a click takes them: boxes around the eye last, then the nearest,
// of equally near ones the one that is drawn later
std::vector<int> clickOrder (std::vector<Hit> hits);

// holding the button goes on to the layer behind the last one, after the last one it starts over
class Steps {
public:
    void start (int selected);
    [[nodiscard]] int next (const std::vector<int>& layers, int selected);

private:
    std::set<int> m_taken;
};

// where on an axis (in its lengths) the ray passes it, none when it runs along it
std::optional<double> alongAxis (const Ray& ray, const glm::dvec3& origin, const glm::dvec3& axis);
// the angle about an axis at which the ray meets the plane through `origin`, against a fixed direction in the plane
std::optional<double> aroundAxis (const Ray& ray, const glm::dvec3& origin, const glm::dvec3& axis);
std::pair<glm::dvec3, glm::dvec3> acrossAxis (const glm::dvec3& axis);
}
