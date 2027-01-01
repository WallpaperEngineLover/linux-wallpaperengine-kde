#include "ModelEditorDialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numbers>
#include <ranges>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>

#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyle>
#include <QTabWidget>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <utility>

#include "AnimationGraphPage.h"
#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "IkConstraintBox.h"
#include "MachinePreview.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetMath.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"

using WallpaperEngine::Editor::boolField;
using WallpaperEngine::Editor::hasBoolean;
using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::listField;
using WallpaperEngine::Editor::stringField;

using json = nlohmann::json;

namespace Editor {
namespace {
    // a root motion axis can be ticked with a root bone; X and Z rotation (WE 2.9 refuses those) only untick
    bool clipAxisUsable (const std::string& rootMotion, uint32_t flags, size_t axis) {
	if (rootMotion.empty ()) {
	    return false;
	}

	return (axis != 3 && axis != 5) || (flags & (0x800u << axis)) != 0;
    }

    constexpr double pi = std::numbers::pi;
    // the bone setting each Simulation mode entry turns on, by index
    constexpr std::array<const char*, 5> MODE_KEYS { nullptr, "se", "re", "ik", "ikce" };
    // the mode only a joint inside a chain may take besides none
    constexpr int CONSTRAINED_MODE = 4;
    constexpr const char* IK_ONLY_HERE
	= "Only linux-wallpaperengine-kde supports inverse kinematics on 3D models. Wallpaper Engine ignores it: there "
	  "the bones follow the animation as if this was not set.";

    // an entry only this engine plays: red in the list, with the reason as its tooltip
    void markLweOnly (QComboBox* box, int index) {
	box->setItemData (index, Colours::danger, Qt::ForegroundRole);
	box->setItemData (index, IK_ONLY_HERE, Qt::ToolTipRole);
    }

    // a bone the model does not have (any more) stays the one that is set until another is picked
    void addUnknownBone (QComboBox* box, const std::string& bone) {
	const QString name = QString::fromStdString (bone);

	if (!name.isEmpty () && box->findText (name) < 0) {
	    box->addItem (name, name);
	}
    }

    int frameTime (const ModelEditorDialog::Animation& animation) {
	return static_cast<int> (1000.0f / std::max (animation.fps, 1.0f));
    }

    double numberOf (const nlohmann::json& value, double fallback) {
	return value.is_number () ? value.get<double> () : fallback;
    }

    QString idText (const json& value) {
	return value.is_string () ? QString::fromStdString (value.get<std::string> ())
	    : value.is_number ()  ? QString::fromStdString (value.dump ())
				  : QString ();
    }

    QString nameText (const json& entry) { return QString::fromStdString (stringField (entry, "name")); }

    std::array<double, 3> wordsOf (const json& value) {
	std::array<double, 3> out { 0, 0, 0 };

	if (!value.is_string ()) {
	    return out;
	}

	std::istringstream words (value.get<std::string> ());

	for (double& number : out) {
	    if (!(words >> number)) {
		break;
	    }
	}

	return out;
    }

    std::string textOf (const std::array<double, 3>& values) {
	char text[120];

	std::snprintf (text, sizeof (text), "%.9g %.9g %.9g", values[0], values[1], values[2]);

	return text;
    }

    std::array<float, 16> transformMatrix (const std::array<double, 3>& origin, const std::array<double, 3>& degrees) {
	const glm::vec3 angles (
	    static_cast<float> (degrees[0] * pi / 180.0), static_cast<float> (degrees[1] * pi / 180.0),
	    static_cast<float> (degrees[2] * pi / 180.0)
	);
	const glm::mat4 matrix = WallpaperEngine::Editor::PuppetMath::eulerMatrix (
	    angles,
	    glm::vec3 (static_cast<float> (origin[0]), static_cast<float> (origin[1]), static_cast<float> (origin[2]))
	);
	std::array<float, 16> out {};

	for (int c = 0; c < 4; c++) {
	    for (int r = 0; r < 4; r++) {
		out[static_cast<size_t> (c) * 4 + r] = matrix[c][r];
	    }
	}

	return out;
    }

    std::string transformText (const std::array<double, 3>& origin, const std::array<double, 3>& degrees) {
	const glm::vec3 angles (
	    static_cast<float> (degrees[0] * pi / 180.0), static_cast<float> (degrees[1] * pi / 180.0),
	    static_cast<float> (degrees[2] * pi / 180.0)
	);
	const glm::mat4 matrix = WallpaperEngine::Editor::PuppetMath::eulerMatrix (
	    angles,
	    glm::vec3 (static_cast<float> (origin[0]), static_cast<float> (origin[1]), static_cast<float> (origin[2]))
	);
	std::string out;

	for (int c = 0; c < 4; c++) {
	    for (int r = 0; r < 4; r++) {
		char text[40];

		std::snprintf (text, sizeof (text), "%.9g", static_cast<double> (matrix[c][r]));
		out += (out.empty () ? "" : " ") + std::string (text);
	    }
	}

	return out;
    }

    void readTransform (const std::string& text, std::array<double, 3>& origin, std::array<double, 3>& degrees) {
	std::istringstream words (text);
	glm::mat4 matrix (1.0f);

	for (int at = 0; at < 16 && words >> matrix[at / 4][at % 4]; at++) { }

	origin = { matrix[3][0], matrix[3][1], matrix[3][2] };

	for (int c = 0; c < 3; c++) {
	    const float length = glm::length (glm::vec3 (matrix[c]));

	    matrix[c] = length > 0.0f ? matrix[c] / length : matrix[c];
	}

	const std::array<float, 3> angles = WallpaperEngine::Editor::PuppetMath::eulerOf (matrix);

	for (size_t axis = 0; axis < 3; axis++) {
	    degrees[axis] = static_cast<double> (angles[axis]) * 180.0 / pi;
	}
    }

    // the original's physics boxes of a bone (physicsconstraints.html) by their json key
    struct Field {
	const char* key;
	const char* label;
	int kind;
    };

    const Field physicsFields[] = {
	{ "r", "Physics rotation", 0 },
	{ "rs", "Rotational stiffness", 1 },
	{ "rf", "Rotational friction", 1 },
	{ "ri", "Rotational inertia", 1 },
	{ "rax", "Rotation axis X", 0 },
	{ "ray", "Rotation axis Y", 0 },
	{ "raz", "Rotation axis Z", 0 },
	{ "t", "Physics translation", 0 },
	{ "ts", "Translational stiffness", 1 },
	{ "tf", "Translational friction", 1 },
	{ "ti", "Translational inertia", 1 },
	{ "tm", "Max distance", 1 },
	{ "tax", "Translation axis X", 0 },
	{ "tay", "Translation axis Y", 0 },
	{ "taz", "Translation axis Z", 0 },
	{ "ge", "Gravity enabled", 0 },
	{ "m", "Tip mass", 1 },
	{ "gd", "Gravity direction", 2 },
	{ "s", "Tip size", 1 },
	{ "a", "Tip forward angle", 2 },
	{ "la", "Limit rotation", 0 },
	{ "lamin", "Min angle", 3 },
	{ "lamax", "Max angle", 3 },
	{ "lt", "Limit torque", 0 },
	{ "ltmax", "Max torque", 1 },
    };
}

class FrameSlider : public QSlider {
public:
    struct Mark {
	int frame = 0;
	QString name;
	bool sync = false;
    };

    explicit FrameSlider (QWidget* parent = nullptr) : QSlider (Qt::Horizontal, parent) { }

    void setMarks (std::vector<Mark> marks) {
	QStringList lines;

	for (const Mark& mark : marks) {
	    lines << QString ("%1: %2").arg (mark.frame).arg (mark.name);
	}

	m_marks = std::move (marks);
	setToolTip (lines.join ("\n"));
	setMinimumHeight (m_marks.empty () ? 0 : sizeHint ().height () + 8);
	update ();
    }

