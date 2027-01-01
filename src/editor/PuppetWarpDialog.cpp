#include "PuppetWarpDialog.h"

#include "AppearancesDialog.h"
#include "ClipsDialog.h"
#include "EditorTheme.h"
#include "MaskPaintDialog.h"
#include "ShapesDialog.h"
#include "TopologyDialog.h"

#include "EditorHelpers.h"
#include "IkConstraintBox.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetDepth.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include "WallpaperEngine/Editor/AssetJson.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <optional>

using WallpaperEngine::Editor::hasInteger;

namespace Editor {
namespace {
    constexpr int IK_TWO_LIMBS = 7;
    constexpr int IK_ROPE = 8;
    constexpr int IK_CONSTRAINED = 9;

    const std::vector<std::string> PHYSICS_PRESETS = { "",
						       "bouncyrotation",
						       "bouncyposition",
						       "gravityrotation",
						       "gravityposition",
						       "dragrotation",
						       "dragposition",
						       "ik2limbs",
						       "ikrope4",
						       "ikconstrained" };
}

using namespace WallpaperEngine::Editor;
using nlohmann::json;

class JointCanvas : public QWidget {
public:
    explicit JointCanvas (QImage picture) : m_picture (std::move (picture)) {
	setMouseTracking (true);
	setMinimumSize (480, 480);
    }

    std::vector<QPointF> joints;
    std::vector<int> parents;
    int selected = -1;
    std::vector<int> presets;
    std::vector<int> responses;
    std::vector<json> extras;
    std::vector<int> boneIds;
    std::vector<std::string> names;
    std::vector<std::array<double, 3>> angles;
    // empty for a picture that is the puppet as it stands
    std::vector<Editor::PuppetWarpDialog::Settings::Placed> placed;
    std::function<void ()> jointMoved;
    // a drag is over: the joint and where it was before
    std::function<void (size_t joint, QPointF from)> jointDropped;
    // the new number of every joint, -1 for a removed one
    std::function<void (const std::vector<int>&)> renumbered;
    std::vector<std::vector<std::pair<int, std::string>>> rules;
    const WallpaperEngine::Editor::PuppetWeightEditor* weights = nullptr;
    const std::vector<float>* depth = nullptr;
    float depthRange = 1.0f;
    WallpaperEngine::Editor::PuppetView* view = nullptr;
    const std::vector<std::array<float, 2>>* depthPositions = nullptr;
    bool shading = false;
    int wireframeOpacity = 10;
    std::set<int> hiddenIslands;
    std::function<void (QPointF pixel)> dab;
    std::function<void ()> strokeStarted;
    std::function<void ()> selectionChanged;
    std::function<void (QPointF pixel)> jointWanted;
    std::function<void (int joint)> jointUnwanted;
    int brushSize = 40;

    void addJoint (QPointF pixel) {
	parents.push_back (joints.empty () ? -1 : (selected >= 0 ? selected : static_cast<int> (joints.size ()) - 1));
	joints.push_back (pixel);
	presets.push_back (0);
	responses.push_back (67);
	extras.push_back (json::object ());
	boneIds.push_back (0);
	names.emplace_back ();
	angles.push_back ({ 0.0, 0.0, 0.0 });
	rules.emplace_back ();

	if (!placed.empty ()) {
	    const auto& above = placed[static_cast<size_t> (std::max (0, parents.back ()))];

	    placed.push_back ({ .shift = above.shift, .priority = above.priority });
	}

	selected = static_cast<int> (joints.size ()) - 1;

	if (selectionChanged) {
	    selectionChanged ();
	}

	update ();
    }

    void removeBranch (int index) {
	if (index <= 0 || static_cast<size_t> (index) >= joints.size ()) {
	    return;
	}

	std::vector<bool> gone (joints.size (), false);

	gone[static_cast<size_t> (index)] = true;

	for (size_t i = static_cast<size_t> (index) + 1; i < joints.size (); i++) {
	    gone[i] = parents[i] >= 0 && gone[static_cast<size_t> (parents[i])];
	}

	std::vector<int> newPosition (joints.size (), -1);
	std::vector<QPointF> keptJoints;
	std::vector<int> keptParents;
	std::vector<int> keptPresets;
	std::vector<int> keptResponses;
	std::vector<json> keptExtras;
	std::vector<int> keptIds;
	std::vector<std::string> keptNames;
	std::vector<std::array<double, 3>> keptAngles;
	std::vector<Editor::PuppetWarpDialog::Settings::Placed> keptPlaced;
	std::vector<std::vector<std::pair<int, std::string>>> keptRules;

	for (size_t i = 0; i < joints.size (); i++) {
	    if (gone[i]) {
		continue;
	    }

	    newPosition[i] = static_cast<int> (keptJoints.size ());
	    keptJoints.push_back (joints[i]);
	    keptPresets.push_back (presets[i]);
	    keptResponses.push_back (responses[i]);
	    keptExtras.push_back (extras[i]);
	    keptIds.push_back (boneIds[i]);
	    keptNames.push_back (names[i]);
	    keptAngles.push_back (angles[i]);

	    if (!placed.empty ()) {
		keptPlaced.push_back (placed[i]);
	    }

	    keptRules.push_back (rules[i]);
	    keptParents.push_back (parents[i] < 0 ? -1 : newPosition[static_cast<size_t> (parents[i])]);
	}

	if (keptJoints.size () < 2) {
	    return;
	}

	joints = keptJoints;
	parents = keptParents;
	presets = keptPresets;
	responses = keptResponses;
	extras = keptExtras;
	boneIds = keptIds;
	names = keptNames;
	angles = keptAngles;
	placed = keptPlaced;

	for (auto& list : keptRules) {
	    std::vector<std::pair<int, std::string>> kept;

	    for (const auto& [target, mode] : list) {
		if (target >= 0 && static_cast<size_t> (target) < newPosition.size ()
		    && newPosition[static_cast<size_t> (target)] >= 0) {
		    kept.emplace_back (newPosition[static_cast<size_t> (target)], mode);
		}
	    }

	    list = kept;
	}

	rules = keptRules;
	selected = -1;

	if (renumbered) {
	    renumbered (newPosition);
	}

	if (selectionChanged) {
	    selectionChanged ();
	}

	update ();
    }

    [[nodiscard]] QRectF area () const {
	const double scale = std::min (
	    static_cast<double> (width ()) / m_picture.width (), static_cast<double> (height ()) / m_picture.height ()
	);

	return { (width () - m_picture.width () * scale) / 2.0, (height () - m_picture.height () * scale) / 2.0,
		 m_picture.width () * scale, m_picture.height () * scale };
    }

    [[nodiscard]] QPointF toPicture (QPointF widgetPoint) const {
	const QRectF box = area ();
	const double scale = box.width () / m_picture.width ();

	return { (widgetPoint.x () - box.left ()) / scale, (widgetPoint.y () - box.top ()) / scale };
    }

    [[nodiscard]] QPointF toWidget (QPointF pixel) const {
	const QRectF box = area ();
	const double scale = box.width () / m_picture.width ();

	return { box.left () + pixel.x () * scale, box.top () + pixel.y () * scale };
    }

    [[nodiscard]] int jointNear (QPointF widgetPoint) const {
	for (size_t i = 0; i < joints.size (); i++) {
	    const QPointF at = toWidget (joints[i]);

	    if (std::hypot (at.x () - widgetPoint.x (), at.y () - widgetPoint.y ()) <= 9.0) {
		return static_cast<int> (i);
	    }
	}

	return -1;
    }

    // the bone constraints window's three kinds of bone: 0 on no IK chain (the regular
    // presets), 1 the end bone of a chain (all of them), 2 a bone between the end and the root of a chain (Not
    // simulated or Inverse kinematics constrained only, the window's "ikIntermediate" mode), 3 the root of a chain (no
    // constraints button at all) the Limb depth of a bone that ends an IK chain (-1 for one that does not): the IK
    // preset or the Kinematic chain mode, the window's Limb depth over the preset's
    [[nodiscard]] int ikDepth (size_t i) const {
	if (i >= presets.size ()) {
	    return -1;
	}

	bool on = presets[i] == IK_TWO_LIMBS || presets[i] == IK_ROPE;

	if (i < extras.size () && extras[i].contains ("ik") && extras[i]["ik"].is_boolean ()) {
	    on = extras[i]["ik"].get<bool> ();
	}

	if (!on) {
	    return -1;
	}

	int levels = presets[i] == IK_ROPE ? 4 : 2;

	if (i < extras.size () && extras[i].contains ("ikd") && extras[i]["ikd"].is_number ()) {
	    levels = std::max (extras[i]["ikd"].get<int> (), 1);
	}

	return levels;
    }

    [[nodiscard]] int chainRole (int joint) const {
	std::vector<bool> member (joints.size (), false);
	std::vector<bool> end (joints.size (), false);

	for (size_t i = 0; i < joints.size () && i < presets.size (); i++) {
	    const int reach = ikDepth (i);

	    if (reach < 0) {
		continue;
	    }

	    end[i] = true;

	    int at = static_cast<int> (i);

	    for (int step = 0; at != -1 && step <= reach; step++, at = parents[static_cast<size_t> (at)]) {
		member[static_cast<size_t> (at)] = true;
	    }
	}

	if (joint < 0 || static_cast<size_t> (joint) >= joints.size () || !member[static_cast<size_t> (joint)]) {
	    return 0;
	}

	if (end[static_cast<size_t> (joint)]) {
	    return 1;
	}

	const int up = parents[static_cast<size_t> (joint)];

	return up >= 0 && member[static_cast<size_t> (up)] ? 2 : 3;
    }

    void clampToPicture (QPointF& pixel) const {
	pixel.setX (std::clamp (pixel.x (), 0.0, static_cast<double> (m_picture.width ())));
	pixel.setY (std::clamp (pixel.y (), 0.0, static_cast<double> (m_picture.height ())));
    }

    [[nodiscard]] std::vector<std::array<uint32_t, 3>> shownFaces () const {
	std::vector<std::array<uint32_t, 3>> shown = weights->faces ();

	if (hiddenIslands.empty ()) {
	    return shown;
	}

	PuppetMesh::Mesh mesh { .points = weights->points () };

	for (const auto& face : shown) {
	    mesh.faces.emplace_back (face.begin (), face.end ());
	}

	const std::vector<int> piece = PuppetMesh::pieces (mesh).first;

	std::erase_if (shown, [&] (const auto& face) { return hiddenIslands.contains (piece[face[0]]); });

	return shown;
    }

    void drawTurnedMesh (QPainter& painter) {
	const auto faces = shownFaces ();
	const auto& points = depthPositions != nullptr && depthPositions->size () == depth->size ()
	    ? *depthPositions
	    : weights->points ();
	auto world = WallpaperEngine::Editor::worldPositions (view->view, points, *depth);
	std::vector<bool> behind (world.size (), false);

	for (size_t i = 0; i < world.size (); i++) {
	    const auto seen = view->seen (world[i]);

	    behind[i] = !seen;
	    world[i] = seen.value_or (world[i]);
	}

	using WallpaperEngine::Editor::Vec3;
	const std::vector<Vec3> normals = shading
	    ? WallpaperEngine::Editor::vertexNormals (points, *depth, weights->faces ())
	    : std::vector<Vec3> {};
	std::vector<size_t> order (faces.size ());

	for (size_t i = 0; i < order.size (); i++) {
	    order[i] = i;
	}

	const auto zOf = [&] (size_t face) {
	    const auto& f = faces[face];

	    return world[f[0]][2] + world[f[1]][2] + world[f[2]][2];
	};

	std::sort (order.begin (), order.end (), [&] (size_t a, size_t b) { return zOf (a) < zOf (b); });

	const auto at = [&] (uint32_t vertex) {
	    return toWidget (
		{ world[vertex][0] + m_picture.width () / 2.0, m_picture.height () / 2.0 - world[vertex][1] }
	    );
	};

	painter.setPen (QPen (QColor (255, 255, 255, shading ? wireframeOpacity * 255 / 100 : 40), 1));

	for (const size_t index : order) {
	    const auto& face = faces[index];

	    if (behind[face[0]] || behind[face[1]] || behind[face[2]]) {
		continue;
	    }

	    if (shading) {
		Vec3 sum { 0, 0, 0 };

		for (const uint32_t vertex : face) {
		    for (int row = 0; row < 3; row++) {
			const Vec3 n = normals[vertex];

			sum[static_cast<size_t> (row)] += view->view.at (0, row) * n[0] + view->view.at (1, row) * n[1]
			    + view->view.at (2, row) * n[2];
		    }
		}

		const float grey = WallpaperEngine::Editor::shadingGrey (sum);

		painter.setBrush (QColor::fromRgbF (grey, grey, grey, 0.5));
	    } else {
		const float lift
		    = ((*depth)[face[0]] + (*depth)[face[1]] + (*depth)[face[2]]) / 3.0f / std::max (depthRange, 1e-3f);
		const float t = std::clamp (lift, -1.0f, 1.0f);

		painter.setBrush (
		    t >= 0.0f ? QColor::fromRgbF (0.35f + 0.65f * t, 0.35f + 0.35f * t, 0.35f - 0.3f * t, 0.6)
			      : QColor::fromRgbF (0.35f + 0.3f * t, 0.35f + 0.3f * t, 0.35f - 0.65f * t, 0.6)
		);
	    }

	    painter.drawPolygon (QPolygonF { at (face[0]), at (face[1]), at (face[2]) });
	}
    }

protected:
    void paintEvent (QPaintEvent*) override {
	QPainter painter (this);

	paintBackdrop (painter);

	if (weights != nullptr && depth != nullptr && view != nullptr && depth->size () == weights->points ().size ()) {
	    drawTurnedMesh (painter);
	} else if (weights != nullptr && selected >= 0 && static_cast<size_t> (selected) < weights->boneCount ()) {
	    paintWeightMap (painter);
	}

	paintSkeleton (painter, chainJoints ());

	if (weights != nullptr && m_hover) {
	    painter.setPen (QPen (Qt::white, 1));
	    painter.setBrush (Qt::NoBrush);
	    painter.drawEllipse (*m_hover, brushSize / 2.0, brushSize / 2.0);
	}
    }

