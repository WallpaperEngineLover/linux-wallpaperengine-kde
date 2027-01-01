#include "BlendPlaneCanvas.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

using WallpaperEngine::Editor::blendSnap;

namespace Editor {
namespace {
    constexpr double RADIUS = 8.0, SIDE = 20.0, TOP = 10.0, LABELS = 22.0, LINE = 28.0;
    const QColor FRAME (74, 78, 88);
    const QColor MUTED (150, 155, 165);
    const QColor POINT (44, 48, 56);
    const QColor SELECTED (124, 108, 240);
    const QColor MASTER (92, 184, 92);
    const QColor CURSOR (255, 190, 70);

    QString shortNumber (double value) { return QString::number (value, 'f', 2); }
}

BlendPlaneCanvas::BlendPlaneCanvas (QWidget* parent) : QWidget (parent) {
    setObjectName ("blendPlane");
    setFocusPolicy (Qt::ClickFocus);
    setCursor (Qt::CrossCursor);
}

QSize BlendPlaneCanvas::sizeHint () const { return { 280, plane () ? 240 : 64 }; }

void BlendPlaneCanvas::setSamples (std::vector<Axis> axes, std::vector<Sample> samples) {
    const bool resized = axes.size () != m_axes.size ();

    if (resized || samples.size () != m_samples.size ()) {
	m_drag = Drag::None;
    }

    m_axes = std::move (axes);
    m_samples = std::move (samples);
    std::erase_if (m_active, [this] (int sample) { return std::cmp_greater_equal (sample, m_samples.size ()); });

    if (std::cmp_greater_equal (m_selected, m_samples.size ())) {
	m_selected = -1;
    }

    if (resized) {
	setMinimumHeight (plane () ? 180 : 64);
	setMaximumHeight (plane () ? QWIDGETSIZE_MAX : 64);
	setVisible (!m_axes.empty ());
	updateGeometry ();
    }

    update ();
}

void BlendPlaneCanvas::setSelected (int sample) {
    m_selected = sample;
    update ();
}

void BlendPlaneCanvas::setValue (size_t axis, double value) {
    if (axis < m_axes.size ()) {
	m_axes[axis].value = value;
	update ();
    }
}

void BlendPlaneCanvas::setActive (std::set<int> samples) {
    if (samples != m_active) {
	m_active = std::move (samples);
	update ();
    }
}

QRectF BlendPlaneCanvas::area () const {
    const QRectF all (rect ());

    return plane () ? all.adjusted (SIDE + RADIUS, TOP, -SIDE, -LABELS)
		    : QRectF (SIDE, LINE, std::max (1.0, all.width () - 2.0 * SIDE), 0.0);
}

QPointF BlendPlaneCanvas::placeOf (double x, double y) const {
    const QRectF inside = area ();

    if (m_axes.empty ()) {
	return inside.center ();
    }

    return { inside.left () + inside.width () * m_axes[0].range.share (x),
	     plane () ? inside.bottom () - inside.height () * m_axes[1].range.share (y) : inside.top () };
}

QPointF BlendPlaneCanvas::position (int sample) const {
    const auto& one = m_samples.at (static_cast<size_t> (sample));

    return placeOf (one.x, one.y);
}

QPointF BlendPlaneCanvas::cursorPosition () const {
    return placeOf (m_axes.empty () ? 0.0 : m_axes[0].value, plane () ? m_axes[1].value : 0.0);
}

int BlendPlaneCanvas::sampleAt (const QPointF& point) const {
    for (int i = static_cast<int> (m_samples.size ()) - 1; i >= 0; i--) {
	const QPointF away = position (i) - point;

	if (std::hypot (away.x (), away.y ()) <= RADIUS + 1.0) {
	    return i;
	}
    }

    return -1;
}

double BlendPlaneCanvas::pointedValue (size_t axis) const {
    const QRectF inside = area ();

    return m_axes[axis].range.at (
	axis == 0 ? (m_pointer.x () - inside.left ()) / std::max (1.0, inside.width ())
		  : (inside.bottom () - m_pointer.y ()) / std::max (1.0, inside.height ())
    );
}

void BlendPlaneCanvas::dragSample (bool grid) {
    Sample& sample = m_samples[static_cast<size_t> (m_dragged)];
    const double x = blendSnap (pointedValue (0), m_axes[0].range, grid);
    const double y = plane () ? blendSnap (pointedValue (1), m_axes[1].range, grid) : 0.0;

    if (x == sample.x && (!plane () || y == sample.y)) {
	return;
    }

    sample.x = x;
    sample.y = y;
    m_changed = true;
    update ();
    emit moved (m_dragged, x, y);
}

void BlendPlaneCanvas::dragValue () {
    for (size_t axis = 0; axis < m_axes.size (); axis++) {
	const double value = pointedValue (axis);

	setValue (axis, value);
	emit valueDragged (static_cast<int> (axis), value);
    }
}

void BlendPlaneCanvas::endDrag () {
    const bool dropping = m_drag == Drag::Sample && m_changed;

    m_drag = Drag::None;
    m_changed = false;

    if (dropping) {
	emit dropped ();
    }
}

void BlendPlaneCanvas::mousePressEvent (QMouseEvent* event) {
    if (event->button () != Qt::LeftButton || m_axes.empty ()) {
	return;
    }

    endDrag ();
    m_pointer = m_pressed = event->position ();
    m_far = false;
    m_dragged = sampleAt (m_pointer);

    if (m_dragged < 0) {
	m_drag = Drag::Value;
	dragValue ();

	return;
    }

    m_drag = Drag::Sample;
    setSelected (m_dragged);
    emit picked (m_dragged);
}

void BlendPlaneCanvas::mouseMoveEvent (QMouseEvent* event) {
    if (m_drag == Drag::None) {
	return;
    }

    if (!(event->buttons () & Qt::LeftButton)) {
	endDrag ();

	return;
    }

    m_pointer = event->position ();
    // a click that picks a sample does not move it
    m_far = m_far || (m_pointer - m_pressed).manhattanLength () >= 3.0;

    if (m_drag == Drag::Sample) {
	if (m_far) {
	    dragSample (event->modifiers () & Qt::ShiftModifier);
	}
    } else {
	dragValue ();
    }
}

void BlendPlaneCanvas::mouseReleaseEvent (QMouseEvent* event) {
    if (event->button () == Qt::LeftButton) {
	endDrag ();
    }
}

void BlendPlaneCanvas::gridKey (QKeyEvent* event, bool down) {
    if (event->key () == Qt::Key_Shift && m_drag == Drag::Sample && m_far) {
	dragSample (down);
    } else {
	event->ignore ();
    }
}

void BlendPlaneCanvas::keyPressEvent (QKeyEvent* event) { gridKey (event, true); }

void BlendPlaneCanvas::keyReleaseEvent (QKeyEvent* event) { gridKey (event, false); }

void BlendPlaneCanvas::focusOutEvent (QFocusEvent* event) {
    endDrag ();
    QWidget::focusOutEvent (event);
}

bool BlendPlaneCanvas::event (QEvent* event) {
    if (event->type () == QEvent::ToolTip) {
	const auto* help = static_cast<QHelpEvent*> (event);
	const int at = sampleAt (help->pos ());

	if (at >= 0) {
	    const Sample& sample = m_samples[static_cast<size_t> (at)];

	    QToolTip::showText (
		help->globalPos (),
		sample.name + " \u00B7 " + shortNumber (sample.x)
		    + (plane () ? ", " + shortNumber (sample.y) : QString ())
	    );
	} else {
	    QToolTip::showText (
		help->globalPos (),
		"Drag a sample to move it, with Shift in steps of 0.25. Drag anywhere else to change what the preview "
		"plays."
	    );
	}

	return true;
    }

    return QWidget::event (event);
}

void BlendPlaneCanvas::paintEvent (QPaintEvent* /*event*/) {
    if (m_axes.empty ()) {
	return;
    }

    QPainter painter (this);
    const QRectF inside = area ();
    const Range& across = m_axes[0].range;

    if (plane ()) {
	const Range& up = m_axes[1].range;

	painter.fillRect (inside, QColor (20, 22, 26));
	painter.setPen (QPen (QColor (FRAME.red (), FRAME.green (), FRAME.blue (), 110), 1));

	for (int i = 1; i < 4; i++) {
	    const double x = inside.left () + inside.width () * i / 4.0, y = inside.top () + inside.height () * i / 4.0;

	    painter.drawLine (QPointF (x, inside.top ()), QPointF (x, inside.bottom ()));
	    painter.drawLine (QPointF (inside.left (), y), QPointF (inside.right (), y));
	}

	painter.setPen (QPen (MUTED, 1));

	if (across.minimum <= 0.0 && across.maximum >= 0.0) {
	    const double x = placeOf (0.0, up.minimum).x ();

	    painter.drawLine (QPointF (x, inside.top ()), QPointF (x, inside.bottom ()));
	}

	if (up.minimum <= 0.0 && up.maximum >= 0.0) {
	    const double y = placeOf (across.minimum, 0.0).y ();

	    painter.drawLine (QPointF (inside.left (), y), QPointF (inside.right (), y));
	}

	painter.setPen (QPen (FRAME, 1));
	painter.drawRect (inside);
    } else {
	painter.setPen (QPen (FRAME, 3));
	painter.drawLine (inside.topLeft (), inside.topRight ());
    }

    QFont small = font ();

    small.setPointSizeF (small.pointSizeF () * 0.85);
    painter.setFont (small);
    painter.setPen (MUTED);

    const auto nameWithin = [&painter] (const Axis& axis, double width) {
	const QFontMetricsF metrics = painter.fontMetrics ();
	const double ends = std::max (
	    metrics.horizontalAdvance (shortNumber (axis.range.minimum)),
	    metrics.horizontalAdvance (shortNumber (axis.range.maximum))
	);

	return metrics.elidedText (axis.name, Qt::ElideRight, std::max (0.0, width - 2.0 * ends - 12.0));
    };
    const QRectF below (inside.left (), height () - LABELS + 4.0, inside.width (), LABELS - 4.0);

    painter.drawText (below, Qt::AlignLeft | Qt::AlignVCenter, shortNumber (across.minimum));
    painter.drawText (below, Qt::AlignRight | Qt::AlignVCenter, shortNumber (across.maximum));
    painter.drawText (below, Qt::AlignCenter, nameWithin (m_axes[0], below.width ()));

    if (plane ()) {
	painter.save ();
	painter.translate (0.0, inside.bottom ());
	painter.rotate (-90.0);

	const QRectF beside (0.0, 1.0, inside.height (), SIDE - 4.0);

	painter.drawText (beside, Qt::AlignLeft | Qt::AlignVCenter, shortNumber (m_axes[1].range.minimum));
	painter.drawText (beside, Qt::AlignRight | Qt::AlignVCenter, shortNumber (m_axes[1].range.maximum));
	painter.drawText (beside, Qt::AlignCenter, nameWithin (m_axes[1], beside.width ()));
	painter.restore ();
    }

    painter.setRenderHint (QPainter::Antialiasing);

    const QPointF cursor = cursorPosition ();

    painter.setBrush (Qt::NoBrush);
    painter.setPen (QPen (CURSOR, 2));

    if (plane ()) {
	painter.drawEllipse (cursor, 5.0, 5.0);
    } else {
	painter.drawLine (cursor - QPointF (0.0, 13.0), cursor + QPointF (0.0, 13.0));
    }

    for (int i = 0; std::cmp_less (i, m_samples.size ()); i++) {
	const QPointF at = position (i);

	if (m_active.contains (i)) {
	    painter.setPen (Qt::NoPen);
	    painter.setBrush (QColor (CURSOR.red (), CURSOR.green (), CURSOR.blue (), 70));
	    painter.drawEllipse (at, RADIUS + 3.0, RADIUS + 3.0);
	}

	painter.setPen (QPen (i == 0 ? MASTER : i == m_selected ? SELECTED.lighter (130) : MUTED, 2));
	painter.setBrush (i == m_selected ? SELECTED : POINT);
	painter.drawEllipse (at, RADIUS - 1.0, RADIUS - 1.0);
    }
}
}