    [[nodiscard]] const std::vector<Mark>& marks () const { return m_marks; }

protected:
    void paintEvent (QPaintEvent* event) override {
	QSlider::paintEvent (event);

	if (m_marks.empty () || maximum () <= minimum ()) {
	    return;
	}

	QPainter painter (this);
	const int handle = style ()->pixelMetric (QStyle::PM_SliderLength, nullptr, this);

	painter.setRenderHint (QPainter::Antialiasing);
	painter.setPen (Qt::NoPen);

	for (const Mark& mark : m_marks) {
	    const double x = handle / 2.0
		+ QStyle::sliderPositionFromValue (minimum (), maximum (), mark.frame, width () - handle);

	    painter.setBrush (mark.sync ? QColor (120, 190, 255) : QColor (255, 190, 70));
	    painter.drawPolygon (QPolygonF { { x - 4.0, 0.0 }, { x + 4.0, 0.0 }, { x, 6.0 } });
	}
    }

private:
    std::vector<Mark> m_marks;
};

// The skeleton of the model drawn from the side, a pose at a time: a stand in for the original's 3D view, which plays
// the clip on the model. Drag looks at it from elsewhere, with Shift it moves the picture, the right button turns the
// model in its lights, the wheel zooms, a click picks the nearest bone
class SkeletonView : public QWidget {
    Q_OBJECT

public:
    explicit SkeletonView (QWidget* parent = nullptr) : QWidget (parent) {
	setMinimumSize (300, 300);
	setSizePolicy (QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setBones (const std::vector<int>& parents, const std::vector<std::array<float, 16>>& bind) {
	m_parents = parents;
	m_bind = bind;
	m_pose = bind;
	m_inverse.clear ();
	m_world.clear ();

	for (const auto& m : bind) {
	    glm::mat4 matrix;

	    for (int c = 0; c < 4; c++) {
		for (int r = 0; r < 4; r++) {
		    matrix[c][r] = m[static_cast<size_t> (c) * 4 + r];
		}
	    }

	    m_inverse.push_back (glm::inverse (matrix));
	}

	skin ();
	fit ();
	update ();
    }

    [[nodiscard]] std::array<double, 3> bonePosition (size_t bone) const {
	return bone < m_pose.size () ? position (bone) : std::array<double, 3> { 0, 0, 0 };
    }

    void setPose (const std::vector<std::array<float, 16>>& pose) {
	if (pose.size () == m_parents.size ()) {
	    m_pose = pose;
	    skin ();
	    update ();
	}
    }

    void setMeshes (
	const std::vector<ModelEditorDialog::Input::Mesh>& meshes,
	const std::function<QImage (const std::string&)>& texture
    ) {
	m_meshes = meshes;
	m_pictures.clear ();
	m_means.clear ();

	for (const auto& mesh : meshes) {
	    const QImage picture = texture ? texture (mesh.label) : QImage ();
	    QColor mean;

	    if (!picture.isNull ()) {
		const QImage tiny = picture.scaled (1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
					.convertToFormat (QImage::Format_ARGB32);

		mean = QColor::fromRgb (tiny.pixel (0, 0));
	    }

	    m_pictures.push_back (picture.convertToFormat (QImage::Format_ARGB32));
	    m_means.push_back (mean);
	}

	skin ();
	update ();
    }

    // the view fits every pose of an animation, so the skeleton does not leave it while it plays
    void fitPoses (const std::vector<std::vector<std::array<float, 16>>>& poses) {
	m_fitPoses = poses;
	fit ();
	update ();
    }

    void setDebug (const std::string& what, bool on) {
	if (on) {
	    m_debug.insert (what);
	} else {
	    m_debug.erase (what);
	}

	if (on && (what == "normalvectors" || what == "tangentvectors")) {
	    skin ();
	}

	update ();
    }

    void setSelected (int bone) {
	m_selected = bone;
	update ();
    }

    void setMarkers (const std::vector<std::pair<int, std::array<float, 16>>>& markers, int current) {
	m_markers = markers;
	m_currentMarker = current;
	update ();
    }

    void setBoxes (const std::vector<WallpaperEngine::Editor::BoneBox>& boxes) {
	m_boxes = boxes;
	m_held.assign (m_parents.size (), m_meshes.empty ());

	// as the engine takes them: only of bones that hold a vertex by more than half
	for (const auto& mesh : m_meshes) {
	    for (size_t at = 0; at < mesh.boneWeights.size () && at < mesh.boneIndices.size (); at++) {
		if (mesh.boneWeights[at] > 0.5f && mesh.boneIndices[at] < m_held.size ()) {
		    m_held[mesh.boneIndices[at]] = true;
		}
	    }
	}

	update ();
    }

    [[nodiscard]] size_t shownBoxes () const {
	size_t count = 0;

	for (size_t bone = 0; bone < m_boxes.size () && bone < m_held.size (); bone++) {
	    count += m_held[bone] ? 1 : 0;
	}

	return m_debug.contains ("hitboxes") || m_debug.contains ("collisioncapsules") ? count : 0;
    }

    // the tip of a simulated bone in its own space; one that is worked out can't be dragged
    void setTip (int bone, const std::array<double, 3>& tip, bool given) {
	m_tipBone = bone;
	m_tip = glm::vec3 (tip[0], tip[1], tip[2]);
	m_tipGiven = given;
	update ();
    }

    [[nodiscard]] QPointF tipHandle () const {
	if (m_tipBone < 0 || static_cast<size_t> (m_tipBone) >= m_pose.size ()) {
	    return { -1.0, -1.0 };
	}

	return place (glm::vec3 (poseMatrix (static_cast<size_t> (m_tipBone)) * glm::vec4 (m_tip, 1.0f)));
    }

    bool grabTip (const QPointF& at) {
	const QPointF handle = tipHandle () - at;

	m_draggingTip = m_tipBone >= 0 && m_tipGiven && std::hypot (handle.x (), handle.y ()) < 12.0;

	return m_draggingTip;
    }

    void moveTip (const QPointF& at) {
	const QPointF by = (at - tipHandle ()) / std::max (m_scale * m_zoom, 1e-9);
	const double cosYaw = std::cos (m_yaw), sinYaw = std::sin (m_yaw), cosPitch = std::cos (m_pitch),
		     sinPitch = std::sin (m_pitch);
	const glm::dvec3 right (cosYaw, 0.0, sinYaw);
	const glm::dvec3 up (sinYaw * sinPitch, cosPitch, -cosYaw * sinPitch);
	const glm::vec3 moved (right * by.x () - up * by.y ());
	const glm::mat4 pose = poseMatrix (static_cast<size_t> (m_tipBone));

	m_tip += glm::inverse (glm::mat3 (pose)) * moved;
	update ();
	emit tipMoved (m_tip.x, m_tip.y, m_tip.z);
    }

    void releaseTip () { m_draggingTip = false; }

    void clickAt (const QPointF& at) {
	int nearest = -1;
	double best = 14.0;

	for (size_t bone = 0; bone < m_parents.size (); bone++) {
	    const QPointF place = project (position (bone));
	    const double distance = std::hypot (place.x () - at.x (), place.y () - at.y ());

	    if (distance < best) {
		best = distance;
		nearest = static_cast<int> (bone);
	    }
	}

	if (nearest >= 0) {
	    emit bonePicked (nearest);
	} else {
	    pickSurface (at);
	}
    }

signals:
    void bonePicked (int _t1);
    void surfacePicked (int _t1, double _t2, double _t3, double _t4);
    void tipMoved (double _t1, double _t2, double _t3);

protected:
    void paintEvent (QPaintEvent*) override {
	QPainter painter (this);

	painter.setRenderHint (QPainter::Antialiasing);
	painter.fillRect (rect (), QColor (28, 30, 34));
	painter.setPen (QColor (90, 94, 102));
	painter.drawText (
	    8, 16,
	    "Drag: look around   Right button: turn in the light   Shift: move   Wheel: zoom   Click: pick a bone or "
	    "place an "
	    "attachment"
	);

	drawModel (painter);
	drawDebug (painter);

	for (size_t bone = 0; bone < m_parents.size (); bone++) {
	    const QPointF at = project (position (bone));
	    const int parent = m_parents[bone];

	    if (parent >= 0) {
		painter.setPen (QPen (QColor (150, 170, 200), 2));
		painter.drawLine (project (position (static_cast<size_t> (parent))), at);
	    }
	}

	for (size_t bone = 0; bone < m_parents.size (); bone++) {
	    const bool selected = static_cast<int> (bone) == m_selected;

	    painter.setPen (Qt::NoPen);
	    painter.setBrush (selected ? QColor (255, 190, 60) : QColor (210, 220, 240));
	    painter.drawEllipse (project (position (bone)), selected ? 6.0 : 3.5, selected ? 6.0 : 3.5);
	}

	for (size_t marker = 0; marker < m_markers.size (); marker++) {
	    const auto& [bone, matrix] = m_markers[marker];

	    if (bone < 0 || static_cast<size_t> (bone) >= m_pose.size ()) {
		continue;
	    }

	    const QPointF at = project (transformed (m_pose[static_cast<size_t> (bone)], matrix));
	    const double size = static_cast<int> (marker) == m_currentMarker ? 7.0 : 5.0;

	    painter.setPen (QPen (QColor (90, 220, 150), 2));
	    painter.setBrush (Qt::NoBrush);
	    painter.drawPolygon (
		QPolygonF { { at.x () - size, at.y () },
			    { at.x (), at.y () - size },
			    { at.x () + size, at.y () },
			    { at.x (), at.y () + size } }
	    );
	}

	if (m_tipBone >= 0 && static_cast<size_t> (m_tipBone) < m_pose.size ()) {
	    const QPointF at = tipHandle ();

	    painter.setPen (QPen (QColor (255, 120, 200), 2, m_tipGiven ? Qt::SolidLine : Qt::DashLine));
	    painter.drawLine (project (position (static_cast<size_t> (m_tipBone))), at);
	    painter.setBrush (m_tipGiven ? QBrush (QColor (255, 120, 200)) : QBrush (Qt::NoBrush));
	    painter.drawEllipse (at, 6.0, 6.0);
	}
    }

    void mousePressEvent (QMouseEvent* event) override {
	m_last = event->position ();
	m_tipHeld = true;
	m_moved = event->button () == Qt::LeftButton && grabTip (event->position ());
    }

    void mouseMoveEvent (QMouseEvent* event) override {
	const QPointF delta = event->position () - m_last;

	if (m_draggingTip) {
	    // a click on the handle does not move the tip to the pointer
	    m_tipHeld = m_tipHeld && delta.manhattanLength () < 4.0;

	    if (!m_tipHeld) {
		moveTip (event->position ());
	    }

	    return;
	}

	if (delta.manhattanLength () > 2.0 || m_moved) {
	    m_moved = true;

	    if ((event->modifiers () & Qt::ShiftModifier) != 0) {
		m_offset += delta;
	    } else if ((event->buttons () & Qt::RightButton) != 0) {
		// WE turns the model, the lights stay
		m_yaw += delta.x () * 0.01;
		m_turn += delta.x () * 0.01;
	    } else {
		m_yaw += delta.x () * 0.01;
		m_pitch = std::clamp (m_pitch + delta.y () * 0.01, -1.5, 1.5);
	    }

	    m_last = event->position ();
	    update ();
	}
    }

    void mouseReleaseEvent (QMouseEvent* event) override {
	releaseTip ();

	if (m_moved || event->button () != Qt::LeftButton || m_parents.empty ()) {
	    return;
	}

	clickAt (event->position ());
    }

    void wheelEvent (QWheelEvent* event) override {
	m_zoom = std::clamp (m_zoom * std::pow (1.0015, event->angleDelta ().y ()), 0.1, 20.0);
	update ();
    }

private:
    [[nodiscard]] std::array<double, 3> position (size_t bone) const {
	const auto& m = m_pose[bone];

	return { m[12], m[13], m[14] };
    }

    static std::array<double, 3> transformed (const std::array<float, 16>& bone, const std::array<float, 16>& local) {
	const double x = local[12], y = local[13], z = local[14];

	return { bone[0] * x + bone[4] * y + bone[8] * z + bone[12], bone[1] * x + bone[5] * y + bone[9] * z + bone[13],
		 bone[2] * x + bone[6] * y + bone[10] * z + bone[14] };
    }

    [[nodiscard]] glm::mat4 poseMatrix (size_t bone) const {
	glm::mat4 pose;

	for (int c = 0; c < 4; c++) {
	    for (int r = 0; r < 4; r++) {
		pose[c][r] = m_pose[bone][static_cast<size_t> (c) * 4 + r];
	    }
	}

	return pose;
    }

    static glm::vec3 direction (const glm::mat3& turn, const float* v) {
	const glm::vec3 out = turn * glm::vec3 (v[0], v[1], v[2]);
	const float length = glm::length (out);

	return length > 0.0f ? out / length : out;
    }

    [[nodiscard]] QPointF place (const glm::vec3& point) const {
	const auto at = project3 (point);

	return { at[0], at[1] };
    }

    void drawBox (QPainter& painter, const glm::mat4& frame, const glm::vec3& low, const glm::vec3& high) const {
	for (int corner = 0; corner < 8; corner++) {
	    for (int axis = 0; axis < 3; axis++) {
		if ((corner & (1 << axis)) == 0) {
		    const auto at = [&] (int which) {
			const glm::vec4 point (
			    which & 1 ? high.x : low.x, which & 2 ? high.y : low.y, which & 4 ? high.z : low.z, 1.0f
			);

			return place (glm::vec3 (frame * point));
		    };

		    painter.drawLine (at (corner), at (corner | (1 << axis)));
		}
	    }
	}
    }

    // both are drawn from the same boxes: a capsule runs along the longest side and is as thick as the middle one
    void drawBones (QPainter& painter) const {
	const bool boxes = m_debug.contains ("hitboxes"), capsules = m_debug.contains ("collisioncapsules");

	for (size_t bone = 0; (boxes || capsules) && bone < m_boxes.size () && bone < m_pose.size (); bone++) {
	    if (!m_held[bone]) {
		continue;
	    }

	    const auto index = static_cast<int> (bone);
	    const glm::mat4 frame = poseMatrix (bone) * glm::make_mat4 (m_boxes[bone].frame.data ());
	    const glm::vec3 extents = glm::make_vec3 (m_boxes[bone].extents.data ());
	    const float hue = static_cast<float> (index) * 0.38196665f;
	    QColor colour = QColor::fromHsvF (
		hue - std::floor (hue), 1.0f - static_cast<float> (index / 7 % 2) * 0.5f,
		1.0f - static_cast<float> (index / 14 % 2) * 0.25f
	    );

	    if (boxes) {
		painter.setPen (QPen (colour, 1.5));
		drawBox (painter, frame, -extents, extents);
	    }

	    std::array<int, 3> order { 0, 1, 2 };

	    std::ranges::stable_sort (order, [&extents] (int a, int b) { return extents[a] > extents[b]; });

	    if (!capsules || extents[order[1]] <= 0.0f) {
		continue;
	    }

	    const float radius = extents[order[1]];
	    glm::vec4 end (0.0f, 0.0f, 0.0f, 1.0f);
	    QPainterPath line;
	    QPainterPathStroker around;

	    end[order[0]] = extents[order[0]] - radius;
	    line.moveTo (place (glm::vec3 (frame * end)));
	    end[order[0]] = -end[order[0]];
	    // a path of no length has no ends to round off
	    line.lineTo (place (glm::vec3 (frame * end)) + QPointF (0.01, 0.0));
	    around.setCapStyle (Qt::RoundCap);
	    around.setWidth (2.0 * radius * glm::length (glm::vec3 (frame[order[1]])) * m_scale * m_zoom);
	    painter.setPen (QPen (colour, 1.5));
	    colour.setAlpha (70);
	    painter.setBrush (colour);
	    painter.drawPath (around.createStroke (line).simplified ());
	    painter.setBrush (Qt::NoBrush);
	}
    }

    void drawDebug (QPainter& painter) const {
	drawBones (painter);

	if (m_debug.contains ("boundingbox")) {
	    glm::vec3 low (std::numeric_limits<float>::max ()), high (std::numeric_limits<float>::lowest ());

	    for (const auto& mesh : m_world) {
		for (const glm::vec3& point : mesh) {
		    low = glm::min (low, point);
		    high = glm::max (high, point);
		}
	    }

	    painter.setPen (QPen (QColor (255, 210, 80), 1.5));

	    if (low.x <= high.x) {
		drawBox (painter, glm::mat4 (1.0f), low, high);
	    }
	}

	const float length = static_cast<float> (12.0 / std::max (m_scale * m_zoom, 1e-9));

	for (size_t m = 0; m < m_meshes.size () && m < m_world.size (); m++) {
	    drawVectors (painter, "normalvectors", m, m_normals[m], length, QColor (90, 190, 255));
	    drawVectors (painter, "tangentvectors", m, m_tangents[m], length, QColor (255, 120, 120));
	}
    }

    void drawVectors (
	QPainter& painter, const char* name, size_t mesh, const std::vector<glm::vec3>& vectors, float length,
	const QColor& colour
    ) const {
	if (!m_debug.contains (name) || vectors.size () != m_world[mesh].size ()) {
	    return;
	}

	painter.setPen (QPen (colour, 1));

	for (size_t v = 0; v < vectors.size (); v++) {
	    const auto from = project3 (m_world[mesh][v]);
	    const auto to = project3 (m_world[mesh][v] + vectors[v] * length);

	    painter.drawLine (QPointF (from[0], from[1]), QPointF (to[0], to[1]));
	}
    }

    void skin () {
	m_world.clear ();
	m_normals.clear ();
	m_tangents.clear ();

	std::vector<glm::mat4> skinMatrices;

	for (size_t bone = 0; bone < m_pose.size () && bone < m_inverse.size (); bone++) {
	    skinMatrices.push_back (poseMatrix (bone) * m_inverse[bone]);
	}

	for (const auto& mesh : m_meshes) {
	    const size_t count = mesh.positions.size () / 3;
	    const bool skinned = mesh.boneWeights.size () == count * 4 && !skinMatrices.empty ();
	    const bool shaded = m_debug.contains ("normalvectors") && mesh.normals.size () == count * 3;
	    const bool tangented = m_debug.contains ("tangentvectors") && mesh.tangents.size () == count * 4;
	    std::vector<glm::vec3> world (count);
	    std::vector<glm::vec3> normals (shaded ? count : 0), tangents (tangented ? count : 0);

	    for (size_t v = 0; v < count; v++) {
		const glm::vec4 at (mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2], 1.0f);

		glm::mat3 turn (skinned ? 0.0f : 1.0f);
		glm::vec4 sum = skinned ? glm::vec4 (0.0f) : at;

		for (size_t slot = 0; skinned && slot < 4; slot++) {
		    const float weight = mesh.boneWeights[v * 4 + slot];
		    const size_t bone = mesh.boneIndices[v * 4 + slot];

		    if (weight != 0.0f && bone < skinMatrices.size ()) {
			sum += weight * (skinMatrices[bone] * at);
			turn += weight * glm::mat3 (skinMatrices[bone]);
		    }
		}

		world[v] = glm::vec3 (sum);

		if (shaded) {
		    normals[v] = direction (turn, &mesh.normals[v * 3]);
		}

		if (tangented) {
		    tangents[v] = direction (turn, &mesh.tangents[v * 4]);
		}
	    }

	    m_world.push_back (std::move (world));
	    m_normals.push_back (std::move (normals));
	    m_tangents.push_back (std::move (tangents));
	}
    }

    [[nodiscard]] std::array<double, 3> project3 (const glm::vec3& point) const {
	const double x = point.x - m_centre[0], y = point.y - m_centre[1], z = point.z - m_centre[2];
	const double cosYaw = std::cos (m_yaw), sinYaw = std::sin (m_yaw), cosPitch = std::cos (m_pitch),
		     sinPitch = std::sin (m_pitch);
	const double turnedX = x * cosYaw + z * sinYaw;
	const double turnedZ = -x * sinYaw + z * cosYaw;
	const double screenY = y * cosPitch - turnedZ * sinPitch;
	const double depth = y * sinPitch + turnedZ * cosPitch;
	const double scale = m_scale * m_zoom;

	return { width () / 2.0 + m_offset.x () + turnedX * scale, height () / 2.0 + m_offset.y () - screenY * scale,
		 depth };
    }

    struct Triangle {
	size_t mesh = 0;
	size_t index = 0;
	std::array<std::array<double, 3>, 3> corner {};
	double depth = 0;
    };

    [[nodiscard]] std::vector<Triangle> triangles () const {
	std::vector<Triangle> out;

	for (size_t m = 0; m < m_meshes.size () && m < m_world.size (); m++) {
	    const auto& mesh = m_meshes[m];
	    const size_t count = mesh.indices.size () / 3;
	    const size_t step = std::max<size_t> (1, count / 12000);

	    for (size_t t = 0; t < count; t += step) {
		Triangle triangle;

		triangle.mesh = m;
		triangle.index = t;

		for (size_t k = 0; k < 3; k++) {
		    triangle.corner[k] = project3 (m_world[m][mesh.indices[t * 3 + k]]);
		    triangle.depth += triangle.corner[k][2] / 3.0;
		}

		out.push_back (triangle);
	    }
	}

	std::sort (out.begin (), out.end (), [] (const Triangle& a, const Triangle& b) { return a.depth < b.depth; });

	return out;
    }

    // the light of WE's model editor on a face: the ambient light and its two lamps, one before the model on the right
    // and a weaker one behind it on the left
    [[nodiscard]] glm::dvec3 shineOf (const Triangle& t) const {
	constexpr double DIFFUSE = 1.0 / std::numbers::pi;

	const auto corner
	    = [&] (size_t k) { return glm::dvec3 (m_world[t.mesh][m_meshes[t.mesh].indices[t.index * 3 + k]]); };
	const glm::dvec3 first = corner (0);
	glm::dvec3 normal = glm::cross (corner (1) - first, corner (2) - first);
	const double length = glm::length (normal);

	if (!(length > 1e-12)) {
	    return glm::dvec3 (0.35);
	}

	const glm::dvec3 viewer (
	    -std::sin (m_yaw) * std::cos (m_pitch), std::sin (m_pitch), std::cos (m_yaw) * std::cos (m_pitch)
	);

	normal /= glm::dot (normal, viewer) < 0.0 ? -length : length;
	normal = { normal.x * std::cos (m_turn) + normal.z * std::sin (m_turn), normal.y,
		   -normal.x * std::sin (m_turn) + normal.z * std::cos (m_turn) };

	glm::dvec3 shine = glm::mix (glm::dvec3 (0.3), glm::dvec3 (0.4), normal.y * 0.5 + 0.5);

	for (const auto& [place, colour, intensity, radius] :
	     { std::tuple { glm::dvec3 (15.644, 15.9, 15.0), glm::dvec3 (0.631, 1.0, 0.953), 6.0, 150.0 },
	       std::tuple { glm::dvec3 (-2.644, -5.9, -4.0), glm::dvec3 (0.5, 0.2, 1.0), 5.0, 50.0 } }) {
	    const double away = glm::length (place);
	    const double fade = 1.0 - away / radius;

	    shine += colour * (intensity * DIFFUSE * fade * fade * std::max (glm::dot (normal, place / away), 0.0));
	}

	return shine;
    }

    void drawModel (QPainter& painter) const {
	static const QColor palette[]
	    = { QColor (150, 170, 200), QColor (200, 160, 130), QColor (140, 190, 150), QColor (190, 150, 190) };

	const auto list = triangles ();
	const bool textured = list.size () <= 3000;

	for (const Triangle& t : list) {
	    const glm::dvec3 shine = shineOf (t);
	    const double light = std::clamp (std::max ({ shine.x, shine.y, shine.z }), 0.0, 1.0);
	    QColor colour
		= t.mesh < m_means.size () && m_means[t.mesh].isValid () ? m_means[t.mesh] : palette[t.mesh % 4];

	    colour.setRgbF (
		static_cast<float> (std::min (colour.redF () * shine.x, 1.0)),
		static_cast<float> (std::min (colour.greenF () * shine.y, 1.0)),
		static_cast<float> (std::min (colour.blueF () * shine.z, 1.0))
	    );
	    painter.setPen (QPen (colour.darker (130), 0.5));
	    painter.setBrush (colour);
	    const QPolygonF shape { { t.corner[0][0], t.corner[0][1] },
				    { t.corner[1][0], t.corner[1][1] },
				    { t.corner[2][0], t.corner[2][1] } };

	    painter.drawPolygon (shape);

	    if (textured && t.mesh < m_pictures.size () && !m_pictures[t.mesh].isNull ()
		&& m_meshes[t.mesh].uv.size () == m_meshes[t.mesh].positions.size () / 3 * 2) {
		const auto& mesh = m_meshes[t.mesh];
		const QImage& picture = m_pictures[t.mesh];
		std::array<QPointF, 3> texel;

		for (size_t k = 0; k < 3; k++) {
		    const size_t vertex = mesh.indices[t.index * 3 + k];

		    texel[k] = { mesh.uv[vertex * 2] * picture.width (), mesh.uv[vertex * 2 + 1] * picture.height () };
		}

		const double du1 = texel[1].x () - texel[0].x (), dv1 = texel[1].y () - texel[0].y ();
		const double du2 = texel[2].x () - texel[0].x (), dv2 = texel[2].y () - texel[0].y ();
		const double det = du1 * dv2 - du2 * dv1;

		if (std::abs (det) > 1e-9) {
		    const double dx1 = shape[1].x () - shape[0].x (), dy1 = shape[1].y () - shape[0].y ();
		    const double dx2 = shape[2].x () - shape[0].x (), dy2 = shape[2].y () - shape[0].y ();
		    const double a11 = (dx1 * dv2 - dx2 * dv1) / det, a12 = (dx2 * du1 - dx1 * du2) / det;
		    const double a21 = (dy1 * dv2 - dy2 * dv1) / det, a22 = (dy2 * du1 - dy1 * du2) / det;
		    const double ox = shape[0].x () - a11 * texel[0].x () - a12 * texel[0].y ();
		    const double oy = shape[0].y () - a21 * texel[0].x () - a22 * texel[0].y ();
		    QBrush brush (picture);

		    brush.setTransform (QTransform (a11, a21, a12, a22, ox, oy));
		    painter.save ();
		    painter.setOpacity (light);
		    painter.setPen (Qt::NoPen);
		    painter.setBrush (brush);
		    painter.drawPolygon (shape);
		    painter.restore ();
		}
	    }
	}
    }

    void pickSurface (const QPointF& at) {
	const auto list = triangles ();

	for (const auto& t : std::views::reverse (list)) {
	    const double ax = t.corner[0][0], ay = t.corner[0][1];
	    const double bx = t.corner[1][0], by = t.corner[1][1];
	    const double cx = t.corner[2][0], cy = t.corner[2][1];
	    const double det = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);

	    if (std::abs (det) < 1e-9) {
		continue;
	    }

	    const double u = ((by - cy) * (at.x () - cx) + (cx - bx) * (at.y () - cy)) / det;
	    const double v = ((cy - ay) * (at.x () - cx) + (ax - cx) * (at.y () - cy)) / det;
	    const double w = 1.0 - u - v;

	    if (u < 0 || v < 0 || w < 0) {
		continue;
	    }

	    const auto& mesh = m_meshes[t.mesh];
	    const size_t i0 = mesh.indices[t.index * 3], i1 = mesh.indices[t.index * 3 + 1],
			 i2 = mesh.indices[t.index * 3 + 2];
	    const glm::vec3 spot = static_cast<float> (u) * m_world[t.mesh][i0]
		+ static_cast<float> (v) * m_world[t.mesh][i1] + static_cast<float> (w) * m_world[t.mesh][i2];

	    std::map<size_t, double> held;
	    const size_t corners[3] = { i0, i1, i2 };
	    const double share[3] = { u, v, w };

	    for (size_t k = 0; k < 3; k++) {
		for (size_t slot = 0; slot < 4 && mesh.boneWeights.size () == mesh.positions.size () / 3 * 4; slot++) {
		    held[mesh.boneIndices[corners[k] * 4 + slot]] += share[k] * mesh.boneWeights[corners[k] * 4 + slot];
		}
	    }

	    size_t bone = 0;
	    double most = -1.0;

	    for (const auto& [index, weight] : held) {
		if (weight > most) {
		    most = weight;
		    bone = index;
		}
	    }

	    if (bone >= m_pose.size ()) {
		bone = 0;
	    }

	    const glm::vec4 local = glm::inverse (poseMatrix (bone)) * glm::vec4 (spot, 1.0f);

	    emit surfacePicked (static_cast<int> (bone), local.x, local.y, local.z);

	    return;
	}
    }

    [[nodiscard]] QPointF project (const std::array<double, 3>& point) const {
	const double x = point[0] - m_centre[0], y = point[1] - m_centre[1], z = point[2] - m_centre[2];
	const double cosYaw = std::cos (m_yaw), sinYaw = std::sin (m_yaw), cosPitch = std::cos (m_pitch),
		     sinPitch = std::sin (m_pitch);
	const double turnedX = x * cosYaw + z * sinYaw;
	const double turnedZ = -x * sinYaw + z * cosYaw;
	const double screenY = y * cosPitch - turnedZ * sinPitch;
	const double scale = m_scale * m_zoom;

	return { width () / 2.0 + m_offset.x () + turnedX * scale, height () / 2.0 + m_offset.y () - screenY * scale };
    }

    void fit () {
	std::array<double, 3> low { 1e30, 1e30, 1e30 }, high { -1e30, -1e30, -1e30 };

	const auto widen = [&] (const std::vector<std::array<float, 16>>& pose) {
	    for (const auto& m : pose) {
		const std::array<double, 3> p { m[12], m[13], m[14] };

		for (size_t axis = 0; axis < 3; axis++) {
		    low[axis] = std::min (low[axis], p[axis]);
		    high[axis] = std::max (high[axis], p[axis]);
		}
	    }
	};

	widen (m_bind);

	for (const auto& mesh : m_meshes) {
	    for (size_t v = 0; v + 2 < mesh.positions.size (); v += 3) {
		for (size_t axis = 0; axis < 3; axis++) {
		    low[axis] = std::min (low[axis], static_cast<double> (mesh.positions[v + axis]));
		    high[axis] = std::max (high[axis], static_cast<double> (mesh.positions[v + axis]));
		}
	    }
	}

	for (const auto& pose : m_fitPoses) {
	    widen (pose);
	}

	if (m_bind.empty ()) {
	    return;
	}

	for (size_t axis = 0; axis < 3; axis++) {
	    m_centre[axis] = (low[axis] + high[axis]) / 2.0;
	}

	const double extent = std::max ({ high[0] - low[0], high[1] - low[1], high[2] - low[2], 1e-6 });

	m_scale = 240.0 / extent;
    }

    std::vector<int> m_parents;
    std::vector<std::array<float, 16>> m_pose;
    std::vector<std::array<float, 16>> m_bind;
    std::vector<glm::mat4> m_inverse;
    std::vector<std::vector<glm::vec3>> m_world;
    std::vector<std::vector<glm::vec3>> m_normals;
    std::vector<std::vector<glm::vec3>> m_tangents;
    std::set<std::string> m_debug;
    std::vector<QImage> m_pictures;
    std::vector<QColor> m_means;
    std::vector<ModelEditorDialog::Input::Mesh> m_meshes;
    std::vector<std::vector<std::array<float, 16>>> m_fitPoses;
    std::vector<std::pair<int, std::array<float, 16>>> m_markers;
    int m_currentMarker = -1;
    int m_selected = -1;
    std::array<double, 3> m_centre { 0, 0, 0 };
    double m_scale = 1.0;
    double m_zoom = 1.0;
    std::vector<WallpaperEngine::Editor::BoneBox> m_boxes;
    std::vector<bool> m_held;
    int m_tipBone = -1;
    glm::vec3 m_tip { 0.0f };
    bool m_tipGiven = false;
    bool m_draggingTip = false;
    bool m_tipHeld = false;
    double m_yaw = 0.4;
    double m_pitch = 0.2;
    // the part of the yaw that turned the model in its lights
    double m_turn = 0.0;
    QPointF m_offset;
    QPointF m_last;
    bool m_moved = false;
};

ModelEditorDialog::Input ModelEditorDialog::inputFrom (const WallpaperEngine::Editor::SkeletalModel& compiled) {
    Input input;

    for (const auto& clip : compiled.clips) {
	if (!clip.cut) {
	    input.animations.push_back ({ clip.name, clip.id, clip.length, clip.fps, clip.poses, clip.events });
	}
    }

    input.bones = compiled.boneNames;
    input.parents = compiled.boneParents;
    input.bindPose = compiled.bindPose;

    input.meshes = compiled.meshes;
    input.boxes = WallpaperEngine::Editor::boneBoxes (compiled);
    input.hasVertexColors = compiled.hasVertexColors;

    return input;
}

ModelEditorDialog::ModelEditorDialog (Input input, QWidget* parent) : QDialog (parent), m_input (std::move (input)) {
    setWindowTitle ("Model Editor");
    stayOnReturn (this);
    resize (1100, 640);

    const json& editor = m_input.editor.is_object () ? m_input.editor : m_other;

    readOtherKeys (editor);
    readClips (editor);
    readFiles (editor);
    readAttachments (editor);
    readEvents (editor);

    if (m_input.embedded) {
	readEmbeddedEvents ();
    }

    readConstraints (editor);

    if (m_input.layers.is_array ()) {
	for (const json& layer : m_input.layers) {
	    if (layer.is_object ()) {
		m_layers.push_back (layer);
		m_nextLayerId = std::max (m_nextLayerId, layer.value ("id", 0) + 1);
	    }
	}
    }

    m_nextLayerId = std::max (m_nextLayerId, m_input.firstLayerId);

    auto* layout = new QVBoxLayout (this);

    buildLayout (layout);
    connectSignals ();
    buildFooter (layout);
}

void ModelEditorDialog::readOtherKeys (const json& editor) {
    for (const auto& [key, value] : editor.items ()) {
	if (key != "fixbugs" && key != "clips" && key != "additionalfiles" && key != "attachments" && key != "events"
	    && key != "constraints") {
	    m_other[key] = value;
	}
    }
}

void ModelEditorDialog::readClips (const json& editor) {
    for (const json& entry : listField (editor, "clips")) {
	if (!entry.is_object ()) {
	    continue;
	}

	Clip clip;

	clip.id = entry.value ("id", 0u);
	clip.name = entry.value ("name", std::string ());
	clip.animation = entry.value ("animation", std::string ());
	clip.start = entry.value ("start", 0);
	clip.end = entry.value ("end", 0);
	clip.frameOffset = entry.value ("frameoffset", 0);
	clip.matchLoop = entry.value ("matchloop", false);
	clip.rootMotion = entry.value ("rootmotion", std::string ());
	clip.motionFlags = entry.value ("motionflags", 0u);

	for (const auto& [key, value] : entry.items ()) {
	    if (key != "id" && key != "name" && key != "animation" && key != "start" && key != "end"
		&& key != "frameoffset" && key != "matchloop" && key != "rootmotion" && key != "motionflags") {
		clip.extra[key] = value;
	    }
	}

	m_clips.push_back (std::move (clip));
    }
}

void ModelEditorDialog::readFiles (const json& editor) {
    for (const json& file : listField (editor, "additionalfiles")) {
	if (file.is_string ()) {
	    m_files.push_back (file.get<std::string> ());
	}
    }
}

void ModelEditorDialog::readAttachments (const json& editor) {
    for (const json& entry : listField (editor, "attachments")) {
	if (!entry.is_object ()) {
	    continue;
	}

	Attachment attachment;

	attachment.name = entry.value ("name", std::string ());
	attachment.bone = entry.value ("bone", std::string ());

	attachment.given = entry.value ("transform", std::string ());

	if (entry.contains ("lweorigin")) {
	    attachment.origin = wordsOf (entry["lweorigin"]);
	    attachment.angles = wordsOf (entry.value ("lweangles", json ()));
	}

	if (!attachment.given.empty () && transformText (attachment.origin, attachment.angles) != attachment.given) {
	    readTransform (attachment.given, attachment.origin, attachment.angles);
	}

	attachment.givenOrigin = attachment.origin;
	attachment.givenAngles = attachment.angles;

	for (const auto& [key, value] : entry.items ()) {
	    if (key != "name" && key != "bone" && key != "transform" && key != "lweorigin" && key != "lweangles") {
		attachment.extra[key] = value;
	    }
	}

	m_attachments.push_back (std::move (attachment));
    }
}

void ModelEditorDialog::readEvents (const json& editor) {
    for (const json& entry : listField (editor, "events")) {
	if (!hasString (entry, "name")) {
	    continue;
	}

	EventRow event;

	event.name = entry["name"].get<std::string> ();
	event.frame = entry.value ("frame", 0);
	event.extra = entry;

	for (const char* own : { "name", "frame", "clip", "animation" }) {
	    event.extra.erase (own);
	}

	if (hasNumber (entry, "clip")) {
	    event.clip = entry["clip"].get<uint32_t> ();
	} else if (hasString (entry, "animation")) {
	    for (const Animation& animation : m_input.animations) {
		if (animation.name == entry["animation"].get<std::string> ()) {
		    event.clip = animation.id;

		    break;
		}
	    }

	    if (event.clip == 0) {
		event.extra["animation"] = entry["animation"];
	    }
	}

	m_events.push_back (std::move (event));
    }
}

void ModelEditorDialog::readConstraints (const json& editor) {
    for (const json& entry : listField (editor, "constraints")) {
	if (hasString (entry, "bone") && entry.contains ("config") && entry["config"].is_object ()) {
	    m_constraints[entry["bone"].get<std::string> ()] = entry["config"];
	}
    }
}

void ModelEditorDialog::buildLayout (QVBoxLayout* layout) {
    auto* tabs = new QTabWidget;
    auto* body = new QHBoxLayout;
    auto* side = new QVBoxLayout;

    m_tabs = tabs;
    m_view = new SkeletonView;
    m_view->setBones (m_input.parents, m_input.bindPose);
    m_view->setMeshes (m_input.meshes, m_input.texture);
    m_view->setBoxes (m_input.boxes);
    m_frameSlider = new FrameSlider;
    m_frameLabel = new QLabel ("Frame 0");
    m_play = new QPushButton ("Play");
    m_timer = new QTimer (this);
    side->addWidget (m_view, 1);

    auto* playRow = new QHBoxLayout;

    playRow->addWidget (m_play);
    playRow->addWidget (m_frameSlider, 1);
    playRow->addWidget (m_frameLabel);

    if (m_input.ikPoses) {
	m_solveIk = new QCheckBox ("Solve IK");
	m_solveIk->setToolTip ("Show the clips with the bones' IK solved, as a scene plays them");
	playRow->addWidget (m_solveIk);
    }

    side->addLayout (playRow);
    body->addWidget (tabs, 3);
    body->addLayout (side, 2);
    layout->addLayout (body);
    buildGeneralTab (tabs);
    buildAnimationTab (tabs);

    m_graph = new AnimationGraphPage (m_other, [this] { return targets (); });
    m_graph->keepIdsOf (m_layers);
    m_graph->clips = [this] { return MachinePreview::graphClips (machineClips ()); };
    m_graph->previewSource = [this] { return machinePreview (); };
    m_graph->posed = [this] (const auto& pose) {
	m_timer->stop ();
	m_play->setText ("Play");
	m_view->setPose (pose);
    };
    tabs->addTab (m_graph, "State Machines");
    buildAttachmentTab (tabs);
    buildEventTab (tabs);
    buildConstraintTab (tabs);
    buildLayerTab (tabs);
    buildTransitionTab (tabs);

    if (m_input.embedded) {
	tabs->setTabEnabled (StateMachinesTab, false);
	tabs->setTabToolTip (StateMachinesTab, "Stored in the .osmodel, read-only");
    }
}

void ModelEditorDialog::connectSignals () {
    connect (m_view, &SkeletonView::bonePicked, this, [this] (int bone) { previewBonePicked (bone); });
    connect (m_view, &SkeletonView::surfacePicked, this, [this] (int bone, double x, double y, double z) {
	const int at = m_attachmentList->currentRow ();

	if (m_tabs->currentIndex () != AttachmentsTab || at < 0
	    || static_cast<size_t> (bone) >= m_input.bones.size ()) {
	    return;
	}

	m_attachmentBone->setCurrentIndex (
	    std::max (
		0, m_attachmentBone->findText (QString::fromStdString (m_input.bones[static_cast<size_t> (bone)]))
	    )
	);
	m_attachmentOrigin[0]->setValue (x);
	m_attachmentOrigin[1]->setValue (y);
	m_attachmentOrigin[2]->setValue (z);
    });
    connect (m_view, &SkeletonView::tipMoved, this, [this] (double x, double y, double z) {
	const std::array<double, 3> at { x, y, z };

	for (size_t axis = 0; axis < 3; axis++) {
	    m_tip[axis]->setValue (at[axis]);
	}
    });
    connect (m_frameSlider, &QSlider::valueChanged, this, [this] (int frame) { previewFrame (frame); });
    connect (m_play, &QPushButton::clicked, this, [this] {
	if (m_timer->isActive ()) {
	    m_timer->stop ();
	    m_play->setText ("Play");
	} else if (m_shown != nullptr) {
	    m_timer->start (frameTime (*m_shown));
	    m_play->setText ("Pause");
	}
    });
    connect (m_timer, &QTimer::timeout, this, [this] {
	if (m_frameSlider->maximum () > m_frameSlider->minimum ()) {
	    m_frameSlider->setValue (
		m_frameSlider->value () >= m_frameSlider->maximum () ? m_frameSlider->minimum ()
								     : m_frameSlider->value () + 1
	    );
	}
    });
    connect (m_tabs, &QTabWidget::currentChanged, this, [this] (int tab) {
	if (tab == GeneralTab) {
	    refreshStatistics ();
	} else if (tab == StateMachinesTab) {
	    // the clips and their names can be others now
	    m_graph->refresh ();
	} else if (tab == EventsTab) {
	    refreshEvents ();
	} else if (tab == BlendLayersTab || tab == TransitionsTab) {
	    showLayer ();
	}

	updateMarkers ();
	showTipHandle ();
	solveIk ();
    });

    if (m_solveIk != nullptr) {
	connect (m_solveIk, &QCheckBox::toggled, this, [this] { solveIk (); });
    }
    connect (m_animationList, &QListWidget::currentRowChanged, this, [this] (int row) {
	if (row >= 0 && static_cast<size_t> (row) < m_input.animations.size ()) {
	    showPreview (
		m_input.animations[static_cast<size_t> (row)].name, 0,
		m_input.animations[static_cast<size_t> (row)].length
	    );
	}
    });
    connect (m_boneList, &QListWidget::currentRowChanged, this, [this] (int row) { m_view->setSelected (row); });
    connect (m_attachmentList, &QListWidget::currentRowChanged, this, [this] { updateMarkers (); });
}

void ModelEditorDialog::buildFooter (QVBoxLayout* layout) {
    auto* buttons = okCancelBox (this);
    layout->addWidget (buttons);
    refreshFiles ();
    refreshClips ();
    refreshAttachments ();
    refreshEvents ();
    refreshLayers ();
    refreshStatistics ();

    if (!m_input.animations.empty ()) {
	showPreview (m_input.animations.front ().name, 0, m_input.animations.front ().length);
    }
}

void ModelEditorDialog::previewTarget (uint32_t id) {
    for (const Animation& animation : m_input.animations) {
	if (animation.id == id) {
	    showPreview (animation.name, 0, animation.length);
	}
    }

    for (const Clip& clip : m_clips) {
	if (clip.id == id) {
	    showPreview (clip.animation, clip.start, clip.end, clip.id);
	}
    }
}

void ModelEditorDialog::showPreview (const std::string& animation, int start, int end, uint32_t clip) {
    m_shown = nullptr;

    for (const Animation& entry : m_input.animations) {
	if (entry.name == animation) {
	    m_shown = &entry;

	    break;
	}
    }

    if (m_shown == nullptr || m_shown->poses.empty ()) {
	m_shown = nullptr;

	return;
    }

    const int last = static_cast<int> (m_shown->poses.size ()) - 1;

    m_shownStart = std::clamp (start, 0, last);
    m_shownEnd = std::clamp (end, m_shownStart, last);
    m_view->fitPoses (m_shown->poses);
    m_frameSlider->setRange (m_shownStart, m_shownEnd);
    m_frameSlider->setValue (m_shownStart);
    m_shownClip = clip != 0 ? clip : m_shown->id;

    if (m_timer->isActive ()) {
	m_timer->setInterval (frameTime (*m_shown));
    }

    showEventMarks ();
    previewFrame (m_shownStart);
}

void ModelEditorDialog::showEventMarks () {
    std::vector<FrameSlider::Mark> marks;

    for (const EventRow& event : m_events) {
	const int frame = m_shownStart + event.frame;

	if (m_shown != nullptr && event.clip == m_shownClip && frame >= m_shownStart && frame <= m_shownEnd) {
	    marks.push_back (
		{ frame, QString::fromStdString (event.name), event.extra.value ("type", json ()) == json (1) }
	    );
	}
    }

    m_frameSlider->setMarks (std::move (marks));
}

std::vector<int> ModelEditorDialog::eventMarks () const {
    std::vector<int> frames;

    for (const auto& mark : m_frameSlider->marks ()) {
	frames.push_back (mark.frame);
    }

    return frames;
}

void ModelEditorDialog::readEmbeddedEvents () {
    for (const Animation& animation : m_input.animations) {
	for (const auto& [time, text] : animation.events) {
	    const json payload = json::parse (text, nullptr, false);
	    EventRow event;

	    if (!payload.is_object ()) {
		continue;
	    }

	    event.name = stringField (payload, "name");
	    event.frame = static_cast<int> (std::lround (time * animation.fps));
	    event.clip = animation.id;
	    event.extra = payload;
	    event.embedded = true;
	    m_events.push_back (std::move (event));
	}
    }
}

size_t ModelEditorDialog::shownBoxes () const { return m_view->shownBoxes (); }

QPointF ModelEditorDialog::tipHandle () const { return m_view->tipHandle (); }

void ModelEditorDialog::dragTip (QPointF from, QPointF to) {
    if (m_view->grabTip (from)) {
	m_view->moveTip (to);
	m_view->releaseTip ();
    }
}

void ModelEditorDialog::showTipHandle () {
    const int bone = m_boneList->currentRow ();
    const bool simulated
	= m_tabs->currentIndex () == ConstraintsTab && m_tipBox->isVisibleTo (m_tipBox->parentWidget ());

    if (bone < 0 || !simulated) {
	m_view->setTip (-1, {}, false);

	return;
    }

    const bool given = m_tipFields->isVisibleTo (m_tipBox);
    const std::array<double, 3> typed { m_tip[0]->value (), m_tip[1]->value (), m_tip[2]->value () };

    m_view->setTip (bone, given ? typed : automaticTip (static_cast<size_t> (bone)), given);
}

void ModelEditorDialog::setTab (Tab tab) { m_tabs->setCurrentIndex (tab); }

void ModelEditorDialog::clickView (double x, double y) { m_view->clickAt ({ x, y }); }

QSize ModelEditorDialog::viewSize () const { return m_view->size (); }

std::array<double, 3> ModelEditorDialog::bonePosition (size_t bone) const { return m_view->bonePosition (bone); }

void ModelEditorDialog::previewFrame (int frame) {
    if (m_shown == nullptr || frame < 0 || static_cast<size_t> (frame) >= m_shown->poses.size ()) {
	return;
    }

    const auto solved = m_solved.find (m_shown->id);

    if (solved != m_solved.end () && static_cast<size_t> (frame) < solved->second.size ()) {
	m_view->setPose (solved->second[static_cast<size_t> (frame)]);
    } else {
	m_view->setPose (m_shown->poses[static_cast<size_t> (frame)]);
    }

    m_frameLabel->setText (QString ("Frame %1").arg (frame));
}

// a solve compiles the whole model: done again only when the keys changed since the last one
void ModelEditorDialog::solveIk () {
    if (m_solveIk == nullptr || !m_solveIk->isChecked ()) {
	m_solved.clear ();
	m_solvedFor.reset ();
	m_solving.reset ();
	m_solveSerial++;
	unsetCursor ();
	previewFrame (m_frameSlider->value ());

	return;
    }

    json keys = editor ();

    if (keys == m_solvedFor || keys == m_solving) {
	previewFrame (m_frameSlider->value ());

	return;
    }

    // the compile behind the solve takes seconds on a big model, so it runs on a worker and the clip plays meanwhile
    std::function<WallpaperEngine::Editor::IkPoses ()> solve;

    try {
	solve = m_input.ikPoses (keys);
    } catch (const std::exception&) {
	ikSolved (++m_solveSerial, std::nullopt);

	return;
    }

    const uint64_t serial = ++m_solveSerial;
    m_solving = std::move (keys);
    setCursor (Qt::BusyCursor);
    previewFrame (m_frameSlider->value ());

    QThreadPool::globalInstance ()->start ([solve = std::move (solve), serial, self = QPointer (this)] {
	std::optional<WallpaperEngine::Editor::IkPoses> poses;

	try {
	    poses = solve ();
	} catch (const std::exception&) { }

	QMetaObject::invokeMethod (qApp, [self, serial, poses = std::move (poses)] () mutable {
	    if (self != nullptr) {
		self->ikSolved (serial, std::move (poses));
	    }
	});
    });
}

void ModelEditorDialog::ikSolved (const uint64_t serial, std::optional<WallpaperEngine::Editor::IkPoses> poses) {
    if (serial != m_solveSerial) {
	return;
    }

    unsetCursor ();

    if (poses.has_value () && m_solving.has_value ()) {
	m_solved = std::move (*poses);
	m_solvedFor = std::exchange (m_solving, std::nullopt);
    } else {
	// a compile that fails on these keys turns the solve off instead of retrying it at every tab change
	m_solved.clear ();
	m_solvedFor.reset ();
	m_solving.reset ();

	const QSignalBlocker blocker (m_solveIk);

	m_solveIk->setChecked (false);
    }

    previewFrame (m_frameSlider->value ());
}

void ModelEditorDialog::updateMarkers () {
    std::vector<std::pair<int, std::array<float, 16>>> markers;

    for (const Attachment& attachment : m_attachments) {
	const auto found = std::find (m_input.bones.begin (), m_input.bones.end (), attachment.bone);

	markers.emplace_back (
	    found == m_input.bones.end () ? -1 : static_cast<int> (found - m_input.bones.begin ()),
	    transformMatrix (attachment.origin, attachment.angles)
	);
    }

    m_view->setMarkers (markers, m_tabs->currentIndex () == AttachmentsTab ? m_attachmentList->currentRow () : -1);

    if (m_tabs->currentIndex () == AttachmentsTab && m_attachmentList->currentRow () >= 0) {
	const std::string& bone = m_attachments[static_cast<size_t> (m_attachmentList->currentRow ())].bone;
	const auto found = std::find (m_input.bones.begin (), m_input.bones.end (), bone);

	m_view->setSelected (found == m_input.bones.end () ? -1 : static_cast<int> (found - m_input.bones.begin ()));
    }
}

void ModelEditorDialog::previewBonePicked (int bone) {
    if (bone < 0 || static_cast<size_t> (bone) >= m_input.bones.size ()) {
	return;
    }

    const QString name = QString::fromStdString (m_input.bones[static_cast<size_t> (bone)]);

    switch (m_tabs->currentIndex ()) {
	case AnimationTab:
	    if (m_clipList->currentRow () >= 0) {
		m_clipRoot->setCurrentIndex (std::max (0, m_clipRoot->findData (name)));
	    }

	    break;
	case AttachmentsTab:
	    if (m_attachmentList->currentRow () >= 0) {
		m_attachmentBone->setCurrentIndex (std::max (0, m_attachmentBone->findText (name)));
	    }

	    break;
	case ConstraintsTab:
	    m_boneList->setCurrentRow (bone);

	    break;
	default:
	    break;
    }

    m_view->setSelected (bone);
}

int ModelEditorDialog::lengthOf (const std::string& animation) const {
    for (const Animation& entry : m_input.animations) {
	if (entry.name == animation) {
	    return entry.length;
	}
    }

    return 0;
}

uint32_t ModelEditorDialog::nextClipId () const {
    uint32_t highest = 0;

    for (const Animation& animation : m_input.animations) {
	highest = std::max (highest, animation.id);
    }

    for (const Clip& clip : m_clips) {
	highest = std::max (highest, clip.id);
    }

    for (const json& id : m_other.value ("animationmapping", json::object ())) {
	if (id.is_number_unsigned ()) {
	    highest = std::max (highest, id.get<uint32_t> ());
	}
    }

    // the events and layers of a removed clip still name it; a damaged number says nothing
    constexpr uint32_t DAMAGED = 0x7fffffff;

    for (const EventRow& event : m_events) {
	highest = std::max (highest, event.clip < DAMAGED ? event.clip : 0);
    }

    for (const json& layer : m_layers) {
	const auto id = WallpaperEngine::Editor::wholeNumber (layer.value ("animation", json ())).value_or (0);

	highest = std::max (highest, id < DAMAGED ? static_cast<uint32_t> (id) : 0);
    }

    return highest + 1;
}

// WE's editor gives each animation its id for good when files come and go (`animationmapping`). Clips, events, layers
// and the graph name an animation by it, and without the table the compiler counts them anew
void ModelEditorDialog::keepAnimationIds (std::vector<Animation>& animations) {
    std::set<std::string> names;

    for (const Animation& animation : animations) {
	names.insert (animation.name);
    }

    // the table has one id for a name: two animations of the same one stay as the compiler counts them
    if (names.size () != animations.size ()) {
	m_other.erase ("animationmapping");

	if (const auto given = m_input.editor.find ("animationmapping"); given != m_input.editor.end ()) {
	    m_other["animationmapping"] = *given;
	}

	return;
    }

    uint32_t next = nextClipId ();
    json& ids = m_other["animationmapping"];

    if (!ids.is_object ()) {
	ids = json::object ();
    }

    const auto known
	= [&ids] (const std::string& name) { return ids.contains (name) && ids[name].is_number_unsigned (); };

    for (const Animation& animation : m_input.animations) {
	if (!known (animation.name)) {
	    ids[animation.name] = animation.id;
	}
    }

    for (Animation& animation : animations) {
	if (!known (animation.name)) {
	    ids[animation.name] = next++;
	}

	animation.id = ids[animation.name].get<uint32_t> ();
    }
}

std::vector<MachinePreview::Clip> ModelEditorDialog::machineClips () const {
    std::vector<MachinePreview::Clip> clips;

    clips.reserve (m_input.animations.size ());
    for (const Animation& animation : m_input.animations) {
	clips.push_back ({ animation.id, animation.fps, 0, animation.length, &animation.poses, {}, -1, 0 });
    }

    for (const Clip& cut : m_clips) {
	const auto source = std::ranges::find (m_input.animations, cut.animation, &Animation::name);

	if (source != m_input.animations.end ()) {
	    const auto root = std::ranges::find (m_input.bones, cut.rootMotion);

	    clips.push_back (
		{ cut.id,
		  source->fps,
		  cut.start,
		  cut.end - cut.start,
		  &source->poses,
		  {},
		  root != m_input.bones.end () ? static_cast<int> (root - m_input.bones.begin ()) : -1,
		  cut.motionFlags }
	    );
	}
    }

    for (const EventRow& event : m_events) {
	json payload = event.extra;

	payload["name"] = event.name;
	payload["frame"] = event.frame;

	for (auto& clip : clips) {
	    if (clip.id == event.clip) {
		clip.events.emplace_back (event.frame, payload.dump ());
	    }
	}
    }

    return clips;
}

std::unique_ptr<MachinePreview> ModelEditorDialog::machinePreview () const {
    return std::make_unique<MachinePreview> (editor (), machineClips (), m_input.parents);
}

std::vector<std::pair<uint32_t, std::string>> ModelEditorDialog::targets () const {
    std::vector<std::pair<uint32_t, std::string>> out;

    out.reserve (m_input.animations.size ());
    for (const Animation& animation : m_input.animations) {
	out.emplace_back (animation.id, animation.name);
    }

    for (const Clip& clip : m_clips) {
	out.emplace_back (clip.id, clip.name + " (clip)");
    }

    return out;
}

void ModelEditorDialog::buildGeneralTab (QTabWidget* tabs) {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);

