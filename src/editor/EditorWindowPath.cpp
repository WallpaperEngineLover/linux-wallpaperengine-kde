#include "EditorWindow.h"
#include "TimelineDialog.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <utility>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/euler_angles.hpp>
#include <glm/gtx/matrix_decompose.hpp>

#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>

#include "EditorHelpers.h"
#include "PropertyEditors.h"
#include "PropertyForm.h"
#include "ViewportWidget.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/DropPlace.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PanelSchema.h"
#include "WallpaperEngine/Editor/PathEdit.h"
#include "WallpaperEngine/Editor/PuppetAttachments.h"
#include "WallpaperEngine/Render/PathCurve.h"

using nlohmann::json;
using WallpaperEngine::Editor::listField;
using WallpaperEngine::Editor::UndoStep;

namespace PathEdit = WallpaperEngine::Editor::PathEdit;
using WallpaperEngine::Editor::boolField;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::numberField;

namespace Editor {
namespace {
    constexpr double SMALLEST = 1.1920929e-7;

    glm::dvec3 vectorOf (const json& object, const char* key, double otherwise) {
	const auto found = PropertyEditors::vectorField (object, key);

	return found && found->size () >= 3 ? glm::dvec3 ((*found)[0], (*found)[1], (*found)[2])
					    : glm::dvec3 (otherwise);
    }

    glm::dvec3 scaleOf (const json& object) {
	glm::dvec3 scale = vectorOf (object, "scale", 1.0);

	for (int axis = 0; axis < 3; axis++) {
	    scale[axis] = scale[axis] != 0.0 ? scale[axis] : 1.0;
	}

	return scale;
    }

    glm::dmat4 placeOf (const json& object, bool scaled = true) {
	const glm::dvec3 angles = vectorOf (object, "angles", 0.0);

	return glm::translate (glm::dmat4 (1.0), vectorOf (object, "origin", 0.0))
	    * glm::eulerAngleZYX (angles.z, angles.y, angles.x)
	    * glm::scale (glm::dmat4 (1.0), scaled ? scaleOf (object) : glm::dvec3 (1.0));
    }

    // six decimals without the zeros at the end, as WE 2.9 writes a place
    std::string placeText (const glm::dvec3& place) {
	std::string text;

	for (int axis = 0; axis < 3; axis++) {
	    std::string number = QString::number (place[axis], 'f', 6).toStdString ();

	    number.erase (number.find_last_not_of ('0') + 1);

	    if (number.back () == '.') {
		number.pop_back ();
	    }

	    text += (axis > 0 ? " " : "") + (number == "-0" ? "0" : number);
	}

	return text;
    }

    json plainOf (const json& object, const char* key) {
	const auto found = object.find (key);

	return found == object.end () ? json::object () : found->is_object () ? *found : json { { "value", *found } };
    }

    constexpr QPointF HIDDEN (-1e6, -1e6);

