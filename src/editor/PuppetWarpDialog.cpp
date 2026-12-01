#include "PuppetWarpDialog.h"
#include "MaskPaintDialog.h"

#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetDepth.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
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
    std::vector<std::string> names;
    std::vector<std::array<double, 3>> angles;
    std::function<void ()> jointMoved;
    std::vector<std::vector<std::pair<int, std::string>>> rules;
    const WallpaperEngine::Editor::PuppetWeightEditor* weights = nullptr;
    const std::vector<float>* depth = nullptr;
    float depthRange = 1.0f;
    WallpaperEngine::Editor::PuppetView* view = nullptr;
    const std::vector<std::array<float, 2>>* depthPositions = nullptr;
    bool shading = false;
    int wireframeOpacity = 10;
    std::function<void (QPointF pixel)> dab;
    std::function<void ()> strokeStarted;
    std::function<void ()> selectionChanged;
    int brushSize = 40;

    void addJoint (QPointF pixel) {
	parents.push_back (joints.empty () ? -1 : (selected >= 0 ? selected : static_cast<int> (joints.size ()) - 1));
	joints.push_back (pixel);
	presets.push_back (0);
	responses.push_back (67);
	extras.push_back (json::object ());
	names.emplace_back ();
	angles.push_back ({ 0.0, 0.0, 0.0 });
	rules.emplace_back ();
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
	std::vector<std::string> keptNames;
	std::vector<std::array<double, 3>> keptAngles;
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
	    keptNames.push_back (names[i]);
	    keptAngles.push_back (angles[i]);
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
	names = keptNames;
	angles = keptAngles;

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

    // the bone constraints window's three kinds of bone (wallpaperui `sub_14017DEE0`): 0 on no IK chain (the regular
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

    void drawTurnedMesh (QPainter& painter) {
	const auto& points = depthPositions != nullptr && depthPositions->size () == depth->size ()
	    ? *depthPositions
	    : weights->points ();
	const auto world = WallpaperEngine::Editor::worldPositions (view->view, points, *depth);
	using WallpaperEngine::Editor::Vec3;
	const std::vector<Vec3> normals = shading
	    ? WallpaperEngine::Editor::vertexNormals (points, *depth, weights->faces ())
	    : std::vector<Vec3> {};
	std::vector<size_t> order (weights->faces ().size ());

	for (size_t i = 0; i < order.size (); i++) {
	    order[i] = i;
	}

	const auto zOf = [&] (size_t face) {
	    const auto& f = weights->faces ()[face];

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
	    const auto& face = weights->faces ()[index];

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

	for (const auto& face : weights->faces ()) {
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

    // the weights window greys the bones of IK chains (0.3, `sub_140328920`): an end bone and `ikd` parents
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
	    removeBranch (near);

	    return;
	}

	if (event->button () != Qt::LeftButton) {
	    return;
	}

	if (near >= 0) {
	    m_dragging = weights != nullptr ? -1 : near;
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

	addJoint (pixel);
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
	m_dragging = -1;
	m_painting = false;
	m_camera = Qt::NoButton;
    }

    void leaveEvent (QEvent*) override {
	m_hover.reset ();
	update ();
    }

private:
    QImage m_picture;
    int m_dragging = -1;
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
    m_alpha.resize (static_cast<size_t> (image.width) * image.height);

    for (size_t i = 0; i < m_alpha.size (); i++) {
	m_alpha[i] = image.rgba[i * 4 + 3];
    }

    setWindowTitle ("Edit Puppet Warp");

    const QImage picture
	= QImage (image.rgba.data (), image.width, image.height, image.width * 4, QImage::Format_RGBA8888).copy ();

    m_canvas = new JointCanvas (picture);

    const Settings initial = start.joints.size () >= 2 ? start : defaultSettings (image.width, image.height);

    loadJoints (initial);

    auto* layout = new QHBoxLayout (this);
    auto* side = new QVBoxLayout;
    auto* buttons = okCancelBox (this);

    m_startWeights = start.weights;
    addSkeletonControls (side, initial);
    buildBonePanel ();
    side->addWidget (m_boneBox);
    addPhysicsControls (side);
    buildIkBox ();
    buildBlendBox ();
    side->addWidget (m_ikBox);
    side->addWidget (m_blendBox);
    addWeightControls (side);
    addExtrusionControls (side, initial);
    addChannelControls (side, initial);
    addMaskControls (side, initial);
    connectCanvas ();
    m_canvas->selectionChanged ();
    refreshLayout ();

    side->addStretch (1);
    side->addWidget (buttons);
    layout->addWidget (m_canvas, 1);
    layout->addLayout (side);
    resize (900, 640);
}

void PuppetWarpDialog::loadJoints (const Settings& initial) {
    for (size_t i = 0; i < initial.joints.size (); i++) {
	m_canvas->joints.emplace_back (
	    initial.joints[i].first + m_width / 2.0, m_height / 2.0 - initial.joints[i].second
	);
	m_canvas->parents.push_back (
	    initial.parents.size () == initial.joints.size () ? initial.parents[i] : static_cast<int> (i) - 1
	);

	const std::string preset = i < initial.physics.size () ? initial.physics[i] : std::string ();
	const auto known = std::find (PHYSICS_PRESETS.begin (), PHYSICS_PRESETS.end (), preset);

	m_canvas->presets.push_back (
	    known == PHYSICS_PRESETS.end () ? 0 : static_cast<int> (known - PHYSICS_PRESETS.begin ())
	);
	m_canvas->responses.push_back (i < initial.responsiveness.size () ? initial.responsiveness[i] : 67);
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
    m_subdivision = intSpin (0, 4, initial.subdivision);
    m_sway = new QCheckBox ("Sway animation");
    m_sway->setChecked (initial.sway);
    m_amplitude = doubleSpin (0.5, 45.0);
    m_amplitude->setSuffix (" degrees");
    m_amplitude->setValue (initial.swayDegrees);
    m_delay = intSpin (0, 12);
    m_delay->setSuffix (" frames");
    m_delay->setValue (initial.delayFrames);
    form->addRow ("Mesh subdivision", m_subdivision);
    form->addRow (m_sway);
    form->addRow ("Sway amplitude", m_amplitude);
    form->addRow ("Delay per bone", m_delay);
    connect (m_sway, &QCheckBox::toggled, m_amplitude, &QWidget::setEnabled);
    connect (m_sway, &QCheckBox::toggled, m_delay, &QWidget::setEnabled);
    m_amplitude->setEnabled (initial.sway);
    m_delay->setEnabled (initial.sway);
    connect (reset, &QPushButton::clicked, this, [this] {
	const Settings fresh = defaultSettings (m_width, m_height);

	m_canvas->joints.clear ();
	m_canvas->parents.clear ();
	m_canvas->presets.clear ();
	m_canvas->responses.clear ();
	m_canvas->extras.clear ();
	m_canvas->names.clear ();
	m_canvas->angles.clear ();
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
	    m_canvas->names.emplace_back ();
	    m_canvas->angles.push_back ({ 0.0, 0.0, 0.0 });
	    m_canvas->rules.emplace_back ();
	}

	m_canvas->update ();
    });
    m_startLayout = skeletonLayout ();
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
	if (m_weights != nullptr) {
	    m_weights->smoothAll ();
	    m_canvas->update ();
	}
    });
    connect (resetWeights, &QPushButton::clicked, this, [this] {
	if (m_weights != nullptr) {
	    m_weights->reset ();
	    m_canvas->update ();
	}
    });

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
	if (m_canvas->selected > 0) {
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

    m_physicsLabel = new QLabel ("Physics of the selected joint");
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
    {
	m_ikBox = new QWidget;

	auto* form = new QFormLayout (m_ikBox);

	form->setContentsMargins (0, 0, 0, 0);
	m_ikDepth = intSpin (-1000000, 1000000);
	m_ikBehavior = new QComboBox;
	m_ikBehavior->addItem ("Inverse kinematics", "");
	m_ikBehavior->addItem ("Rope", "rope");
	m_ikController = new QCheckBox ("Use orientation controller");
	m_ikRotate = new QCheckBox ("Rotate when overstretched");
	m_ikRotate->setToolTip (
	    "The last bone will rotate to point towards the target controller when the chain is fully stretched out."
	);
	m_ikRotateDistance = intSpin (-1000000, 1000000);
	m_ikRope = new QWidget;

	auto* rope = new QFormLayout (m_ikRope);

	rope->setContentsMargins (0, 0, 0, 0);
	m_ikGravity = new QCheckBox ("Gravity enabled");
	m_ikStretch = new QCheckBox ("Stretch enabled");
	m_ikFree = new QCheckBox ("Free endpoint");
	m_ikMass = doubleSpin (-1000000.0, 1000000.0, 1);
	m_ikFriction = doubleSpin (-1000000.0, 1000000.0, 1);
	rope->addRow (m_ikGravity);
	rope->addRow (m_ikStretch);
	rope->addRow (m_ikFree);
	rope->addRow ("Mass", m_ikMass);
	rope->addRow ("Friction", m_ikFriction);
	m_ikLimits = new QWidget;

	auto* limits = new QFormLayout (m_ikLimits);

	limits->setContentsMargins (0, 0, 0, 0);
	m_ikMin = doubleSpin (-1000000.0, 1000000.0, 1);
	m_ikMax = doubleSpin (-1000000.0, 1000000.0, 1);
	limits->addRow ("Min rotation", m_ikMin);
	limits->addRow ("Max rotation", m_ikMax);
	form->addRow ("Limb depth", m_ikDepth);
	form->addRow ("Behavior", m_ikBehavior);
	form->addRow (m_ikController);
	form->addRow (m_ikRotate);
	form->addRow ("Full rotation distance", m_ikRotateDistance);
	form->addRow (m_ikRope);
	form->addRow (m_ikLimits);

	const auto set = [this] (const char* key, const json& value) {
	    if (!m_ikRefreshing) {
		setIkValue (key, value);
	    }
	};

	connect (m_ikDepth, &QSpinBox::valueChanged, this, [set] (int value) { set ("ikd", value); });
	connect (m_ikBehavior, &QComboBox::activated, this, [this, set] (int index) {
	    const std::string mode = m_ikBehavior->itemData (index).toString ().toStdString ();

	    if (!m_ikRefreshing && m_canvas->selected > 0) {
		auto& keys = m_canvas->extras[static_cast<size_t> (m_canvas->selected)];

		keys["ikm"] = mode;
		keys["m"] = mode == "rope" ? 600.0 : 20.0;
		keys["tf"] = mode == "rope" ? 5.0 : 20.0;
		keys["ikg"] = mode != "rope";
		keys["ikr"] = mode != "rope";
		refreshIk ();
	    }
	});
	connect (m_ikController, &QCheckBox::toggled, this, [set] (bool on) { set ("ikg", on); });
	connect (m_ikRotate, &QCheckBox::toggled, this, [this, set] (bool on) {
	    set ("ikr", on);
	    refreshIk ();
	});
	connect (m_ikRotateDistance, &QSpinBox::valueChanged, this, [set] (int value) { set ("ikrd", value); });
	connect (m_ikGravity, &QCheckBox::toggled, this, [set] (bool on) { set ("ge", on); });
	connect (m_ikStretch, &QCheckBox::toggled, this, [set] (bool on) { set ("ikse", on); });
	connect (m_ikFree, &QCheckBox::toggled, this, [set] (bool on) { set ("ikfe", on); });
	connect (m_ikMass, &QDoubleSpinBox::valueChanged, this, [set] (double value) { set ("m", value); });
	connect (m_ikFriction, &QDoubleSpinBox::valueChanged, this, [set] (double value) { set ("tf", value); });
	connect (m_ikMin, &QDoubleSpinBox::valueChanged, this, [set] (double value) {
	    set ("ikrmin", value * 3.14159265358979323846 / 180.0);
	});
	connect (m_ikMax, &QDoubleSpinBox::valueChanged, this, [set] (double value) {
	    set ("ikrmax", value * 3.14159265358979323846 / 180.0);
	});
    }
}

void PuppetWarpDialog::buildBlendBox () {
    {
	m_blendBox = new QWidget;

	auto* column = new QVBoxLayout (m_blendBox);

	column->setContentsMargins (0, 0, 0, 0);
	column->addWidget (new QLabel ("Blend rules: match another bone's transform during animation"));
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

	    if (!file.isEmpty () && !this->importDepth (QImage (file))) {
		QMessageBox::warning (this, "Import depth", "That picture could not be read.");
	    }
	});
	connect (exportDepth, &QPushButton::clicked, this, [this] {
	    const QString file = QFileDialog::getSaveFileName (this, "Export depth", "depth.png", "PNG (*.png)");

	    if (!file.isEmpty () && !this->exportDepth ().save (file)) {
		QMessageBox::warning (this, "Export depth", "The picture could not be written.");
	    }
	});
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
	auto* channelsLabel = new QLabel ("Texture channels");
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
	    QImage picture (file);

	    if (picture.isNull ()) {
		QMessageBox::warning (this, "Add Channel", "The picture could not be read.");

		return;
	    }

	    picture = picture.convertToFormat (QImage::Format_RGBA8888);

	    TextureImage texture { picture.width (), picture.height (), {} };

	    texture.rgba.resize (static_cast<size_t> (picture.width ()) * picture.height () * 4);

	    for (int y = 0; y < picture.height (); y++) {
		std::copy_n (
		    picture.constScanLine (y), static_cast<size_t> (picture.width ()) * 4,
		    texture.rgba.begin () + static_cast<std::ptrdiff_t> (y) * picture.width () * 4
		);
	    }

	    if (!addChannel (texture, &error)) {
		QMessageBox::warning (this, "Image Resolution Mismatch", error);
	    }
	});
	connect (remove, &QPushButton::clicked, this, [this] {
	    const int row = m_channelList->currentRow ();

	    if (row >= 0 && static_cast<size_t> (row) < m_channels.size ()) {
		m_channels.erase (m_channels.begin () + row);
		fillChannelList ();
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

void PuppetWarpDialog::addMaskControls (QVBoxLayout* side, const Settings& initial) {
    {
	auto* label = new QLabel ("Clipping masks");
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
	    const QImage picture
		= QImage (
		      m_image.rgba.data (), m_image.width, m_image.height, m_image.width * 4, QImage::Format_RGBA8888
		)
		      .copy ();
	    MaskPaintDialog dialog (picture, mask.picture, MaskPaintDialog::Kind::Grey, 512, this);

	    if (dialog.exec () == QDialog::Accepted) {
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
    m_canvas->jointMoved = [this] { refreshBone (); };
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

PuppetWarpDialog::Settings PuppetWarpDialog::settings () const {
    Settings out;

    for (const QPointF& joint : m_canvas->joints) {
	out.joints.emplace_back (
	    static_cast<float> (joint.x () - m_width / 2.0), static_cast<float> (m_height / 2.0 - joint.y ())
	);
    }

    out.parents = m_canvas->parents;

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

    if (m_weights != nullptr && m_weightsFor == skeletonLayout ()) {
	out.weights = m_weights->samples ();
    }

    out.subdivision = m_subdivision->value ();
    out.sway = m_sway->isChecked ();
    out.swayDegrees = m_amplitude->value ();
    out.delayFrames = m_delay->value ();
    out.channels = m_channels;
    out.alphaWriting = m_alphaWriting->isChecked ();
    out.clipMasks = m_clipMasks;
    out.islands = m_islands;
    out.extrusion = m_extrusion->isChecked ();
    out.extrusionScale = m_extrusionScale->value ();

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
    }
}

nlohmann::json PuppetWarpDialog::lockedSource () const {
    using namespace WallpaperEngine::Editor;

    const Settings now = settings ();
    std::vector<int> parents = now.parents;

    if (parents.size () != now.joints.size ()) {
	parents.assign (now.joints.size (), -1);

	for (size_t i = 1; i < parents.size (); i++) {
	    parents[i] = static_cast<int> (i) - 1;
	}
    }

    nlohmann::json source = ObjectTemplates::skeletonPuppet (now.joints, parents, now.subdivision, 0.0, 0, {});
    const PuppetPicture picture { m_width, m_height, m_alpha.data () };

    source["puppet"]["weights"]
	= now.weights.is_array () && !now.weights.empty () ? now.weights : automaticPuppetWeights (source, picture);
    source["puppet"]["material"] = "material";
    source["materialbasedirectory"] = "materials/";

    return lockedPuppetSource (source, picture);
}

size_t PuppetWarpDialog::findIslands () {
    const size_t count = WallpaperEngine::Editor::vertexIslandCount (lockedSource ());

    m_islands.resize (count);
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

    return true;
}

void PuppetWarpDialog::addJointAt (QPointF pixel) { m_canvas->addJoint (pixel); }

void PuppetWarpDialog::selectJoint (int index) {
    m_canvas->selected = index;

    if (m_canvas->selectionChanged) {
	m_canvas->selectionChanged ();
    }

    m_canvas->update ();
}

void PuppetWarpDialog::removeJoint (size_t index) { m_canvas->removeBranch (static_cast<int> (index)); }

int PuppetWarpDialog::jointRole (int index) const { return m_canvas->chainRole (index); }

size_t PuppetWarpDialog::jointCount () const { return m_canvas->joints.size (); }

PuppetWarpDialog::Layout PuppetWarpDialog::skeletonLayout () const {
    Layout out;

    for (const QPointF& joint : m_canvas->joints) {
	out.joints.emplace_back (
	    static_cast<float> (joint.x () - m_width / 2.0), static_cast<float> (m_height / 2.0 - joint.y ())
	);
    }

    out.parents = m_canvas->parents;
    out.subdivision = m_subdivision->value ();

    return out;
}

void PuppetWarpDialog::ensureEditor () {
    const Layout now = skeletonLayout ();

    if (m_weights != nullptr && m_weightsFor == now) {
	return;
    }

    json source
	= WallpaperEngine::Editor::ObjectTemplates::skeletonPuppet (now.joints, now.parents, now.subdivision, 0.0, 0);

    if (m_startWeights.is_array () && !m_startWeights.empty () && m_startLayout == now) {
	source["puppet"]["weights"] = m_startWeights;
    }

    const WallpaperEngine::Editor::PuppetPicture picture { m_width, m_height, m_alpha.data () };

    m_weights = std::make_unique<WallpaperEngine::Editor::PuppetWeightEditor> (source, picture);
    m_weightsFor = now;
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
	setSimulationMode (m_simMode->itemData (index).toString ().toStdString ());
    });
    m_physBox = new QWidget;

    auto* form = new QFormLayout (m_physBox);

    form->setContentsMargins (0, 0, 0, 0);

    const auto set = [this] (const std::string& key, const json& value) {
	if (!m_ikRefreshing) {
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

	QPointF pixel (m_width / 2.0 + m_originX->value (), m_height / 2.0 - m_originY->value ());

	m_canvas->joints[static_cast<size_t> (at)] = pixel;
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

    m_ikRefreshing = true;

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
	if (const auto row = m_physRow.find (key); row != m_physRow.end ()) {
	    row->second->setVisible (on);

	    if (auto* form = qobject_cast<QFormLayout*> (m_physBox->layout ())) {
		if (auto* label = form->labelForField (row->second)) {
		    label->setVisible (on);
		}
	    }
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
    m_ikRefreshing = false;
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

    m_ikRefreshing = true;

    const bool rope = ikValue ("ikm").is_string () && ikValue ("ikm").get<std::string> () == "rope";

    m_ikDepth->setValue (ikValue ("ikd").get<int> ());
    m_ikBehavior->setCurrentIndex (rope ? 1 : 0);
    m_ikController->setChecked (ikValue ("ikg").get<bool> ());
    m_ikRotate->setChecked (ikValue ("ikr").get<bool> ());
    m_ikRotateDistance->setValue (static_cast<int> (std::lround (ikValue ("ikrd").get<double> ())));
    m_ikGravity->setChecked (ikValue ("ge").get<bool> ());
    m_ikStretch->setChecked (ikValue ("ikse").get<bool> ());
    m_ikFree->setChecked (ikValue ("ikfe").get<bool> ());
    m_ikMass->setValue (ikValue ("m").get<double> ());
    m_ikFriction->setValue (ikValue ("tf").get<double> ());
    m_ikMin->setValue (ikValue ("ikrmin").get<double> () * 180.0 / 3.14159265358979323846);
    m_ikMax->setValue (ikValue ("ikrmax").get<double> () * 180.0 / 3.14159265358979323846);

    for (QWidget* widget : { static_cast<QWidget*> (m_ikDepth), static_cast<QWidget*> (m_ikBehavior) }) {
	widget->setVisible (chain);

	if (auto* form = qobject_cast<QFormLayout*> (m_ikBox->layout ())) {
	    if (auto* label = form->labelForField (widget)) {
		label->setVisible (chain);
	    }
	}
    }

    m_ikController->setVisible (chain && !rope);
    m_ikRotate->setVisible (chain && !rope);
    m_ikRotateDistance->setVisible (chain && !rope && m_ikRotate->isChecked ());

    if (auto* form = qobject_cast<QFormLayout*> (m_ikBox->layout ())) {
	if (auto* label = form->labelForField (m_ikRotateDistance)) {
	    label->setVisible (m_ikRotateDistance->isVisible ());
	}
    }

    m_ikRope->setVisible (chain && rope);
    m_ikLimits->setVisible (limited);
    m_ikRefreshing = false;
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

	// the original's list (`getBoneInfos`, wallpaperui sub_1400E6820) leaves out the bone itself and everything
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

    if (kind == 4) {
	const auto hit = WallpaperEngine::Editor::pickMesh (world, m_weights->faces (), brush.x, brush.y);
	const WallpaperEngine::Editor::Vec3 point
	    = hit ? *hit : WallpaperEngine::Editor::Vec3 { brush.x, brush.y, 0.0f };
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
	    m_depthPositions, m_depth, world, m_view.view, point, { dx, dy, 0.0f }, brush
	);

	return;
    }

    std::vector<std::array<float, 2>> seen (world.size ());

    for (size_t i = 0; i < world.size (); i++) {
	seen[i] = { world[i][0], world[i][1] };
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

float PuppetWarpDialog::depthNear (QPointF pixel) const {
    if (m_weights == nullptr || m_depth.size () != m_weights->points ().size ()) {
	return 0.0f;
    }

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

    return m_depth[best];
}

float PuppetWarpDialog::weightNear (QPointF pixel, int bone) const {
    if (m_weights == nullptr) {
	return 0.0f;
    }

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

    return m_weights->weightOf (best, static_cast<size_t> (bone));
}
}