    row->addLayout (sourceColumn (), 2);
    row->addWidget (statisticsColumn (), 3);
    tabs->addTab (page, "General");
}

QLayout* ModelEditorDialog::sourceColumn () {
    auto* column = new QVBoxLayout;
    auto* addFile = new QPushButton ("Add FBX File");
    auto* removeFile = new QPushButton ("Remove");
    auto* files = new QHBoxLayout;

    m_fileList = new QListWidget;
    connect (addFile, &QPushButton::clicked, this, [this] {
	addFbxFile (m_input.addFbx ? m_input.addFbx () : std::string ());
    });
    connect (removeFile, &QPushButton::clicked, this, [this] { removeFbxFile (m_fileList->currentRow ()); });

    for (QPushButton* button : { addFile, removeFile }) {
	button->setEnabled (!m_input.embedded);
	files->addWidget (button);
    }

    column->addWidget (formHeading ("Source files"));
    column->addWidget (m_fileList, 1);
    column->addLayout (files);
    column->addWidget (formHeading ("Import settings"));
    column->addWidget (new QLabel ("Transform composition"));
    m_composition = new QComboBox (this);
    m_composition->setObjectName ("transform-composition");
    m_composition->addItems ({ "Affine (default)", "Separated TRS" });
    m_composition->setCurrentIndex (m_input.separatedTrs ? 1 : 0);
    m_composition->setEnabled (!m_input.embedded);
    column->addWidget (m_composition);

    const auto help = [column] (const QString& text) {
	auto* label = new QLabel (text);

	label->setWordWrap (true);
	label->setProperty ("hint", true);
	column->addWidget (label);
    };

    help (
	"Separated TRS composes translation, rotation and scale independently to prevent non-uniform parent scale from "
	"skewing child transforms. Changing this setting recompiles the model."
    );
    m_vertexColors = new QCheckBox ("Import vertex colors");
    m_vertexColors->setChecked (m_input.vertexColors && m_input.hasVertexColors);
    m_vertexColors->setEnabled (m_input.hasVertexColors && !m_input.embedded);
    column->addWidget (m_vertexColors);

    if (!m_input.hasVertexColors) {
	help ("This model source contains no vertex colors.");
    }

    if (m_input.embedded) {
	help ("Embedded model import settings are read-only.");
    }

    column->addWidget (formHeading ("Debug"));

    for (const auto& [name, text] :
	 { std::pair { "boundingbox", "Bounding box" }, std::pair { "normalvectors", "Normal vectors" },
	   std::pair { "tangentvectors", "Tangent vectors" }, std::pair { "hitboxes", "Hitboxes" },
	   std::pair { "collisioncapsules", "Collision capsules" } }) {
	auto* box = new QCheckBox (text);

	box->setObjectName (name);
	connect (box, &QCheckBox::toggled, this, [this, key = std::string (name)] (bool on) {
	    m_view->setDebug (key, on);
	});
	column->addWidget (box);
    }

    return column;
}

QWidget* ModelEditorDialog::statisticsColumn () {
    static const std::vector<std::pair<const char*, std::vector<const char*>>> SECTIONS {
	{ "Geometry",
	  { "Model file", "Mesh parts", "Vertices", "Triangles", "Materials", "Opaque passes", "Transparent passes",
	    "Dimensions" } },
	{ "Rigging",
	  { "Bones", "Physics bones", "Animations", "Morph targets", "Attachments", "Events", "State Machines" } },
	{ "Features",
	  { "Skinning", "Normals", "Tangent space", "Vertex colors", "Animated hierarchy", "Separated TRS" } },
    };
    auto* scroll = new QScrollArea;
    auto* page = new QWidget;
    auto* form = new QFormLayout (page);

    form->addRow (formHeading ("Statistics"));

    for (const auto& [section, names] : SECTIONS) {
	auto* title = new QLabel (QString ("<b>%1</b>").arg (section));

	form->addRow (title);

	for (const char* name : names) {
	    auto* value = new QLabel;

	    value->setAlignment (Qt::AlignRight | Qt::AlignVCenter);
	    m_statistics[name] = value;
	    form->addRow (name, value);
	}
    }

    scroll->setWidgetResizable (true);
    scroll->setFrameShape (QFrame::NoFrame);
    scroll->setWidget (page);

    return scroll;
}

void ModelEditorDialog::refreshStatistics () {
    size_t vertices = 0, triangles = 0, morphs = 0;
    bool normals = false, tangents = false, skinned = false;
    std::set<std::string> materials;
    std::array<float, 3> low {}, high {};
    bool first = true;

    for (const Input::Mesh& mesh : m_input.meshes) {
	vertices += mesh.positions.size () / 3;
	triangles += mesh.indices.size () / 3;
	morphs += mesh.morphTargets;
	normals |= !mesh.normals.empty ();
	tangents |= !mesh.tangents.empty ();
	skinned |= !mesh.boneWeights.empty ();
	materials.insert (mesh.label);

	for (size_t i = 0; i < mesh.positions.size (); i++) {
	    const size_t axis = i % 3;

	    low[axis] = first ? mesh.positions[i] : std::min (low[axis], mesh.positions[i]);
	    high[axis] = first ? mesh.positions[i] : std::max (high[axis], mesh.positions[i]);
	    first = first && axis != 2;
	}
    }

    const auto count = [this] (const char* name, size_t value) {
	m_statistics.at (name)->setText (QLocale ().toString (static_cast<qulonglong> (value)));
    };
    const auto feature = [this] (const char* name, bool on) { m_statistics.at (name)->setText (on ? "Yes" : "No"); };
    const auto simulated = std::count_if (m_constraints.begin (), m_constraints.end (), [] (const auto& entry) {
	return entry.second.value ("se", json ()) == json (true) || entry.second.value ("re", json ()) == json (true);
    });
    const json stored = editor ();
    const json machines = stored.value ("animationstatemachines", json::array ());

    m_statistics.at ("Model file")->setText (QString::fromStdString (m_input.path));
    count ("Mesh parts", m_input.meshes.size ());
    count ("Vertices", vertices);
    count ("Triangles", triangles);
    count ("Materials", materials.size ());
    count ("Opaque passes", m_input.meshes.size () - std::min (m_input.meshes.size (), m_input.transparentPasses));
    count ("Transparent passes", m_input.transparentPasses);
    m_statistics.at ("Dimensions")
	->setText (QString ("%1 \u00d7 %2 \u00d7 %3")
		       .arg (static_cast<double> (high[0] - low[0]), 0, 'f', 2)
		       .arg (static_cast<double> (high[1] - low[1]), 0, 'f', 2)
		       .arg (static_cast<double> (high[2] - low[2]), 0, 'f', 2));
    count ("Bones", m_input.bones.size ());
    count ("Physics bones", static_cast<size_t> (simulated));
    count ("Animations", m_input.animations.size ());
    count ("Morph targets", morphs);
    count ("Attachments", m_attachments.size ());
    count ("Events", m_events.size ());
    count ("State Machines", machines.is_array () ? machines.size () : 0);
    feature ("Skinning", skinned);
    feature ("Normals", normals);
    feature ("Tangent space", tangents);
    feature ("Vertex colors", vertexColors ());
    feature ("Animated hierarchy", !skinned && !m_input.animations.empty ());
    feature ("Separated TRS", separatedTrs ());
}

QString ModelEditorDialog::statistic (const char* name) const { return m_statistics.at (name)->text (); }

void ModelEditorDialog::setDebug (const char* name, bool on) { findChild<QCheckBox*> (name)->setChecked (on); }

void ModelEditorDialog::buildAnimationTab (QTabWidget* tabs) {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;

    left->addWidget (new QLabel ("Animations"));
    m_animationList = new QListWidget;

    for (const Animation& animation : m_input.animations) {
	m_animationList->addItem (QString::fromStdString (animation.name));
    }

    left->addWidget (m_animationList);

    auto* add = new QPushButton ("Add Clip");

    connect (add, &QPushButton::clicked, this, [this] {
	if (m_animationList->currentRow () >= 0) {
	    addClip (static_cast<size_t> (m_animationList->currentRow ()));
	}
    });
    left->addWidget (add);
    add->setEnabled (!m_input.embedded);
    row->addLayout (left);

    right->addWidget (new QLabel ("Clips"));
    m_clipList = new QListWidget;
    right->addWidget (m_clipList);

    auto* removeClip = new QPushButton ("Remove Clip");

    connect (removeClip, &QPushButton::clicked, this, [this] {
	const int at = m_clipList->currentRow ();

	if (at >= 0) {
	    m_clips.erase (m_clips.begin () + at);
	    refreshClips ();
	    m_clipList->setCurrentRow (std::min (at, m_clipList->count () - 1));
	}
    });
    right->addWidget (removeClip);
    right->addWidget (new QLabel ("Clip options"));

    auto* form = new QFormLayout;

    m_clipName = new QLineEdit;
    m_clipStart = new QSpinBox;
    m_clipEnd = new QSpinBox;
    m_clipOffset = new QSpinBox;
    m_clipLoop = new QCheckBox;
    m_clipRoot = new QComboBox;
    m_clipRoot->addItem ("None", "");

    for (const std::string& bone : m_input.bones) {
	m_clipRoot->addItem (QString::fromStdString (bone), QString::fromStdString (bone));
    }

    for (const Clip& clip : m_clips) {
	addUnknownBone (m_clipRoot, clip.rootMotion);
    }

    form->addRow ("Name", m_clipName);
    form->addRow ("Start frame", m_clipStart);
    form->addRow ("End frame", m_clipEnd);
    form->addRow ("Frame offset", m_clipOffset);
    form->addRow ("Match loop", m_clipLoop);
    form->addRow ("Motion root bone", m_clipRoot);

    const char* axisNames[6] = { "Position X", "Position Y", "Position Z", "Rotation X", "Rotation Y", "Rotation Z" };

    for (size_t axis = 0; axis < 6; axis++) {
	m_clipAxes[axis] = new QCheckBox;
	form->addRow (axisNames[axis], m_clipAxes[axis]);

	if (axis == 3 || axis == 5) {
	    m_clipAxes[axis]->setToolTip (
		"Wallpaper Engine 2.9 refuses a model with X or Z root rotation; only untick it here."
	    );
	}
    }

    right->addLayout (form);
    row->addLayout (right);

    const auto changed = [this] {
	const int at = m_filling ? -1 : m_clipList->currentRow ();

	if (at < 0) {
	    return;
	}

	Clip& clip = m_clips[static_cast<size_t> (at)];

	clip.name = m_clipName->text ().toStdString ();
	clip.start = m_clipStart->value ();
	clip.end = m_clipEnd->value ();
	clip.frameOffset = m_clipOffset->value ();
	clip.matchLoop = m_clipLoop->isChecked ();
	clip.rootMotion = m_clipRoot->currentData ().toString ().toStdString ();

	for (size_t axis = 0; axis < 6; axis++) {
	    const uint32_t flag = 0x800u << axis;

	    clip.motionFlags = m_clipAxes[axis]->isChecked () ? clip.motionFlags | flag : clip.motionFlags & ~flag;
	}

	for (size_t axis = 0; axis < 6; axis++) {
	    m_clipAxes[axis]->setEnabled (clipAxisUsable (clip.rootMotion, clip.motionFlags, axis));
	}

	m_clipList->item (at)->setText (QString::fromStdString (clip.name));

	if (m_view != nullptr) {
	    showPreview (clip.animation, clip.start, clip.end, clip.id);
	}
    };

    connect (m_clipName, &QLineEdit::textEdited, this, changed);

    for (QSpinBox* spin : { m_clipStart, m_clipEnd, m_clipOffset }) {
	connect (spin, &QSpinBox::valueChanged, this, changed);
    }

    connect (m_clipLoop, &QCheckBox::toggled, this, changed);
    connect (m_clipRoot, &QComboBox::currentIndexChanged, this, changed);

    for (QCheckBox* box : m_clipAxes) {
	connect (box, &QCheckBox::toggled, this, changed);
    }

    connect (m_clipList, &QListWidget::currentRowChanged, this, [this] {
	if (!m_filling) {
	    showClip ();
	}
    });
    tabs->addTab (page, "Animation");
}

void ModelEditorDialog::addFbxFile (const std::string& file) {
    if (!file.empty () && std::find (m_files.begin (), m_files.end (), file) == m_files.end ()) {
	m_files.push_back (file);
	reloadAnimations ();
    }
}

void ModelEditorDialog::removeFbxFile (int row) {
    if (row >= 0 && static_cast<size_t> (row) < m_files.size ()) {
	m_files.erase (m_files.begin () + row);
	reloadAnimations ();
    }
}

QString ModelEditorDialog::fileLabel (int row) const {
    const QListWidgetItem* item = m_fileList->item (row);

    return item != nullptr ? item->text () : QString ();
}

bool ModelEditorDialog::presetAllowed (const std::string& bone, const std::string& preset) {
    const auto found = std::find (m_input.bones.begin (), m_input.bones.end (), bone);
    const int index = m_preset->findData (QString::fromStdString (preset));

    if (found == m_input.bones.end () || index < 0) {
	return false;
    }

    m_boneList->setCurrentRow (static_cast<int> (found - m_input.bones.begin ()));
    showConstraint ();

    const auto* model = qobject_cast<QStandardItemModel*> (m_preset->model ());

    return m_preset->isEnabled () && model != nullptr && model->item (index)->isEnabled ();
}

// a further file the project does not hold is listed, but the compiler skips it, so are its animations
void ModelEditorDialog::refreshFiles () {
    const int at = m_fileList->currentRow ();

    m_fileList->clear ();

    for (const std::string& file : m_files) {
	const bool missing = m_input.inProject && !m_input.inProject (file);

	m_fileList->addItem (QString::fromStdString (missing ? file + " (not in the project)" : file));
    }

    m_fileList->setCurrentRow (std::min (at, m_fileList->count () - 1));
}

// the animation list after the further files changed: the new files' animations join it at once, a removed file's
// leave it (clips and events that name them stay, like the original keeps them in the json)
void ModelEditorDialog::reloadAnimations () {
    refreshFiles ();

    if (!m_input.animationsWith) {
	return;
    }

    std::vector<Animation> animations;

    try {
	animations = m_input.animationsWith (m_files);
    } catch (const std::exception&) {
	return;
    }

    keepAnimationIds (animations);

    const int row = m_animationList->currentRow ();
    const std::string selected
	= row >= 0 && static_cast<size_t> (row) < m_input.animations.size () ? m_input.animations[row].name : "";

    m_timer->stop ();
    m_shown = nullptr;
    m_input.animations = std::move (animations);
    m_animationList->blockSignals (true);
    m_animationList->clear ();

    int keep = -1;

    for (size_t i = 0; i < m_input.animations.size (); i++) {
	m_animationList->addItem (QString::fromStdString (m_input.animations[i].name));

	if (m_input.animations[i].name == selected) {
	    keep = static_cast<int> (i);
	}
    }

    m_animationList->blockSignals (false);
    refreshClips ();
    refreshEvents ();

    // the ids of animations with the same name can move with the files: the old solve would pose another clip
    m_solved.clear ();
    m_solvedFor.reset ();
    solveIk ();

    if (!m_input.animations.empty ()) {
	m_animationList->setCurrentRow (std::max (keep, 0));
    }
}

void ModelEditorDialog::refreshClips () {
    m_filling = true;
    m_clipList->clear ();

    for (const Clip& clip : m_clips) {
	m_clipList->addItem (QString::fromStdString (clip.name));
    }

    m_filling = false;

    if (!m_clips.empty ()) {
	m_clipList->setCurrentRow (0);
    }

    showClip ();
}

void ModelEditorDialog::showClip () {
    const int at = m_clipList->currentRow ();

    m_filling = true;

    for (QWidget* widget :
	 std::initializer_list<QWidget*> { m_clipName, m_clipStart, m_clipEnd, m_clipOffset, m_clipLoop, m_clipRoot }) {
	widget->setEnabled (at >= 0);
    }

    if (at >= 0) {
	const Clip& clip = m_clips[static_cast<size_t> (at)];
	const int length = lengthOf (clip.animation);

	if (m_view != nullptr) {
	    showPreview (clip.animation, clip.start, clip.end, clip.id);
	}

	m_clipName->setText (QString::fromStdString (clip.name));

	// a clip of an animation that is not loaded, or one outside its animation, keeps its frames
	for (const auto& [spin, value, most] :
	     { std::tuple { m_clipStart, clip.start, length }, std::tuple { m_clipEnd, clip.end, length },
	       std::tuple { m_clipOffset, clip.frameOffset, 1000000 } }) {
	    spin->setRange (std::min (0, value), std::max (most, value));
	    spin->setValue (value);
	}

	m_clipLoop->setChecked (clip.matchLoop);
	m_clipRoot->setCurrentIndex (std::max (0, m_clipRoot->findData (QString::fromStdString (clip.rootMotion))));

	for (size_t axis = 0; axis < 6; axis++) {
	    m_clipAxes[axis]->setChecked ((clip.motionFlags & (0x800u << axis)) != 0);
	    m_clipAxes[axis]->setEnabled (clipAxisUsable (clip.rootMotion, clip.motionFlags, axis));
	}
    }

    m_filling = false;
}

void ModelEditorDialog::addClip (size_t animation) {
    if (animation >= m_input.animations.size ()) {
	return;
    }

    const Animation& source = m_input.animations[animation];
    Clip clip;

    clip.id = nextClipId ();
    clip.name = source.name;
    clip.animation = source.name;
    clip.start = 0;
    clip.end = source.length;
    m_clips.push_back (std::move (clip));
    refreshClips ();
    m_clipList->setCurrentRow (static_cast<int> (m_clips.size ()) - 1);
}

void ModelEditorDialog::setClipRange (size_t clip, int start, int end) {
    if (clip < m_clips.size ()) {
	m_clips[clip].start = start;
	m_clips[clip].end = end;
	showClip ();
    }
}

void ModelEditorDialog::buildAttachmentTab (QTabWidget* tabs) {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* right = new QFormLayout;

    left->addWidget (new QLabel ("Attachments"));
    m_attachmentList = new QListWidget;
    left->addWidget (m_attachmentList);

    auto* add = new QPushButton ("Add Attachment");
    auto* remove = new QPushButton ("Remove");

    connect (add, &QPushButton::clicked, this, [this] {
	addAttachment (m_input.bones.empty () ? std::string () : m_input.bones.front ());
    });
    connect (remove, &QPushButton::clicked, this, [this] {
	const int at = m_attachmentList->currentRow ();

	if (at >= 0) {
	    m_attachments.erase (m_attachments.begin () + at);
	    refreshAttachments ();
	    m_attachmentList->setCurrentRow (std::min (at, m_attachmentList->count () - 1));
	}
    });
    left->addWidget (add);
    left->addWidget (remove);
    row->addLayout (left, 1);

    m_attachmentName = new QLineEdit;
    m_attachmentBone = new QComboBox;

    for (const std::string& bone : m_input.bones) {
	m_attachmentBone->addItem (QString::fromStdString (bone));
    }

    for (const Attachment& attachment : m_attachments) {
	addUnknownBone (m_attachmentBone, attachment.bone);
    }

    right->addRow ("Name", m_attachmentName);
    right->addRow ("Bone", m_attachmentBone);

    const auto triple = [&] (std::array<QDoubleSpinBox*, 3>& boxes, const QString& label) {
	auto* cell = new QWidget;
	auto* box = new QHBoxLayout (cell);

	box->setContentsMargins (0, 0, 0, 0);

	for (QDoubleSpinBox*& spin : boxes) {
	    spin = doubleSpin (-1000000.0, 1000000.0, 3);
	    box->addWidget (spin);
	}

	right->addRow (label, cell);
    };

    triple (m_attachmentOrigin, "Origin");
    triple (m_attachmentAngles, "Angles");
    row->addLayout (right, 2);

    const auto changed = [this] {
	const int at = m_filling ? -1 : m_attachmentList->currentRow ();

	if (at < 0) {
	    return;
	}

	Attachment& attachment = m_attachments[static_cast<size_t> (at)];

	attachment.name = m_attachmentName->text ().toStdString ();
	attachment.bone = m_attachmentBone->currentText ().toStdString ();

	for (size_t axis = 0; axis < 3; axis++) {
	    attachment.origin[axis] = enteredNumber (m_attachmentOrigin[axis], attachment.origin[axis]);
	    attachment.angles[axis] = enteredNumber (m_attachmentAngles[axis], attachment.angles[axis]);
	}

	m_attachmentList->item (at)->setText (QString::fromStdString (attachment.name));
	updateMarkers ();
    };

    connect (m_attachmentName, &QLineEdit::textEdited, this, changed);
    connect (m_attachmentBone, &QComboBox::currentIndexChanged, this, changed);

    for (size_t axis = 0; axis < 3; axis++) {
	connect (m_attachmentOrigin[axis], &QDoubleSpinBox::valueChanged, this, changed);
	connect (m_attachmentAngles[axis], &QDoubleSpinBox::valueChanged, this, changed);
    }

    connect (m_attachmentList, &QListWidget::currentRowChanged, this, [this] {
	if (!m_filling) {
	    showAttachment ();
	}
    });
    tabs->addTab (page, "Attachments");
}

void ModelEditorDialog::refreshAttachments () {
    m_filling = true;
    m_attachmentList->clear ();

    for (const Attachment& attachment : m_attachments) {
	m_attachmentList->addItem (QString::fromStdString (attachment.name));
    }

    m_filling = false;

    if (!m_attachments.empty ()) {
	m_attachmentList->setCurrentRow (0);
    }

    showAttachment ();
}

void ModelEditorDialog::showAttachment () {
    const int at = m_attachmentList->currentRow ();

    m_filling = true;
    m_attachmentName->setEnabled (at >= 0);
    m_attachmentBone->setEnabled (at >= 0);

    if (at >= 0) {
	const Attachment& attachment = m_attachments[static_cast<size_t> (at)];

	m_attachmentName->setText (QString::fromStdString (attachment.name));
	m_attachmentBone->setCurrentIndex (
	    std::max (0, m_attachmentBone->findText (QString::fromStdString (attachment.bone)))
	);

	for (size_t axis = 0; axis < 3; axis++) {
	    m_attachmentOrigin[axis]->setValue (attachment.origin[axis]);
	    m_attachmentAngles[axis]->setValue (attachment.angles[axis]);
	}
    }

    m_filling = false;
}

void ModelEditorDialog::addAttachment (const std::string& bone) {
    Attachment attachment;

    attachment.name = "Attachment " + std::to_string (m_attachments.size () + 1);
    attachment.bone = bone;
    m_attachments.push_back (std::move (attachment));
    refreshAttachments ();
    m_attachmentList->setCurrentRow (static_cast<int> (m_attachments.size ()) - 1);
}

void ModelEditorDialog::buildEventTab (QTabWidget* tabs) {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* middle = new QVBoxLayout;
    auto* right = new QFormLayout;

    left->addWidget (new QLabel ("Animations"));
    m_targetList = new QListWidget;
    m_targetList->setObjectName ("eventTargets");
    left->addWidget (m_targetList);

    auto* add = new QPushButton ("Add Event");

    connect (add, &QPushButton::clicked, this, [this] {
	const int at = m_targetList->currentRow ();
	const auto list = targets ();

	if (at >= 0 && static_cast<size_t> (at) < list.size ()) {
	    addEvent (static_cast<size_t> (at), "Event", 0);
	}
    });
    add->setEnabled (!m_input.embedded);
    left->addWidget (add);
    row->addLayout (left, 1);

    middle->addWidget (new QLabel ("Events"));
    m_eventList = new QListWidget;
    middle->addWidget (m_eventList);

    auto* remove = new QPushButton ("Remove");

    connect (remove, &QPushButton::clicked, this, [this] {
	const EventRow* event = selectedEvent ();

	if (event == nullptr) {
	    return;
	}

	const int at = m_eventList->currentRow ();

	m_events.erase (m_events.begin () + (event - m_events.data ()));
	refreshEvents ();
	m_eventList->setCurrentRow (std::min (at, m_eventList->count () - 1));
    });
    remove->setEnabled (!m_input.embedded);
    middle->addWidget (remove);
    row->addLayout (middle, 1);

    m_eventName = new QLineEdit;
    m_eventFrame = intSpin (-1000000, 1000000);
    m_eventType = new QComboBox;
    m_eventType->addItems ({ "Script event", "Synchronization marker" });
    right->addRow ("Type", m_eventType);
    right->addRow ("Name", m_eventName);
    right->addRow ("Frame", m_eventFrame);
    row->addLayout (right, 2);

    const auto changed = [this] {
	EventRow* event = m_filling ? nullptr : selectedEvent ();

	if (event == nullptr) {
	    return;
	}

	event->name = m_eventName->text ().toStdString ();
	event->frame = m_eventFrame->value ();

	if (m_eventType->currentIndex () == 1) {
	    event->extra["type"] = 1;
	} else if (event->extra.contains ("type")) {
	    event->extra["type"] = 0;
	}

	m_eventList->currentItem ()->setText (QString::fromStdString (event->name));
	showEventMarks ();
    };

    connect (m_eventName, &QLineEdit::textEdited, this, changed);
    connect (m_eventFrame, &QSpinBox::valueChanged, this, changed);
    connect (m_eventType, &QComboBox::currentIndexChanged, this, changed);
    connect (m_targetList, &QListWidget::currentRowChanged, this, [this] {
	if (!m_filling) {
	    refreshEvents ();

	    if (const auto list = targets (); m_targetList->currentRow () >= 0) {
		previewTarget (list[static_cast<size_t> (m_targetList->currentRow ())].first);
	    }
	}
    });
    connect (m_eventList, &QListWidget::currentRowChanged, this, [this] {
	if (!m_filling) {
	    showSelectedEvent ();
	}
    });
    tabs->addTab (page, "Events");
}

void ModelEditorDialog::refreshEvents () {
    const auto list = targets ();
    const QListWidgetItem* shown = m_targetList->currentItem ();
    const uint32_t kept = shown != nullptr ? shown->data (Qt::UserRole).toUInt () : 0;

    m_filling = true;
    m_targetList->clear ();

    for (const auto& [id, name] : list) {
	auto* row = new QListWidgetItem (QString::fromStdString (name), m_targetList);

	row->setData (Qt::UserRole, id);

	if (id == kept) {
	    m_targetList->setCurrentItem (row);
	}
    }

    if (m_targetList->currentRow () < 0) {
	m_targetList->setCurrentRow (0);
    }

    m_eventList->clear ();

    const int target = m_targetList->currentRow ();

    if (target >= 0 && static_cast<size_t> (target) < list.size ()) {
	for (const EventRow& event : m_events) {
	    if (event.clip == list[static_cast<size_t> (target)].first) {
		m_eventList->addItem (QString::fromStdString (event.name));
	    }
	}
    }

    m_filling = false;

    if (m_eventList->count () > 0) {
	m_eventList->setCurrentRow (m_eventList->count () - 1);
    }

    showSelectedEvent ();
    showEventMarks ();
}

ModelEditorDialog::EventRow* ModelEditorDialog::selectedEvent () {
    const auto list = targets ();
    const int target = m_targetList->currentRow ();
    int left = m_eventList->currentRow ();

    if (left < 0 || target < 0 || static_cast<size_t> (target) >= list.size ()) {
	return nullptr;
    }

    for (EventRow& event : m_events) {
	if (event.clip == list[static_cast<size_t> (target)].first && left-- == 0) {
	    return &event;
	}
    }

    return nullptr;
}

void ModelEditorDialog::showSelectedEvent () {
    m_filling = true;

    for (QWidget* field : std::initializer_list<QWidget*> { m_eventName, m_eventFrame, m_eventType }) {
	field->setEnabled (m_eventList->currentRow () >= 0 && !m_input.embedded);
    }

    if (const EventRow* event = selectedEvent ()) {
	m_eventName->setText (QString::fromStdString (event->name));
	m_eventFrame->setValue (event->frame);
	m_eventType->setCurrentIndex (event->extra.value ("type", json ()) == json (1) ? 1 : 0);
    }

    m_filling = false;
}

void ModelEditorDialog::addEvent (size_t target, const std::string& name, int frame) {
    const auto list = targets ();

    if (target >= list.size ()) {
	return;
    }

    EventRow event;

    event.name = name;
    event.frame = frame;
    event.clip = list[target].first;
    m_events.push_back (std::move (event));
    refreshEvents ();
    m_targetList->setCurrentRow (static_cast<int> (target));
}

void ModelEditorDialog::buildConstraintTab (QTabWidget* tabs) {
    namespace Templates = WallpaperEngine::Editor::ObjectTemplates;

    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;

    left->addWidget (new QLabel ("Bones"));
    m_boneList = new QListWidget;

    for (const std::string& bone : m_input.bones) {
	m_boneList->addItem (QString::fromStdString (bone));
    }

    left->addWidget (m_boneList);
    row->addLayout (left, 1);

    m_layout = new QComboBox;
    m_layout->addItem ("Simple", "simple");
    m_layout->addItem ("Advanced", "advanced");
    form->addRow ("Mode", m_layout);

    m_preset = new QComboBox;
    m_preset->addItem ("Not simulated", "none");
    m_preset->addItem ("Bouncy rotation", "bouncyrotation");
    m_preset->addItem ("Bouncy position", "bouncyposition");
    m_preset->addItem ("Gravity rotation", "gravityrotation");
    m_preset->addItem ("Gravity position", "gravityposition");
    m_preset->addItem ("Drag rotation", "dragrotation");
    m_preset->addItem ("Drag position", "dragposition");
    // the original's Model Editor leaves the IK presets out ("noik"); ours writes the chains into the model
    m_preset->addItem ("Inverse kinematics arm/leg", "ik2limbs");
    m_preset->addItem ("Rope with 4 elements", "ikrope4");
    m_preset->addItem ("Inverse kinematics constrained", "ikconstrained");
    m_responsiveness = new QSlider (Qt::Horizontal);
    m_responsiveness->setRange (0, 100);
    form->addRow ("Simulation preset", m_preset);
    form->addRow ("Responsiveness", m_responsiveness);
    m_simple = { form->labelForField (m_preset), m_preset, form->labelForField (m_responsiveness), m_responsiveness };

    m_mode = new QComboBox;
    m_mode->addItems ({ "Not simulated", "Spring physics", "Rigid physics", "Kinematic chain", "IK constraints" });
    form->addRow ("Simulation mode", m_mode);
    m_advanced.push_back (form->labelForField (m_mode));
    m_advanced.push_back (m_mode);

    // measured 2026-12-08: Wallpaper Engine loads a model's IK sections but never solves them, its bones follow the
    // clip
    m_lweOnly = new QLabel (IK_ONLY_HERE);
    m_lweOnly->setWordWrap (true);
    m_lweOnly->setStyleSheet (QString ("color: %1;").arg (Colours::danger.name ()));
    m_lweOnly->hide ();
    form->addRow (m_lweOnly);

    for (int i = 0; i < m_preset->count (); i++) {
	if (m_preset->itemData (i).toString ().startsWith ("ik")) {
	    markLweOnly (m_preset, i);
	}
    }

    for (int i = 1; i < static_cast<int> (MODE_KEYS.size ()); i++) {
	if (std::string_view (MODE_KEYS[static_cast<size_t> (i)]).starts_with ("ik")) {
	    markLweOnly (m_mode, i);
	}
    }

    const auto update = [this] (const std::string& key, const json& value) {
	if (json* settings = selectedSettings ()) {
	    (*settings)[key] = value;
	}
    };

    for (const Field& field : physicsFields) {
	const std::string key = field.key;
	QWidget* widget = nullptr;

	if (field.kind == 0) {
	    auto* box = new QCheckBox;

	    connect (box, &QCheckBox::toggled, this, [this, update, key] (bool on) {
		update (key, on);

		if (!m_filling) {
		    showConstraint ();
		}
	    });
	    widget = box;
	} else if (field.kind == 1) {
	    auto* box = doubleSpin (-1000000.0, 1000000.0, 2);
	    connect (box, &QDoubleSpinBox::valueChanged, this, [update, key] (double value) { update (key, value); });
	    widget = box;
	} else if (field.kind == 2) {
	    // a 3D model's vectors are three number boxes (the original's vector input), kept as the text "x y z"
	    auto* cell = new QWidget;
	    auto* box = new QHBoxLayout (cell);
	    std::array<QDoubleSpinBox*, 3> spins {};

	    box->setContentsMargins (0, 0, 0, 0);

	    for (QDoubleSpinBox*& spin : spins) {
		spin = doubleSpin (-1000000.0, 1000000.0, 4);
		box->addWidget (spin);
	    }

	    for (QDoubleSpinBox* spin : spins) {
		connect (spin, &QDoubleSpinBox::valueChanged, this, [this, key, spins] {
		    if (json* settings = selectedSettings ()) {
			auto words = wordsOf (settings->value (key, json ()));

			for (size_t axis = 0; axis < 3; axis++) {
			    words[axis] = enteredNumber (spins[axis], words[axis]);
			}

			(*settings)[key] = textOf (words);
		    }
		});
	    }

	    m_vectors[key] = spins;
	    widget = cell;
	} else {
	    auto* box = intSpin (-180, 180);
	    connect (box, &QSpinBox::valueChanged, this, [update, key] (int degrees) {
		update (key, Templates::limitText (degrees));
	    });
	    widget = box;
	}

	m_physics[key] = widget;
	form->addRow (field.label, widget);
	m_advanced.push_back (form->labelForField (widget));
	m_advanced.push_back (widget);
    }

    buildTipBox (form);
    buildIkBox (form);
    connect (m_mode, &QComboBox::currentIndexChanged, this, [this, update] (int mode) {
	for (int i = 1; i < static_cast<int> (MODE_KEYS.size ()); i++) {
	    update (MODE_KEYS[static_cast<size_t> (i)], mode == i);
	}

	if (!m_filling) {
	    showConstraint ();
	}
    });
    connect (m_layout, &QComboBox::currentIndexChanged, this, [this, update] {
	update ("layout", m_layout->currentData ().toString ().toStdString ());

	if (!m_filling) {
	    showConstraint ();
	}
    });
    connect (m_preset, &QComboBox::currentIndexChanged, this, [this] {
	const int at = m_filling ? -1 : m_boneList->currentRow ();

	if (at >= 0) {
	    applyPreset (m_input.bones[static_cast<size_t> (at)]);
	    showConstraint ();
	}
    });
    connect (m_responsiveness, &QSlider::valueChanged, this, [this] {
	const int at = m_filling ? -1 : m_boneList->currentRow ();

	if (at >= 0) {
	    settingsOf (m_input.bones[static_cast<size_t> (at)])["presetresponsiveness"] = m_responsiveness->value ();
	    applyPreset (m_input.bones[static_cast<size_t> (at)]);
	    showConstraint ();
	}
    });

    auto* buttons = new QHBoxLayout;
    auto* reset = new QPushButton ("Reset");
    auto* copy = new QPushButton ("Copy");
    auto* paste = new QPushButton ("Paste");

    connect (reset, &QPushButton::clicked, this, [this] {
	const int at = m_boneList->currentRow ();

	if (at >= 0) {
	    resetConstraint (m_input.bones[static_cast<size_t> (at)]);
	    showConstraint ();
	}
    });
    connect (copy, &QPushButton::clicked, this, [this] {
	const int at = m_boneList->currentRow ();

	if (at >= 0) {
	    m_copied = settingsOf (m_input.bones[static_cast<size_t> (at)]);
	}
    });
    connect (paste, &QPushButton::clicked, this, [this] {
	const int at = m_boneList->currentRow ();

	if (at >= 0 && m_copied.is_object ()) {
	    json& settings = settingsOf (m_input.bones[static_cast<size_t> (at)]);
	    const json layout = settings["layout"];

	    settings = m_copied;
	    settings["layout"] = layout;
	    showConstraint ();
	}
    });
    buttons->addWidget (reset);
    buttons->addWidget (copy);
    buttons->addWidget (paste);
    form->addRow (buttons);

    auto* holder = new QWidget;
    auto* scroll = new QScrollArea;

    holder->setLayout (form);
    scroll->setWidgetResizable (true);
    scroll->setFrameShape (QFrame::NoFrame);
    scroll->setWidget (holder);
    row->addWidget (scroll, 2);
    connect (m_boneList, &QListWidget::currentRowChanged, this, [this] {
	if (!m_filling) {
	    showConstraint ();
	}
    });
    tabs->addTab (page, "Constraints");
    showConstraint ();
}

// Blend Layers: the model object's animation layers, which the original's window lists as a tab without content (the
// scene keeps them on the object, the engine plays them bottom to top): the clip, the speed, the weight it blends
// with, whether it shows and whether it adds its difference from the rest pose
int ModelEditorDialog::selectedLayer () const { return m_filling ? -1 : m_layerList->currentRow (); }

auto ModelEditorDialog::layerSetter (const char* key) {
    return [this, key] (auto value) {
	if (const int at = selectedLayer (); at >= 0) {
	    setLayerValue (static_cast<size_t> (at), key, value);
	}
    };
}

void ModelEditorDialog::buildLayerTab (QTabWidget* tabs) {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;
    auto* buttons = new QHBoxLayout;

    left->addWidget (new QLabel ("Layers"));
    m_layerList = new QListWidget;
    left->addWidget (m_layerList);

    auto* add = new QPushButton ("Add Layer");
    auto* remove = new QPushButton ("Remove");
    auto* up = new QPushButton ("Up");
    auto* down = new QPushButton ("Down");

    buttons->addWidget (add);
    buttons->addWidget (remove);
    buttons->addWidget (up);
    buttons->addWidget (down);
    left->addLayout (buttons);
    row->addLayout (left, 1);

    m_layerName = new QLineEdit;
    m_layerAnimation = new QComboBox;
    m_layerTarget = new QComboBox;
    m_layerRate = doubleSpin (-100.0, 100.0, 2);
    m_layerRate->setSingleStep (0.1);
    m_layerBlend = doubleSpin (0.0, 1.0, 2);
    m_layerBlend->setSingleStep (0.05);
    m_layerVisible = new QCheckBox;
    m_layerAdditive = new QCheckBox;
    m_layerAdditive->setToolTip ("Adds the clip's difference from the rest pose to the layers below");
    form->addRow ("Name", m_layerName);
    form->addRow ("Animation", m_layerAnimation);
    form->addRow ("Target", m_layerTarget);
    form->addRow ("Rate", m_layerRate);
    form->addRow ("Blend", m_layerBlend);
    form->addRow ("Visible", m_layerVisible);
    form->addRow ("Additive", m_layerAdditive);
    m_layerParameters = new QWidget;
    m_layerParameters->setObjectName ("layerParameters");
    new QFormLayout (m_layerParameters);
    m_layerParameters->layout ()->setContentsMargins (0, 0, 0, 0);
    form->addRow (m_layerParameters);

    auto* holder = new QWidget;

    holder->setLayout (form);
    row->addWidget (holder, 2);

    connect (add, &QPushButton::clicked, this, [this] {
	const auto choices = targets ();

	addLayer (choices.empty () ? 1 : choices.front ().first);
    });
    connect (remove, &QPushButton::clicked, this, [this] {
	const int at = m_layerList->currentRow ();

	if (at >= 0) {
	    m_layers.erase (static_cast<size_t> (at));
	    refreshLayers ();
	}
    });

    const auto move = [this] (int by) {
	const int at = m_layerList->currentRow ();
	const int to = at + by;

	if (at < 0 || to < 0 || to >= static_cast<int> (m_layers.size ())) {
	    return;
	}

	std::swap (m_layers[static_cast<size_t> (at)], m_layers[static_cast<size_t> (to)]);
	refreshLayers ();
	m_layerList->setCurrentRow (to);
    };

    connect (up, &QPushButton::clicked, this, [move] { move (-1); });
    connect (down, &QPushButton::clicked, this, [move] { move (1); });
    connect (m_layerList, &QListWidget::currentRowChanged, this, [this] {
	if (!m_filling) {
	    showLayer ();
	}
    });
    connect (m_layerName, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (const int at = selectedLayer (); at >= 0) {
	    setLayerValue (static_cast<size_t> (at), "name", text.toStdString ());
	    m_layerList->item (at)->setText (text);
	    m_transitionList->item (at)->setText (text);
	}
    });
    // a layer plays one of: an animation or clip (`animation`), a blend animation (`blendanimation`, its parameters at
    // their defaults) or a state machine from one of its targets (`statemachine` and `target`)
    connect (m_layerAnimation, &QComboBox::activated, this, [this] {
	const int at = selectedLayer ();
	const QString choice = m_layerAnimation->currentData ().toString ();

	// the same one again keeps its target and parameters
	if (at < 0 || choice == layerChoice (static_cast<size_t> (at))) {
	    return;
	}

	const auto id = choice.mid (2).toULongLong ();
	json& layer = m_layers[static_cast<size_t> (at)];

	layer.erase ("animation");
	layer.erase ("blendanimation");
	layer.erase ("statemachine");
	layer.erase ("target");
	layer.erase ("parameters");

	if (choice.startsWith ("b:")) {
	    layer["blendanimation"] = id;
	    layer["parameters"] = json::array ();
	} else if (choice.startsWith ("m:")) {
	    layer["statemachine"] = id;

	    for (const json& machine : m_graph->machines ()) {
		if (idText (machine.value ("id", json ())) == choice.mid (2)) {
		    layer["target"] = idText (machine.value ("defaulttarget", json ())).toULongLong ();
		}
	    }
	} else {
	    layer["animation"] = id;
	}

	showLayer ();
    });
    connect (m_layerTarget, &QComboBox::activated, this, [this] {
	if (const int at = selectedLayer (); at >= 0) {
	    m_layers[static_cast<size_t> (at)]["target"] = m_layerTarget->currentData ().toString ().toULongLong ();
	}
    });
    connect (m_layerRate, &QDoubleSpinBox::valueChanged, this, layerSetter ("rate"));
    connect (m_layerBlend, &QDoubleSpinBox::valueChanged, this, layerSetter ("blend"));
    connect (m_layerVisible, &QCheckBox::toggled, this, layerSetter ("visible"));
    connect (m_layerAdditive, &QCheckBox::toggled, this, layerSetter ("additive"));
    tabs->addTab (page, "Blend Layers");
}