    bool near (QPointF a, QPointF b) { return std::hypot (a.x () - b.x (), a.y () - b.y ()) <= 9.0; }
}

QPointF PathSpace::toScene (const glm::vec3& point) const {
    const glm::dvec4 seen = m_view * glm::dvec4 (point, 1.0);

    return { seen.x / seen.w, seen.y / seen.w };
}

bool PathSpace::shows (const glm::vec3& point) const { return (m_view * glm::dvec4 (point, 1.0)).w > 0.01; }

std::optional<glm::vec3> PathSpace::toPath (QPointF point, float z) const {
    const auto row = [this] (int index, double by) {
	return glm::dvec4 (
	    m_view[0][index] - by * m_view[0][3], m_view[1][index] - by * m_view[1][3],
	    m_view[2][index] - by * m_view[2][3], m_view[3][index] - by * m_view[3][3]
	);
    };
    const glm::dvec4 across = row (0, point.x ()), up = row (1, point.y ());
    const double right = -(across.z * z + across.w), top = -(up.z * z + up.w);
    const double divisor = across.x * up.y - across.y * up.x;

    if (std::abs (divisor) < 1e-9) {
	return std::nullopt;
    }

    const glm::vec3 found (
	static_cast<float> ((right * up.y - across.y * top) / divisor),
	static_cast<float> ((across.x * top - right * up.x) / divisor), z
    );

    return shows (found) ? std::optional (found) : std::nullopt;
}

std::optional<PathPlace> pathPlaceOf (const WallpaperEngine::Editor::SceneDocument& scene, const json& object) {
    if (!object.is_object () || !boolField (plainOf (object, "pathfollow"), "value")) {
	return std::nullopt;
    }

    const int source = intField (object, "pathsource", 0);
    const int id = source > 0 ? source : intField (object, "parent", -1);
    const json* path = scene.object (id);

    if (path == nullptr || !path->contains ("path")) {
	return std::nullopt;
    }

    const WallpaperEngine::Render::PathCurve curve (
	PathEdit::read ((*path)["path"]), intField (*path, "pathquality", 1)
    );
    PathPlace place { id };
    glm::vec3 position;
    glm::vec3 tangent;

    if (curve.evaluate (numberField<float> (plainOf (object, "pathprogress"), "value", 0.0f), position, tangent)) {
	place.position = position;

	if (boolField (plainOf (object, "pathalign"), "value")) {
	    place.angle = std::atan2 (tangent.y, tangent.x);
	}
    }

    return place;
}

glm::dvec2 alignedMiddle (const json& object) {
    using namespace WallpaperEngine::Data::Model;

    const auto size = PropertyEditors::vectorField (object, "size");
    glm::dvec2 middle (0.0);

    // the engine does not align a picture that is bent along a path
    if (!object.contains ("image") || !size || size->size () < 2
	|| boolField (plainOf (object, "pathdeform"), "value")) {
	return middle;
    }

    const uint32_t alignment = WallpaperEngine::Data::Parsers::ObjectParser::parseAlignment (
	WallpaperEngine::Editor::stringField (plainOf (object, "alignment"), "value")
    );
    const glm::dvec2 half = glm::trunc (glm::dvec2 ((*size)[0], (*size)[1])) / 2.0;

    if (alignment & ImageAlignment_Left) {
	middle.x = half.x;
    } else if (alignment & ImageAlignment_Right) {
	middle.x = -half.x;
    }

    if (alignment & ImageAlignment_Top) {
	middle.y = -half.y;
    } else if (alignment & ImageAlignment_Bottom) {
	middle.y = half.y;
    }

    return middle;
}

int bentPathOf (const WallpaperEngine::Editor::SceneDocument& scene, const json& object) {
    if (!object.is_object () || !boolField (plainOf (object, "pathdeform"), "value")) {
	return -1;
    }

    const int source = intField (object, "pathdeformsource", -1);
    const json* path = scene.object (source);

    return path != nullptr && path != &object && path->contains ("path") ? source : -1;
}

glm::dmat4 EditorWindow::worldMatrix (int id, bool scaled, bool bent) const {
    const auto& scene = m_project->scene ();
    glm::dmat4 place (1.0);

    for (int depth = 0; depth < 32; depth++) {
	const json* object = scene.object (id);

	if (object == nullptr) {
	    break;
	}

	place = placeOf (*object, scaled) * place;

	if (const int along = bent && depth == 0 ? bentPathOf (scene, *object) : -1; along >= 0) {
	    id = along;
	} else if (const auto on = pathPlaceOf (scene, *object)) {
	    place = glm::translate (glm::dmat4 (1.0), on->position)
		* glm::rotate (glm::dmat4 (1.0), on->angle, glm::dvec3 (0.0, 0.0, 1.0)) * place;
	    id = on->path;
	} else {
	    id = intField (*object, "parent", -1);

	    if (const auto point = attachmentPlaceOf (*object)) {
		place = *point * place;
	    }
	}
    }

    return place;
}

std::optional<glm::dmat4> EditorWindow::attachmentPlaceOf (const json& object) const {
    const std::string name = WallpaperEngine::Editor::stringField (object, "attachment", "");

    if (name.empty ()) {
	return std::nullopt;
    }

    const auto place = puppetFacts (puppetModelOf (intField (object, "parent", -1))).attachment (name);

    return place ? std::optional (glm::dmat4 (*place)) : std::nullopt;
}

bool EditorWindow::pathUsable (int pathId, int layerId) const {
    const json* path = m_project->scene ().object (pathId);

    return path != nullptr && path->contains ("path") && !dependsOn (pathId, layerId);
}

bool EditorWindow::dependsOn (int start, int layerId) const {
    const auto& scene = m_project->scene ();
    std::vector<int> open { start };
    std::set<int> seen;

    while (!open.empty ()) {
	const int id = open.back ();

	open.pop_back ();

	if (id == layerId) {
	    return true;
	}

	const json* object = scene.object (id);

	if (object == nullptr || !seen.insert (id).second) {
	    continue;
	}

	open.push_back (intField (*object, "parent", -1));

	if (const auto on = pathPlaceOf (scene, *object)) {
	    open.push_back (on->path);
	}
    }

    return false;
}

bool EditorWindow::setPathUse (const std::string& key, const json& value) {
    auto& scene = m_project->scene ();
    const int id = m_selected;
    const json before = *scene.object (id);
    const UndoStep step (scene);
    const auto idOf = [] (const json& chosen) { return chosen.is_number_integer () ? chosen.get<int> () : 0; };
    const auto clearTo = [&] (const char* name, const char* text) { scene.setValue (id, name, text); };

    if (key == "pathdeformsource") {
	const int source = idOf (value);
	const int current = intField (before, "pathdeformsource", 0);
	const bool bent = boolField (plainOf (before, "pathdeform"), "value");

	if (source != 0 && !pathUsable (source, id)) {
	    return false;
	}

	if (source != 0 && (source != current || !bent)) {
	    if (scenePerspective () && current == 0) {
		const glm::dmat4 layer = worldMatrix (id);
		const glm::dmat4 path = worldMatrix (source);
		const auto size = PropertyEditors::vectorField (before, "size");

		for (int axis = 0; axis < 2 && size && size->size () >= 2; axis++) {
		    const char* const name = axis == 0 ? "pathdeformlength" : "pathdeformwidth";

		    if (numberField (plainOf (before, name), "value", 0.0) == 0.0) {
			scene.setValue (
			    id, name,
			    (*size)[axis] * std::max (1e-6, glm::length (glm::dvec3 (layer[axis])))
				/ std::max (1e-6, glm::length (glm::dvec3 (path[axis])))
			);
		    }
		}
	    }

	    clearTo ("origin", "0 0 0");
	    clearTo ("angles", "0 0 0");
	    clearTo ("scale", "1 1 1");
	}

	scene.setValue (id, "pathdeform", source != 0);
	scene.setProperty (id, key, source);

	if (scenePerspective () && source != 0) {
	    scene.setValue (id, "pathdeformorientation", 1);
	}

	return true;
    }

    const int current = intField (before, "pathsource", 0);
    const int source = key == "pathsource" ? idOf (value) : current;
    const int parent = intField (before, "parent", -1);
    const json* above = scene.object (parent);
    const bool followed = boolField (plainOf (before, "pathfollow"), "value");
    const bool follows = key == "pathfollow" ? value.is_boolean () && value.get<bool> ()
					     : source != 0 || (above != nullptr && above->contains ("path"));

    if (follows && !pathUsable (source != 0 ? source : parent, id)) {
	return false;
    }

    const glm::dmat4 world = worldMatrix (id, true, false);

    if (key == "pathsource" || current != 0) {
	scene.setProperty (id, "pathsource", source);
    }

    if (!scene.setValue (id, "pathfollow", follows)) {
	return true;
    }

    if (follows && source == 0 && current == 0 && !followed) {
	clearTo ("origin", "0 0 0");
	clearTo ("angles", "0 0 0");
    } else if (follows != followed || (follows && source != current)) {
	placeInScene (id, world);
    }

    return true;
}

bool EditorWindow::changeParent (int id, int parentId) {
    auto& scene = m_project->scene ();
    const json before = *scene.object (id);
    const int old = intField (before, "parent", -1);

    if (old == parentId && !before.contains ("attachment")) {
	return true;
    }

    if (parentId >= 0 && dependsOn (parentId, id)) {
	return false;
    }

    const UndoStep step (scene);
    const auto isPath = [&scene] (int layer) {
	const json* object = scene.object (layer);

	return object != nullptr && object->contains ("path");
    };
    const int source = intField (before, "pathsource", 0);
    const bool followed = boolField (plainOf (before, "pathfollow"), "value");
    const bool toPath = source == 0 && old != parentId && isPath (parentId);
    const bool offPath = source == 0 && !toPath && followed && isPath (old);
    const glm::dmat4 own = glm::scale (glm::dmat4 (1.0), scaleOf (before));
    const glm::dmat4 world = worldMatrix (id, true, false);
    const glm::dmat4 unscaled = world * glm::inverse (own);
    const glm::dmat3 turn (worldMatrix (id, false, false));

    if (parentId >= 0) {
	scene.setProperty (id, "parent", parentId);
    } else {
	scene.eraseProperty (id, "parent");
    }

    if (before.contains ("attachment")) {
	scene.eraseProperty (id, "attachment");
    }

    if (old == parentId && isPath (parentId)) {
	return true;
    }

    if (toPath) {
	scene.setValue (id, "pathfollow", true);
	scene.setValue (id, "origin", "0 0 0");
	scene.setValue (id, "angles", "0 0 0");
    } else if (offPath) {
	scene.setValue (id, "pathfollow", false);
	placeInScene (id, world);
    } else if (source == 0 || !followed) {
	const glm::dmat4 above = parentId >= 0 ? worldMatrix (parentId, true, false) : glm::dmat4 (1.0);
	const glm::dmat3 aboveTurn (parentId >= 0 ? worldMatrix (parentId, false, false) : glm::dmat4 (1.0));
	glm::dvec3 angles;
	glm::dvec3 scale = scaleOf (before);

	glm::extractEulerAngleZYX (glm::dmat4 (glm::inverse (aboveTurn) * turn), angles.z, angles.y, angles.x);
	scene.setValue (id, "origin", placeText (glm::dvec3 ((glm::inverse (above) * world)[3])));
	scene.setValue (id, "angles", placeText (angles));

	const glm::dmat4 now = worldMatrix (id, true, false) * glm::inverse (own);

	for (int axis = 0; axis < 3; axis++) {
	    const double length = glm::length (glm::dvec3 (now[axis]));

	    scale[axis] *= glm::length (glm::dvec3 (unscaled[axis])) / (length > SMALLEST ? length : 1.0);
	}

	scene.setValue (id, "scale", placeText (scale));
    }

    return true;
}

void EditorWindow::placeInScene (int id, const glm::dmat4& world) {
    const glm::dmat4 frame = worldMatrix (id, true, false) * glm::inverse (placeOf (*m_project->scene ().object (id)));

    if (std::abs (glm::determinant (frame)) <= SMALLEST) {
	return;
    }

    const glm::dmat4 place = glm::inverse (frame) * world;
    glm::dvec3 scale, origin (place[3]), skew;
    glm::dvec4 perspective;
    glm::dquat turn;
    auto& scene = m_project->scene ();

    // a shear is left out, so the scale is not the length of the axes
    if (glm::decompose (place, scale, turn, origin, skew, perspective)) {
	glm::dvec3 angles;

	glm::extractEulerAngleZYX (glm::mat4_cast (turn), angles.z, angles.y, angles.x);
	scene.setValue (id, "angles", placeText (angles));
	scene.setValue (id, "scale", placeText (scale));
    }

    scene.setValue (id, "origin", placeText (origin));
}

std::optional<PathSpace> EditorWindow::pathSpace () const {
    const glm::dmat4 place = worldMatrix (m_selected);

    if (!scenePerspective ()) {
	return PathSpace (place);
    }

    const auto camera = cameraMatrix ();

    return camera ? std::optional (PathSpace (*camera * place)) : std::nullopt;
}

std::optional<glm::dmat4> EditorWindow::cameraMatrix () const {
    const auto& scene = m_project->scene ();

    // a camera layer looks at the scene from elsewhere
    for (const json& object : listField (scene.root (), "objects")) {
	if (object.contains ("camera") && shownOf (object)) {
	    return std::nullopt;
	}
    }

    const auto view = cameraView ();

    if (!view) {
	return std::nullopt;
    }

    const auto& [eye, centre, up] = *view;
    const json general = scene.root ().value ("general", json::object ());
    const json fov = general.value ("fov", json (50.0));
    const double degrees = fov.is_object () ? numberField<double> (fov, "value", 50.0)
	: fov.is_number ()                  ? fov.get<double> ()
					    : 50.0;
    const QSize size = sceneSize ();
    const double height = 1.0 / std::tan (glm::radians (std::clamp (degrees, 0.1, 179.9)) / 2.0);
    glm::dmat4 lens (0.0);

    // from the camera to the units of the viewport, w is the distance along the view
    lens[0][0] = height * size.height () / 2.0;
    lens[1][1] = height * size.height () / 2.0;
    lens[2] = glm::dvec4 (-size.width () / 2.0, -size.height () / 2.0, -1.0, -1.0);
    lens[3][2] = 1.0;

    return lens
	* glm::lookAt (
	       glm::dvec3 (eye.x (), eye.y (), eye.z ()), glm::dvec3 (centre.x (), centre.y (), centre.z ()),
	       glm::dvec3 (up.x (), up.y (), up.z ())
	);
}

std::optional<QPointF> EditorWindow::sceneSpot (const glm::dvec3& place) const {
    const auto camera = m_project != nullptr ? cameraMatrix () : std::nullopt;

    return camera && PathSpace (*camera).shows (place) ? std::optional (PathSpace (*camera).toScene (place))
						       : std::nullopt;
}

std::optional<WallpaperEngine::Editor::SceneView::Ray> EditorWindow::rayUnder (QPointF scenePoint) const {
    const auto camera = m_project != nullptr ? cameraMatrix () : std::nullopt;

    if (!camera) {
	return std::nullopt;
    }

    const glm::dmat4 back = glm::inverse (*camera);
    const auto at = [&back, &scenePoint] (double distance) {
	return glm::dvec3 (
	    back * glm::dvec4 (scenePoint.x () * distance, scenePoint.y () * distance, distance + 1.0, distance)
	);
    };
    const glm::dvec3 eye = at (0.0);

    return WallpaperEngine::Editor::SceneView::Ray { eye, glm::normalize (at (1.0) - eye) };
}

EditorWindow::FileStamp EditorWindow::stampOf (const std::string& path) const {
    const auto& files = m_project->assetFiles ();
    FileStamp stamp;

    if (const auto held = files.find (path); held != files.end ()) {
	stamp.data = held->second.data ();
	stamp.size = held->second.size ();
    } else if (const auto place = onDisk (path)) {
	std::error_code error;

	stamp.size = std::filesystem::file_size (*place, error);
	stamp.written = std::filesystem::last_write_time (*place, error);
    }

    return stamp;
}

std::optional<std::pair<glm::dvec3, glm::dvec3>> EditorWindow::modelBox (const std::string& path) const {
    ModelBox now { .stamp = stampOf (path), .box = {} };

    if (const auto known = m_modelBoxes.find (path); known != m_modelBoxes.end () && known->second.stamp == now.stamp) {
	return known->second.box;
    }

    const auto file = currentFile (path);

    for (const glm::vec3& corner :
	 file ? WallpaperEngine::Editor::modelCorners ({ file->begin (), file->end () }) : std::vector<glm::vec3> {}) {
	const glm::dvec3 place (corner);

	now.box = now.box ? std::pair { glm::min (now.box->first, place), glm::max (now.box->second, place) }
			  : std::pair { place, place };
    }

    return m_modelBoxes.insert_or_assign (path, std::move (now)).first->second.box;
}

// what a click finds of the layers of a 3D scene, the sizes are the original's: a picture or text its rectangle, a
// model the box of its corners, a light and a camera a small box about them, a particle system the one about the
// particles that are alive in the preview
std::vector<WallpaperEngine::Editor::SceneView::Box> EditorWindow::layerBoxes (const std::vector<int>* only) const {
    std::vector<WallpaperEngine::Editor::SceneView::Box> boxes;
    std::optional<decltype (m_preview->engineStats ().particleBoxes)> alive;

    for (const json& object : listField (m_project->scene ().root (), "objects")) {
	const int id = intField (object, "id", -1);

	if (!shownOf (object) || (only != nullptr && std::ranges::find (*only, id) == only->end ())) {
	    continue;
	}

	if (object.contains ("particle")) {
	    if (!alive) {
		alive = m_preview->engineStats ().particleBoxes;
	    }

	    for (const auto& box : *alive) {
		if (box.layer == id) {
		    boxes.push_back (
			{ id, glm::dmat4 (1.0), glm::make_vec3 (box.low.data ()), glm::make_vec3 (box.high.data ()) }
		    );
		}
	    }
	} else if (object.contains ("model") && object["model"].is_string ()) {
	    if (const auto box = modelBox (object["model"].get<std::string> ())) {
		boxes.push_back ({ id, worldMatrix (id), box->first, box->second });
	    }
	} else if (object.contains ("light")) {
	    boxes.push_back ({ id, worldMatrix (id), glm::dvec3 (-0.25), glm::dvec3 (0.25) });
	} else if (object.contains ("camera")) {
	    boxes.push_back ({ id, worldMatrix (id), { -0.2, -0.2, -0.35 }, { 0.2, 0.2, 0.23 } });
	} else if (const auto size = PropertyEditors::vectorField (object, "size"); size && size->size () >= 2) {
	    const glm::dvec3 half ((*size)[0] / 2.0, (*size)[1] / 2.0, 0.0);
	    const glm::dvec3 middle (alignedMiddle (object), 0.0);

	    boxes.push_back ({ id, worldMatrix (id), middle - half, middle + half });
	}
    }

    return boxes;
}

std::vector<int> EditorWindow::movedLayers () const {
    const auto selected = selectedLayerIds ();
    std::vector<int> layers;

    for (const int id : selected) {
	bool below = false;
	const json* object = m_project->scene ().object (id);

	for (int depth = 0; object != nullptr && !below && depth < 32; depth++) {
	    const int parent = intField (*object, "parent", -1);

	    below = std::find (selected.begin (), selected.end (), parent) != selected.end ();
	    object = parent >= 0 ? m_project->scene ().object (parent) : nullptr;
	}

	if (!below) {
	    layers.push_back (id);
	}
    }

    return layers;
}

glm::dvec3 EditorWindow::movedMiddle () const {
    const auto layers = movedLayers ();
    glm::dvec3 middle (0.0);

    for (const int id : layers) {
	middle += glm::dvec3 (worldMatrix (id)[3]) / static_cast<double> (layers.size ());
    }

    return middle;
}

void EditorWindow::changeSelected (const glm::dmat4& change) {
    constexpr double SAME = 1e-9;

    auto& scene = m_project->scene ();
    const auto selected = selectedLayerIds ();
    const UndoStep step (scene);
    std::vector<std::pair<int, glm::dmat4>> places;

    for (const int id : movedLayers ()) {
	const json* object = scene.object (id);
	const glm::dmat4 world = worldMatrix (id);

	if (object != nullptr && !boolField (*object, "locktransforms", false)
	    && std::abs (glm::determinant (world)) > 1e-300) {
	    places.emplace_back (id, placeOf (*object) * glm::inverse (world) * change * world);
	}
    }

    for (const auto& [id, local] : places) {
	const json before = *scene.object (id);
	const glm::dvec3 scale = scaleOf (before);
	const glm::dvec3 turn = vectorOf (before, "angles", 0.0);
	glm::dvec3 size;
	glm::dvec3 angles;
	glm::dmat4 turned (1.0);

	for (int axis = 0; axis < 3; axis++) {
	    size[axis] = glm::length (glm::dvec3 (local[axis])) * (scale[axis] < 0.0 ? -1.0 : 1.0);
	    turned[axis] = glm::dvec4 (glm::dvec3 (local[axis]) / size[axis], 0.0);
	}

	glm::extractEulerAngleZYX (turned, angles.z, angles.y, angles.x);

	const auto store = [&scene, id = id] (const char* key, const glm::dvec3& was, const glm::dvec3& now) {
	    if (glm::length (was - now) > SAME * std::max (1.0, glm::length (was))) {
		scene.setValue (id, key, PropertyEditors::formatVector ({ now.x, now.y, now.z }));
	    }
	};

	store ("origin", vectorOf (before, "origin", 0.0), glm::dvec3 (local[3]));
	store ("scale", scale, size);

	// the same turn can be written in several ways, so only a real one is
	if (glm::length (glm::dvec3 (glm::eulerAngleZYX (turn.z, turn.y, turn.x)[0] - turned[0]))
		+ glm::length (glm::dvec3 (glm::eulerAngleZYX (turn.z, turn.y, turn.x)[1] - turned[1]))
	    > 1e-7) {
	    store ("angles", turn, angles);
	}
    }

    rebuildObjects ();
    selectLayers (selected);
    updateActions ();
}

// a path is taken by its curve: within eight pixels of it, as far away as the place it is met at
std::vector<WallpaperEngine::Editor::SceneView::Hit> EditorWindow::pathsUnder (QPointF point) const {
    constexpr double PIXELS = 8.0;
    constexpr int STEPS = 32;

    std::vector<WallpaperEngine::Editor::SceneView::Hit> hits;
    const bool space = scenePerspective ();
    const auto camera = space ? cameraMatrix () : std::nullopt;
    const auto ray = space ? rayUnder (point) : std::nullopt;
    const QPointF pixel = m_viewport->toWidget ({ 1.0, 0.0 }) - m_viewport->toWidget ({ 0.0, 0.0 });
    const double reach = PIXELS / std::max (std::hypot (pixel.x (), pixel.y ()), 1e-9);

    if (space && (!camera || !ray)) {
	return hits;
    }

    for (const json& object : listField (m_project->scene ().root (), "objects")) {
	if (!object.contains ("path") || !object["path"].is_object () || !shownOf (object)) {
	    continue;
	}

	const int id = intField (object, "id", -1);
	const glm::dmat4 world = worldMatrix (id);
	const PathSpace shape (space ? *camera * world : world);
	const auto data = PathEdit::read (object["path"]);
	std::optional<double> nearest;
	std::optional<std::pair<QPointF, glm::dvec3>> before;

	for (size_t segment = 0; segment < PathEdit::segmentsOf (data); segment++) {
	    for (int step = segment == 0 ? 0 : 1; step <= STEPS; step++) {
		const glm::vec3 place = PathEdit::pointOf (data, segment, static_cast<float> (step) / STEPS);

		if (!shape.shows (place)) {
		    before.reset ();

		    continue;
		}

		const std::pair now { shape.toScene (place), glm::dvec3 (world * glm::dvec4 (place, 1.0)) };

		if (before) {
		    const QPointF along = now.first - before->first;
		    const QPointF from = point - before->first;
		    const double length = QPointF::dotProduct (along, along);
		    const double share
			= length > 0.0 ? std::clamp (QPointF::dotProduct (from, along) / length, 0.0, 1.0) : 0.0;
		    const QPointF off = from - along * share;

		    if (std::hypot (off.x (), off.y ()) <= reach) {
			const glm::dvec3 met = glm::mix (before->second, now.second, share);
			const double distance = ray ? glm::dot (met - ray->from, ray->along) : -met.z;

			nearest = std::min (nearest.value_or (distance), distance);
		    }
		}

		before = now;
	    }
	}

	if (nearest) {
	    hits.push_back ({ id, *nearest, false });
	}
    }

    return hits;
}

// where a layer is while the gizmo is dragged: the change happens in the scene, before the layer's parent
glm::dmat4 EditorWindow::draggedPlace (int id) const {
    const glm::dmat4 world = worldMatrix (id);

    if (const auto selected = selectedLayerIds ();
	!m_spaceDrag || std::find (selected.begin (), selected.end (), id) == selected.end ()) {
	return world;
    }

    const glm::dmat4 to = glm::translate (glm::dmat4 (1.0), m_spaceDrag->origin);
    const glm::dmat4 from = glm::translate (glm::dmat4 (1.0), -m_spaceDrag->origin);
    const double by = m_spaceDrag->now - m_spaceDrag->from;

    switch (m_spaceDrag->kind) {
	case ViewportWidget::SpacePart::Move:
	    return glm::translate (glm::dmat4 (1.0), m_spaceDrag->along * by) * world;
	case ViewportWidget::SpacePart::Turn:
	    return to * glm::rotate (glm::dmat4 (1.0), by, m_spaceDrag->along) * from * world;
	default:
	    {
		glm::dvec3 factor (1.0);

		factor[m_spaceDrag->axis] = m_spaceDrag->now / m_spaceDrag->from;

		return world * glm::scale (glm::dmat4 (1.0), factor);
	    }
    }
}

std::optional<ViewportWidget::SpaceGizmo> EditorWindow::spaceGizmo () const {
    constexpr double PIXELS = 90.0;
    constexpr int RING = 48;

    using Part = ViewportWidget::SpacePart;

    if (m_project == nullptr || m_selected < 0 || !scenePerspective ()
	|| m_project->scene ().object (m_selected) == nullptr) {
	return std::nullopt;
    }

    const auto camera = cameraMatrix ();

    if (!camera) {
	return std::nullopt;
    }

    const auto shown = [&camera] (const glm::dvec3& place) -> std::optional<QPointF> {
	const glm::dvec4 at = *camera * glm::dvec4 (place, 1.0);

	return at.w > 1e-3 ? std::optional (QPointF (at.x / at.w, at.y / at.w)) : std::nullopt;
    };
    const glm::dmat4 world = draggedPlace (m_selected);
    const auto moved = movedLayers ();
    const auto selected = selectedLayerIds ();
    glm::dvec3 origin (world[3]);
    ViewportWidget::SpaceGizmo gizmo;

    if (moved.size () > 1) {
	origin = m_spaceDrag ? m_spaceDrag->origin : movedMiddle ();

	if (m_spaceDrag && m_spaceDrag->kind == Part::Move) {
	    origin += m_spaceDrag->along * (m_spaceDrag->now - m_spaceDrag->from);
	}
    }

    for (const auto& box : layerBoxes (&selected)) {
	const glm::dmat4 at = draggedPlace (box.id);

	for (int corner = 0; corner < 8; corner++) {
	    for (int axis = 0; axis < 3; axis++) {
		if ((corner & 1 << axis) != 0) {
		    continue;
		}

		glm::dvec3 from;

		for (int i = 0; i < 3; i++) {
		    from[i] = (corner & 1 << i) != 0 ? box.high[i] : box.low[i];
		}

		glm::dvec3 to = from;

		to[axis] = box.high[axis];

		const auto a = shown (glm::dvec3 (at * glm::dvec4 (from, 1.0)));
		const auto b = shown (glm::dvec3 (at * glm::dvec4 (to, 1.0)));

		if (a && b) {
		    gizmo.box.emplace_back (*a, *b);
		}
	    }
	}
    }

    const glm::dvec4 middle = *camera * glm::dvec4 (origin, 1.0);

    if (middle.w <= 1e-3 || (m_form != nullptr && m_form->locked ())) {
	return gizmo;
    }

    const glm::dvec3 distance ((*camera)[0].w, (*camera)[1].w, (*camera)[2].w);
    const glm::dvec3 right
	= glm::dvec3 ((*camera)[0].x, (*camera)[1].x, (*camera)[2].x) - distance * (sceneSize ().width () / 2.0);
    const double pixels = m_viewport->sceneRect ().width () / std::max (1, sceneSize ().width ());
    const double length = PIXELS * middle.w / std::max (1e-9, glm::length (right) * pixels);
    const auto tool = m_viewport->gizmo ();

    for (int axis = 0; axis < 3; axis++) {
	glm::dvec3 along (0.0);

	along[axis] = 1.0;

	if (tool == ViewportWidget::Gizmo::Scale) {
	    const glm::dvec3 own (world[axis]);

	    if (!(glm::length (own) > 0.0)) {
		continue;
	    }

	    along = glm::normalize (own);
	}

	if (tool != ViewportWidget::Gizmo::Rotate) {
	    const auto from = shown (origin);
	    const auto to = shown (origin + along * length);

	    if (from && to) {
		gizmo.parts.push_back (
		    { tool == ViewportWidget::Gizmo::Scale ? Part::Scale : Part::Move, axis, QPolygonF { *from, *to } }
		);
	    }
	}

	if (tool == ViewportWidget::Gizmo::Rotate || tool == ViewportWidget::Gizmo::Multi) {
	    const auto [first, second] = WallpaperEngine::Editor::SceneView::acrossAxis (along);
	    QPolygonF ring;

	    for (int i = 0; i <= RING; i++) {
		const double angle = 2.0 * M_PI * i / RING;

		if (const auto at
		    = shown (origin + (first * std::cos (angle) + second * std::sin (angle)) * length * 0.7)) {
		    ring << *at;
		}
	    }

	    gizmo.parts.push_back ({ Part::Turn, axis, ring });
	}
    }

    return gizmo;
}

bool EditorWindow::pressOnSpaceGizmo (QPointF point) {
    namespace SceneView = WallpaperEngine::Editor::SceneView;

    m_spaceDrag.reset ();

    const int found = m_viewport->spacePartAt (m_viewport->toWidget (point));
    const auto ray = found >= 0 ? rayUnder (point) : std::nullopt;

    if (!ray) {
	return false;
    }

    const auto& part = m_viewport->shownSpaceGizmo ()->parts[static_cast<size_t> (found)];
    const glm::dmat4 world = worldMatrix (m_selected);
    SpaceDrag drag { m_selected, part.axis, part.kind, glm::dvec3 (world[3]), glm::dvec3 (0.0) };

    if (movedLayers ().size () > 1) {
	drag.origin = movedMiddle ();
    }

    if (part.kind == ViewportWidget::SpacePart::Scale) {
	drag.along = glm::normalize (glm::dvec3 (world[part.axis]));
    } else {
	drag.along[part.axis] = 1.0;
    }

    const auto from = part.kind == ViewportWidget::SpacePart::Turn
	? SceneView::aroundAxis (*ray, drag.origin, drag.along)
	: SceneView::alongAxis (*ray, drag.origin, drag.along);

    if (!from || (part.kind == ViewportWidget::SpacePart::Scale && std::abs (*from) < 1e-9)) {
	return false;
    }

    drag.from = drag.now = *from;
    m_spaceDrag = drag;

    return true;
}

void EditorWindow::dragSpace (QPointF point, bool commit) {
    namespace SceneView = WallpaperEngine::Editor::SceneView;

    using Part = ViewportWidget::SpacePart;

    if (const auto ray = rayUnder (point)) {
	const auto now = m_spaceDrag->kind == Part::Turn
	    ? SceneView::aroundAxis (*ray, m_spaceDrag->origin, m_spaceDrag->along)
	    : SceneView::alongAxis (*ray, m_spaceDrag->origin, m_spaceDrag->along);

	if (now) {
	    m_spaceDrag->now
		= m_spaceDrag->kind == Part::Scale && *now / m_spaceDrag->from < 0.01 ? m_spaceDrag->from * 0.01 : *now;
	}
    }

    if (!commit) {
	updateSpaceGizmo ();

	return;
    }

    const SpaceDrag drag = *m_spaceDrag;
    const glm::dmat4 world = worldMatrix (drag.id);
    const glm::dmat4 moved = draggedPlace (drag.id);
    const json* object = m_project->scene ().object (drag.id);

    m_spaceDrag.reset ();

    if (object == nullptr || m_pressedAt == point || std::abs (glm::determinant (world)) < 1e-300) {
	updateSelectionOutline ();

	return;
    }

    if (movedLayers ().size () > 1 && drag.kind != Part::Scale) {
	changeSelected (moved * glm::inverse (world));

	return;
    }

    // world = parent * own, so the parent is what the own place leaves of it
    const glm::dmat4 own = placeOf (*object);
    const glm::dmat4 local = own * glm::inverse (world) * moved;
    glm::dvec3 value;
    const char* key = "origin";

    if (drag.kind == Part::Move) {
	value = glm::dvec3 (local[3]);
    } else if (drag.kind == Part::Scale) {
	key = "scale";
	value = scaleOf (*object);
	value[drag.axis] *= drag.now / drag.from;

	if (selectedLayerIds ().size () > 1) {
	    forSelectedLayers ([this, &drag] {
		const json& layer = *selectedLayer ();
		glm::dvec3 own = scaleOf (layer);

		if (boolField (layer, "locktransforms")) {
		    return;
		}

		own[drag.axis] *= drag.now / drag.from;
		m_project->scene ().setValue (
		    m_selected, "scale", PropertyEditors::formatVector ({ own.x, own.y, own.z })
		);
	    });

	    return;
	}
    } else {
	const glm::dvec3 scale = scaleOf (*object);
	glm::dmat4 turned (1.0);

	for (int axis = 0; axis < 3; axis++) {
	    turned[axis]
		= glm::dvec4 (glm::normalize (glm::dvec3 (local[axis]) * (scale[axis] < 0.0 ? -1.0 : 1.0)), 0.0);
	}

	key = "angles";
	glm::extractEulerAngleZYX (turned, value.z, value.y, value.x);
    }

    m_project->scene ().setValue (drag.id, key, PropertyEditors::formatVector ({ value.x, value.y, value.z }));
    rebuildObjects ();
}

int EditorWindow::addPath () {
    const QSize scene = sceneSize ();
    json object = WallpaperEngine::Editor::ObjectTemplates::transformLayer (
	"Path", scene.width () / 2.0f + static_cast<float> (m_viewport->eye ().x ()),
	scene.height () / 2.0f + static_cast<float> (m_viewport->eye ().y ())
    );

    if (scenePerspective ()) {
	const QVector3D focus = viewFocus ();

	object["origin"] = PropertyEditors::formatVector ({ focus.x (), focus.y (), focus.z () });
    }

    object["path"] = PathEdit::create (scenePerspective ());

    const int id = addObject (object);

    if (id >= 0 && !scenePerspective ()) {
	editPath (PropertyForm::PathAction::Edit, -1);
    }

    return id;
}

const json* EditorWindow::selectedPath () const {
    const json* object = selectedLayer ();

    return object != nullptr && object->contains ("path") ? &(*object)["path"] : nullptr;
}

bool EditorWindow::pathEditing () const { return m_pathObject >= 0 && m_pathObject == m_selected; }

bool EditorWindow::editPath (PropertyForm::PathAction action, int point) {
    using Action = PropertyForm::PathAction;

    const json* current = selectedPath ();

    if (current == nullptr || m_form->locked ()) {
	return false;
    }

    if (action == Action::Edit) {
	m_pathObject = pathEditing () ? -1 : m_selected;
	m_pathPoint = pathEditing () ? static_cast<int> (PathEdit::read (*current).points.size ()) - 1 : -1;
	rebuildProperties ();

	return true;
    }

    if (action == Action::Select) {
	m_pathPoint = point;
	rebuildProperties ();

	return true;
    }

    if (action == Action::Animate) {
	// Cancel leaves a path that was not animated as it was
	json animated = *current;

	if (PathEdit::animate (animated).empty ()) {
	    return false;
	}

	if (const auto edited = TimelineDialog::askPath (this, animated); edited && *edited != *selectedPath ()) {
	    m_project->scene ().setProperty (m_selected, "path", *edited);
	    rebuildProperties ();
	    updateActions ();
	    schedulePreview ();
	}

	return true;
    }

    json path = *current;
    const auto index = static_cast<size_t> (std::max (0, point));
    bool changed = false;

    switch (action) {
	case Action::Remove:
	    changed = PathEdit::remove (path, index);
	    m_pathPoint = std::min (m_pathPoint, static_cast<int> (PathEdit::read (path).points.size ()) - 1);
	    break;
	case Action::CycleMode:
	    changed = PathEdit::cycleMode (path, index);
	    break;
	case Action::ResetHandles:
	    changed = PathEdit::resetHandles (path, index, scenePerspective ());
	    break;
	case Action::ToggleClosed:
	    PathEdit::toggleClosed (path);
	    changed = true;
	    break;
	case Action::RemoveAnimation:
	    changed = PathEdit::removeAnimation (path);
	    break;
	case Action::Reverse:
	    changed = PathEdit::reverse (path);

	    if (changed && m_pathPoint >= 0) {
		m_pathPoint = static_cast<int> (PathEdit::read (path).points.size ()) - 1 - m_pathPoint;
	    }

	    break;
	default:
	    break;
    }

    return changed && setPropertyValue ("path", path);
}

bool EditorWindow::setPathVector (int point, int part, const QString& text) {
    const json* current = selectedPath ();
    const auto value = PropertyEditors::parseVector (text.toStdString ());

    if (current == nullptr || m_form->locked () || point < 0 || !value || value->size () != 3) {
	rebuildProperties ();

	return false;
    }

    json path = *current;
    const glm::vec3 vector (
	static_cast<float> ((*value)[0]), static_cast<float> ((*value)[1]), static_cast<float> ((*value)[2])
    );

    return PathEdit::move (path, static_cast<size_t> (point), static_cast<PathEdit::Part> (part), vector)
	&& setPropertyValue ("path", path);
}

bool EditorWindow::pressOnPath (QPointF point) {
    m_pathDrag.reset ();

    const json* current = selectedPath ();

    if (!pathEditing () || current == nullptr || m_form->locked ()) {
	return false;
    }

    const auto found = pathSpace ();

    if (!found) {
	return false;
    }

    const PathSpace& space = *found;
    const auto data = PathEdit::read (*current);
    const QPointF at = m_viewport->toWidget (point);
    const int count = static_cast<int> (data.points.size ());
    const auto shown = [&] (const glm::vec3& place) {
	return space.shows (place) ? m_viewport->toWidget (space.toScene (place)) : HIDDEN;
    };

    m_pathDraft = *current;

    if (m_pathPoint >= 0 && m_pathPoint < count) {
	const auto& selected = data.points[static_cast<size_t> (m_pathPoint)];

	if (selected.mode == 1 || selected.mode == 2) {
	    for (const auto& [part, handle] : { std::pair { PathEdit::Part::Outgoing, selected.outgoing },
						std::pair { PathEdit::Part::Incoming, selected.incoming } }) {
		if (near (shown (selected.position + handle), at)) {
		    m_pathDrag = PathDrag { m_pathPoint, static_cast<int> (part) };

		    return true;
		}
	    }
	}
    }

    for (int index = 0; index < count; index++) {
	if (!near (shown (data.points[static_cast<size_t> (index)].position), at)) {
	    continue;
	}

	if (!data.closed && count > 2
	    && ((m_pathPoint == 0 && index == count - 1) || (m_pathPoint == count - 1 && index == 0))) {
	    PathEdit::toggleClosed (m_pathDraft);
	    m_pathPoint = index;

	    return setPropertyValue ("path", m_pathDraft);
	}

	m_pathPoint = index;
	m_pathDrag = PathDrag { index, static_cast<int> (PathEdit::Part::Position) };
	rebuildProperties ();

	return true;
    }

    std::optional<size_t> added;
    std::optional<PathEdit::Hit> hit;

    for (size_t segment = 0; segment < PathEdit::segmentsOf (data); segment++) {
	for (int step = 1; step < 64; step++) {
	    const float t = static_cast<float> (step) / 64.0f;
	    const QPointF away = shown (PathEdit::pointOf (data, segment, t)) - at;
	    const auto distance = static_cast<float> (std::hypot (away.x (), away.y ()));

	    if (distance <= 9.0f && (!hit || distance < hit->distance)) {
		hit = PathEdit::Hit { segment, t, distance };
	    }
	}
    }

    const auto flat = scenePerspective () ? std::nullopt : space.toPath (point);

    if (const auto exact = flat ? PathEdit::nearest (data, *flat) : std::nullopt;
	exact && near (shown (PathEdit::pointOf (data, exact->segment, exact->t)), at)) {
	hit = exact;
    }

    if (hit) {
	added = PathEdit::split (m_pathDraft, hit->segment, hit->t);
    } else if (count < 2 || m_pathPoint == 0 || m_pathPoint == count - 1) {
	const bool atStart = count > 1 && m_pathPoint == 0;
	const float z = count > 0 ? data.points[atStart ? 0 : static_cast<size_t> (count) - 1].position.z : 0.0f;

	if (const auto place = space.toPath (point, z)) {
	    added = PathEdit::extend (m_pathDraft, *place, atStart);
	}
    }

    if (added) {
	m_pathPoint = static_cast<int> (*added);
	setPropertyValue ("path", m_pathDraft);
    }

    return true;
}

void EditorWindow::dragPath (QPointF point, bool finished) {
    if (!m_pathDrag || selectedPath () == nullptr) {
	return;
    }

    const auto space = pathSpace ();
    const auto data = PathEdit::read (*selectedPath ());
    const auto index = static_cast<size_t> (m_pathDrag->point);

    if (index >= data.points.size () || !space) {
	m_pathDrag.reset ();

	return;
    }

    const auto part = static_cast<PathEdit::Part> (m_pathDrag->part);
    const auto& held = data.points[index];
    const glm::vec3 offset = part == PathEdit::Part::Position ? glm::vec3 (0.0f)
	: part == PathEdit::Part::Incoming                    ? held.incoming
							      : held.outgoing;
    const auto place = space->toPath (point, held.position.z + offset.z);

    if (!place) {
	if (finished) {
	    m_pathDrag.reset ();
	    updateSelectionOutline ();
	}

	return;
    }

    glm::vec3 value = *place;

    if (part != PathEdit::Part::Position) {
	value -= held.position;
	value.z = offset.z;
    }

    m_pathDraft = *selectedPath ();

    if (m_pathDrag->moved || !finished) {
	PathEdit::move (m_pathDraft, index, part, value);
	m_pathDrag->moved = true;
    }

    if (!finished) {
	showPaths ();

	return;
    }

    const bool moved = m_pathDrag->moved;

    m_pathDrag.reset ();

    if (moved && m_pathDraft != *selectedPath ()) {
	setPropertyValue ("path", m_pathDraft);
    }
}

void EditorWindow::showPaths () {
    std::vector<ViewportWidget::PathView> views;

    const json* path = selectedPath ();

    if (const auto space = path != nullptr ? pathSpace () : std::nullopt) {
	const auto data = PathEdit::read (m_pathDrag ? m_pathDraft : *path);
	ViewportWidget::PathView view;

	view.editing = pathEditing ();
	view.selected = m_pathPoint;

	for (size_t segment = 0; segment < PathEdit::segmentsOf (data); segment++) {
	    for (int step = segment == 0 ? 0 : 1; step <= 32; step++) {
		const glm::vec3 place = PathEdit::pointOf (data, segment, static_cast<float> (step) / 32.0f);

		if (space->shows (place)) {
		    view.curve.push_back (space->toScene (place));
		} else if (!view.curve.empty ()) {
		    // the curve goes behind the camera: the part so far is a line of its own
		    ViewportWidget::PathView part;

		    part.editing = view.editing;
		    part.curve = std::exchange (view.curve, {});
		    views.push_back (std::move (part));
		}
	    }
	}

	for (const auto& point : data.points) {
	    view.points.push_back (space->shows (point.position) ? space->toScene (point.position) : HIDDEN);
	}

	if (view.editing && m_pathPoint >= 0 && m_pathPoint < static_cast<int> (data.points.size ())) {
	    const auto& point = data.points[static_cast<size_t> (m_pathPoint)];

	    if ((point.mode == 1 || point.mode == 2) && space->shows (point.position)) {
		for (const glm::vec3& handle : { point.incoming, point.outgoing }) {
		    if (space->shows (point.position + handle)) {
			view.handles.emplace_back (
			    space->toScene (point.position), space->toScene (point.position + handle)
			);
		    }
		}
	    }
	}

	views.push_back (std::move (view));
    }

    m_viewport->setPathViews (std::move (views));
}

bool EditorWindow::setPathConnection (int layerId) { return setLayerConnection ("path", 0, layerId); }

bool EditorWindow::followsClosedPath (int id, const QString& key) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr) {
	return false;
    }

    const char* const source = key == "pathdeformprogress" ? "pathdeformsource" : "pathsource";
    const int fallback = key == "pathdeformprogress" ? -1 : intField (*object, "parent", -1);
    const int chosen = intField (*object, source, 0);
    const json* path = m_project->scene ().object (chosen > 0 ? chosen : fallback);

    return path != nullptr && path->contains ("path") && boolField ((*path)["path"], "closed");
}

