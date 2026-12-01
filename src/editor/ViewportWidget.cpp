#include "ViewportWidget.h"

#include <QFocusEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QWheelEvent>

#include "EditorTheme.h"

#include <algorithm>
#include <cmath>

#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>

namespace Editor {
ViewportWidget::ViewportWidget (QWidget* parent) : QWidget (parent) {
    setMinimumSize (320, 180);
    setMouseTracking (true);
    setFocusPolicy (Qt::ClickFocus);
    m_keyTimer.setInterval (16);
    connect (&m_keyTimer, &QTimer::timeout, this, [this] {
	const double seconds = std::min (0.1, static_cast<double> (m_keyClock.restart ()) / 1000.0);

	panByHeldKeys (seconds);
    });
}

bool ViewportWidget::isMovementKey (int key) {
    return key == Qt::Key_W || key == Qt::Key_A || key == Qt::Key_S || key == Qt::Key_D || key == Qt::Key_Up
	|| key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_E || key == Qt::Key_Q;
}

// Ctrl and Shift change the speed of the keys, so Ctrl+S, Ctrl+A and Ctrl+D with the view focused are movement here,
// not Save, Select All and Duplicate (the original's key handler reads them the same way)
bool ViewportWidget::event (QEvent* event) {
    if (event->type () == QEvent::ShortcutOverride) {
	const auto* key = static_cast<QKeyEvent*> (event);

	if (isMovementKey (key->key ()) && (key->modifiers () & (Qt::ControlModifier | Qt::ShiftModifier)) != 0) {
	    event->accept ();

	    return true;
	}
    }

    return QWidget::event (event);
}

double ViewportWidget::keySpeed (Qt::KeyboardModifiers modifiers) {
    if (modifiers.testFlag (Qt::ShiftModifier)) {
	return 2.0;
    }

    return modifiers.testFlag (Qt::ControlModifier) ? 0.3 : 1.0;
}

QPointF ViewportWidget::keyDirection (const std::set<int>& keys) {
    const auto held = [&keys] (int first, int second) { return keys.count (first) != 0 || keys.count (second) != 0; };
    QPointF direction;

    if (held (Qt::Key_W, Qt::Key_Up)) {
	direction.ry () += 1.0;
    }

    if (held (Qt::Key_S, Qt::Key_Down)) {
	direction.ry () -= 1.0;
    }

    if (held (Qt::Key_D, Qt::Key_Right)) {
	direction.rx () += 1.0;
    }

    if (held (Qt::Key_A, Qt::Key_Left)) {
	direction.rx () -= 1.0;
    }

    return direction;
}

QVector3D ViewportWidget::flyDirection (const std::set<int>& keys) {
    const QPointF flat = keyDirection (keys);
    float up = 0.0f;

    if (keys.count (Qt::Key_Q) != 0) {
	up += 1.0f;
    }

    if (keys.count (Qt::Key_E) != 0) {
	up -= 1.0f;
    }

    return { static_cast<float> (flat.x ()), up, static_cast<float> (flat.y ()) };
}

void ViewportWidget::panByHeldKeys (double seconds) {
    const double speed = keySpeed (m_heldModifiers);

    if (m_fly) {
	const QVector3D direction = flyDirection (m_heldKeys);

	if (!direction.isNull ()) {
	    emit flyMoved (direction * static_cast<float> (3.0 * speed * seconds));
	}

	return;
    }

    const QPointF direction = keyDirection (m_heldKeys);

    if (direction.isNull ()) {
	return;
    }

    const QRectF area = sceneRect ();
    const double zoom = std::max (m_zoom, 1e-6);
    const double units = 900.0 * speed * (static_cast<double> (m_scene.height ()) / 1080.0) / (zoom * zoom) * seconds;
    const double pixelsPerUnit = area.width () / std::max (1, m_scene.width ());

    m_eye += direction * units;
    m_pan += QPointF (-direction.x (), direction.y ()) * units * pixelsPerUnit;
    update ();
}

void ViewportWidget::keyPressEvent (QKeyEvent* event) {
    const int key = event->key ();
    const bool movement = isMovementKey (key);

    m_heldModifiers = event->modifiers ();

    if (!movement) {
	QWidget::keyPressEvent (event);
	return;
    }

    if (!event->isAutoRepeat ()) {
	m_heldKeys.insert (key);
	panByHeldKeys ();
	m_keyClock.restart ();
	m_keyTimer.start ();
    }

    event->accept ();
}

void ViewportWidget::keyReleaseEvent (QKeyEvent* event) {
    m_heldModifiers = event->modifiers ();

    if (!event->isAutoRepeat ()) {
	m_heldKeys.erase (event->key ());

	if (m_heldKeys.empty ()) {
	    m_keyTimer.stop ();
	}
    }

    QWidget::keyReleaseEvent (event);
}

void ViewportWidget::focusOutEvent (QFocusEvent* event) {
    m_heldKeys.clear ();
    m_keyTimer.stop ();
    QWidget::focusOutEvent (event);
}

void ViewportWidget::setImage (const QImage& image) {
    m_image = image;
    update ();
}

void ViewportWidget::setGlBacked (bool on) {
    if (m_glBacked == on) {
	return;
    }

    m_glBacked = on;
    update ();
}

void ViewportWidget::setSceneSize (QSize size) {
    m_scene = size.isValid () ? size : QSize (1920, 1080);
    update ();
}

void ViewportWidget::setSelection (const std::optional<QRectF>& bounds) {
    m_selection = bounds;
    update ();
}

void ViewportWidget::setGizmo (Gizmo gizmo) {
    m_gizmo = gizmo;
    update ();
}

void ViewportWidget::setShowGrid (bool on) {
    m_grid = on;
    update ();
}

void ViewportWidget::setShowAxis (bool on) {
    m_axis = on;
    update ();
}

void ViewportWidget::setShowSelectionBox (bool on) {
    m_selectionBox = on;
    update ();
}

void ViewportWidget::setShowStats (bool on) {
    m_stats = on;
    update ();
}

void ViewportWidget::setHitboxes (const std::vector<QRectF>& boxes) {
    m_hitboxes = boxes;
    update ();
}

void ViewportWidget::setControlPoints (const std::vector<std::pair<QPointF, int>>& points) {
    m_controlPoints = points;
    update ();
}

void ViewportWidget::setCollisionShapes (const std::vector<CollisionShape>& shapes) {
    m_collisionShapes = shapes;
    update ();
}

void ViewportWidget::setPreviewFrames (bool desktop, bool phone) {
    m_desktopFrame = desktop;
    m_phoneFrame = phone;
    update ();
}

void ViewportWidget::setDesktopAspect (double ratio) {
    if (ratio > 0.0) {
	m_desktopAspect = ratio;
	update ();
    }
}

void ViewportWidget::setSelectionAngle (double radians) {
    m_angle = radians;
    update ();
}

namespace {
    constexpr double HANDLE_DISTANCE = 30.0;