// Transitions: how a layer fades in after it starts and out before its clip ends (the layer's blend in, blend out and
// blend time, which the engine ramps its weight with), the other tab the original lists without content
void ModelEditorDialog::buildTransitionTab (QTabWidget* tabs) {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;

    left->addWidget (new QLabel ("Layers"));
    m_transitionList = new QListWidget;
    left->addWidget (m_transitionList);
    row->addLayout (left, 1);

    m_blendIn = new QCheckBox;
    m_blendOut = new QCheckBox;
    m_blendTime = doubleSpin (0.0, 60.0, 2);
    m_blendTime->setSingleStep (0.1);
    m_blendTime->setSuffix (" s");
    form->addRow ("Blend in", m_blendIn);
    form->addRow ("Blend out", m_blendOut);
    form->addRow ("Blend time", m_blendTime);
    auto* hint = new QLabel (
	"A layer that blends in starts at no weight and reaches its Blend value after the blend time; one that blends "
	"out fades away over the blend time before its clip ends."
    );

    hint->setWordWrap (true);
    form->addRow (hint);

    auto* holder = new QWidget;

    holder->setLayout (form);
    row->addWidget (holder, 2);

    connect (m_transitionList, &QListWidget::currentRowChanged, this, [this] (int at) {
	if (!m_filling) {
	    m_filling = true;
	    m_layerList->setCurrentRow (at);
	    m_filling = false;
	    showLayer ();
	}
    });
    connect (m_blendIn, &QCheckBox::toggled, this, layerSetter ("blendin"));
    connect (m_blendOut, &QCheckBox::toggled, this, layerSetter ("blendout"));
    connect (m_blendTime, &QDoubleSpinBox::valueChanged, this, layerSetter ("blendtime"));
    tabs->addTab (page, "Transitions");
}