bool EditorWindow::animatePathProgress (int id, const QString& key, const PathEdit::Travel& travel) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;
    const json animation = PathEdit::travelAnimation (travel);
    const std::string name = key.toStdString ();

    if (object == nullptr || animation.is_null ()) {
	return false;
    }

    const json before = *object;
    json changed = before;

    PathEdit::detachClocks (changed, name);

    if (!changed.contains (name)) {
	changed[name] = WallpaperEngine::Editor::PanelSchema::defaultsOf (
	    "layer", key == "pathprogress" ? "follow" : "deform"
	)[name];
    }

    const UndoStep step (m_project->scene ());

    for (const auto& [other, value] : changed.items ()) {
	if (!before.contains (other) || value != before[other]) {
	    m_project->scene ().setProperty (id, other, value);
	}
    }

    const bool set = setPropertyAnimation (id, key, animation);

    schedulePreview ();

    return set;
}

void EditorWindow::askPathAnimation (const QString& key) {
    QDialog window (this);
    auto* form = new QFormLayout (&window);
    auto* seconds = new QDoubleSpinBox;
    auto* playback = new QComboBox;
    auto* direction = new QComboBox;
    auto* movement = new QComboBox;
    auto* hint = new QLabel ("Time for one traversal. Back and forth takes twice as long.");

    window.setWindowTitle (key == "pathprogress" ? "Animate path following" : "Animate path deformation");
    hint->setWordWrap (true);
    seconds->setRange (0.01, 1000000.0);
    seconds->setDecimals (2);
    seconds->setValue (5.0);
    playback->addItem ("Once", "single");
    playback->addItem ("Loop", "loop");
    playback->addItem ("Back and forth", "mirror");
    playback->setCurrentIndex (followsClosedPath (m_selected, key) ? 1 : 2);
    direction->addItems ({ "Forward", "Reverse" });
    movement->addItems ({ "Constant speed", "Ease in/out" });
    form->addRow (hint);
    form->addRow ("Travel time (seconds)", seconds);
    form->addRow ("Playback", playback);
    form->addRow ("Direction", direction);
    form->addRow ("Movement", movement);
    form->addRow (okCancelBox (&window));

    if (window.exec () == QDialog::Accepted) {
	animatePathProgress (
	    m_selected, key,
	    { seconds->value (), playback->currentData ().toString ().toStdString (), direction->currentIndex () == 1,
	      movement->currentIndex () == 1 }
	);
    }
}