    void paintBackdrop (QPainter& painter) {
	const QRectF box = area ();

	painter.fillRect (rect (), QColor (20, 20, 20));

	for (int y = 0; y < box.height (); y += 12) {
	    for (int x = 0; x < box.width (); x += 12) {
		painter.fillRect (
		    QRectF (box.left () + x, box.top () + y, 12, 12) & box,
		    ((x / 12 + y / 12) % 2 == 0) ? QColor (70, 70, 70) : QColor (100, 100, 100)
		);
	    }
	}

	painter.setRenderHint (QPainter::SmoothPixmapTransform);
	painter.drawImage (box, m_picture);
	painter.setRenderHint (QPainter::Antialiasing);
    }

    void paintWeightMap (QPainter& painter) {
	const auto colourOf = [&] (float weight) {
	    const float t = std::clamp (weight, 0.0f, 1.0f);

	    return QColor::fromRgbF (
		std::clamp (2.0f * t - 0.5f, 0.0f, 1.0f), 1.0f - std::abs (2.0f * t - 1.0f),
		std::clamp (1.0f - 2.0f * t, 0.0f, 1.0f), 0.55
	    );
	};
	const auto at = [&] (uint32_t vertex) {
	    const auto& point = weights->points ()[vertex];

	    return toWidget ({ point[0] + m_picture.width () / 2.0, m_picture.height () / 2.0 - point[1] });
	};

	painter.setPen (QPen (QColor (255, 255, 255, 40), 1));

	for (const auto& face : shownFaces ()) {
	    const float average = (weights->weightOf (face[0], static_cast<size_t> (selected))
				   + weights->weightOf (face[1], static_cast<size_t> (selected))
				   + weights->weightOf (face[2], static_cast<size_t> (selected)))
		/ 3.0f;

	    if (depth != nullptr && depth->size () == weights->points ().size ()) {
		const float lift
		    = ((*depth)[face[0]] + (*depth)[face[1]] + (*depth)[face[2]]) / 3.0f / std::max (depthRange, 1e-3f);
		const float t = std::clamp (lift, -1.0f, 1.0f);

		painter.setBrush (
		    t >= 0.0f ? QColor::fromRgbF (0.35f + 0.65f * t, 0.35f + 0.35f * t, 0.35f - 0.3f * t, 0.6)
			      : QColor::fromRgbF (0.35f + 0.3f * t, 0.35f + 0.3f * t, 0.35f - 0.65f * t, 0.6)
		);
	    } else {
		painter.setBrush (colourOf (average));
	    }

	    painter.drawPolygon (QPolygonF { at (face[0]), at (face[1]), at (face[2]) });
	}
    }

    // the weights window greys the bones of IK chains (0.3): an end bone and `ikd` parents
    [[nodiscard]] std::vector<bool> chainJoints () const {
	std::vector<bool> inChain (joints.size (), false);

	if (weights == nullptr) {
	    return inChain;
	}

	for (size_t i = 0; i < joints.size () && i < presets.size (); i++) {
	    const int reach = ikDepth (i);
	    int at = reach >= 0 ? static_cast<int> (i) : -1;

	    for (int step = 0; at != -1 && step <= reach; step++, at = parents[static_cast<size_t> (at)]) {
		inChain[static_cast<size_t> (at)] = true;
	    }
	}

	return inChain;
    }

    void paintSkeleton (QPainter& painter, const std::vector<bool>& inChain) {
	const QColor chainGrey (77, 77, 77);

	for (size_t i = 1; i < joints.size (); i++) {
	    if (parents[i] < 0) {
		continue;
	    }

	    painter.setPen (QPen (
		weights == nullptr ? QColor (120, 255, 120)
		    : inChain[i]   ? chainGrey
				   : PuppetWarpDialog::boneColour (static_cast<int> (i)),
		3
	    ));
	    painter.drawLine (toWidget (joints[static_cast<size_t> (parents[i])]), toWidget (joints[i]));
	}

	for (size_t i = 0; i < joints.size (); i++) {
	    painter.setPen (QPen (Qt::black, 1));
	    painter.setBrush (
		static_cast<int> (i) == selected       ? QColor (255, 255, 255)
		    : weights != nullptr && inChain[i] ? chainGrey
		    : weights != nullptr               ? PuppetWarpDialog::boneColour (static_cast<int> (i))
		    : i == 0                           ? QColor (255, 90, 60)
						       : QColor (255, 190, 40)
	    );
	    painter.drawEllipse (toWidget (joints[i]), i == 0 ? 8.0 : 6.0, i == 0 ? 8.0 : 6.0);
	    painter.setPen (Qt::white);
	    painter.drawText (toWidget (joints[i]) + QPointF (10, -8), QString::number (i));
	}
    }

    void mousePressEvent (QMouseEvent* event) override {
	if (view != nullptr && depth != nullptr && (event->modifiers () & Qt::AltModifier) != 0) {
	    m_camera = event->button ();
	    m_cameraLast = event->position ();

	    return;
	}

	const int near = jointNear (event->position ());

	if (event->button () == Qt::RightButton) {
	    // the brush is out: a joint that goes would take what was painted along
	    if (weights == nullptr && near > 0) {
		jointUnwanted (near);
	    }

	    return;
	}

	if (event->button () != Qt::LeftButton) {
	    return;
	}

	if (near >= 0) {
	    m_dragging = weights != nullptr ? -1 : near;
	    m_pressed = event->position ();
	    m_dragFrom = joints[static_cast<size_t> (near)];
	    selected = near;

	    if (selectionChanged) {
		selectionChanged ();
	    }

	    update ();

	    return;
	}

	if (weights != nullptr) {
	    if (selected >= 0 && dab) {
		m_painting = true;

		if (strokeStarted) {
		    strokeStarted ();
		}

		m_last = event->position ();
		dab (toPicture (event->position ()));
		update ();
	    }

	    return;
	}

	QPointF pixel = toPicture (event->position ());

	if (pixel.x () < 0 || pixel.y () < 0 || pixel.x () > m_picture.width () || pixel.y () > m_picture.height ()) {
	    return;
	}

	jointWanted (pixel);
    }

    void mouseMoveEvent (QMouseEvent* event) override {
	m_hover = event->position ();

	if (m_camera != Qt::NoButton && view != nullptr) {
	    // the original sends the move as a fraction of the viewport, doubled
	    const float dx = static_cast<float> ((event->position ().x () - m_cameraLast.x ()) / width () * 2.0);
	    const float dy = static_cast<float> ((event->position ().y () - m_cameraLast.y ()) / height () * 2.0);

	    if (m_camera == Qt::RightButton) {
		view->pan (dx, dy, view->view);
	    } else {
		view->orbit (dx, dy, view->view);
	    }

	    m_cameraLast = event->position ();
	    update ();

	    return;
	}

	if (m_painting && dab) {
	    const double step = std::max (1.0, brushSize * 0.2);
	    const QPointF now = event->position ();
	    const double length = std::hypot (now.x () - m_last.x (), now.y () - m_last.y ());
	    const int dabs = static_cast<int> (length / step);

	    for (int i = 1; i <= dabs; i++) {
		dab (toPicture (m_last + (now - m_last) * (i * step / length)));
	    }

	    if (dabs > 0) {
		m_last = m_last + (now - m_last) * (dabs * step / length);
	    }

	    update ();

	    return;
	}

	if (weights != nullptr) {
	    update ();
	}

	if (m_dragging >= 0 && static_cast<size_t> (m_dragging) < joints.size ()) {
	    // a click selects the joint and leaves it where it is, however still the hand was
	    if (joints[static_cast<size_t> (m_dragging)] == m_dragFrom
		&& (event->position () - m_pressed).manhattanLength () < 4.0) {
		return;
	    }

	    QPointF pixel = toPicture (event->position ());

	    clampToPicture (pixel);
	    joints[static_cast<size_t> (m_dragging)] = pixel;
	    update ();

	    if (jointMoved) {
		jointMoved ();
	    }
	}
    }

    void mouseReleaseEvent (QMouseEvent*) override {
	const int dropped = std::exchange (m_dragging, -1);

	m_painting = false;
	m_camera = Qt::NoButton;

	if (dropped >= 0 && static_cast<size_t> (dropped) < joints.size ()
	    && joints[static_cast<size_t> (dropped)] != m_dragFrom && jointDropped) {
	    jointDropped (static_cast<size_t> (dropped), m_dragFrom);
	}
    }