void ModelEditorDialog::addLayer (uint32_t animation) {
    std::string name = "Layer";

    for (const auto& [id, label] : targets ()) {
	if (id == animation) {
	    name = label;
	}
    }

    m_layers.push_back (WallpaperEngine::Editor::ObjectTemplates::animationLayer (m_nextLayerId++, animation, name));
    refreshLayers ();
    m_layerList->setCurrentRow (static_cast<int> (m_layers.size ()) - 1);
}

// a value bound to a user property keeps its binding: the number goes into the binding's "value"
void ModelEditorDialog::setLayerValue (size_t layer, const std::string& key, const json& value) {
    if (layer >= m_layers.size ()) {
	return;
    }

    json& entry = m_layers[layer];

    if (entry.contains (key) && entry[key].is_object () && entry[key].contains ("value")) {
	entry[key]["value"] = value;
    } else {
	entry[key] = value;
    }
}

json ModelEditorDialog::layerValue (size_t layer, const char* key, const json& fallback) const {
    if (layer >= m_layers.size () || !m_layers[layer].contains (key)) {
	return fallback;
    }

    const json& value = m_layers[layer][key];

    if (value.is_object ()) {
	return value.contains ("value") ? value["value"] : fallback;
    }

    return value;
}

double ModelEditorDialog::layerNumber (size_t layer, const char* key, double fallback) const {
    return numberOf (layerValue (layer, key, fallback), fallback);
}