    QPointF turned (QPointF point, QPointF centre, double radians) {
	const double c = std::cos (radians);
	const double s = std::sin (radians);
	const QPointF d = point - centre;

	return { centre.x () + d.x () * c - d.y () * s, centre.y () + d.x () * s + d.y () * c };
    }
}

std::optional<QPointF> ViewportWidget::translateHandle (int axis) const {
    if (!m_selection || m_gizmo != Gizmo::Translate) {
	return std::nullopt;
    }

    const QPointF centre = toWidget (m_selection->center () + m_dragOffset);
    const double reach = 70.0;

    // the arrows turn with the object, like the original's local space
    return axis == 0 ? centre + QPointF (std::cos (m_angle), -std::sin (m_angle)) * reach
		     : centre + QPointF (-std::sin (m_angle), -std::cos (m_angle)) * reach;
}

std::optional<QPointF> ViewportWidget::rotationHandle () const {
    if (!m_selection || (m_gizmo != Gizmo::Multi && m_gizmo != Gizmo::Rotate)) {
	return std::nullopt;
    }

    const QPointF centre = m_selection->center () + m_dragOffset;
    const QPointF top
	= toWidget (turned ({ centre.x (), centre.y () + m_selection->height () / 2.0 }, centre, m_angle));
    const QPointF away (-std::sin (m_angle), -std::cos (m_angle));

    return top + away * HANDLE_DISTANCE;
}

void ViewportWidget::setDragOffset (QPointF offset) {
    m_dragOffset = offset;
    update ();
}

QRectF ViewportWidget::sceneRect () const {
    const double scale = std::min (
	static_cast<double> (width ()) / m_scene.width (), static_cast<double> (height ()) / m_scene.height ()
    );
    const double w = m_scene.width () * scale * m_zoom;
    const double h = m_scene.height () * scale * m_zoom;

    return { (width () - w) / 2.0 + m_pan.x (), (height () - h) / 2.0 + m_pan.y (), w, h };
}

void ViewportWidget::setPaintView (const std::optional<PaintView>& view) {
    m_paint = view;
    m_paintDown = false;
    m_paintOverlayKey = 0;

    if (!view) {
	m_paintHover.reset ();
	m_paintOverlay = QImage ();
    }

    setCursor (view ? Qt::CrossCursor : Qt::ArrowCursor);
    setMouseTracking (true);
    update ();
}

double ViewportWidget::maskScale () const {
    if (!m_paint || m_paint->mask.isNull () || m_scene.width () <= 0) {
	return 1.0;
    }

    return sceneRect ().width () / m_scene.width () * m_paint->box.width () / m_paint->mask.width ();
}

std::optional<QPointF> ViewportWidget::maskFraction (QPointF widgetPoint) const {
    if (!m_paint || m_paint->box.width () <= 0.0 || m_paint->box.height () <= 0.0) {
	return std::nullopt;
    }

    const QPointF offset = toScene (widgetPoint) - m_paint->box.center ();
    const double c = std::cos (m_paint->angle);
    const double s = std::sin (m_paint->angle);
    const double x = offset.x () * c + offset.y () * s;
    const double y = -offset.x () * s + offset.y () * c;

    return QPointF (
	(x + m_paint->box.width () / 2.0) / m_paint->box.width (),
	1.0 - (y + m_paint->box.height () / 2.0) / m_paint->box.height ()
    );
}

void ViewportWidget::resetView () {
    m_zoom = 1.0;
    m_pan = {};
    m_eye = {};
    update ();
    emit viewReset ();
    emit shownSizeChanged ();
}

void ViewportWidget::resizeEvent (QResizeEvent* event) {
    QWidget::resizeEvent (event);
    emit shownSizeChanged ();
}

void ViewportWidget::wheelEvent (QWheelEvent* event) {
    const double steps = event->angleDelta ().y () / 120.0;

    if (steps == 0.0) {
	return;
    }

    const double factor = std::clamp (m_zoom * (1.0 + 0.1 * steps), 0.0625, 1000.0) / m_zoom;
    const QRectF area = sceneRect ();
    const QPointF offset = event->position () - area.center ();

    m_zoom *= factor;
    m_pan += offset * (1.0 - factor);
    event->accept ();
    update ();
    emit shownSizeChanged ();
}

QPointF ViewportWidget::toScene (QPointF widgetPoint) const {
    const QRectF area = sceneRect ();

    return { (widgetPoint.x () - area.left ()) / area.width () * m_scene.width (),
	     (1.0 - (widgetPoint.y () - area.top ()) / area.height ()) * m_scene.height () };
}

QPointF ViewportWidget::toWidget (QPointF scenePoint) const {
    const QRectF area = sceneRect ();

    return { area.left () + scenePoint.x () / m_scene.width () * area.width (),
	     area.top () + (1.0 - scenePoint.y () / m_scene.height ()) * area.height () };
}

void ViewportWidget::drawGrid (QPainter& painter, const QRectF& area) {
    QPen gridPen (QColor (0, 0, 0, 40), 1);

    painter.setPen (gridPen);

    for (int x = 0; x <= m_scene.width (); x += 100) {
	const QPointF top = toWidget ({ static_cast<double> (x), 0.0 });

	painter.drawLine (QPointF (top.x (), area.top ()), QPointF (top.x (), area.bottom ()));
    }

    for (int y = 0; y <= m_scene.height (); y += 100) {
	const QPointF left = toWidget ({ 0.0, static_cast<double> (y) });

	painter.drawLine (QPointF (area.left (), left.y ()), QPointF (area.right (), left.y ()));
    }
}

void ViewportWidget::drawAxis (QPainter& painter) {
    const double length = std::max (100.0, std::min (m_scene.width (), m_scene.height ()) / 6.0);
    const QPointF origin = toWidget ({ 0.0, 0.0 });
    const QPointF xTip = toWidget ({ length, 0.0 });
    const QPointF yTip = toWidget ({ 0.0, length });
    const auto arrow = [&painter, &origin] (const QPointF& tip, const QColor& colour) {
	const QPointF along = tip - origin;
	const double size = std::hypot (along.x (), along.y ());

	if (size < 1.0) {
	    return;
	}

	const QPointF unit = along / size;
	const QPointF side (-unit.y (), unit.x ());
	const double head = std::min (12.0, size / 4.0);

	painter.setPen (QPen (colour, 2));
	painter.drawLine (origin, tip);
	painter.setBrush (colour);
	painter.drawPolygon (
	    QPolygonF { tip, tip - unit * head + side * head / 2.0, tip - unit * head - side * head / 2.0 }
	);
    };

    arrow (xTip, QColor (230, 60, 60));
    arrow (yTip, QColor (70, 200, 70));
}

void ViewportWidget::drawGuides (QPainter& painter) {
    if (!m_hitboxes.empty ()) {
	painter.setPen (QPen (QColor (255, 170, 0), 1));
	painter.setBrush (Qt::NoBrush);

	for (const QRectF& box : m_hitboxes) {
	    painter.drawRect (
		QRectF (toWidget ({ box.left (), box.bottom () }), toWidget ({ box.right (), box.top () }))
	    );
	}
    }

    if (!m_controlPoints.empty ()) {
	painter.setPen (QPen (QColor (0, 220, 120), 1));

	for (const auto& [point, number] : m_controlPoints) {
	    const QPointF at = toWidget (point);

	    painter.drawLine (at - QPointF (6, 0), at + QPointF (6, 0));
	    painter.drawLine (at - QPointF (0, 6), at + QPointF (0, 6));
	    painter.drawText (at + QPointF (8, -4), QString::number (number));
	}
    }

    if (!m_collisionShapes.empty ()) {
	painter.setPen (QPen (QColor (255, 90, 90), 1, Qt::DashLine));
	painter.setBrush (Qt::NoBrush);

	const double scale = sceneRect ().width () / std::max (1, m_scene.width ());

	for (const CollisionShape& shape : m_collisionShapes) {
	    if (shape.cone) {
		painter.setPen (QPen (QColor (255, 220, 70, 200), 1));
	    } else if (shape.mesh) {
		painter.setPen (QPen (QColor (80, 200, 255, 150), 1));
	    } else if (shape.bone) {
		painter.setPen (QPen (QColor (120, 255, 120), 2));
	    } else {
		painter.setPen (QPen (shape.capsule ? QColor (255, 170, 40) : QColor (255, 90, 90), 1, Qt::DashLine));
	    }

	    if (shape.circle) {
		painter.drawEllipse (toWidget (shape.a), shape.radius * scale, shape.radius * scale);
	    } else {
		painter.drawLine (toWidget (shape.a), toWidget (shape.b));
	    }
	}
    }
}

void ViewportWidget::drawScreenFrames (QPainter& painter) {
    for (const auto& [on, ratio] :
	 { std::pair { m_desktopFrame, m_desktopAspect }, std::pair { m_phoneFrame, 9.0 / 19.5 } }) {
	if (!on) {
	    continue;
	}

	double w = m_scene.height () * ratio;
	double h = m_scene.height ();

	if (w > m_scene.width ()) {
	    w = m_scene.width ();
	    h = w / ratio;
	}

	const QRectF frame (
	    toWidget ({ (m_scene.width () - w) / 2.0, (m_scene.height () + h) / 2.0 }),
	    toWidget ({ (m_scene.width () + w) / 2.0, (m_scene.height () - h) / 2.0 })
	);

	painter.setPen (QPen (QColor (65, 131, 245), 1, Qt::DashLine));
	painter.setBrush (Qt::NoBrush);
	painter.drawRect (frame);
    }
}

QColor ViewportWidget::handleColour (HandleState state) {
    switch (state) {
	case HandleState::Hovered:
	    return QColor (255, 255, 0);
	case HandleState::Active:
	    return QColor::fromRgbF (0.77, 0.5, 0.06);
	default:
	    return QColor::fromRgbF (0.37, 0.37, 0.37);
    }
}

int ViewportWidget::handleAt (QPointF widgetPoint) const {
    if (!m_selection) {
	return -1;
    }

    const auto near
	= [&widgetPoint] (QPointF at, double radius) { return QLineF (widgetPoint, at).length () <= radius; };

    if (const auto rotation = rotationHandle (); rotation && near (*rotation, 8.0)) {
	return 4;
    }

    for (int axis = 0; axis < 2; axis++) {
	if (const auto tip = translateHandle (axis); tip && near (*tip, 9.0)) {
	    return 5 + axis;
	}
    }

    if (m_gizmo == Gizmo::Multi || m_gizmo == Gizmo::Scale) {
	const QRectF box = m_selection->translated (m_dragOffset);
	const QPointF centre = box.center ();
	int index = 0;

	for (const QPointF corner : { box.bottomLeft (), box.bottomRight (), box.topRight (), box.topLeft () }) {
	    if (near (toWidget (turned (corner, centre, m_angle)), 7.0)) {
		return index;
	    }

	    index++;
	}
    }

    return -1;
}

void ViewportWidget::leaveEvent (QEvent* event) {
    if (m_paintHover) {
	m_paintHover.reset ();
	update ();
    }

    if (m_hoverHandle != -1) {
	m_hoverHandle = -1;
	update ();
    }

    QWidget::leaveEvent (event);
}

void ViewportWidget::drawSelection (QPainter& painter) {
    const QRectF box = m_selection->translated (m_dragOffset);
    const QPointF centre = box.center ();
    QPolygonF outline;

    for (const QPointF corner : { box.bottomLeft (), box.bottomRight (), box.topRight (), box.topLeft () }) {
	outline << toWidget (turned (corner, centre, m_angle));
    }

    if (m_selectionBox) {
	painter.setPen (QPen (QColor (65, 131, 245), 1));
	painter.setBrush (Qt::NoBrush);
	painter.drawPolygon (outline);
    }

    painter.setPen (QPen (QColor (65, 131, 245), 1));

    const auto stateOf = [this] (int handle) {
	if (handle != m_hoverHandle) {
	    return HandleState::Resting;
	}

	return m_dragging ? HandleState::Active : HandleState::Hovered;
    };

    if (m_gizmo == Gizmo::Multi || m_gizmo == Gizmo::Scale) {
	int index = 0;

	for (const QPointF& corner : outline) {
	    painter.setBrush (handleColour (stateOf (index++)));
	    painter.drawRect (QRectF (corner - QPointF (4, 4), QSizeF (8, 8)));
	}
    }

    if (const auto handle = rotationHandle ()) {
	const QPointF edge = (outline[0] + outline[1]) / 2.0;

	painter.drawLine (edge, *handle);
	painter.setBrush (handleColour (stateOf (4)));
	painter.drawEllipse (*handle, 6.0, 6.0);
    }

    if (m_gizmo == Gizmo::Translate) {
	const QPointF origin = toWidget (centre);

	for (int axis = 0; axis < 2; axis++) {
	    const QColor colour = handleColour (stateOf (5 + axis));

	    if (const auto tip = translateHandle (axis)) {
		const QPointF along = (*tip - origin) / 70.0;
		const QPointF across (-along.y (), along.x ());

		painter.setPen (QPen (colour, 2));
		painter.drawLine (origin, *tip - along * 10.0);
		painter.setBrush (colour);
		painter.drawPolygon (
		    QPolygonF { *tip, *tip - along * 14.0 + across * 5.0, *tip - along * 14.0 - across * 5.0 }
		);
	    }
	}
    }
}

void ViewportWidget::drawStats (QPainter& painter, const QRectF& area) {
    if (!m_stats) {
	return;
    }

    std::vector<std::pair<QString, QString>> rows;

    for (const auto& row : m_statsRows) {
	if (!m_statsAutoOnly || m_statsDanger.contains (row.first)) {
	    rows.push_back (row);
	}
    }

    if (rows.empty ()) {
	return;
    }

    QFont font = painter.font ();

    font.setPointSizeF (font.pointSizeF () * 0.9);
    painter.setFont (font);

    const QFontMetrics metrics (font);
    int labelWidth = 0;
    int valueWidth = 0;

    for (const auto& [label, value] : rows) {
	labelWidth = std::max (labelWidth, metrics.horizontalAdvance (label));
	valueWidth = std::max (valueWidth, metrics.horizontalAdvance (value));
    }

    const int rowHeight = metrics.height () + 2;
    const QRectF box (
	area.right () - (labelWidth + valueWidth + 14), area.top (), labelWidth + valueWidth + 14,
	static_cast<double> (rows.size ()) * rowHeight
    );

    painter.fillRect (box, QColor (255, 255, 255, 77));

    for (size_t i = 0; i < rows.size (); i++) {
	const QRectF line (box.left (), box.top () + static_cast<double> (i) * rowHeight, box.width (), rowHeight);

	if (m_statsDanger.contains (rows[i].first)) {
	    painter.fillRect (line, QColor (0xd9, 0x53, 0x4f));
	}

	painter.setPen (Qt::black);
	painter.drawText (line.adjusted (4, 0, -4, 0), Qt::AlignLeft | Qt::AlignVCenter, rows[i].first);
	painter.drawText (line.adjusted (4, 0, -4, 0), Qt::AlignRight | Qt::AlignVCenter, rows[i].second);
    }
}

void ViewportWidget::paintEvent (QPaintEvent*) {
    QPainter painter (this);
    const QRectF area = sceneRect ();

    if (!m_glBacked) {
	painter.fillRect (rect (), QColor (0x14, 0x16, 0x1a));

	if (m_image.isNull ()) {
	    painter.setPen (palette ().text ().color ());
	    painter.drawText (rect (), Qt::AlignCenter, m_emptyText);

	    return;
	}

	painter.setRenderHint (QPainter::SmoothPixmapTransform);
	painter.drawImage (area, m_image);
    }

    if (m_grid) {
	this->drawGrid (painter, area);
    }

    if (m_axis) {
	this->drawAxis (painter);
    }

    this->drawGuides (painter);
    this->drawScreenFrames (painter);

    if (m_paint && !m_paint->mask.isNull ()) {
	const double scale = area.width () / m_scene.width ();
	const QPointF middle = toWidget (m_paint->box.center ());
	const QRectF target (
	    -m_paint->box.width () * scale / 2.0, -m_paint->box.height () * scale / 2.0, m_paint->box.width () * scale,
	    m_paint->box.height () * scale
	);

	painter.save ();
	painter.translate (middle);
	painter.rotate (-m_paint->angle * 180.0 / M_PI);

	if (m_paint->showMask) {
	    painter.setOpacity (m_paint->opacity / 100.0);

	    if (m_paint->coloured) {
		painter.drawImage (target, m_paint->mask);
	    } else {
		if (m_paintOverlay.isNull () || m_paintOverlayKey != m_paint->mask.cacheKey ()) {
		    const QImage grey = m_paint->mask.convertToFormat (QImage::Format_Grayscale8);

		    m_paintOverlay = QImage (grey.size (), QImage::Format_ARGB32_Premultiplied);

		    for (int y = 0; y < grey.height (); y++) {
			const uchar* from = grey.constScanLine (y);
			auto* to = reinterpret_cast<QRgb*> (m_paintOverlay.scanLine (y));

			for (int x = 0; x < grey.width (); x++) {
			    to[x] = qPremultiply (qRgba (255, 70, 70, from[x]));
			}
		    }

		    m_paintOverlayKey = m_paint->mask.cacheKey ();
		}

		painter.drawImage (target, m_paintOverlay);
	    }
	}

	painter.restore ();

	if (m_paintHover) {
	    const double radius = (m_paintBrushOf ? m_paintBrushOf () : m_paintBrush) * maskScale () / 2.0;

	    painter.setBrush (Qt::NoBrush);
	    painter.setPen (QPen (QColor (255, 255, 255, 220), 1));
	    painter.drawEllipse (*m_paintHover, radius, radius);
	}
    }

    if (m_selection && !m_paint) {
	this->drawSelection (painter);
    }

    if (m_stats) {
	this->drawStats (painter, area);
    }
}

void ViewportWidget::setStatsRows (std::vector<std::pair<QString, QString>> rows, QStringList danger) {
    m_statsRows = std::move (rows);
    m_statsDanger = std::move (danger);
    update ();
}

void ViewportWidget::setStatsAutoOnly (bool on) {
    m_statsAutoOnly = on;
    update ();
}

namespace {
    QPointF fractionIn (const QRectF& area, QPointF point) {
	return area.width () > 0 && area.height () > 0
	    ? QPointF ((point.x () - area.left ()) / area.width (), (point.y () - area.top ()) / area.height ())
	    : QPointF (0.5, 0.5);
    }
}

void ViewportWidget::setPointOfView (bool on) {
    m_pointOfView = on;
    m_viewFrom.reset ();
    setCursor (on ? Qt::SizeAllCursor : Qt::ArrowCursor);
}

void ViewportWidget::mousePressEvent (QMouseEvent* event) {
    if (event->button () == Qt::MiddleButton) {
	m_panFrom = event->position ();

	return;
    }

    if (event->button () == Qt::LeftButton && m_paint) {
	if (const auto fraction = maskFraction (event->position ())) {
	    m_paintDown = true;
	    emit paintPressed (*fraction, event->modifiers (), event->position ());
	}

	return;
    }

    if (event->button () == Qt::LeftButton && m_pointOfView) {
	m_viewFrom = event->position ();

	return;
    }

    if (event->button () == Qt::LeftButton) {
	emit pointer (fractionIn (sceneRect (), event->position ()), true);
    }

    if (event->button () == Qt::LeftButton && sceneRect ().contains (event->position ())) {
	m_dragging = true;
	emit pressed (toScene (event->position ()));
    }
}

void ViewportWidget::mouseMoveEvent (QMouseEvent* event) {
    if (m_panFrom) {
	m_pan += event->position () - *m_panFrom;
	m_panFrom = event->position ();
	update ();

	return;
    }

    if (m_paint) {
	m_paintHover = event->position ();

	if (m_paintDown) {
	    if (const auto fraction = maskFraction (event->position ())) {
		emit paintMoved (*fraction, event->modifiers (), event->position ());
	    }
	}

	update ();

	return;
    }

    if (m_viewFrom) {
	emit pointOfViewDragged (event->position () - *m_viewFrom, false);

	return;
    }

    emit pointer (fractionIn (sceneRect (), event->position ()), (event->buttons () & Qt::LeftButton) != 0);

    if (!m_dragging) {
	const int hovered = handleAt (event->position ());

	if (hovered != m_hoverHandle) {
	    m_hoverHandle = hovered;
	    update ();
	}
    }

    if (m_dragging) {
	emit moved (toScene (event->position ()));
    }
}

void ViewportWidget::mouseReleaseEvent (QMouseEvent* event) {
    if (event->button () == Qt::MiddleButton) {
	m_panFrom.reset ();

	return;
    }

    if (event->button () == Qt::LeftButton && m_paint) {
	if (m_paintDown) {
	    m_paintDown = false;
	    emit paintReleased ();
	}

	return;
    }

    if (event->button () == Qt::LeftButton && m_viewFrom) {
	const QPointF moved = event->position () - *m_viewFrom;

	m_viewFrom.reset ();
	emit pointOfViewDragged (moved, true);

	return;
    }

    if (event->button () == Qt::LeftButton) {
	emit pointer (fractionIn (sceneRect (), event->position ()), false);
    }

    if (m_dragging && event->button () == Qt::LeftButton) {
	m_dragging = false;
	emit released (toScene (event->position ()));
    }
}
}