    void leaveEvent (QEvent*) override {
	m_hover.reset ();
	update ();
    }

private:
    QImage m_picture;
    int m_dragging = -1;
    QPointF m_pressed;
    QPointF m_dragFrom;
    bool m_painting = false;
    Qt::MouseButton m_camera = Qt::NoButton;
    QPointF m_cameraLast;
    QPointF m_last;
    std::optional<QPointF> m_hover;
};

QColor PuppetWarpDialog::boneColour (int index) {
    const float hue = std::fmod (static_cast<float> (index) * 0.38196665f, 1.0f);
    const float saturation = 1.0f - static_cast<float> (index / 7 % 2) * 0.5f;
    const float value = 1.0f - static_cast<float> (index / 14 % 2) * 0.25f;

    return QColor::fromHsvF (hue, saturation, value);
}

PuppetWarpDialog::Settings PuppetWarpDialog::defaultSettings (int, int height) {
    Settings settings;

    settings.joints = { { 0.0f, -static_cast<float> (height) * 0.4f }, { 0.0f, static_cast<float> (height) * 0.4f } };

    return settings;
}

PuppetWarpDialog::PuppetWarpDialog (const TextureImage& image, const Settings& start, QWidget* parent) :
    QDialog (parent), m_image (image), m_width (image.width), m_height (image.height) {
    setWindowTitle ("Edit Puppet Warp");
    stayOnReturn (this);

    const QImage picture = imageFromTexture (image);

    m_canvas = new JointCanvas (picture);

    const Settings initial = start.joints.size () >= 2 ? start : defaultSettings (image.width, image.height);

    m_alpha = alphaOf (image, initial);
    loadJoints (initial);

    auto* layout = new QHBoxLayout (this);
    auto* side = new QVBoxLayout;
    auto* buttons = okCancelBox (this);

    m_startWeights = start.weights;
    m_appearances = initial.appearances;
    m_appearanceKeys = initial.appearanceKeys;
    m_appearanceFrames = initial.appearanceFrames;
    m_psd = initial.psd;
    m_islandHints = initial.islandHints;
    m_mesh = initial.mesh;
    m_motion = initial.motion;
    addSkeletonControls (side, initial);
    addGeometryControls (side);
    buildBonePanel ();
    side->addWidget (formHeading ("Selected joint"));
    side->addWidget (m_boneBox);
    addPhysicsControls (side);
    buildIkBox ();
    buildBlendBox ();
    side->addWidget (m_ikBox);
    side->addWidget (m_blendBox);
    addWeightControls (side);
    addExtrusionControls (side, initial);
    addChannelControls (side, initial);
    addAppearanceControls (side);
    addMaskControls (side, initial);
    connectCanvas ();
    m_canvas->selectionChanged ();
    refreshLayout ();

    side->addStretch (1);

    // the controls are taller than most screens: they scroll, OK and Cancel stay in view
    auto* scroll = sidePanel (side);
    auto* column = new QVBoxLayout;

    scroll->setMinimumWidth (scroll->widget ()->sizeHint ().width () + 16);
    column->addWidget (scroll, 1);
    column->addWidget (buttons);
    layout->addWidget (m_canvas, 1);
    layout->addLayout (column);
    resize (900, 640);
    followSheet ();
}

namespace {
    // every joint leads up to a root: a damaged file can name one that is not there, or lead around in a circle
    bool isTree (const std::vector<int>& parents, size_t joints) {
	return parents.size () == joints && std::ranges::all_of (parents, [&parents] (int at) {
		   size_t steps = 0;

		   for (; at >= 0 && static_cast<size_t> (at) < parents.size () && steps <= parents.size (); steps++) {
		       at = parents[static_cast<size_t> (at)];
		   }

		   return at < 0;
	       });
    }
}

void PuppetWarpDialog::loadJoints (const Settings& initial) {
    if (initial.placed.size () == initial.joints.size ()) {
	m_canvas->placed = initial.placed;
    }

    const bool tree = isTree (initial.parents, initial.joints.size ());

    for (size_t i = 0; i < initial.joints.size (); i++) {
	m_canvas->joints.emplace_back (
	    initial.joints[i].first + m_width / 2.0, m_height / 2.0 - initial.joints[i].second
	);
	m_canvas->parents.push_back (tree ? initial.parents[i] : static_cast<int> (i) - 1);

	const std::string preset = i < initial.physics.size () ? initial.physics[i] : std::string ();
	const auto known = std::find (PHYSICS_PRESETS.begin (), PHYSICS_PRESETS.end (), preset);

	m_canvas->presets.push_back (
	    known == PHYSICS_PRESETS.end () ? 0 : static_cast<int> (known - PHYSICS_PRESETS.begin ())
	);
	m_canvas->responses.push_back (i < initial.responsiveness.size () ? initial.responsiveness[i] : 67);
	m_canvas->boneIds.push_back (i < initial.boneIds.size () ? initial.boneIds[i] : 0);
	m_canvas->names.push_back (i < initial.names.size () ? initial.names[i] : std::string ());
	m_canvas->angles.push_back (
	    i < initial.angles.size () ? initial.angles[i] : std::array<double, 3> { 0.0, 0.0, 0.0 }
	);
	m_canvas->extras.push_back (
	    i < initial.constraintKeys.size () && initial.constraintKeys[i].is_object () ? initial.constraintKeys[i]
											 : json::object ()
	);

	std::vector<std::pair<int, std::string>> list;

	if (i < initial.blendRules.size () && initial.blendRules[i].is_array ()) {
	    for (const auto& rule : initial.blendRules[i]) {
		if (hasInteger (rule, "target")) {
		    list.emplace_back (rule["target"].get<int> (), rule.value ("mode", std::string ()));
		}
	    }
	}

	m_canvas->rules.push_back (list);
    }
}

void PuppetWarpDialog::addSkeletonControls (QVBoxLayout* side, const Settings& initial) {
    auto* form = new QFormLayout;
    auto* hint = new QLabel (
	"Click the picture to add a joint under the selected one, click a joint to select it, drag it to move it, "
	"right "
	"click removes it with the joints below it. The first joint is the root and does not move."
    );
    auto* reset = new QPushButton ("Reset the skeleton");

    hint->setWordWrap (true);
    m_subdivision = intSpin (0, std::max (4, initial.subdivision), initial.subdivision);
    m_padding = intSpin (0, std::max (40, initial.padding), initial.padding);
    m_holes = new QCheckBox ("Holes");
    m_holes->setChecked (initial.holes);
    m_sway = new QCheckBox ("Sway animation");
    m_sway->setChecked (initial.sway);
    m_amplitude = doubleSpin (0.5, 45.0);
    m_amplitude->setSuffix (" degrees");
    m_amplitude->setValue (initial.swayDegrees);
    m_startAmplitude = initial.swayDegrees;
    m_delay = intSpin (0, std::max (12, initial.delayFrames));
    m_delay->setSuffix (" frames");
    m_delay->setValue (initial.delayFrames);
    form->addRow ("Mesh subdivision", m_subdivision);
    form->addRow ("Padding", m_padding);
    form->addRow (m_holes);
    form->addRow (m_sway);
    form->addRow ("Sway amplitude", m_amplitude);
    form->addRow ("Delay per bone", m_delay);

    for (QSpinBox* spin : { m_subdivision, m_padding }) {
	connect (spin, &QSpinBox::valueChanged, this, [this, spin, shown = spin->value ()] (int value) mutable {
	    const QSignalBlocker quiet (spin);

	    spin->setValue (std::exchange (shown, value));
	    changeLayout ([&] { spin->setValue (value); });
	});
    }

    connect (m_holes, &QCheckBox::toggled, this, [this] (bool on) {
	const QSignalBlocker quiet (m_holes);

	m_holes->setChecked (!on);
	changeLayout ([&] { m_holes->setChecked (on); });
    });
    connect (m_sway, &QCheckBox::toggled, m_amplitude, &QWidget::setEnabled);
    connect (m_sway, &QCheckBox::toggled, m_delay, &QWidget::setEnabled);
    m_amplitude->setEnabled (initial.sway);
    m_delay->setEnabled (initial.sway);
    connect (reset, &QPushButton::clicked, this, [this] {
	const Settings fresh = defaultSettings (m_width, m_height);

	m_paint->setChecked (false);
	m_depthPaint->setChecked (false);
	WallpaperEngine::Editor::PuppetMotion::renumberJoints (
	    m_motion, std::vector<int> (m_canvas->joints.size (), -1)
	);
	m_islandHints = json::array ();
	m_canvas->joints.clear ();
	m_canvas->parents.clear ();
	m_canvas->presets.clear ();
	m_canvas->responses.clear ();
	m_canvas->extras.clear ();
	m_canvas->boneIds.clear ();
	m_canvas->names.clear ();
	m_canvas->angles.clear ();
	m_canvas->placed.clear ();
	m_canvas->rules.clear ();
	m_canvas->selected = -1;

	for (size_t i = 0; i < fresh.joints.size (); i++) {
	    m_canvas->joints.emplace_back (
		fresh.joints[i].first + m_width / 2.0, m_height / 2.0 - fresh.joints[i].second
	    );
	    m_canvas->parents.push_back (static_cast<int> (i) - 1);
	    m_canvas->presets.push_back (0);
	    m_canvas->responses.push_back (67);
	    m_canvas->extras.push_back (json::object ());
	    m_canvas->boneIds.push_back (0);
	    m_canvas->names.emplace_back ();
	    m_canvas->angles.push_back ({ 0.0, 0.0, 0.0 });
	    m_canvas->rules.emplace_back ();
	}

	m_canvas->selectionChanged ();
	m_canvas->update ();
    });
    m_startLayout = skeletonLayout ();
    side->addWidget (formHeading ("Skeleton"));
    side->addWidget (hint);
    side->addLayout (form);
    side->addWidget (reset);
}

void PuppetWarpDialog::addWeightControls (QVBoxLayout* side) {
    m_paint = new QCheckBox ("Paint weights");
    m_paint->setToolTip ("Shows the weight of the selected joint's bone on the mesh and lets the brush change it");
    m_size = new QSlider (Qt::Horizontal);
    m_size->setRange (4, 200);
    m_size->setValue (40);
    m_hardness = new QSlider (Qt::Horizontal);
    m_hardness->setRange (0, 100);
    m_hardness->setValue (50);
    m_opacity = new QSlider (Qt::Horizontal);
    m_opacity->setRange (1, 100);
    m_opacity->setValue (100);
    m_amount = new QSlider (Qt::Horizontal);
    m_amount->setRange (0, 100);
    m_amount->setValue (100);

    auto* kinds = new QButtonGroup (this);
    auto* kindRow = new QHBoxLayout;
    auto* weightForm = new QFormLayout;
    auto* smoothAll = new QPushButton ("Smooth all weights");
    auto* resetWeights = new QPushButton ("Automatic weights again");

    for (const auto& entry : { std::pair<int, const char*> { 0, "Add" }, { 1, "Subtract" }, { 2, "Smooth" } }) {
	auto* kind = new QRadioButton (entry.second);

	kind->setChecked (entry.first == 0);
	kinds->addButton (kind, entry.first);
	kindRow->addWidget (kind);
    }

    connect (kinds, &QButtonGroup::idClicked, this, [this] (int id) { m_brushKind = id; });
    weightForm->addRow ("Size", m_size);
    weightForm->addRow ("Hardness", m_hardness);
    weightForm->addRow ("Opacity", m_opacity);
    weightForm->addRow ("Amount", m_amount);
    connect (m_paint, &QCheckBox::toggled, this, &PuppetWarpDialog::enterWeights);
    connect (m_size, &QSlider::valueChanged, this, [this] (int size) { m_canvas->brushSize = size; });
    connect (smoothAll, &QPushButton::clicked, this, [this] {
	ensureEditor ();
	m_weights->smoothAll ();
	m_weightsPainted = true;
	m_canvas->update ();
    });
    connect (resetWeights, &QPushButton::clicked, this, [this] {
	ensureEditor ();
	m_weights->reset ();
	m_weightsPainted = false;
	m_startWeights = json ();
	m_canvas->update ();
    });

    side->addWidget (formHeading ("Weights"));
    side->addWidget (m_paint);
    side->addLayout (kindRow);
    side->addLayout (weightForm);
    side->addWidget (smoothAll);
    side->addWidget (resetWeights);
}

void PuppetWarpDialog::addPhysicsControls (QVBoxLayout* side) {
    // the physics of the selected joint's bone: the presets of the original's bone constraints window
    m_physics = new QComboBox;

    for (const char* label : { "Not simulated", "Bouncy rotation", "Bouncy position", "Gravity rotation",
			       "Gravity position", "Drag rotation", "Drag position", "Inverse kinematics arm/leg",
			       "Rope with 4 elements", "Inverse kinematics constrained" }) {
	m_physics->addItem (label);
    }

    m_response = new QSlider (Qt::Horizontal);
    m_response->setRange (0, 100);
    m_response->setValue (67);
    connect (m_physics, &QComboBox::activated, this, [this] (int index) {
	// the same one again keeps what was set for the bone
	if (m_canvas->selected > 0 && m_canvas->presets[static_cast<size_t> (m_canvas->selected)] != index) {
	    m_canvas->presets[static_cast<size_t> (m_canvas->selected)] = index;
	    m_canvas->extras[static_cast<size_t> (m_canvas->selected)] = json::object ();
	    refreshIk ();
	    refreshPhysicsRole ();
	    m_canvas->update ();
	}
    });
    connect (m_response, &QSlider::valueChanged, this, [this] (int value) {
	if (m_canvas->selected > 0) {
	    m_canvas->responses[static_cast<size_t> (m_canvas->selected)] = value;
	}
    });

    m_physicsLabel = formHeading ("Physics");
    side->addWidget (m_physicsLabel);
    {
	auto* row = new QWidget;
	auto* layoutRow = new QHBoxLayout (row);
	auto* group = new QButtonGroup (this);

	layoutRow->setContentsMargins (0, 0, 0, 0);
	layoutRow->addWidget (new QLabel ("Layout"));
	m_layoutSimple = new QPushButton ("Simple");
	m_layoutAdvanced = new QPushButton ("Advanced");

	for (auto* button : { m_layoutSimple, m_layoutAdvanced }) {
	    button->setCheckable (true);
	    group->addButton (button);
	    layoutRow->addWidget (button, 1);
	}

	group->setExclusive (true);
	connect (m_layoutSimple, &QPushButton::clicked, this, [this] { setIkValue ("layout", "simple"); });
	connect (m_layoutAdvanced, &QPushButton::clicked, this, [this] { setIkValue ("layout", "advanced"); });
	side->addWidget (row);
    }
    side->addWidget (m_physics);
    side->addWidget (m_response);
    buildPhysicsFields ();
    {
	m_simRow = new QWidget;

	auto* rowForm = new QFormLayout (m_simRow);

	rowForm->setContentsMargins (0, 0, 0, 0);
	rowForm->addRow ("Simulation mode", m_simMode);
	side->addWidget (m_simRow);
    }

    side->addWidget (m_physBox);
}

void PuppetWarpDialog::buildIkBox () {
    m_ikBox = new IkConstraintBox ({ .ropePhysics = true, .unclamped = true, .distanceFollowsRotate = true });
    m_ikBox->onChange = [this] (const char* key, const json& value) { setIkValue (key, value); };
    m_ikBox->onRefresh = [this] { refreshIk (); };
}

void PuppetWarpDialog::buildBlendBox () {
    {
	m_blendBox = new QWidget;

	auto* column = new QVBoxLayout (m_blendBox);

	column->setContentsMargins (0, 0, 0, 0);
	column->addWidget (formHeading ("Blend rules"));
	column->addWidget (new QLabel ("Match another bone's transform during animation"));
	m_blendAdd = new QComboBox;
	m_blendList = new QListWidget;
	m_blendList->setMaximumHeight (80);
	m_blendMode = new QComboBox;
	m_blendMode->addItem ("Origin and angles", "transform");
	m_blendMode->addItem ("Origin", "origin");

	auto* remove = new QPushButton ("Remove rule");

	column->addWidget (m_blendAdd);
	column->addWidget (m_blendList);
	column->addWidget (m_blendMode);
	column->addWidget (remove);
	connect (m_blendAdd, &QComboBox::activated, this, [this] (int index) {
	    if (index > 0) {
		addBlendRule (m_blendAdd->itemData (index).toInt ());
	    }
	});
	connect (m_blendList, &QListWidget::currentRowChanged, this, [this] (int) { refreshBlend (); });
	connect (m_blendMode, &QComboBox::activated, this, [this] (int index) {
	    if (m_blendList->currentRow () >= 0) {
		setBlendMode (
		    static_cast<size_t> (m_blendList->currentRow ()),
		    m_blendMode->itemData (index).toString ().toStdString ()
		);
	    }
	});
	connect (remove, &QPushButton::clicked, this, [this] {
	    const int at = m_canvas->selected;
	    const int row = m_blendList->currentRow ();

	    if (at > 0 && row >= 0 && static_cast<size_t> (at) < m_canvas->rules.size ()
		&& static_cast<size_t> (row) < m_canvas->rules[static_cast<size_t> (at)].size ()) {
		auto& list = m_canvas->rules[static_cast<size_t> (at)];

		list.erase (list.begin () + row);
		refreshBlend ();
	    }
	});
    }
}

void PuppetWarpDialog::addExtrusionControls (QVBoxLayout* side, const Settings& initial) {
    // 3D perspective extrusion (the original's Geometry group): the depth brush shares Size, Hardness and Opacity above
    {
	m_extrusion = new QCheckBox ("3D perspective extrusion");
	m_extrusion->setChecked (initial.extrusion);
	m_extrusion->setToolTip (
	    "Lifts the mesh by the depth painted below (the original's Geometry > 3D perspective extrusion)"
	);
	m_extrusionScale = doubleSpin (0.0, 2.0);
	m_extrusionScale->setSingleStep (0.1);
	m_extrusionScale->setValue (initial.extrusionScale);
	m_startExtrusionScale = initial.extrusionScale;
	m_depthPaint = new QCheckBox ("Paint depth");
	m_depthPaint->setToolTip ("Shows the depth of the mesh and lets the brush raise, lower, flatten or smooth it");
	m_depth = initial.depth;
	m_depthPositions = initial.depthPositions;
	m_depthFor = initial.depth.empty () ? -1 : initial.depthSubdivision;

	auto* depthKinds = new QButtonGroup (this);
	auto* depthRow = new QHBoxLayout;
	auto* clearDepth = new QPushButton ("Clear depth");
	auto* extrusionForm = new QFormLayout;

	for (const auto& entry : { std::pair<int, const char*> { 0, "Raise" },
				   { 1, "Lower" },
				   { 2, "Flatten" },
				   { 3, "Smooth" },
				   { 4, "Smudge" } }) {
	    auto* kind = new QRadioButton (entry.second);

	    kind->setChecked (entry.first == 0);
	    depthKinds->addButton (kind, entry.first);
	    depthRow->addWidget (kind);
	}

	extrusionForm->addRow ("Extrusion scale", m_extrusionScale);
	connect (depthKinds, &QButtonGroup::idClicked, this, [this] (int id) { m_depthKind = id; });
	connect (m_depthPaint, &QCheckBox::toggled, this, &PuppetWarpDialog::enterDepth);
	connect (clearDepth, &QPushButton::clicked, this, [this] {
	    std::fill (m_depth.begin (), m_depth.end (), 0.0f);
	    m_depthPositions.clear ();
	    m_canvas->update ();
	});
	m_shading = new QCheckBox ("Show shading");
	m_shading->setToolTip ("Draws the mesh lit from the viewer, with its wireframe");
	auto* wireframe = new QSlider (Qt::Horizontal);

	wireframe->setRange (0, 100);
	wireframe->setValue (m_wireframeOpacity);
	wireframe->setToolTip ("Wireframe opacity");
	auto* resetCamera = new QPushButton ("Reset Camera");

	resetCamera->setToolTip (
	    "Alt + drag turns the mesh (left button) or slides it (right button) while painting depth"
	);
	connect (m_shading, &QCheckBox::toggled, this, [this] (bool on) {
	    m_canvas->shading = on;
	    m_canvas->update ();
	});
	connect (wireframe, &QSlider::valueChanged, this, [this] (int value) {
	    m_wireframeOpacity = value;
	    m_canvas->wireframeOpacity = value;
	    m_canvas->update ();
	});
	connect (resetCamera, &QPushButton::clicked, this, &PuppetWarpDialog::resetView3d);
	auto* importDepth = new QPushButton ("Import depth...");
	auto* exportDepth = new QPushButton ("Export depth...");
	auto* depthFiles = new QHBoxLayout;

	depthFiles->addWidget (importDepth);
	depthFiles->addWidget (exportDepth);
	connect (importDepth, &QPushButton::clicked, this, [this] {
	    const QString file
		= QFileDialog::getOpenFileName (this, "Import depth", {}, "Pictures (*.png *.jpg *.jpeg *.bmp *.tga)");

	    if (!file.isEmpty () && !this->importDepth (importedPicture (file))) {
		QMessageBox::warning (this, "Import depth", "That picture could not be read.");
	    }
	});
	connect (exportDepth, &QPushButton::clicked, this, [this] {
	    const QString file = QFileDialog::getSaveFileName (this, "Export depth", "depth.png", "PNG (*.png)");

	    if (!file.isEmpty () && !this->exportDepth ().save (file, "PNG")) {
		QMessageBox::warning (this, "Export depth", "The picture could not be written.");
	    }
	});
	side->addWidget (formHeading ("Depth"));
	side->addWidget (m_extrusion);
	side->addLayout (extrusionForm);
	side->addWidget (m_depthPaint);
	side->addLayout (depthRow);
	side->addWidget (m_shading);
	side->addWidget (wireframe);
	side->addWidget (resetCamera);
	side->addWidget (clearDepth);
	side->addLayout (depthFiles);
    }
}

void PuppetWarpDialog::addChannelControls (QVBoxLayout* side, const Settings& initial) {
    {
	auto* channelsLabel = formHeading ("Texture channels");
	auto* add = new QPushButton ("Add Channel...");
	auto* remove = new QPushButton ("Remove Channel");

	m_channelList = new QListWidget;
	m_channelList->setMaximumHeight (90);
	m_channelWeight = doubleSpin (0.0, 1.0);
	m_channelWeight->setSingleStep (0.1);
	m_channelWeight->setValue (1.0);
	m_channelWeight->setEnabled (false);
	m_alphaWriting = new QCheckBox ("Alpha writing");
	m_alphaWriting->setChecked (initial.alphaWriting);
	connect (m_alphaWriting, &QCheckBox::toggled, this, &PuppetWarpDialog::followSheet);
	m_alphaWriting->setToolTip (
	    "Allows you to add new elements in translucent spaces. If you have overlapping texture channels, "
	    "disabling alpha writing improves how they blend together."
	);

	m_channels = initial.channels;

	auto* channelButtons = new QHBoxLayout;

	channelButtons->addWidget (add);
	channelButtons->addWidget (remove);
	side->addWidget (channelsLabel);
	side->addWidget (m_channelList);
	side->addLayout (channelButtons);
	side->addWidget (m_channelWeight);
	side->addWidget (m_alphaWriting);
	fillChannelList ();

	connect (add, &QPushButton::clicked, this, [this] {
	    const QString file = QFileDialog::getOpenFileName (
		this, "Add Channel", {}, "Images (*.png *.jpg *.jpeg *.bmp *.webp *.tga)"
	    );

	    if (file.isEmpty ()) {
		return;
	    }

	    QString error;
	    const QImage picture = importedPicture (file);

	    if (picture.isNull ()) {
		QMessageBox::warning (this, "Add Channel", "The picture could not be read.");

		return;
	    }

	    if (!addChannel (textureFromImage (picture), &error)) {
		QMessageBox::warning (this, "Image Resolution Mismatch", error);
	    }
	});
	connect (remove, &QPushButton::clicked, this, [this] {
	    const int row = m_channelList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_channels.size ()) {
		m_channels.erase (m_channels.begin () + row);
		fillChannelList ();
		followSheet ();
	    }
	});
	connect (m_channelList, &QListWidget::currentRowChanged, this, [this] (int row) {
	    m_channelWeight->setEnabled (row >= 0);

	    if (row >= 0 && static_cast<size_t> (row) < m_channels.size ()) {
		const QSignalBlocker blocker (m_channelWeight);

		m_channelWeight->setValue (m_channels[static_cast<size_t> (row)].weight);
	    }
	});
	connect (m_channelWeight, &QDoubleSpinBox::valueChanged, this, [this] (double value) {
	    const int row = m_channelList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_channels.size ()) {
		m_channels[static_cast<size_t> (row)].weight = value;
	    }
	});
    }
}