QString ModelEditorDialog::layerChoice (size_t index) const {
    const json& layer = m_layers[index];

    if (layer.contains ("blendanimation")) {
	return "b:" + idText (layer["blendanimation"]);
    }

    return layer.contains ("statemachine")
	? "m:" + idText (layer["statemachine"])
	: QString ("a:%1").arg (static_cast<uint32_t> (layerNumber (index, "animation", 0.0)));
}

void ModelEditorDialog::refreshLayers () {
    if (m_layerList == nullptr) {
	return;
    }

    const int at = m_layerList->currentRow ();

    m_filling = true;
    m_layerList->clear ();
    m_transitionList->clear ();

    for (size_t i = 0; i < m_layers.size (); i++) {
	const json value = layerValue (i, "name", "Layer");
	const QString name = value.is_string () ? QString::fromStdString (value.get<std::string> ()) : "Layer";

	m_layerList->addItem (name);
	m_transitionList->addItem (name);
    }

    m_filling = false;

    const int keep = std::min (std::max (at, 0), static_cast<int> (m_layers.size ()) - 1);

    m_layerList->setCurrentRow (keep);
    showLayer ();
}

void ModelEditorDialog::showLayerParameters (size_t index) {
    const json layer = m_layers[index];
    const auto text = [] (const json& value) { return value.is_string () ? value.get<std::string> () : value.dump (); };
    std::set<std::string> blends, used;

    if (layer.contains ("blendanimation")) {
	blends.insert (text (layer["blendanimation"]));
    } else if (layer.contains ("statemachine")) {
	for (const json& machine : m_graph->machines ()) {
	    if (text (machine.value ("id", json ())) != text (layer["statemachine"])) {
		continue;
	    }

	    for (const json& state : listField (machine, "states")) {
		if ((WallpaperEngine::Editor::intField (state, "flags") & 2) != 0) {
		    blends.insert (text (state.value ("source", json ())));
		}
	    }
	}
    }

    for (const json& blend : m_graph->blends ()) {
	for (const json& id : blends.contains (text (blend.value ("id", json ())))
		 ? blend.value ("parameters", json::array ())
		 : json::array ()) {
	    used.insert (text (id));
	}
    }

    for (const json& parameter : m_graph->parameters ()) {
	const std::string id = text (parameter.value ("id", json ()));

	if (!used.contains (id)) {
	    continue;
	}

	auto* value = doubleSpin (
	    WallpaperEngine::Editor::numberField<double> (parameter, "minimum", 0.0),
	    WallpaperEngine::Editor::numberField<double> (parameter, "maximum", 1.0), 3
	);

	value->setObjectName ("parameter-" + QString::fromStdString (id));
	value->setSingleStep ((value->maximum () - value->minimum ()) / 20.0);
	value->setValue (WallpaperEngine::Editor::numberField<double> (parameter, "default", 0.0));

	for (const json& set : layer.value ("parameters", json::array ())) {
	    if (set.is_object () && text (set.value ("id", json ())) == id
		&& set.value ("value", json ()).is_number ()) {
		value->setValue (set["value"].get<double> ());
	    }
	}

	static_cast<QFormLayout*> (m_layerParameters->layout ())->addRow (nameText (parameter), value);
	connect (value, &QDoubleSpinBox::valueChanged, this, [this, index, id, text] (double now) {
	    json& values = m_layers[index]["parameters"];

	    if (!values.is_array ()) {
		values = json::array ();
	    }

	    const auto known = std::ranges::find_if (values, [&] (const json& entry) {
		return entry.is_object () && text (entry.value ("id", json ())) == id;
	    });

	    if (known != values.end ()) {
		(*known)["value"] = now;
	    } else {
		values.push_back ({ { "id", QString::fromStdString (id).toULongLong () }, { "value", now } });
	    }
	});
    }
}