// tools/wecompare/probes/path_choices.py: the choices of <folder>/choices.json made one after the other, the scene
// written after each
bool runPathCase (EditorWindow& window, const std::filesystem::path& folder) {
    QString error;

    if (!window.openFolder (folder, &error)) {
	std::cerr << "path case: " << error.toStdString () << std::endl;

	return false;
    }

    std::ifstream file (folder / "choices.json");
    const json choices = json::parse (file, nullptr, false);

    if (!choices.is_array ()) {
	std::cerr << "path case: no choices.json" << std::endl;

	return false;
    }

    for (const json& choice : choices) {
	const int layer = intField (choice, "layer", -1);
	const std::string key = choice.value ("key", "");
	const json value = choice.value ("value", json ());

	window.selectObject (layer);

	const bool made = key == "attachment"
	    ? window.setAttachment (layer, value.is_string () ? QString::fromStdString (value.get<std::string> ()) : "")
	    : key != "parent"  ? window.setPropertyValue (QString::fromStdString (key), value)
	    : value.is_null () ? window.detachFromParent (layer)
			       : window.attachToParent (layer, value.get<int> ());

	if (!made) {
	    std::cout << "refused: " << choice.dump () << std::endl;
	}

	std::ofstream (folder / (choice.value ("name", "") + ".json")) << window.project ()->scene ().root ().dump (1);
    }

    return true;
}
}