void PuppetWarpDialog::addAppearanceControls (QVBoxLayout* side) {
    auto* edit = new QPushButton ("Appearances...");

    edit->setToolTip (
	"Drawings a part of the puppet switches between (blinking eyes, hands, mouths): put them next to each other on "
	"the "
	"picture, the clip shows one at a time"
    );
    m_appearanceSummary = new QLabel;
    side->addWidget (formHeading ("Appearances"));
    side->addWidget (m_appearanceSummary);
    side->addWidget (edit);
    fillAppearances ();
    connect (edit, &QPushButton::clicked, this, [this] {
	int clipFrames = m_sway->isChecked () ? 120 : !m_channels.empty () ? 30 : 0;

	for (const auto& clip : m_motion.clips) {
	    clipFrames = std::max (clipFrames, clip.length);
	}

	AppearancesDialog window (
	    sheetPicture (), { m_appearances, m_appearanceKeys, m_appearanceFrames, m_mesh }, clipFrames, this
	);

	askBeforeLosing (&window, [&window] { return window.setup (); });

	if (window.exec () == QDialog::Accepted) {
	    const auto chosen = window.setup ();

	    setAppearances (chosen.groups, chosen.selections, chosen.frames);
	}
    });
}

std::vector<uint8_t> PuppetWarpDialog::alphaOf (const TextureImage& image, const Settings& settings) {
    std::vector<TextureImage> pictures;

    if (settings.alphaWriting) {
	for (const auto& channel : settings.channels) {
	    pictures.push_back (channel.picture);
	}
    }

    return sheetAlpha (image, pictures);
}

// the layer's picture with what the texture channels add where it is more transparent
TextureImage PuppetWarpDialog::sheetPicture () const {
    TextureImage sheet = m_image;

    for (const auto& channel : m_channels) {
	const auto& rgba = channel.picture.rgba;

	if (!m_alphaWriting->isChecked () || rgba.size () != sheet.rgba.size ()) {
	    continue;
	}

	for (size_t i = 0; i + 3 < rgba.size (); i += 4) {
	    if (rgba[i + 3] > sheet.rgba[i + 3]) {
		std::copy_n (&rgba[i], 4, &sheet.rgba[i]);
	    }
	}
    }

    return sheet;
}

void PuppetWarpDialog::followSheet () {
    Settings now;

    now.alphaWriting = m_alphaWriting->isChecked ();
    now.channels = m_channels;

    std::vector<uint8_t> alpha = alphaOf (m_image, now);

    if (alpha != m_alpha) {
	const bool painting = m_paint->isChecked ();
	const bool depth = m_depthPaint->isChecked ();

	keepPainted ([&] { m_alpha = std::move (alpha); });
	m_paint->setChecked (painting);
	m_depthPaint->setChecked (depth);
    }
}

void PuppetWarpDialog::fillAppearances () {
    size_t drawings = 0;

    for (const auto& group : m_appearances) {
	drawings += group["appearances"].size ();
    }

    m_appearanceSummary->setText (
	m_appearances.empty () ? QString ("None")
			       : QString ("%1 groups, %2 appearances").arg (m_appearances.size ()).arg (drawings)
    );
}

void PuppetWarpDialog::setAppearances (const json& groups, const json& keys, int frames) {
    const bool painting = m_paint->isChecked ();
    const bool depth = m_depthPaint->isChecked ();

    // the mesh follows the drawings: what is shown of it has to be made again
    if (groups != m_appearances) {
	keepPainted ([&] { m_appearances = groups.is_array () ? groups : json::array (); });
    }

    m_appearanceKeys = keys.is_array () ? keys : json::array ();
    m_appearanceFrames = std::max (1, frames);

    for (auto& clip : m_motion.clips) {
	if (clip.other.contains ("appearanceselections")) {
	    json& own = clip.other["appearanceselections"];

	    own = AppearanceEdit::selectionsFor (own, m_appearances);
	}
    }

    fillAppearances ();
    followSheet ();
    m_paint->setChecked (painting);
    m_depthPaint->setChecked (depth);
}

void PuppetWarpDialog::addMaskControls (QVBoxLayout* side, const Settings& initial) {
    {
	auto* label = formHeading ("Clipping masks");
	auto* find = new QPushButton ("Find Islands");
	auto* add = new QPushButton ("New Mask...");
	auto* paint = new QPushButton ("Paint Mask...");
	auto* remove = new QPushButton ("Remove Mask");

	m_maskList = new QListWidget;
	m_maskList->setMaximumHeight (70);
	m_islandList = new QListWidget;
	m_islandList->setMaximumHeight (70);
	m_islandMask = new QComboBox;
	m_islandMask->setEnabled (false);
	m_islandAdditive = new QCheckBox ("Additive blend");
	m_islandAdditive->setEnabled (false);
	m_maskInvert = new QCheckBox ("Invert");
	m_maskInvert->setEnabled (false);
	m_maskHide = new QCheckBox ("Hide mask geometry");
	m_maskHide->setEnabled (false);
	find->setToolTip (
	    "A clipping mask belongs to a vertex island, a connected piece of the mesh. The skeleton and the mesh "
	    "subdivision "
	    "decide the islands: find them again after changing either."
	);
	m_clipMasks = initial.clipMasks;
	m_islands = initial.islands;

	auto* maskButtons = new QHBoxLayout;

	maskButtons->addWidget (add);
	maskButtons->addWidget (paint);
	maskButtons->addWidget (remove);
	side->addWidget (label);
	side->addWidget (m_maskList);
	side->addLayout (maskButtons);
	side->addWidget (m_maskInvert);
	side->addWidget (m_maskHide);
	side->addWidget (find);
	side->addWidget (m_islandList);
	side->addWidget (m_islandMask);
	side->addWidget (m_islandAdditive);
	fillClipLists ();

	const auto paintMask = [this] (int row) {
	    if (row < 0 || static_cast<size_t> (row) >= m_clipMasks.size ()) {
		return;
	    }

	    auto& mask = m_clipMasks[static_cast<size_t> (row)];
	    const QImage picture = imageFromTexture (m_image);
	    const QSize size = mask.picture.isNull () ? QSize (512, 512) : mask.picture.size ();
	    MaskPaintDialog dialog (picture, mask.picture, MaskPaintDialog::Kind::Grey, size, this);

	    askBeforeLeaving (&dialog, [&dialog] { return dialog.painted (); });

	    if (dialog.exec () == QDialog::Accepted && dialog.painted ()) {
		mask.picture = dialog.mask ();
	    }
	};

	connect (find, &QPushButton::clicked, this, [this] { findIslands (); });
	connect (add, &QPushButton::clicked, this, [this, paintMask] {
	    bool ok = false;
	    const QString name = QInputDialog::getText (
		this, "New Clipping Mask", "Enter new clipping mask name:", QLineEdit::Normal, "Clipping Mask", &ok
	    );

	    if (!ok || name.trimmed ().isEmpty ()) {
		return;
	    }

	    if (addClipMask (name.trimmed ().toStdString (), QImage ())) {
		m_maskList->setCurrentRow (static_cast<int> (m_clipMasks.size ()) - 1);
		paintMask (static_cast<int> (m_clipMasks.size ()) - 1);
	    }
	});
	connect (paint, &QPushButton::clicked, this, [this, paintMask] { paintMask (m_maskList->currentRow ()); });
	connect (remove, &QPushButton::clicked, this, [this] {
	    const int row = m_maskList->currentRow ();

	    if (row < 0 || static_cast<size_t> (row) >= m_clipMasks.size ()) {
		return;
	    }

	    m_clipMasks.erase (m_clipMasks.begin () + row);

	    for (auto& island : m_islands) {
		if (island.mask == row) {
		    island.mask = -1;
		} else if (island.mask > row) {
		    island.mask--;
		}
	    }

	    fillClipLists ();
	});
	connect (m_maskList, &QListWidget::currentRowChanged, this, [this] (int row) {
	    const bool valid = row >= 0 && static_cast<size_t> (row) < m_clipMasks.size ();
	    const QSignalBlocker invert (m_maskInvert);
	    const QSignalBlocker hide (m_maskHide);

	    m_maskInvert->setEnabled (valid);
	    m_maskHide->setEnabled (valid);
	    m_maskInvert->setChecked (valid && m_clipMasks[static_cast<size_t> (row)].invert);
	    m_maskHide->setChecked (valid && m_clipMasks[static_cast<size_t> (row)].hideGeometry);
	});
	connect (m_maskInvert, &QCheckBox::toggled, this, [this] (bool on) {
	    const int row = m_maskList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_clipMasks.size ()) {
		m_clipMasks[static_cast<size_t> (row)].invert = on;
	    }
	});
	connect (m_maskHide, &QCheckBox::toggled, this, [this] (bool on) {
	    const int row = m_maskList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_clipMasks.size ()) {
		m_clipMasks[static_cast<size_t> (row)].hideGeometry = on;
	    }
	});
	connect (m_islandList, &QListWidget::itemChanged, this, [this] (const QListWidgetItem* item) {
	    showIsland (m_islandList->row (item), item->checkState () == Qt::Checked);
	});
	connect (m_islandList, &QListWidget::currentRowChanged, this, [this] (int row) {
	    const bool valid = row >= 0 && static_cast<size_t> (row) < m_islands.size ();
	    const QSignalBlocker mask (m_islandMask);
	    const QSignalBlocker additive (m_islandAdditive);

	    m_islandMask->setEnabled (valid);
	    m_islandAdditive->setEnabled (valid);
	    m_islandMask->setCurrentIndex (valid ? m_islands[static_cast<size_t> (row)].mask + 1 : 0);
	    m_islandAdditive->setChecked (valid && m_islands[static_cast<size_t> (row)].additive);
	});
	connect (m_islandMask, &QComboBox::currentIndexChanged, this, [this] (int index) {
	    const int row = m_islandList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_islands.size ()) {
		m_islands[static_cast<size_t> (row)].mask = index - 1;
		fillClipLists ();
		m_islandList->setCurrentRow (row);
	    }
	});
	connect (m_islandAdditive, &QCheckBox::toggled, this, [this] (bool on) {
	    const int row = m_islandList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_islands.size ()) {
		m_islands[static_cast<size_t> (row)].additive = on;
	    }
	});
    }
}