void ModelEditorDialog::showLayer () {
    const int at = m_layerList->currentRow ();
    const bool any = at >= 0;

    m_filling = true;

    for (QWidget* widget : std::initializer_list<QWidget*> { m_layerName, m_layerAnimation, m_layerRate, m_layerBlend,
							     m_layerVisible, m_layerAdditive }) {
	widget->setEnabled (any);
    }

    m_layerAnimation->clear ();
    m_layerTarget->clear ();
    m_layerTarget->setEnabled (false);

    for (auto* rows = static_cast<QFormLayout*> (m_layerParameters->layout ()); rows->rowCount () > 0;) {
	rows->removeRow (0);
    }

    for (const auto& [id, label] : targets ()) {
	m_layerAnimation->addItem (QString::fromStdString (label), QString ("a:%1").arg (id));
    }

    if (m_graph != nullptr) {
	for (const json& blend : m_graph->blends ()) {
	    m_layerAnimation->addItem (
		QString ("Blend animation: %1").arg (nameText (blend)), "b:" + idText (blend.value ("id", json ()))
	    );
	}

	for (const json& machine : m_graph->machines ()) {
	    m_layerAnimation->addItem (
		QString ("State machine: %1").arg (nameText (machine)), "m:" + idText (machine.value ("id", json ()))
	    );
	}
    }

    if (any) {
	const auto index = static_cast<size_t> (at);
	const json& layer = m_layers[index];
	const auto id = static_cast<uint32_t> (layerNumber (index, "animation", 0.0));
	const QString choice = layerChoice (index);

	if (choice.startsWith ("m:")) {
	    for (const json& machine : m_graph != nullptr ? m_graph->machines () : json::array ()) {
		if ("m:" + idText (machine.value ("id", json ())) != choice) {
		    continue;
		}

		for (const json& target : listField (machine, "targets")) {
		    m_layerTarget->addItem (nameText (target), idText (target.value ("id", json ())));
		}
	    }

	    m_layerTarget->setEnabled (true);
	    m_layerTarget->setCurrentIndex (
		std::max (0, m_layerTarget->findData (idText (layer.value ("target", json ()))))
	    );
	}

	if (m_layerAnimation->findData (choice) < 0) {
	    m_layerAnimation->addItem (QString ("%1 (not in the model)").arg (choice.mid (2)), choice);
	}

	const json name = layerValue (index, "name", "");

	m_layerName->setText (name.is_string () ? QString::fromStdString (name.get<std::string> ()) : QString ());
	m_layerAnimation->setCurrentIndex (m_layerAnimation->findData (choice));
	showLayerParameters (index);
	m_layerRate->setValue (layerNumber (index, "rate", 1.0));
	m_layerBlend->setValue (layerNumber (index, "blend", 1.0));
	m_layerVisible->setChecked (layerValue (index, "visible", true) != false);
	m_layerAdditive->setChecked (layerValue (index, "additive", false) == true);

	m_transitionList->setCurrentRow (at);

	previewTarget (id);
    } else {
	m_layerName->clear ();
    }

    m_filling = false;
    showTransition ();
}

void ModelEditorDialog::showTransition () {
    const int at = m_transitionList->currentRow ();
    const bool any = at >= 0;

    m_filling = true;
    m_blendIn->setEnabled (any);
    m_blendOut->setEnabled (any);
    m_blendTime->setEnabled (any);

    if (any) {
	const auto index = static_cast<size_t> (at);

	m_blendIn->setChecked (layerValue (index, "blendin", false) == true);
	m_blendOut->setChecked (layerValue (index, "blendout", false) == true);
	m_blendTime->setValue (layerNumber (index, "blendtime", 0.5));
    }

    m_filling = false;
}

// a bone's settings the way the original keeps them: the window's defaults with what the file has laid over
json& ModelEditorDialog::settingsOf (const std::string& bone) {
    namespace Templates = WallpaperEngine::Editor::ObjectTemplates;

    auto found = m_constraints.find (bone);

    if (found == m_constraints.end () || !m_touched.count (bone)) {
	json settings = Templates::physicsDefaults (50);

	if (found != m_constraints.end ()) {
	    for (const auto& [key, value] : found->second.items ()) {
		settings[key] = value;
	    }
	}

	m_constraints[bone] = settings;
	m_touched.insert (bone);
	found = m_constraints.find (bone);
    }

    return found->second;
}

void ModelEditorDialog::applyPreset (const std::string& bone) {
    namespace Templates = WallpaperEngine::Editor::ObjectTemplates;

    json& settings = settingsOf (bone);
    const std::string preset = m_preset->currentData ().toString ().toStdString ();
    const int responsiveness = settings.value ("presetresponsiveness", 50);
    json made = preset == "none" ? Templates::physicsDefaults (responsiveness)
				 : Templates::physicsConstraints (preset, responsiveness);

    if (made.is_null ()) {
	made = Templates::physicsDefaults (responsiveness);
    }

    made["layout"] = settings.value ("layout", std::string ("simple"));
    made["preset"] = preset;

    // no preset has these two, they stay as they were set
    if (settings.contains ("tipposition")) {
	made["tipposition"] = settings["tipposition"];
    }

    if (settings.contains ("lweiktarget") && boolField (made, "ik")) {
	made["lweiktarget"] = settings["lweiktarget"];
    }

    settings = made;
}

void ModelEditorDialog::resetConstraint (const std::string& bone) {
    namespace Templates = WallpaperEngine::Editor::ObjectTemplates;

    json& settings = settingsOf (bone);
    const std::string layout = settings.value ("layout", std::string ("simple"));

    settings = Templates::physicsDefaults (50);
    settings["layout"] = layout;
}

