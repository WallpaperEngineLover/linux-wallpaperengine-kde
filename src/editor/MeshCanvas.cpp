#include "MeshCanvas.h"

#include <algorithm>
#include <cmath>

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include "EditorHelpers.h"
#include "EditorTheme.h"

namespace PuppetMesh = WallpaperEngine::Editor::PuppetMesh;

namespace Editor {
namespace {
    constexpr double REACH = 8.0;
    // a press and a release closer together than this are a click
    constexpr double CLICK = 4.0;
    const QColor SELECTED (80, 200, 255);
    const QColor CUT (255, 120, 60);

    double distance (QPointF a, QPointF b) { return std::hypot (a.x () - b.x (), a.y () - b.y ()); }

    double distanceToEdge (QPointF at, QPointF a, QPointF b) {
	const QPointF along = b - a;
	const double length = QPointF::dotProduct (along, along);
	const double part = length > 0.0 ? std::clamp (QPointF::dotProduct (at - a, along) / length, 0.0, 1.0) : 0.0;

	return distance (at, a + along * part);
    }

    template <typename T> void toggle (std::set<T>& selection, const T& one, bool add) {
	if (!add) {
	    selection = { one };
	} else if (!selection.erase (one)) {
	    selection.insert (one);
	}
    }
}

MeshCanvas::MeshCanvas (QImage picture) : m_picture (std::move (picture)) {
    setMinimumSize (480, 400);
    setMouseTracking (true);
    setFocusPolicy (Qt::StrongFocus);
}

void MeshCanvas::setMesh (const Mesh& mesh) {
    m_mesh = mesh;
    m_triangles = PuppetMesh::triangles (mesh);
    m_edges = PuppetMesh::edges (mesh);
    m_moved.clear ();
    m_corners.clear ();
    std::erase_if (points, [&mesh] (uint32_t point) { return point >= mesh.points.size (); });
    std::erase_if (edges, [this] (const Edge& edge) { return !std::ranges::binary_search (m_edges, edge); });
    std::erase_if (faces, [&mesh] (size_t face) { return face >= mesh.faces.size (); });
    update ();
}

void MeshCanvas::setMode (Mode mode) {
    m_mode = mode;
    m_corners.clear ();
    clearSelection ();
}

void MeshCanvas::clearSelection () {
    points.clear ();
    edges.clear ();
    faces.clear ();
    update ();

    if (selectionChanged) {
	selectionChanged ();
    }
}

void MeshCanvas::setMoved (std::vector<QPointF> moved) {
    m_moved = std::move (moved);
    update ();
}

QPointF MeshCanvas::pixelOf (std::array<float, 2> point) const {
    return { point[0] + m_picture.width () / 2.0, m_picture.height () / 2.0 - point[1] };
}

QPointF MeshCanvas::shown (uint32_t point) const {
    return m_moved.size () == m_mesh.points.size () ? m_moved[point] : pixelOf (m_mesh.points[point]);
}

double MeshCanvas::scale () const {
    return m_zoom
	* std::min (
	       (width () - 24.0) / std::max (1, m_picture.width ()),
	       (height () - 24.0) / std::max (1, m_picture.height ())
	);
}

QPointF MeshCanvas::origin () const {
    return QPointF (width () / 2.0, height () / 2.0) + m_pan
	- QPointF (m_picture.width (), m_picture.height ()) * scale () / 2.0;
}

int MeshCanvas::pointNear (QPointF at) const {
    int best = -1;
    double nearest = REACH;

    for (uint32_t i = 0; i < m_mesh.points.size (); i++) {
	if (const double away = distance (toWidget (shown (i)), at); away <= nearest) {
	    nearest = away;
	    best = static_cast<int> (i);
	}
    }

    return best;
}

void MeshCanvas::drawPicture (QPainter& painter) const {
    if (m_moved.size () != m_mesh.points.size ()) {
	painter.drawImage (QRectF (toWidget ({ 0, 0 }), QSizeF (m_picture.size ()) * scale ()), m_picture);

	return;
    }

    painter.save ();
    painter.setPen (Qt::NoPen);

    for (const auto& face : m_triangles) {
	std::array<QPointF, 3> from, to;

	for (size_t k = 0; k < 3; k++) {
	    from[k] = pixelOf (m_mesh.points[face[k]]);
	    to[k] = toWidget (shown (face[k]));
	}

	const QTransform source (
	    from[1].x () - from[0].x (), from[1].y () - from[0].y (), from[2].x () - from[0].x (),
	    from[2].y () - from[0].y (), from[0].x (), from[0].y ()
	);
	const QTransform target (
	    to[1].x () - to[0].x (), to[1].y () - to[0].y (), to[2].x () - to[0].x (), to[2].y () - to[0].y (),
	    to[0].x (), to[0].y ()
	);

	if (!source.isInvertible ()) {
	    continue;
	}

	QBrush brush (m_picture);

	brush.setTransform (source.inverted () * target);
	painter.setBrush (brush);
	painter.drawPolygon (to.data (), 3);
    }

    painter.restore ();
}

QPolygonF MeshCanvas::outlineOf (size_t face) const {
    QPolygonF outline;

    for (const uint32_t point : m_mesh.faces[face]) {
	outline << toWidget (shown (point));
    }

    return outline;
}

void MeshCanvas::drawSelection (QPainter& painter) const {
    painter.setPen (Qt::NoPen);
    painter.setBrush (QColor (SELECTED.red (), SELECTED.green (), SELECTED.blue (), 90));

    for (const size_t face : faces) {
	painter.drawPolygon (outlineOf (face));
    }

    painter.setPen (QPen (m_mode == Mode::Cut ? CUT : SELECTED, 3));

    for (const auto& [a, b] : edges) {
	painter.drawLine (toWidget (shown (a)), toWidget (shown (b)));
    }

    if (m_mode == Mode::Points || m_mode == Mode::Draw) {
	painter.setPen (QPen (Qt::black, 1));

	for (uint32_t i = 0; i < m_mesh.points.size (); i++) {
	    const bool chosen = points.contains (i);

	    painter.setBrush (chosen ? SELECTED : QColor (255, 255, 255, 200));
	    painter.drawEllipse (toWidget (shown (i)), chosen ? 4.5 : 3.0, chosen ? 4.5 : 3.0);
	}
    }
}

void MeshCanvas::drawJoints (QPainter& painter) const {
    painter.setPen (QPen (QColor (120, 255, 120), 3));

    for (size_t i = 0; i < joints.size () && i < jointParents.size (); i++) {
	if (jointParents[i] >= 0) {
	    painter.drawLine (toWidget (joints[static_cast<size_t> (jointParents[i])]), toWidget (joints[i]));
	}
    }

    painter.setPen (QPen (Qt::black, 1));

    for (size_t i = 0; i < joints.size (); i++) {
	painter.setBrush (static_cast<int> (i) == joint ? SELECTED : QColor (255, 190, 40));
	painter.drawEllipse (toWidget (joints[i]), 6.0, 6.0);
    }
}

void MeshCanvas::paintEvent (QPaintEvent* /*event*/) {
    QPainter painter (this);

    painter.fillRect (rect (), Colours::panel);
    painter.setRenderHint (QPainter::SmoothPixmapTransform);
    drawPicture (painter);
    painter.setRenderHint (QPainter::Antialiasing);
    painter.setPen (QPen (QColor (255, 255, 255, m_mode == Mode::Joints ? 40 : 110), 1));

    for (const auto& [a, b] : m_edges) {
	painter.drawLine (toWidget (shown (a)), toWidget (shown (b)));
    }

    drawSelection (painter);

    if (m_mode == Mode::Joints) {
	drawJoints (painter);
    }

    if (!m_corners.empty ()) {
	painter.setPen (QPen (SELECTED, 2, Qt::DashLine));

	for (size_t k = 0; k < m_corners.size (); k++) {
	    painter.drawLine (
		toWidget (m_corners[k].at), k + 1 < m_corners.size () ? toWidget (m_corners[k + 1].at) : m_now
	    );
	}
    }

    if (m_action == Action::Area) {
	painter.setPen (QPen (SELECTED, 1));
	painter.setBrush (QColor (SELECTED.red (), SELECTED.green (), SELECTED.blue (), 30));
	painter.drawRect (QRectF (m_from, m_now).normalized ());
    }
}

void MeshCanvas::select (QPointF at, bool add) {
    if (m_mode == Mode::Points) {
	if (const int near = pointNear (at); near >= 0) {
	    toggle (points, static_cast<uint32_t> (near), add);
	} else if (!add) {
	    points.clear ();
	}
    } else if (m_mode == Mode::Edges || m_mode == Mode::Cut) {
	const Edge* best = nullptr;
	double nearest = REACH;

	for (const Edge& edge : m_edges) {
	    const double away = distanceToEdge (at, toWidget (shown (edge.first)), toWidget (shown (edge.second)));

	    if (away <= nearest) {
		nearest = away;
		best = &edge;
	    }
	}

	if (best != nullptr) {
	    toggle (edges, *best, add);
	} else if (!add) {
	    edges.clear ();
	}
    } else if (m_mode == Mode::Faces) {
	bool found = false;

	for (size_t f = 0; f < m_mesh.faces.size () && !found; f++) {
	    if (outlineOf (f).containsPoint (at, Qt::OddEvenFill)) {
		toggle (faces, f, add);
		found = true;
	    }
	}

	if (!found && !add) {
	    faces.clear ();
	}
    }
}

void MeshCanvas::selectInside (const QRectF& area, bool add) {
    const auto inside = [this, &area] (uint32_t point) { return area.contains (toWidget (shown (point))); };

    if (!add) {
	points.clear ();
	edges.clear ();
	faces.clear ();
    }

    if (m_mode == Mode::Points) {
	for (uint32_t i = 0; i < m_mesh.points.size (); i++) {
	    if (inside (i)) {
		points.insert (i);
	    }
	}
    } else if (m_mode == Mode::Edges || m_mode == Mode::Cut) {
	for (const Edge& edge : m_edges) {
	    if (inside (edge.first) && inside (edge.second)) {
		edges.insert (edge);
	    }
	}
    } else if (m_mode == Mode::Faces) {
	for (size_t f = 0; f < m_mesh.faces.size (); f++) {
	    if (std::ranges::all_of (m_mesh.faces[f], inside)) {
		faces.insert (f);
	    }
	}
    }
}

void MeshCanvas::addCorner (QPointF at) {
    const int near = pointNear (at);
    const bool closes = m_corners.size () > 2
	&& (distance (toWidget (m_corners.front ().at), at) <= REACH
	    || (near >= 0 && m_corners.front ().point == near));

    if (closes) {
	finishFace ();
    } else if (near >= 0) {
	m_corners.push_back ({ near, shown (static_cast<uint32_t> (near)) });
    } else {
	m_corners.push_back ({ -1, toPicture (at) });
    }

    update ();
}

void MeshCanvas::finishFace () {
    const std::vector<Corner> corners = std::move (m_corners);

    m_corners.clear ();

    if (corners.size () > 2 && faceDrawn) {
	faceDrawn (corners);
    }

    update ();
}

void MeshCanvas::mousePressEvent (QMouseEvent* event) {
    m_from = m_now = event->position ();
    m_startPan = m_pan;
    m_dragging = false;

    if (event->button () != Qt::LeftButton) {
	return;
    }

    if (m_mode == Mode::Draw) {
	addCorner (event->position ());

	return;
    }

    if (m_mode == Mode::Joints) {
	for (size_t i = 0; i < joints.size (); i++) {
	    if (distance (toWidget (joints[i]), m_from) <= REACH + 2.0) {
		joint = static_cast<int> (i);
	    }
	}

	m_action = Action::Joint;

	if (selectionChanged) {
	    selectionChanged ();
	}

	if (dragStarted) {
	    dragStarted ();
	}

	update ();

	return;
    }

    const bool add = (event->modifiers () & Qt::ShiftModifier) != 0;
    const int near = m_mode == Mode::Points ? pointNear (event->position ()) : -1;

    if (near >= 0 && dragged) {
	if (!points.contains (static_cast<uint32_t> (near))) {
	    toggle (points, static_cast<uint32_t> (near), add);
	} else if (add) {
	    points.erase (static_cast<uint32_t> (near));
	}

	m_action = Action::Move;

	if (dragStarted) {
	    dragStarted ();
	}

	if (selectionChanged) {
	    selectionChanged ();
	}

	update ();
    } else {
	m_action = Action::Area;
    }
}

void MeshCanvas::mouseMoveEvent (QMouseEvent* event) {
    m_now = event->position ();

    // the hand is never quite still during a click, that does not move anything yet
    m_dragging = m_dragging || distance (m_from, m_now) >= CLICK;

    if (event->buttons () & Qt::RightButton) {
	m_pan = m_startPan + m_now - m_from;
    } else if ((m_action == Action::Move || m_action == Action::Joint) && !m_dragging) {
	return;
    } else if (m_action == Action::Move && !points.empty ()) {
	dragged ((m_now - m_from) / scale ());
    } else if (m_action == Action::Joint && joint >= 0 && jointDragged) {
	jointDragged (toPicture (m_from), toPicture (m_now));
    } else if (m_action == Action::None && m_corners.empty ()) {
	return;
    }

    update ();
}

void MeshCanvas::mouseReleaseEvent (QMouseEvent* event) {
    if (event->button () == Qt::LeftButton && m_action == Action::Area) {
	const bool add = (event->modifiers () & Qt::ShiftModifier) != 0;

	m_now = event->position ();

	if (distance (m_from, m_now) < CLICK) {
	    select (m_now, add);
	} else {
	    selectInside (QRectF (m_from, m_now).normalized (), add);
	}

	if (selectionChanged) {
	    selectionChanged ();
	}
    }

    m_action = Action::None;
    update ();
}

void MeshCanvas::mouseDoubleClickEvent (QMouseEvent* event) {
    if (m_mode == Mode::Draw) {
	finishFace ();
    } else {
	mousePressEvent (event);
    }
}

void MeshCanvas::keyPressEvent (QKeyEvent* event) {
    if (m_mode == Mode::Draw && (event->key () == Qt::Key_Return || event->key () == Qt::Key_Enter)) {
	finishFace ();
    } else if (m_mode == Mode::Draw && event->key () == Qt::Key_Escape && !m_corners.empty ()) {
	m_corners.clear ();
	update ();
    } else {
	QWidget::keyPressEvent (event);
    }
}

void MeshCanvas::wheelEvent (QWheelEvent* event) {
    const QPointF under = toPicture (event->position ());

    m_zoom = std::clamp (m_zoom * wheelZoom (*event, 1.15), 0.2, 40.0);
    m_pan += event->position () - toWidget (under);
    event->accept ();
    update ();
}
}