void PuppetWarpDialog::connectCanvas () {
    m_canvas->renumbered = [this] (const std::vector<int>& place) {
	m_jointPlaces = place;
	WallpaperEngine::Editor::PuppetMotion::renumberJoints (m_motion, place);

	json hints = json::array ();

	for (json hint : m_islandHints) {
	    const auto joint = static_cast<size_t> (intField (hint, "bone", -1));

	    if (joint < place.size () && place[joint] >= 0) {
		hint["bone"] = place[joint];
		hints.push_back (std::move (hint));
	    }
	}

	m_islandHints = std::move (hints);
    };
    m_canvas->jointWanted = [this] (QPointF pixel) { changeLayout ([&] { m_canvas->addJoint (pixel); }); };
    m_canvas->jointUnwanted = [this] (int joint) { changeLayout ([&] { m_canvas->removeBranch (joint); }); };
    m_canvas->jointMoved = [this] { refreshBone (); };
    m_canvas->jointDropped = [this] (size_t joint, QPointF from) {
	const QPointF to = std::exchange (m_canvas->joints[joint], from);

	changeLayout ([&] { m_canvas->joints[joint] = to; });
    };
    m_canvas->selectionChanged = [this] {
	refreshBone ();
	refreshIk ();
	refreshBlend ();

	const int at = m_canvas->selected;

	m_response->setEnabled (at > 0);
	m_physics->setCurrentIndex (at > 0 ? m_canvas->presets[static_cast<size_t> (at)] : 0);
	refreshPhysicsRole ();
	m_response->setValue (at > 0 ? m_canvas->responses[static_cast<size_t> (at)] : 67);
    };
    m_canvas->dab = [this] (QPointF pixel) { paintDab (pixel); };
    m_canvas->strokeStarted = [this] { strokeStarted (); };
    m_canvas->view = &m_view;
    m_canvas->wireframeOpacity = m_wireframeOpacity;
    m_view.layerHeight = static_cast<float> (m_height);
}

std::vector<std::pair<float, float>> PuppetWarpDialog::centredJoints () const {
    std::vector<std::pair<float, float>> joints;

    joints.reserve (m_canvas->joints.size ());
    for (const QPointF& joint : m_canvas->joints) {
	joints.emplace_back (
	    static_cast<float> (joint.x () - m_width / 2.0), static_cast<float> (m_height / 2.0 - joint.y ())
	);
    }

    return joints;
}

PuppetWarpDialog::Settings PuppetWarpDialog::settings () const {
    Settings out;

    out.joints = centredJoints ();

    out.parents = m_canvas->parents;
    out.placed = m_canvas->placed;
    out.psd = m_psd;
    out.islandHints = m_islandHints;
    out.boneIds = m_canvas->boneIds;

    for (size_t i = 0; i < m_canvas->presets.size (); i++) {
	out.physics.push_back (PHYSICS_PRESETS[static_cast<size_t> (m_canvas->presets[i])]);
	out.responsiveness.push_back (m_canvas->responses[i]);
	out.constraintKeys.push_back (m_canvas->extras[i]);
	out.names.push_back (m_canvas->names[i]);
	out.angles.push_back (m_canvas->angles[i]);

	json list = json::array ();

	for (const auto& [target, mode] : m_canvas->rules[i]) {
	    list.push_back ({ { "target", target }, { "mode", mode } });
	}

	out.blendRules.push_back (list);
    }

    out.weights = paintedWeights ();
    out.mesh = m_mesh;
    out.motion = m_motion;

    out.subdivision = m_subdivision->value ();
    out.padding = m_padding->value ();
    out.holes = m_holes->isChecked ();
    out.sway = m_sway->isChecked ();
    out.swayDegrees = enteredNumber (m_amplitude, m_startAmplitude);
    out.delayFrames = m_delay->value ();
    out.channels = m_channels;
    out.alphaWriting = m_alphaWriting->isChecked ();
    out.clipMasks = m_clipMasks;
    out.appearances = m_appearances;
    out.appearanceKeys = m_appearanceKeys;
    out.appearanceFrames = m_appearanceFrames;
    out.islands = m_islands;
    out.extrusion = m_extrusion->isChecked ();
    out.extrusionScale = enteredNumber (m_extrusionScale, m_startExtrusionScale);

    if (!m_depth.empty () && m_depthFor == m_subdivision->value ()) {
	out.depth = m_depth;
	out.depthSubdivision = m_depthFor;

	if (m_depthPositions.size () == m_depth.size ()) {
	    out.depthPositions = m_depthPositions;
	}
    }

    return out;
}

void PuppetWarpDialog::fillClipLists () {
    m_maskList->clear ();
    m_islandMask->blockSignals (true);
    m_islandMask->clear ();
    m_islandMask->addItem ("No mask");

    for (const auto& mask : m_clipMasks) {
	m_maskList->addItem (QString::fromStdString (mask.name));
	m_islandMask->addItem (QString::fromStdString (mask.name));
    }

    m_islandMask->blockSignals (false);

    const QSignalBlocker blocker (m_islandList);

    m_islandList->clear ();

    for (size_t i = 0; i < m_islands.size (); i++) {
	const int mask = m_islands[i].mask;

	m_islandList->addItem (QString ("Island %1: %2")
				   .arg (i + 1)
				   .arg (
				       mask >= 0 && static_cast<size_t> (mask) < m_clipMasks.size ()
					   ? QString::fromStdString (m_clipMasks[static_cast<size_t> (mask)].name)
					   : QString ("no mask")
				   ));

	QListWidgetItem* item = m_islandList->item (static_cast<int> (i));

	item->setToolTip ("Unticked: its part of the mesh is not drawn here");
	item->setCheckState (m_canvas->hiddenIslands.contains (static_cast<int> (i)) ? Qt::Unchecked : Qt::Checked);
    }
}

void PuppetWarpDialog::showIsland (int island, bool on) {
    if (on) {
	m_canvas->hiddenIslands.erase (island);
    } else {
	m_canvas->hiddenIslands.insert (island);
    }

    m_canvas->update ();
}

size_t PuppetWarpDialog::shownFaceCount () const { return m_weights ? m_canvas->shownFaces ().size () : 0; }

json PuppetWarpDialog::lockedSource () const {
    const auto picture = pictureNow ();
    json source = plainSource ();

    if (!m_mesh.empty ()) {
	return source;
    }

    if (!source["puppet"].contains ("weights")) {
	source["puppet"]["weights"] = automaticPuppetWeights (source, picture);
    }

    source["puppet"]["material"] = "material";
    source["materialbasedirectory"] = "materials/";

    return lockedPuppetSource (source, picture);
}

size_t PuppetWarpDialog::findIslands () {
    const size_t count = WallpaperEngine::Editor::vertexIslandCount (lockedSource ());

    m_islands.resize (count);
    m_canvas->hiddenIslands.clear ();
    m_canvas->update ();
    fillClipLists ();

    return count;
}

bool PuppetWarpDialog::addClipMask (const std::string& name, const QImage& picture) {
    if (name.empty ()) {
	return false;
    }

    Settings::ClipMask mask;

    mask.name = name;
    mask.picture = picture;
    m_clipMasks.push_back (mask);
    fillClipLists ();

    return true;
}

void PuppetWarpDialog::assignIsland (size_t island, int mask, bool additive) {
    if (island >= m_islands.size ()) {
	return;
    }

    m_islands[island] = { mask, additive };
    fillClipLists ();
}

void PuppetWarpDialog::fillChannelList () {
    m_channelList->clear ();

    for (auto& m_channel : m_channels) {
	m_channelList->addItem (QString ("Channel %1 (%2 x %3)")
				    .arg (m_channel.id)
				    .arg (m_channel.picture.width)
				    .arg (m_channel.picture.height));
    }
}

bool PuppetWarpDialog::addChannel (const TextureImage& picture, QString* error) {
    if (picture.width != m_width || picture.height != m_height) {
	if (error != nullptr) {
	    *error = QString (
			 "A texture channel must have the same resolution as the puppet. Please import a texture that "
			 "is exactly %1 pixels wide and %2 pixels tall."
	    )
			 .arg (m_width)
			 .arg (m_height);
	}

	return false;
    }

    int next = 1;

    for (const auto& channel : m_channels) {
	next = std::max (next, channel.id + 1);
    }

    m_channels.push_back ({ next, 1.0, picture });
    fillChannelList ();
    followSheet ();

    return true;
}

void PuppetWarpDialog::addJointAt (QPointF pixel) { m_canvas->jointWanted (pixel); }

void PuppetWarpDialog::selectJoint (int index) {
    m_canvas->selected = index;

    if (m_canvas->selectionChanged) {
	m_canvas->selectionChanged ();
    }

    m_canvas->update ();
}

void PuppetWarpDialog::removeJoint (size_t index) { m_canvas->jointUnwanted (static_cast<int> (index)); }

int PuppetWarpDialog::jointRole (int index) const { return m_canvas->chainRole (index); }

void PuppetWarpDialog::setSubdivision (int value) { m_subdivision->setValue (value); }

void PuppetWarpDialog::placeJoint (double x, double y) {
    m_originX->setValue (x);
    m_originY->setValue (y);
}

size_t PuppetWarpDialog::jointCount () const { return m_canvas->joints.size (); }

PuppetWarpDialog::Layout PuppetWarpDialog::skeletonLayout () const {
    Layout out;

    out.joints = centredJoints ();

    out.parents = m_canvas->parents;
    out.subdivision = m_subdivision->value ();
    out.padding = m_padding->value ();
    out.holes = m_holes->isChecked ();
    out.appearances = m_appearances;
    out.mesh = m_mesh;

    return out;
}

json PuppetWarpDialog::paintedWeights () const {
    const Layout now = skeletonLayout ();

    if (m_weights != nullptr && m_weightsFor == now) {
	return m_weights->samples ();
    }

    return m_startWeights.is_array () && !m_startWeights.empty () && m_startLayout == now ? m_startWeights : json ();
}

json PuppetWarpDialog::plainSource () const {
    const Layout now = skeletonLayout ();
    const auto picture = pictureNow ();
    json source
	= WallpaperEngine::Editor::ObjectTemplates::skeletonPuppet (now.joints, now.parents, now.subdivision, 0.0, 0);

    source["puppet"]["padding"] = now.padding;
    source["puppet"]["holes"] = now.holes;

    if (!m_appearances.empty ()) {
	source["puppet"]["appearancegroups"] = m_appearances;
    }

    if (const json painted = paintedWeights (); !painted.is_null ()) {
	source["puppet"]["weights"] = painted;
    }

    return m_mesh.empty () ? source : PuppetMesh::applied (std::move (source), m_mesh, picture);
}

const PuppetMesh::Mesh& PuppetWarpDialog::lockGeometry () {
    if (m_mesh.empty ()) {
	setMesh (PuppetMesh::lock (plainSource (), pictureNow ()));
    }

    return m_mesh;
}

namespace {
    std::map<int, float> sharesOf (const json& sample) {
	const auto bones = numbersField<int> (sample, "indices");
	const auto weights = numbersField<float> (sample, "weights");
	std::map<int, float> shares;

	for (size_t i = 0; i < std::min (bones.size (), weights.size ()); i++) {
	    shares[bones[i]] += weights[i];
	}

	return shares;
    }

    bool sameWeights (const json& first, const json& second) {
	return first.size () == second.size ()
	    && std::equal (first.begin (), first.end (), second.begin (), [] (const json& one, const json& other) {
		   auto apart = sharesOf (one);

		   for (const auto& [bone, share] : sharesOf (other)) {
		       apart[bone] -= share;
		   }

		   return std::ranges::all_of (apart, [] (const auto& left) {
		       return std::abs (left.second) < 0.001f;
		   });
	       });
    }
}

// a puppet is saved with its automatic weights once they were looked at, and always by the original's editor: only what
// differs from them was painted
void PuppetWarpDialog::dropAutomaticWeights () {
    const json start = paintedWeights ();

    if (start.is_null ()) {
	return;
    }

    m_startWeights = json ();

    if (!sameWeights (start, WallpaperEngine::Editor::PuppetWeightEditor (plainSource (), pictureNow ()).samples ())) {
	m_startWeights = start;
    }
}