void ModelEditorDialog::showConstraint () {
    namespace Templates = WallpaperEngine::Editor::ObjectTemplates;

    const int at = m_boneList->currentRow ();
    const std::string bone = at >= 0 ? m_input.bones[static_cast<size_t> (at)] : std::string ();
    const json config = at >= 0 ? settingsOf (bone) : json::object ();
    const bool advanced = config.value ("layout", std::string ("simple")) == "advanced";

    m_filling = true;
    m_layout->setEnabled (at >= 0);
    m_layout->setCurrentIndex (advanced ? 1 : 0);
    m_preset->setEnabled (at >= 0);
    m_preset->setCurrentIndex (
	std::max (0, m_preset->findData (QString::fromStdString (config.value ("preset", std::string ("none")))))
    );
    m_responsiveness->setEnabled (at >= 0);
    m_responsiveness->setValue (config.value ("presetresponsiveness", 50));
    int mode = 0;

    for (int i = 1; i < static_cast<int> (MODE_KEYS.size ()) && mode == 0; i++) {
	mode = boolField (config, MODE_KEYS[static_cast<size_t> (i)]) ? i : 0;
    }

    m_mode->setCurrentIndex (mode);

    for (QWidget* widget : m_simple) {
	if (widget != nullptr) {
	    widget->setVisible (!advanced);
	}
    }

    for (QWidget* widget : m_advanced) {
	if (widget != nullptr) {
	    widget->setVisible (advanced);
	}
    }

    showIk (config, at >= 0 ? chainRole (bone) : NoChain, advanced);

    for (const Field& field : physicsFields) {
	QWidget* widget = m_physics[field.key];
	const json value = config.contains (field.key) ? config[field.key] : json ();

	widget->setEnabled (at >= 0);

	if (field.kind == 0) {
	    static_cast<QCheckBox*> (widget)->setChecked (value.is_boolean () && value.get<bool> ());
	} else if (field.kind == 1) {
	    static_cast<QDoubleSpinBox*> (widget)->setValue (value.is_number () ? value.get<double> () : 0.0);
	} else if (field.kind == 2) {
	    const auto words = wordsOf (value);

	    for (size_t axis = 0; axis < 3; axis++) {
		m_vectors[field.key][axis]->setValue (words[axis]);
	    }
	} else {
	    const auto words = wordsOf (value);

	    static_cast<QSpinBox*> (widget)->setValue (static_cast<int> (std::lround (words[2] * 180.0 / pi)));
	}
    }

    showTip (config, advanced);
    m_filling = false;
}

// where the tip of a simulated bone is, in the bone's own space. Without it the compiler takes one from the skin and
// the children, or Tip size along Tip forward angle, which the original hides once the position is there
void ModelEditorDialog::buildTipBox (QFormLayout* form) {
    m_tipBox = new QWidget;
    m_tipFields = new QWidget;
    m_tipEdit = new QPushButton ("Edit tip position");
    m_tipInvalid = new QLabel ("Enter a tip position that is not zero, the automatic one is used until then.");
    m_tipInvalid->setWordWrap (true);
    m_tipInvalid->setStyleSheet (QString ("color: %1;").arg (Colours::danger.name ()));

    auto* column = new QVBoxLayout (m_tipBox);
    auto* row = new QHBoxLayout (m_tipFields);
    auto* reset = new QPushButton ("Reset to automatic");

    column->setContentsMargins (0, 0, 0, 0);
    row->setContentsMargins (0, 0, 0, 0);

    for (QDoubleSpinBox*& spin : m_tip) {
	spin = doubleSpin (-1000000.0, 1000000.0, 4);
	row->addWidget (spin);
    }

    column->addWidget (m_tipEdit);
    column->addWidget (m_tipFields);
    column->addWidget (reset);
    column->addWidget (m_tipInvalid);
    form->addRow ("Tip position (bone-local)", m_tipBox);

    for (QDoubleSpinBox* spin : m_tip) {
	connect (spin, &QDoubleSpinBox::valueChanged, this, [this] {
	    json* settings = m_filling ? nullptr : selectedSettings ();

	    if (settings != nullptr) {
		auto tip = wordsOf (settings->value ("tipposition", json ()));

		for (size_t axis = 0; axis < 3; axis++) {
		    tip[axis] = enteredNumber (m_tip[axis], tip[axis]);
		}

		(*settings)["tipposition"] = textOf (tip);
		showConstraint ();
	    }
	});
    }

    connect (m_tipEdit, &QPushButton::clicked, this, [this] { setTip (m_boneList->currentRow (), true); });
    connect (reset, &QPushButton::clicked, this, [this] { setTip (m_boneList->currentRow (), false); });
}

void ModelEditorDialog::setTip (int bone, bool given) {
    m_boneList->setCurrentRow (bone);

    json* settings = selectedSettings ();

    if (settings == nullptr) {
	return;
    }

    if (given) {
	(*settings)["tipposition"] = textOf (automaticTip (static_cast<size_t> (bone)));
    } else {
	settings->erase ("tipposition");
	(*settings)["s"] = 0;
	(*settings)["a"] = "1 0 0";
    }

    showConstraint ();
}

void ModelEditorDialog::showTip (const json& config, bool advanced) {
    const bool simulated = advanced && (boolField (config, "se") || boolField (config, "re"));
    const bool given = hasString (config, "tipposition");
    const auto words = wordsOf (given ? config["tipposition"] : json ());

    m_tipBox->setVisible (simulated);
    m_constraintForm->labelForField (m_tipBox)->setVisible (simulated);
    m_tipEdit->setVisible (!given);
    m_tipFields->setVisible (given);
    m_tipInvalid->setVisible (given && words == std::array<double, 3> {});

    for (size_t axis = 0; axis < 3; axis++) {
	showNumber (m_tip[axis], words[axis]);
    }

    showPhysics (config, simulated, given);
    showTipHandle ();
}

// the fields that mean something in this mode, as the original's template shows them
void ModelEditorDialog::showPhysics (const json& config, bool simulated, bool tipGiven) {
    const bool spring = boolField (config, "se");
    const auto needs = [&] (const std::string& key) {
	if (key == "rs" || key == "ts") {
	    return spring && boolField (config, key == "rs" ? "r" : "t");
	}

	if (key == "s" || key == "a") {
	    return !tipGiven;
	}

	if (key == "m" || key == "gd") {
	    return boolField (config, "ge");
	}

	if (key == "lamin" || key == "lamax") {
	    return boolField (config, "la");
	}

	if (key == "ltmax") {
	    return boolField (config, "lt");
	}

	if (key == "r" || key == "t" || key == "ge" || key == "la" || key == "lt") {
	    return true;
	}

	return boolField (config, key[0] == 'r' ? "r" : "t");
    };

    for (const Field& field : physicsFields) {
	const bool shown = simulated && needs (field.key);

	m_physics[field.key]->setVisible (shown);
	m_constraintForm->labelForField (m_physics[field.key])->setVisible (shown);
    }
}

// the middle of the bone's children, for a bone at the end of a chain as far ahead as it is from its parent
std::array<double, 3> ModelEditorDialog::automaticTip (size_t bone) const {
    const auto matrixOf = [this] (size_t at) { return glm::make_mat4 (m_input.bindPose[at].data ()); };
    glm::vec3 sum (0.0f);
    int children = 0;

    if (bone >= m_input.bindPose.size () || bone >= m_input.parents.size ()) {
	return { 1.0, 0.0, 0.0 };
    }

    const glm::mat4 inverse = glm::inverse (matrixOf (bone));

    for (size_t i = 0; i < m_input.parents.size () && i < m_input.bindPose.size (); i++) {
	if (m_input.parents[i] == static_cast<int> (bone)) {
	    sum += glm::vec3 (inverse * matrixOf (i)[3]);
	    children++;
	}
    }

    if (children > 0 && glm::length (sum) > 0.0f) {
	sum /= static_cast<float> (children);

	return { sum.x, sum.y, sum.z };
    }

    const int parent = m_input.parents[bone];
    const float reach
	= parent >= 0 ? glm::length (glm::vec3 (inverse * matrixOf (static_cast<size_t> (parent))[3])) : 0.0f;

    return { reach > 0.0f ? reach : 1.0, 0.0, 0.0 };
}

// the IK keys of the original's bone constraints window (puppets only there): Limb depth, Behavior, the orientation
// controller, rotation when overstretched, the rope's stretch and free end, an `ikce` joint's rotation limits; and
// ours, where the target of a 3D model's chain goes while a clip plays
void ModelEditorDialog::buildIkBox (QFormLayout* form) {
    m_constraintForm = form;
    m_ikBox = new IkConstraintBox ({});
    m_ikBox->onChange = [this] (const char* key, const json& value) {
	if (json* settings = selectedSettings ()) {
	    (*settings)[key] = value;
	}
    };
    m_ikBox->onRefresh = [this] {
	if (!m_filling) {
	    showConstraint ();
	}
    };
    form->addRow (m_ikBox);

    m_ikTarget = new QComboBox;
    m_ikTarget->addItem ("Follows the animation", "");
    m_ikTarget->addItem ("Stays at the bind pose", "rest");
    m_ikTarget->setToolTip (
	"Where the end of the chain is pulled while a clip plays: where the animation puts the bone, or the place it "
	"has in the model's bind pose (feet that stay on the ground)."
    );
    form->addRow ("IK target", m_ikTarget);

    connect (m_ikTarget, &QComboBox::currentIndexChanged, this, [this] {
	json* settings = selectedSettings ();

	if (settings == nullptr) {
	    return;
	}

	if (m_ikTarget->currentData ().toString () == "rest") {
	    (*settings)["lweiktarget"] = "rest";
	} else {
	    settings->erase ("lweiktarget");
	}
    });
}

const json& ModelEditorDialog::storedConstraint (const std::string& bone) const {
    static const json empty = json::object ();
    const auto found = m_constraints.find (bone);

    return found != m_constraints.end () && found->second.is_object () ? found->second : empty;
}

json* ModelEditorDialog::selectedSettings () {
    const int at = m_filling ? -1 : m_boneList->currentRow ();

    return at >= 0 ? &settingsOf (m_input.bones[static_cast<size_t> (at)]) : nullptr;
}

// the bone's part in the IK chains, as the puppet window's constraints button decides it: the end of a chain (a bone
// with `ik`), a joint between the end and the chain's root (only Inverse kinematics constrained), the root (nothing to
// set) or none; a chain reaches `ikd` bones up from its end
ModelEditorDialog::ChainRole ModelEditorDialog::chainRole (const std::string& bone) const {
    const auto index = std::find (m_input.bones.begin (), m_input.bones.end (), bone);

    if (index == m_input.bones.end ()) {
	return NoChain;
    }

    const int self = static_cast<int> (index - m_input.bones.begin ());
    const auto parentOf = [this] (int at) {
	return at >= 0 && static_cast<size_t> (at) < m_input.parents.size () ? m_input.parents[static_cast<size_t> (at)]
									     : -1;
    };

    if (boolField (storedConstraint (bone), "ik")) {
	return ChainEnd;
    }

    ChainRole role = NoChain;

    for (size_t end = 0; end < m_input.bones.size (); end++) {
	const json& config = storedConstraint (m_input.bones[end]);

	if (!boolField (config, "ik")) {
	    continue;
	}

	const int depth = WallpaperEngine::Editor::ObjectTemplates::ikDepth (config);
	int at = parentOf (static_cast<int> (end));

	for (int level = 1; at >= 0 && level <= depth; level++, at = parentOf (at)) {
	    if (at == self) {
		role = std::max (role, level == depth || parentOf (at) < 0 ? ChainRoot : ChainJoint);
	    }
	}
    }

    return role;
}

void ModelEditorDialog::showIk (const json& config, ChainRole role, bool advanced) {
    const bool chain = boolField (config, "ik");
    const bool limited = boolField (config, "ikce");
    const bool lweOnly = chain || limited || role != NoChain;

    m_lweOnly->setVisible (lweOnly);

    const QString style = lweOnly
	? QString ("QComboBox { border: 1px solid %1; color: %1; }").arg (Colours::danger.name ())
	: QString ();

    // setting a style sheet polishes the box again, even an unchanged one
    for (QComboBox* box : { m_preset, m_mode }) {
	if (box->styleSheet () != style) {
	    box->setStyleSheet (style);
	}
    }

    auto* presets = qobject_cast<QStandardItemModel*> (m_preset->model ());
    auto* modes = qobject_cast<QStandardItemModel*> (m_mode->model ());

    for (int i = 0; presets != nullptr && i < m_preset->count (); i++) {
	const bool constrained = m_preset->itemData (i).toString () == "ikconstrained";
	const bool allowed
	    = role == ChainJoint ? (i == 0 || constrained) : (!constrained || m_preset->currentIndex () == i);
	const bool ikHere = !m_input.embedded || !m_preset->itemData (i).toString ().startsWith ("ik");

	presets->item (i)->setEnabled (allowed && ikHere);
    }

    for (int i = 0; modes != nullptr && i < m_mode->count (); i++) {
	const char* key = MODE_KEYS[static_cast<size_t> (i)];
	const bool ikHere = !m_input.embedded || key == nullptr || !std::string_view (key).starts_with ("ik");

	modes->item (i)->setEnabled (
	    ikHere
	    && (role == ChainJoint ? (i == 0 || i == CONSTRAINED_MODE)
				   : (i != CONSTRAINED_MODE || m_mode->currentIndex () == i))
	);
    }

    m_preset->setEnabled (m_preset->isEnabled () && role != ChainRoot);
    m_mode->setEnabled (m_preset->isEnabled ());
    json values = config;

    values["ikd"] = WallpaperEngine::Editor::ObjectTemplates::ikDepth (config);
    m_ikBox->setVisible (advanced && (chain || limited));
    m_ikBox->setConstraint (values, chain, limited);

    const std::string preset = config.value ("preset", std::string ("none"));
    const bool responsive = preset != "none" && preset != "ik2limbs" && preset != "ikconstrained";

    m_constraintForm->setRowVisible (m_responsiveness, !advanced && responsive);
    m_ikTarget->setCurrentIndex (stringField (config, "lweiktarget") == "rest" ? 1 : 0);
    m_constraintForm->setRowVisible (m_ikTarget, chain);
}

void ModelEditorDialog::choosePreset (const std::string& bone, const std::string& preset, int responsiveness) {
    const auto found = std::find (m_input.bones.begin (), m_input.bones.end (), bone);

    if (found == m_input.bones.end ()) {
	return;
    }

    m_boneList->setCurrentRow (static_cast<int> (found - m_input.bones.begin ()));
    settingsOf (bone)["presetresponsiveness"] = responsiveness;
    m_preset->setCurrentIndex (std::max (0, m_preset->findData (QString::fromStdString (preset))));
    // the same index twice does not signal: apply it by hand then
    applyPreset (bone);
    showConstraint ();
}

void ModelEditorDialog::setConstraint (const std::string& bone, const json& config) {
    m_constraints[bone] = config;
    m_touched.erase (bone);
}

json ModelEditorDialog::editor () const {
    json out = m_other;

    if (!m_clips.empty ()) {
	json clips = json::array ();

	for (const Clip& clip : m_clips) {
	    json entry = clip.extra;

	    entry["id"] = clip.id;
	    entry["name"] = clip.name;
	    entry["animation"] = clip.animation;
	    entry["start"] = clip.start;
	    entry["end"] = clip.end;
	    entry["frameoffset"] = clip.frameOffset;
	    entry["matchloop"] = clip.matchLoop;
	    entry["rootmotion"] = clip.rootMotion;
	    entry["motionflags"] = clip.motionFlags;
	    clips.push_back (entry);
	}

	out["clips"] = clips;
    }

    if (!m_files.empty ()) {
	out["additionalfiles"] = m_files;
    }

    if (!m_attachments.empty ()) {
	json attachments = json::array ();

	for (const Attachment& attachment : m_attachments) {
	    json entry = attachment.extra;

	    entry["name"] = attachment.name;
	    entry["bone"] = attachment.bone;
	    const bool changed = attachment.given.empty () || attachment.origin != attachment.givenOrigin
		|| attachment.angles != attachment.givenAngles;

	    entry["transform"] = changed ? transformText (attachment.origin, attachment.angles) : attachment.given;
	    entry["lweorigin"] = textOf (attachment.origin);
	    entry["lweangles"] = textOf (attachment.angles);
	    attachments.push_back (entry);
	}

	out["attachments"] = attachments;
    }

    if (!m_events.empty ()) {
	json events = json::array ();

	for (const EventRow& event : m_events) {
	    if (event.embedded) {
		continue;
	    }

	    json entry = event.extra;

	    entry["name"] = event.name;
	    entry["frame"] = event.frame;

	    if (!entry.contains ("animation")) {
		entry["clip"] = event.clip;
	    }

	    events.push_back (entry);
	}

	if (!events.empty ()) {
	    out["events"] = events;
	}
    }

    json constraints = json::array ();

    for (const auto& [bone, config] : m_constraints) {
	if (!config.is_object () || config.empty ()) {
	    continue;
	}

	json plain
	    = WallpaperEngine::Editor::ObjectTemplates::physicsDefaults (config.value ("presetresponsiveness", 50));
	json compared = config;

	plain.erase ("layout");
	compared.erase ("layout");

	if (m_touched.count (bone) == 0 || compared != plain) {
	    constraints.push_back ({ { "bone", bone }, { "config", config } });
	}
    }

    if (!constraints.empty ()) {
	out["constraints"] = constraints;
    }

    if (m_graph != nullptr) {
	m_graph->store (out);
    }

    return out;
}

bool ModelEditorDialog::vertexColors () const { return m_vertexColors != nullptr && m_vertexColors->isChecked (); }

bool ModelEditorDialog::separatedTrs () const {
    return m_composition != nullptr && m_composition->currentIndex () == 1;
}
}

#include "ModelEditorDialog.moc"