namespace {
    // a sample names its bones by the numbers of the joints; the share of one that is gone falls to the first bone,
    // where the original's compiler puts a bone it does not find
    json withJoints (json samples, const std::vector<int>& places) {
	for (json& sample : samples) {
	    std::map<int, float> shares;
	    std::string indices, weights;

	    for (const auto& [bone, share] : sharesOf (sample)) {
		const bool known = bone >= 0 && static_cast<size_t> (bone) < places.size ();

		shares[known ? std::max (0, places[static_cast<size_t> (bone)]) : 0] += share;
	    }

	    std::vector<std::pair<int, float>> ordered (shares.begin (), shares.end ());

	    std::ranges::stable_sort (ordered, std::greater {}, &std::pair<int, float>::second);
	    ordered.resize (4, { 0, 0.0f });

	    for (const auto& [bone, share] : ordered) {
		QString amount = QString::number (share, 'f', 6);

		while (amount.contains ('.') && (amount.endsWith ('0') || amount.endsWith ('.'))) {
		    amount.chop (1);
		}

		indices += (indices.empty () ? "" : " ") + std::to_string (bone);
		weights += (weights.empty () ? "" : " ") + amount.toStdString ();
	    }

	    sample["indices"] = indices;
	    sample["weights"] = weights;
	}

	return samples;
    }
}

// the same for a joint and the settings the mesh is made with, but weights nobody painted are worked out again. The
// original leaves the weights of a skinned puppet alone when its skeleton is changed (2.9.74 wallpaperui
// `sub_1804B0740`)
void PuppetWarpDialog::changeLayout (const std::function<void ()>& change) {
    const bool painting = m_paint->isChecked ();
    const bool paintingDepth = m_depthPaint->isChecked ();

    m_paint->setChecked (false);

    if (!m_weightsPainted) {
	m_depthPaint->setChecked (false);
	m_weights.reset ();
	dropAutomaticWeights ();
    }

    keepPainted (change);
    m_paint->setChecked (painting);
    m_depthPaint->setChecked (paintingDepth);
}

// after a change of the mesh the painted weights and depth go to the points next to where they were
void PuppetWarpDialog::keepPainted (const std::function<void ()>& change) {
    // what is shown of the mesh has to be made again
    m_paint->setChecked (false);
    m_depthPaint->setChecked (false);

    json painted = paintedWeights ();
    const bool hasDepth = !m_depth.empty () && m_depthFor == m_subdivision->value ();
    std::vector<std::array<float, 2>> before;

    if (!painted.is_null () || hasDepth) {
	const auto picture = pictureNow ();

	before = WallpaperEngine::Editor::puppetGeometry (plainSource (), picture).points;
    }

    m_jointPlaces.clear ();
    change ();
    m_weights.reset ();
    m_weightsPainted = false;
    m_startWeights = json ();

    if (painted.is_array () && !m_jointPlaces.empty ()) {
	painted = withJoints (std::move (painted), m_jointPlaces);
    }

    if (before.empty ()) {
	return;
    }

    const auto picture = pictureNow ();
    const auto after = m_mesh.empty () ? PuppetMesh::lock (plainSource (), picture).points : m_mesh.points;
    const bool same = before == after;
    const std::vector<size_t> nearest = same ? std::vector<size_t> {} : PuppetMesh::nearestPoints (before, after);

    if (painted.is_array () && painted.size () == before.size ()) {
	json samples = same ? painted : json::array ();

	for (size_t i = 0; i < nearest.size (); i++) {
	    samples.push_back (painted[nearest[i]]);
	    samples.back ()["localpos"] = ObjectTemplates::compactVector3 (after[i][0], after[i][1], 0.0f);
	}

	m_startWeights = std::move (samples);
	m_startLayout = skeletonLayout ();
    }

    if (!hasDepth || m_depth.size () != before.size ()) {
	return;
    }

    m_depthFor = m_subdivision->value ();

    if (!same) {
	std::vector<float> depth;

	depth.reserve (nearest.size ());
	for (const size_t from : nearest) {
	    depth.push_back (m_depth[from]);
	}

	m_depth = std::move (depth);
	m_depthPositions.clear ();
    }
}

void PuppetWarpDialog::setMesh (const PuppetMesh::Mesh& mesh) {
    if (mesh == m_mesh) {
	return;
    }

    const bool wasLocked = !m_mesh.empty ();

    keepPainted ([&] { m_mesh = mesh; });

    if (mesh.empty ()) {
	PuppetMotion::dropShapes (m_motion);
    } else {
	PuppetMotion::keepPointsOf (m_motion, mesh);
    }

    m_subdivision->setEnabled (mesh.empty ());
    m_padding->setEnabled (mesh.empty ());
    m_holes->setEnabled (mesh.empty ());

    // the masks belong to the pieces of a mesh, with other pieces nobody knows to which
    if (!m_islands.empty () && (wasLocked || !mesh.empty ())) {
	const size_t count = WallpaperEngine::Editor::vertexIslandCount (lockedSource ());

	if (count != m_islands.size ()) {
	    m_islands.assign (count, {});
	    fillClipLists ();
	}
    }

    fillGeometry ();
}

void PuppetWarpDialog::setMotion (const PuppetMotion::Motion& motion) {
    m_motion = motion;
    fillGeometry ();
}

QStringList PuppetWarpDialog::jointNames () const {
    QStringList names;

    for (size_t i = 0; i < m_canvas->joints.size (); i++) {
	names
	    << (!m_canvas->names[i].empty () ? QString::fromStdString (m_canvas->names[i])
		    : i == 0                 ? QString ("base")
					     : QString ("bone %1").arg (i));
    }

    return names;
}

void PuppetWarpDialog::addGeometryControls (QVBoxLayout* side) {
    auto* topology = new QPushButton ("Edit Topology...");
    auto* shapes = new QPushButton ("Blend Shapes and Expressions...");
    auto* clips = new QPushButton ("Clips and Poses...");

    m_unlock = new QPushButton ("Unlock Geometry");
    m_geometry = new QLabel;
    m_geometry->setWordWrap (true);
    m_motionSummary = new QLabel;
    m_motionSummary->setWordWrap (true);
    topology->setToolTip (
	"Locks the geometry: the mesh no longer follows the picture and the subdivision, its vertices, edges and faces "
	"can be changed by hand"
    );
    side->addWidget (formHeading ("Geometry"));
    side->addWidget (m_geometry);
    side->addWidget (topology);
    side->addWidget (m_unlock);
    side->addWidget (formHeading ("Animation"));
    side->addWidget (m_motionSummary);
    side->addWidget (shapes);
    side->addWidget (clips);
    connect (topology, &QPushButton::clicked, this, &PuppetWarpDialog::editTopology);
    connect (shapes, &QPushButton::clicked, this, &PuppetWarpDialog::editShapes);
    connect (clips, &QPushButton::clicked, this, &PuppetWarpDialog::editClips);
    connect (m_unlock, &QPushButton::clicked, this, [this] {
	if (QMessageBox::question (
		this, "Unlock Geometry",
		"The mesh is made from the picture again. Changes to its topology and all blend shapes are lost."
	    )
	    == QMessageBox::Yes) {
	    setMesh ({});
	}
    });
    m_subdivision->setEnabled (m_mesh.empty ());
    m_padding->setEnabled (m_mesh.empty ());
    m_holes->setEnabled (m_mesh.empty ());
    fillGeometry ();
}

void PuppetWarpDialog::fillGeometry () {
    m_unlock->setEnabled (!m_mesh.empty ());
    m_geometry->setText (
	m_mesh.empty () ? QString ("The mesh comes from the picture.")
			: QString ("Locked: %1 vertices, %2 faces")
			      .arg (m_mesh.points.size ())
			      .arg (PuppetMesh::triangles (m_mesh).size ())
    );
    m_motionSummary->setText (QString ("%1 blend shapes, %2 expressions, %3 clips, %4 poses")
				  .arg (m_motion.shapes.size ())
				  .arg (m_motion.expressions.size ())
				  .arg (m_motion.clips.size ())
				  .arg (m_motion.poses.size ()));
}

void PuppetWarpDialog::editTopology () {
    const bool locked = !m_mesh.empty ();
    TopologyDialog window (sheetPicture (), lockGeometry (), m_appearances, this);

    askBeforeLosing (&window, [&window] { return window.mesh (); });

    if (window.exec () == QDialog::Accepted) {
	setMesh (window.mesh ());
    } else if (!locked) {
	setMesh ({});
    }
}

void PuppetWarpDialog::editShapes () {
    const bool locked = !m_mesh.empty ();
    ShapesDialog window (m_image, lockGeometry (), m_motion, jointNames (), this);

    askBeforeLosing (&window, [&window] { return window.motion (); });

    if (window.exec () == QDialog::Accepted) {
	setMotion (window.motion ());
    } else if (!locked) {
	setMesh ({});
    }
}

void PuppetWarpDialog::editClips () {
    const Layout now = skeletonLayout ();
    json source = plainSource ();
    const auto picture = pictureNow ();
    ClipsDialog::Puppet puppet;

    puppet.mesh = m_mesh.empty () ? PuppetMesh::lock (source, picture) : m_mesh;
    puppet.samples = PuppetWeightEditor (source, picture).samples ();
    puppet.skeleton = { now.joints, now.parents, {} };
    puppet.names = jointNames ();

    for (const auto& angles : m_canvas->angles) {
	puppet.skeleton.turns.push_back (angles[2]);
    }

    for (size_t i = 0; i < m_canvas->rules.size (); i++) {
	for (const auto& [target, mode] : m_canvas->rules[i]) {
	    puppet.rules.emplace_back (static_cast<int> (i), target);
	}
    }

    ClipsDialog window (m_image, std::move (puppet), m_motion, this);

    askBeforeLosing (&window, [&window] { return window.motion (); });

    if (window.exec () == QDialog::Accepted) {
	setMotion (window.motion ());
    }
}

void PuppetWarpDialog::ensureEditor () {
    const Layout now = skeletonLayout ();

    if (m_weights != nullptr && m_weightsFor == now) {
	return;
    }

    const auto picture = pictureNow ();

    m_weights = std::make_unique<WallpaperEngine::Editor::PuppetWeightEditor> (plainSource (), picture);
    m_weightsFor = now;

    if (m_canvas->weights != nullptr) {
	m_canvas->weights = m_weights.get ();
    }
}

void PuppetWarpDialog::enterWeights (bool on) {
    if (on && m_depthPaint != nullptr && m_depthPaint->isChecked ()) {
	m_depthPaint->setChecked (false);
    }

    if (!on) {
	m_canvas->weights = nullptr;
	m_canvas->depth = nullptr;
	m_canvas->update ();

	return;
    }

    ensureEditor ();

    if (m_canvas->selected < 0) {
	m_canvas->selected = 0;
    }

    m_canvas->depth = nullptr;
    m_canvas->weights = m_weights.get ();
    m_canvas->update ();
}

void PuppetWarpDialog::enterDepth (bool on) {
    if (on && m_paint != nullptr && m_paint->isChecked ()) {
	m_paint->setChecked (false);
    }

    if (!on) {
	m_canvas->weights = nullptr;
	m_canvas->depth = nullptr;
	m_canvas->update ();

	return;
    }

    ensureEditor ();

    if (m_depthFor != m_subdivision->value () || m_depth.size () != m_weights->points ().size ()) {
	m_depth.assign (m_weights->points ().size (), 0.0f);
	m_depthPositions.clear ();
	m_depthFor = m_subdivision->value ();
    }

    ensureDepthPositions ();
    m_canvas->depthPositions = &m_depthPositions;

    if (m_canvas->selected < 0) {
	m_canvas->selected = 0;
    }

    m_canvas->depthRange = static_cast<float> (m_width + m_height) * 0.05f;
    m_canvas->depth = &m_depth;
    m_canvas->weights = m_weights.get ();
    m_canvas->update ();
}

void PuppetWarpDialog::paintDab (QPointF pixel) {
    if (m_depthPaint != nullptr && m_depthPaint->isChecked ()) {
	paintDepthAt (pixel, m_depthKind);
    } else {
	paintAt (pixel, m_brushKind);
    }
}

void PuppetWarpDialog::paintAt (QPointF pixel, int kind) {
    if (m_weights == nullptr || m_canvas->selected < 0) {
	return;
    }

    WallpaperEngine::Editor::WeightBrush brush;
    const QRectF box = m_canvas->area ();
    const double scale = box.width () / m_width;

    brush.x = static_cast<float> (pixel.x () - m_width / 2.0);
    brush.y = static_cast<float> (m_height / 2.0 - pixel.y ());
    brush.scaleX = brush.scaleY = static_cast<float> (scale);
    brush.size = static_cast<float> (m_size->value ());
    brush.hardness = m_hardness->value () / 100.0f;
    brush.opacity = m_opacity->value () / 100.0f;
    brush.amount = m_amount->value () / 100.0f;
    m_weights->dab (
	kind == 0       ? WallpaperEngine::Editor::PuppetWeightEditor::Brush::Add
	    : kind == 1 ? WallpaperEngine::Editor::PuppetWeightEditor::Brush::Subtract
			: WallpaperEngine::Editor::PuppetWeightEditor::Brush::Smooth,
	m_canvas->selected, brush
    );
    m_weightsPainted = true;
}

void PuppetWarpDialog::setWeightsMode (bool on) { m_paint->setChecked (on); }

json PuppetWarpDialog::ikValue (const std::string& key) const {
    const int at = m_canvas->selected;

    if (at < 0 || static_cast<size_t> (at) >= m_canvas->presets.size ()) {
	return json ();
    }

    const auto& extra = m_canvas->extras[static_cast<size_t> (at)];

    if (extra.contains (key)) {
	return extra[key];
    }

    const json base = WallpaperEngine::Editor::ObjectTemplates::physicsConstraints (
	PHYSICS_PRESETS[static_cast<size_t> (m_canvas->presets[static_cast<size_t> (at)])], 67
    );

    if (base.is_object () && base.contains (key)) {
	return base[key];
    }

    static const json defaults = WallpaperEngine::Editor::ObjectTemplates::physicsDefaults (67);

    return defaults.contains (key) ? defaults[key] : json ();
}

namespace {
    constexpr double PI = 3.14159265358979323846;
}

// the Advanced tab's spring and rigid fields (`views/templates/physicsconstraints.html` of the original, modes `spring`
// and `rigid`): rotation and translation physics with their stiffness, friction, inertia, reach and axes, gravity with
// the tip's mass and direction, the tip's size and forward angle, and the rotation and torque limits. Every edit is one
// key of the bone's constraints
void PuppetWarpDialog::buildPhysicsFields () {
    m_simMode = new QComboBox;

    for (const auto& [label, mode] : { std::pair<const char*, const char*> { "Not simulated", "" },
				       { "Spring physics", "spring" },
				       { "Rigid physics", "rigid" },
				       { "Kinematic chain", "ik" },
				       { "IK constraints", "ikc" } }) {
	m_simMode->addItem (label, mode);
    }

    connect (m_simMode, &QComboBox::activated, this, [this] (int index) {
	// the same one again keeps the mass and friction that were set
	if (const std::string mode = m_simMode->itemData (index).toString ().toStdString ();
	    mode != simulationMode ()) {
	    setSimulationMode (mode);
	}
    });
    m_physBox = new QWidget;

    auto* form = new QFormLayout (m_physBox);

    form->setContentsMargins (0, 0, 0, 0);

    const auto set = [this] (const std::string& key, const json& value) {
	if (!m_physicsRefreshing) {
	    setIkValue (key, value);
	    refreshPhysicsFields ();
	}
    };
    const auto check = [&] (const std::string& key, const QString& label) {
	auto* box = new QCheckBox (label);

	connect (box, &QCheckBox::toggled, this, [set, key] (bool on) { set (key, on); });
	m_physField[key] = box;
	m_physRow[key] = box;
	form->addRow (box);
    };
    // the original's boxes are plain number inputs, only its sliders have the template's floor and ceil: a file's 200
    // for Max distance (slider ceil 100) or 600 for the rope's tip mass shows as it is
    const auto number = [&] (const std::string& key, const QString& label, int decimals) {
	auto* spin = doubleSpin (-1000000.0, 1000000.0, decimals);
	connect (spin, &QDoubleSpinBox::valueChanged, this, [set, key] (double value) { set (key, value); });
	m_physField[key] = spin;
	form->addRow (label, spin);
	m_physRow[key] = spin;
    };
    const auto angle = [&] (const std::string& key, const QString& label, double low, double high, bool direction) {
	auto* spin = doubleSpin (low, high, 0);
	connect (spin, &QDoubleSpinBox::valueChanged, this, [set, key, direction] (double degrees) {
	    set (
		key,
		direction ? WallpaperEngine::Editor::ObjectTemplates::directionText (degrees)
			  : WallpaperEngine::Editor::ObjectTemplates::limitText (degrees)
	    );
	});
	m_physField[key] = spin;
	form->addRow (label, spin);
	m_physRow[key] = spin;
    };
    const auto axes = [&] (const std::string& x, const std::string& y, const std::string& z, const QString& label) {
	auto* row = new QWidget;
	auto* layout = new QHBoxLayout (row);

	layout->setContentsMargins (0, 0, 0, 0);

	for (const auto& [key, name] : { std::pair<std::string, const char*> { x, "X" }, { y, "Y" }, { z, "Z" } }) {
	    auto* box = new QCheckBox (name);

	    connect (box, &QCheckBox::toggled, this, [set, key] (bool on) { set (key, on); });
	    m_physField[key] = box;
	    layout->addWidget (box);
	}

	form->addRow (label, row);
	m_physRow[x] = row;
	m_physRow["axes:" + x] = row;
    };

    check ("r", "Physics rotation");
    number ("rs", "Rotational stiffness", 1);
    number ("rf", "Rotational friction", 1);
    number ("ri", "Rotational inertia", 1);
    axes ("rax", "ray", "raz", "Rotation axes");
    check ("t", "Physics translation");
    number ("ts", "Translational stiffness", 1);
    number ("tf", "Translational friction", 1);
    number ("ti", "Translational inertia", 1);
    number ("tm", "Max distance", 1);
    axes ("tax", "tay", "taz", "Translation axes");
    check ("ge", "Gravity enabled");
    number ("m", "Tip mass", 1);
    angle ("gd", "Gravity direction", -360.0, 360.0, true);
    number ("s", "Tip size", 0);
    angle ("a", "Tip forward angle", -360.0, 360.0, true);
    check ("la", "Limit rotation");
    angle ("lamin", "Min angle", -180.0, 180.0, false);
    angle ("lamax", "Max angle", -180.0, 180.0, false);
    check ("lt", "Limit torque");
    number ("ltmax", "Max torque", 0);
    m_physBox->setVisible (false);
}

// the Skeleton page's bone panel of the original: Name, Origin and Angles of the selected bone. The file's origins are
// world positions in layer units and its angles radians; here the joint moves on the picture and the angles are in
// degrees
void PuppetWarpDialog::buildBonePanel () {
    m_boneBox = new QWidget;

    auto* form = new QFormLayout (m_boneBox);

    form->setContentsMargins (0, 0, 0, 0);
    m_boneName = new QLineEdit;
    m_boneName->setPlaceholderText ("Bone name");
    form->addRow ("Bone name", m_boneName);

    const auto pair = [&] (QDoubleSpinBox*& x, QDoubleSpinBox*& y, double limitX, double limitY) {
	auto* row = new QWidget;
	auto* layoutRow = new QHBoxLayout (row);

	layoutRow->setContentsMargins (0, 0, 0, 0);
	x = new QDoubleSpinBox;
	y = new QDoubleSpinBox;
	x->setRange (-limitX, limitX);
	y->setRange (-limitY, limitY);

	for (auto* spin : { x, y }) {
	    spin->setDecimals (2);
	    layoutRow->addWidget (spin);
	}

	return row;
    };

    form->addRow ("Origin", pair (m_originX, m_originY, m_width / 2.0, m_height / 2.0));

    auto* angles = new QWidget;
    auto* anglesRow = new QHBoxLayout (angles);

    anglesRow->setContentsMargins (0, 0, 0, 0);

    for (auto& spin : m_boneAngle) {
	spin = doubleSpin (-100000.0, 100000.0, 2);
	spin->setSuffix (QString::fromUtf8 ("\xC2\xB0"));
	anglesRow->addWidget (spin);
    }

    form->addRow ("Angles", angles);
    connect (m_boneName, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (m_canvas->selected >= 0) {
	    m_canvas->names[static_cast<size_t> (m_canvas->selected)] = text.toStdString ();
	}
    });

    const auto moved = [this] {
	const int at = m_canvas->selected;

	if (at <= 0 || m_boneRefreshing) {
	    return;
	}

	// a joint can lie outside the picture, where the boxes do not reach
	const QPointF before = m_canvas->joints[static_cast<size_t> (at)];
	const QPointF pixel (
	    m_width / 2.0 + enteredNumber (m_originX, before.x () - m_width / 2.0),
	    m_height / 2.0 - enteredNumber (m_originY, m_height / 2.0 - before.y ())
	);

	changeLayout ([&] { m_canvas->joints[static_cast<size_t> (at)] = pixel; });
	m_canvas->update ();
    };

    connect (m_originX, &QDoubleSpinBox::valueChanged, this, moved);
    connect (m_originY, &QDoubleSpinBox::valueChanged, this, moved);

    for (size_t axis = 0; axis < 3; axis++) {
	connect (m_boneAngle[axis], &QDoubleSpinBox::valueChanged, this, [this, axis] (double degrees) {
	    const int at = m_canvas->selected;

	    if (at >= 0 && !m_boneRefreshing) {
		m_canvas->angles[static_cast<size_t> (at)][axis] = degrees;
	    }
	});
    }
}

void PuppetWarpDialog::setBone (size_t index, const std::string& name, const std::array<double, 3>& degrees) {
    if (index >= m_canvas->joints.size ()) {
	return;
    }

    m_canvas->names[index] = name;
    m_canvas->angles[index] = degrees;
    refreshBone ();
}

double PuppetWarpDialog::physicsFieldValue (const std::string& key) const {
    const auto field = m_physField.find (key);

    if (field == m_physField.end ()) {
	return 0.0;
    }

    const auto* spin = qobject_cast<const QDoubleSpinBox*> (field->second);

    return spin != nullptr ? spin->value () : 0.0;
}

void PuppetWarpDialog::refreshBone () {
    if (m_boneBox == nullptr) {
	return;
    }

    const int at = m_canvas->selected;
    const bool valid = at >= 0 && static_cast<size_t> (at) < m_canvas->joints.size ();

    m_boneRefreshing = true;
    m_boneBox->setEnabled (valid);
    m_boneName->setText (valid ? QString::fromStdString (m_canvas->names[static_cast<size_t> (at)]) : QString ());

    if (valid) {
	const QPointF joint = m_canvas->joints[static_cast<size_t> (at)];

	m_originX->setValue (joint.x () - m_width / 2.0);
	m_originY->setValue (m_height / 2.0 - joint.y ());

	for (size_t axis = 0; axis < 3; axis++) {
	    m_boneAngle[axis]->setValue (m_canvas->angles[static_cast<size_t> (at)][axis]);
	}
    }

    m_originX->setEnabled (valid && at > 0);
    m_originY->setEnabled (valid && at > 0);
    m_boneRefreshing = false;
}

std::string PuppetWarpDialog::simulationMode () const {
    if (m_canvas->selected <= 0) {
	return "";
    }

    for (const auto& [key, kind] : { std::pair<const char*, const char*> { "se", "spring" },
				     { "re", "rigid" },
				     { "ik", "ik" },
				     { "ikce", "ikc" } }) {
	if (ikValue (key) == true) {
	    return kind;
	}
    }

    return "";
}

void PuppetWarpDialog::setSimulationMode (const std::string& mode) {
    const int at = m_canvas->selected;

    if (at <= 0 || static_cast<size_t> (at) >= m_canvas->extras.size ()) {
	return;
    }

    auto& keys = m_canvas->extras[static_cast<size_t> (at)];
    const bool rope = mode == "ik" && ikValue ("ikm") == "rope";

    keys["se"] = mode == "spring";
    keys["re"] = mode == "rigid";
    keys["ik"] = mode == "ik";
    keys["ikce"] = mode == "ikc";
    keys["m"] = rope ? 600 : 20;
    keys["tf"] = rope ? 5 : 20;
    keys["ikg"] = !rope;
    keys["ikr"] = !rope;
    refreshIk ();
    m_canvas->update ();
}

void PuppetWarpDialog::refreshPhysicsFields () {
    if (m_physBox == nullptr) {
	return;
    }

    {
	const QSignalBlocker blocker (m_simMode);
	const std::string mode = simulationMode ();

	for (int i = 0; i < m_simMode->count (); i++) {
	    if (m_simMode->itemData (i).toString ().toStdString () == mode) {
		m_simMode->setCurrentIndex (i);
	    }
	}
    }

    const int at = m_canvas->selected;
    const bool spring = at > 0 && ikValue ("se") == true;
    const bool rigid = at > 0 && ikValue ("re") == true;

    m_physBox->setVisible ((spring || rigid) && advancedLayout ());

    if (!spring && !rigid) {
	return;
    }

    const auto flag = [this] (const char* key) { return ikValue (key) == true; };
    const auto direction = [this] (const char* key) {
	const json value = ikValue (key);
	double x = 1.0;
	double y = 0.0;

	if (value.is_string ()) {
	    std::sscanf (value.get<std::string> ().c_str (), "%lf %lf", &x, &y);
	}

	return std::round (std::atan2 (-y, x) * 180.0 / PI);
    };
    const auto limit = [this] (const char* key) {
	const json value = ikValue (key);
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;

	if (value.is_string ()) {
	    std::sscanf (value.get<std::string> ().c_str (), "%lf %lf %lf", &x, &y, &z);
	}

	return std::round (z * 180.0 / PI);
    };

    m_physicsRefreshing = true;

    for (const auto& [key, widget] : m_physField) {
	if (auto* box = qobject_cast<QCheckBox*> (widget)) {
	    box->setChecked (flag (key.c_str ()));
	} else if (auto* spin = qobject_cast<QDoubleSpinBox*> (widget)) {
	    if (key == "gd" || key == "a") {
		spin->setValue (direction (key.c_str ()));
	    } else if (key == "lamin" || key == "lamax") {
		spin->setValue (limit (key.c_str ()));
	    } else if (ikValue (key).is_number ()) {
		spin->setValue (ikValue (key).get<double> ());
	    }
	}
    }

    const bool rotation = flag ("r");
    const bool translation = flag ("t");
    const bool gravity = flag ("ge");
    const auto show = [this] (const std::string& key, bool on) {
	auto* form = qobject_cast<QFormLayout*> (m_physBox->layout ());

	if (const auto row = m_physRow.find (key); row != m_physRow.end () && form != nullptr) {
	    form->setRowVisible (row->second, on);
	}
    };

    show ("rs", spring && rotation);
    show ("rf", rotation);
    show ("ri", rotation);
    show ("rax", rotation);
    show ("ts", spring && translation);
    show ("tf", translation);
    show ("ti", translation);
    show ("tm", translation);
    show ("tax", translation);
    show ("m", gravity);
    show ("gd", gravity);
    show ("lamin", flag ("la"));
    show ("lamax", flag ("la"));
    show ("ltmax", flag ("lt"));
    m_physicsRefreshing = false;
}

// the presets the selected joint's bone may take (the original's constraints window by the bone's role in an IK chain)
void PuppetWarpDialog::refreshPhysicsRole () {
    const int at = m_canvas->selected;
    const int role = at > 0 ? m_canvas->chainRole (at) : 0;
    auto* model = qobject_cast<QStandardItemModel*> (m_physics->model ());

    m_physics->setEnabled (at > 0 && role != 3);

    if (m_simMode != nullptr) {
	m_simMode->setEnabled (at > 0 && role != 3);

	if (auto* modes = qobject_cast<QStandardItemModel*> (m_simMode->model ())) {
	    for (int i = 0; i < m_simMode->count (); i++) {
		const bool intermediateOnly = m_simMode->itemData (i).toString () == "ikc";
		const bool allowed = i == 0 || (role == 2 ? intermediateOnly : !intermediateOnly);

		if (QStandardItem* item = modes->item (i)) {
		    item->setEnabled (allowed);
		}
	    }
	}
    }

    if (model == nullptr) {
	return;
    }

    for (int i = 0; i < m_physics->count (); i++) {
	const bool constrainedOnly = i == IK_CONSTRAINED;
	const bool allowed = role == 2
	    ? (i == 0 || constrainedOnly)
	    : !constrainedOnly || m_canvas->presets[static_cast<size_t> (at > 0 ? at : 0)] == IK_CONSTRAINED;

	if (QStandardItem* item = model->item (i)) {
	    item->setEnabled (allowed);
	}
    }
}

void PuppetWarpDialog::setIkValue (const std::string& key, const json& value) {
    const int at = m_canvas->selected;

    if (at < 0 || static_cast<size_t> (at) >= m_canvas->extras.size ()) {
	return;
    }

    m_canvas->extras[static_cast<size_t> (at)][key] = value;
    refreshIk ();
    m_canvas->update ();
}

bool PuppetWarpDialog::advancedLayout () const {
    const json layout = ikValue ("layout");

    return layout.is_string () && layout.get<std::string> () == "advanced";
}

void PuppetWarpDialog::refreshLayout () {
    if (m_layoutSimple == nullptr) {
	return;
    }

    const int at = m_canvas->selected;
    const bool advanced = at > 0 && advancedLayout ();
    const int preset = at > 0 ? m_canvas->presets[static_cast<size_t> (at)] : 0;
    const bool responsive = preset != 0 && PHYSICS_PRESETS[static_cast<size_t> (preset)] != "ik2limbs"
	&& PHYSICS_PRESETS[static_cast<size_t> (preset)] != "ikconstrained";

    m_layoutSimple->setEnabled (at > 0);
    m_layoutAdvanced->setEnabled (at > 0);
    m_layoutSimple->setChecked (!advanced);
    m_layoutAdvanced->setChecked (advanced);
    m_physics->setVisible (!advanced);
    m_response->setVisible (!advanced && responsive);
    m_simRow->setVisible (advanced);
}

// the IK controls show the selected joint's keys: only for an IK preset, and only what the original's window shows for
// the behaviour (the orientation controller and the end bone rotation of an inverse kinematics chain, the physics of a
// rope)
void PuppetWarpDialog::refreshIk () {
    if (m_physics != nullptr) {
	refreshPhysicsRole ();
	refreshLayout ();
	refreshPhysicsFields ();
    }

    const int at = m_canvas->selected;
    const bool known = at > 0 && static_cast<size_t> (at) < m_canvas->presets.size ();
    const bool chain = known && ikValue ("ik") == true;
    const bool limited = known && ikValue ("ikce") == true;

    m_ikBox->setVisible ((chain || limited) && advancedLayout ());

    if (!chain && !limited) {
	return;
    }

    json values = json::object ();

    for (const char* key :
	 { "ikd", "ikm", "ikg", "ikr", "ikrd", "ge", "ikse", "ikfe", "m", "tf", "ikrmin", "ikrmax" }) {
	values[key] = ikValue (key);
    }

    m_ikBox->setConstraint (values, chain, limited);
}

static QString jointLabel (int index) { return index == 0 ? QString ("base") : QString ("bone %1").arg (index); }

void PuppetWarpDialog::refreshBlend () {
    const int at = m_canvas->selected;
    const bool shown = at > 0 && static_cast<size_t> (at) < m_canvas->rules.size ();

    m_blendBox->setVisible (shown);

    if (!shown) {
	return;
    }

    const auto& list = m_canvas->rules[static_cast<size_t> (at)];
    const int row = m_blendList->currentRow ();
    const QSignalBlocker listLock (m_blendList);

    m_blendList->clear ();

    for (const auto& [target, mode] : list) {
	m_blendList->addItem (
	    jointLabel (target)
	    + (mode.empty ()          ? QString ()
		   : mode == "origin" ? " (origin)"
				      : " (origin and angles)")
	);
    }

    if (!list.empty ()) {
	m_blendList->setCurrentRow (std::clamp (row, 0, static_cast<int> (list.size ()) - 1));
    }

    const QSignalBlocker addLock (m_blendAdd);

    m_blendAdd->clear ();
    m_blendAdd->addItem ("Add blend rule: < Select a bone >", -1);

    for (size_t joint = 0; joint < m_canvas->joints.size (); joint++) {
	const bool taken = std::any_of (list.begin (), list.end (), [joint] (const auto& rule) {
	    return rule.first == static_cast<int> (joint);
	});

	// the original's list (`getBoneInfos`) leaves out the bone itself and everything
	// below it
	bool below = false;

	for (int up = m_canvas->parents[joint]; up >= 0 && !below; up = m_canvas->parents[static_cast<size_t> (up)]) {
	    below = up == at;
	}

	if (static_cast<int> (joint) != at && !taken && !below) {
	    m_blendAdd->addItem (jointLabel (static_cast<int> (joint)), static_cast<int> (joint));
	}
    }

    const bool modes = ikValue ("ik") == true;
    const int current = m_blendList->currentRow ();

    m_blendMode->setVisible (modes && current >= 0);

    if (modes && current >= 0) {
	const QSignalBlocker modeLock (m_blendMode);

	m_blendMode->setCurrentIndex (list[static_cast<size_t> (current)].second == "origin" ? 1 : 0);
    }
}

void PuppetWarpDialog::addBlendRule (int target) {
    const int at = m_canvas->selected;

    if (at <= 0 || static_cast<size_t> (at) >= m_canvas->rules.size () || target < 0 || target == at
	|| static_cast<size_t> (target) >= m_canvas->joints.size ()) {
	return;
    }

    auto& list = m_canvas->rules[static_cast<size_t> (at)];

    if (std::none_of (list.begin (), list.end (), [target] (const auto& rule) { return rule.first == target; })) {
	list.emplace_back (target, std::string ());
    }

    refreshBlend ();
}

void PuppetWarpDialog::setBlendMode (size_t rule, const std::string& mode) {
    const int at = m_canvas->selected;

    if (at <= 0 || static_cast<size_t> (at) >= m_canvas->rules.size ()
	|| rule >= m_canvas->rules[static_cast<size_t> (at)].size ()) {
	return;
    }

    m_canvas->rules[static_cast<size_t> (at)][rule].second = mode;
    refreshBlend ();
}

size_t PuppetWarpDialog::blendRuleCount () const {
    const int at = m_canvas->selected;

    return at > 0 && static_cast<size_t> (at) < m_canvas->rules.size ()
	? m_canvas->rules[static_cast<size_t> (at)].size ()
	: 0;
}

void PuppetWarpDialog::setDepthMode (bool on) { m_depthPaint->setChecked (on); }

static void ensureDepth (
    std::vector<float>& depth, std::vector<std::array<float, 2>>& positions, int& depthFor, size_t count,
    int subdivision
) {
    if (depthFor != subdivision || depth.size () != count) {
	depth.assign (count, 0.0f);
	positions.clear ();
	depthFor = subdivision;
    }
}

void PuppetWarpDialog::ensureDepthPositions () {
    if (m_weights != nullptr && m_depthPositions.size () != m_weights->points ().size ()) {
	m_depthPositions = m_weights->points ();
    }
}

void PuppetWarpDialog::resetView3d () {
    m_view.reset ();
    m_canvas->update ();
}

bool PuppetWarpDialog::importDepth (const QImage& picture) {
    if (picture.isNull ()) {
	return false;
    }

    ensureEditor ();
    ensureDepth (m_depth, m_depthPositions, m_depthFor, m_weights->points ().size (), m_subdivision->value ());

    const QImage grey = picture.convertToFormat (QImage::Format_Grayscale8);
    std::vector<uint8_t> pixels (static_cast<size_t> (grey.width ()) * static_cast<size_t> (grey.height ()));

    for (int y = 0; y < grey.height (); y++) {
	std::copy_n (
	    grey.constScanLine (y), grey.width (), pixels.begin () + static_cast<std::ptrdiff_t> (y) * grey.width ()
	);
    }

    std::vector<std::array<float, 2>> scaled;
    const double sx = static_cast<double> (grey.width ()) / m_width;
    const double sy = static_cast<double> (grey.height ()) / m_height;

    for (const auto& point : m_weights->points ()) {
	scaled.push_back ({ static_cast<float> (point[0] * sx), static_cast<float> (point[1] * sy) });
    }

    m_depth = WallpaperEngine::Editor::depthFromGrey (scaled, pixels, grey.width (), grey.height ());
    m_depthPositions.clear ();

    const float factor = static_cast<float> (m_width + m_height) / static_cast<float> (grey.width () + grey.height ());

    for (float& value : m_depth) {
	value *= factor;
    }

    m_canvas->update ();

    return true;
}

QImage PuppetWarpDialog::exportDepth () {
    ensureEditor ();
    ensureDepth (m_depth, m_depthPositions, m_depthFor, m_weights->points ().size (), m_subdivision->value ());

    ensureDepthPositions ();

    // the real editor's file is transparent where the mesh is not (and opaque grey where it is)
    std::vector<bool> covered;
    const auto grey = WallpaperEngine::Editor::depthToGrey (
	m_depthPositions, m_weights->faces (), m_depth, m_width, m_height, &covered
    );
    QImage out (m_width, m_height, QImage::Format_RGBA8888);

    out.fill (Qt::transparent);

    for (int y = 0; y < m_height; y++) {
	for (int x = 0; x < m_width; x++) {
	    const size_t at = static_cast<size_t> (y) * static_cast<size_t> (m_width) + static_cast<size_t> (x);

	    if (covered[at]) {
		out.setPixelColor (x, y, QColor (grey[at], grey[at], grey[at], 255));
	    }
	}
    }

    return out;
}

bool PuppetWarpDialog::hasPaintedDepth () const {
    return std::any_of (m_depth.begin (), m_depth.end (), [] (float value) { return value != 0.0f; });
}

void PuppetWarpDialog::paintDepthAt (QPointF pixel, int kind) {
    if (m_weights == nullptr || m_depth.size () != m_weights->points ().size ()) {
	return;
    }

    ensureDepthPositions ();

    WallpaperEngine::Editor::DepthBrush brush;
    const QRectF box = m_canvas->area ();
    const double scale = box.width () / m_width;

    brush.x = static_cast<float> (pixel.x () - m_width / 2.0);
    brush.y = static_cast<float> (m_height / 2.0 - pixel.y ());
    brush.scaleX = brush.scaleY = static_cast<float> (scale);
    brush.size = static_cast<float> (m_size->value ());
    brush.hardness = m_hardness->value () / 100.0f;
    brush.opacity = m_opacity->value () / 100.0f;
    brush.extent = static_cast<float> (m_width + m_height);

    const auto world = WallpaperEngine::Editor::worldPositions (m_view.view, m_depthPositions, m_depth);
    std::vector<WallpaperEngine::Editor::Vec3> shown (world.size ());

    // what the camera has behind it lies out of every brush's reach
    for (size_t i = 0; i < world.size (); i++) {
	shown[i] = m_view.seen (world[i]).value_or (WallpaperEngine::Editor::Vec3 { 1e9f, 1e9f, 0.0f });
    }

    if (kind == 4) {
	const auto hit = WallpaperEngine::Editor::pickMesh (shown, m_weights->faces (), brush.x, brush.y);
	const WallpaperEngine::Editor::Vec3 point
	    = hit ? m_view.unseen (*hit) : WallpaperEngine::Editor::Vec3 { brush.x, brush.y, 0.0f };
	const float nearer = hit && m_view.eye ? 1.0f / (*hit)[2] : 1.0f;
	const auto before = m_smudgeFrom;

	m_smudgeFrom = std::array<float, 2> { brush.x, brush.y };

	if (!before) {
	    return;
	}

	const float dx = brush.x - (*before)[0];
	const float dy = brush.y - (*before)[1];

	if (dx * dx + dy * dy <= 0.01f) {
	    return;
	}

	WallpaperEngine::Editor::smudgeDepthDab (
	    m_depthPositions, m_depth, world, m_view.view, point, { dx * nearer, dy * nearer, 0.0f }, brush
	);

	return;
    }

    std::vector<std::array<float, 2>> seen (world.size ());

    for (size_t i = 0; i < world.size (); i++) {
	seen[i] = { shown[i][0], shown[i][1] };
    }

    WallpaperEngine::Editor::paintDepthDab (
	m_depth, seen,
	kind == 0       ? WallpaperEngine::Editor::DepthBrushType::Raise
	    : kind == 1 ? WallpaperEngine::Editor::DepthBrushType::Lower
	    : kind == 2 ? WallpaperEngine::Editor::DepthBrushType::Flatten
			: WallpaperEngine::Editor::DepthBrushType::Smooth,
	brush
    );
}

size_t PuppetWarpDialog::nearestPoint (QPointF pixel) const {
    size_t best = 0;
    double bestDistance = 1e30;

    const auto& points = m_weights->points ();

    for (size_t i = 0; i < points.size (); i++) {
	const auto& point = points[i];
	const double distance
	    = std::hypot (point[0] + m_width / 2.0 - pixel.x (), m_height / 2.0 - point[1] - pixel.y ());

	if (distance < bestDistance) {
	    bestDistance = distance;
	    best = i;
	}
    }

    return best;
}

float PuppetWarpDialog::depthNear (QPointF pixel) const {
    if (m_weights == nullptr || m_depth.size () != m_weights->points ().size ()) {
	return 0.0f;
    }

    return m_depth[nearestPoint (pixel)];
}

float PuppetWarpDialog::weightNear (QPointF pixel, int bone) const {
    if (m_weights == nullptr) {
	return 0.0f;
    }

    return m_weights->weightOf (nearestPoint (pixel), static_cast<size_t> (bone));
}
}
