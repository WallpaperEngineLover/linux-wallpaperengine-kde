#include "MaskPaintDialog.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "EditorTheme.h"

namespace Editor {
namespace {
    void paintColourButton (QPushButton* button, const QColor& colour) {
	button->setStyleSheet ("QPushButton { background-color: " + colour.name () + "; color: black; }");
    }

    class PaintCanvas : public QWidget {
    public:
	std::function<const QImage&()> picture;
	std::function<const QImage&()> mask;
	std::function<bool ()> showMask;
	std::function<bool ()> coloured;
	std::function<int ()> maskOpacity;
	std::function<void ()> begin;
	std::function<void (QPointF)> dab;
	std::function<bool (QPointF)> pick;
	std::function<int ()> brushSize;
	// size, opacity and hardness: Ctrl + drag changes the size (across) and hardness (down), Ctrl + Shift the
	// hardness (across), Shift the opacity (across), like the original's brush
	std::function<std::array<int, 3> ()> brushValues;
	std::function<void (int, int, int)> setBrushValues;
	std::function<double ()> maskScale;

	PaintCanvas () {
	    setMouseTracking (true);
	    setMinimumSize (480, 320);
	    setCursor (Qt::CrossCursor);
	}

	[[nodiscard]] QRectF imageRect () const {
	    const QImage& image = picture ();

	    if (image.isNull ()) {
		return {};
	    }

	    const double scale = std::min (
		width () / static_cast<double> (image.width ()), height () / static_cast<double> (image.height ())
	    );
	    const QSizeF size (image.width () * scale, image.height () * scale);

	    return QRectF (QPointF ((width () - size.width ()) / 2.0, (height () - size.height ()) / 2.0), size);
	}

	[[nodiscard]] QPointF toImage (QPointF widgetPoint) const {
	    const QRectF area = imageRect ();

	    return QPointF (
		(widgetPoint.x () - area.left ()) * mask ().width () / area.width (),
		(widgetPoint.y () - area.top ()) * mask ().height () / area.height ()
	    );
	}

    protected:
	void paintEvent (QPaintEvent*) override {
	    QPainter painter (this);
	    const QRectF area = imageRect ();

	    painter.fillRect (rect (), QColor ("#14161a"));

	    if (area.isEmpty ()) {
		return;
	    }

	    painter.setRenderHint (QPainter::SmoothPixmapTransform);
	    painter.drawImage (area, picture ());

	    if (showMask () && coloured && coloured ()) {
		painter.setOpacity (maskOpacity () / 100.0);
		painter.drawImage (area, mask ());
		painter.setOpacity (1.0);
	    } else if (showMask ()) {
		const QSize shown = area.size ().toSize ();
		const QImage scaled = mask ()
					  .scaled (shown, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
					  .convertToFormat (QImage::Format_Grayscale8);
		QImage overlay (shown, QImage::Format_ARGB32_Premultiplied);

		for (int y = 0; y < shown.height (); y++) {
		    const uchar* from = scaled.constScanLine (y);
		    auto* to = reinterpret_cast<QRgb*> (overlay.scanLine (y));

		    for (int x = 0; x < shown.width (); x++) {
			to[x] = qPremultiply (qRgba (255, 70, 70, from[x]));
		    }
		}

		painter.setOpacity (maskOpacity () / 100.0);
		painter.drawImage (area.topLeft (), overlay);
		painter.setOpacity (1.0);
	    }

	    if (m_hover) {
		const double radius = brushSize () * area.width () / mask ().width () / 2.0;

		painter.setPen (QPen (QColor (255, 255, 255, 200), 1));
		painter.setBrush (Qt::NoBrush);
		painter.drawEllipse (*m_hover, radius, radius);
	    }
	}

	void mousePressEvent (QMouseEvent* event) override {
	    if (event->button () != Qt::LeftButton || !imageRect ().contains (event->position ())) {
		return;
	    }

	    if (event->modifiers () & (Qt::ControlModifier | Qt::ShiftModifier)) {
		m_adjust = event->position ();
		m_adjustFrom = brushValues ();

		return;
	    }

	    if (pick && pick (event->position ())) {
		return;
	    }

	    begin ();
	    m_last = toImage (event->position ());
	    dab (*m_last);
	    update ();
	}

	void mouseMoveEvent (QMouseEvent* event) override {
	    m_hover = event->position ();

	    if (m_adjust) {
		const double across = event->position ().x () - m_adjust->x ();
		const double down = event->position ().y () - m_adjust->y ();
		const bool control = event->modifiers () & Qt::ControlModifier;
		const bool shift = event->modifiers () & Qt::ShiftModifier;
		auto values = m_adjustFrom;

		if (control && shift) {
		    values[2] = static_cast<int> (std::lround (m_adjustFrom[2] + 0.25 * across));
		} else if (control) {
		    values[0] = static_cast<int> (std::lround (m_adjustFrom[0] + across / maskScale ()));
		    values[2] = static_cast<int> (std::lround (m_adjustFrom[2] + 0.25 * down));
		} else if (shift) {
		    values[1] = static_cast<int> (std::lround (m_adjustFrom[1] + 0.25 * across));
		}

		setBrushValues (values[0], std::clamp (values[1], 1, 100), std::clamp (values[2], 0, 100));
		update ();

		return;
	    }

	    if (m_last) {
		const QPointF now = toImage (event->position ());
		const double step = std::max (1.0, brushSize () * 0.2);
		const double length = std::hypot (now.x () - m_last->x (), now.y () - m_last->y ());
		const int dabs = static_cast<int> (length / step);

		for (int i = 1; i <= dabs; i++) {
		    dab (*m_last + (now - *m_last) * (i * step / length));
		}

		if (dabs > 0) {
		    m_last = *m_last + (now - *m_last) * (dabs * step / length);
		}
	    }

	    update ();
	}

	void mouseReleaseEvent (QMouseEvent* event) override {
	    if (event->button () == Qt::LeftButton) {
		m_last.reset ();
		m_adjust.reset ();
	    }
	}

	void leaveEvent (QEvent*) override {
	    m_hover.reset ();
	    update ();
	}

    private:
	std::optional<QPointF> m_last;
	std::optional<QPointF> m_hover;
	std::optional<QPointF> m_adjust;
	std::array<int, 3> m_adjustFrom {};
    };

    QSlider* slider (int low, int high, int value) {
	auto* made = new QSlider (Qt::Horizontal);

	made->setRange (low, high);
	made->setValue (value);

	return made;
    }
}

namespace {
    // what is read of a grey mask is its red
    QImage redOf (const QImage& mask) {
	const QImage from = mask.convertToFormat (QImage::Format_RGBA8888);
	QImage grey (from.size (), QImage::Format_Grayscale8);

	for (int y = 0; y < from.height (); y++) {
	    const uchar* pixels = from.constScanLine (y);
	    uchar* line = grey.scanLine (y);

	    for (int x = 0; x < from.width (); x++) {
		line[x] = pixels[x * 4];
	    }
	}

	return grey;
    }
}

MaskPaintDialog::MaskPaintDialog (const QImage& picture, const QImage& mask, QWidget* parent) :
    MaskPaintDialog (picture, mask, Kind::Grey, { MASK_SIZE, MASK_SIZE }, parent) { }

MaskPaintDialog::MaskPaintDialog (
    const QImage& picture, const QImage& mask, Kind kind, QSize size, QWidget* parent, bool embedded
) :
    QDialog (parent), m_picture (picture.convertToFormat (QImage::Format_RGBA8888)), m_kind (kind),
    m_embedded (embedded) {
    setWindowTitle (
	kind == Kind::Flow         ? "Paint Flow Mask"
	    : kind == Kind::Colour ? "Paint Mask"
				   : "Paint Opacity Mask"
    );
    resize (1100, 700);

    if (m_picture.isNull ()) {
	m_picture = QImage (256, 256, QImage::Format_RGBA8888);
	m_picture.fill (QColor ("#1d2733"));
    }

    size = size.expandedTo ({ 1, 1 }).boundedTo ({ 16384, 16384 });
    m_newMask = mask.isNull ();
    m_size = std::max (m_size, m_size * size.width () / 512);

    if (kind == Kind::Grey) {
	m_mask = mask.isNull () ? QImage (size, QImage::Format_Grayscale8) : redOf (mask);

	if (mask.isNull ()) {
	    m_mask.fill (0);
	}
    } else {
	m_mask
	    = mask.isNull () ? QImage (size, QImage::Format_RGBA8888) : mask.convertToFormat (QImage::Format_RGBA8888);

	if (mask.isNull ()) {
	    m_mask.fill (kind == Kind::Flow ? QColor (127, 127, 0) : QColor (0, 0, 0));
	}

	m_amount = kind == Kind::Flow ? 255 : m_amount;
    }

    if (m_mask.size () != size) {
	m_mask = m_mask.scaled (size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    build ();
}

void MaskPaintDialog::build () {
    auto* canvas = new PaintCanvas;

    m_canvas = canvas;
    canvas->picture = [this] () -> const QImage& { return m_picture; };
    canvas->mask = [this] () -> const QImage& { return m_mask; };
    canvas->showMask = [this] { return m_showMask; };
    canvas->coloured = [this] { return m_kind != Kind::Grey; };
    canvas->maskOpacity = [this] { return m_maskOpacity; };
    canvas->brushSize = [this] { return m_size; };
    canvas->begin = [this] { beginStroke (); };
    canvas->dab = [this] (QPointF point) { dab (point); };

    auto* panel = new QWidget;
    auto* column = new QVBoxLayout (panel);

    m_panel = panel;
    panel->setFixedWidth (290);

    if (m_embedded) {
	canvas->setParent (this);
	canvas->hide ();
    } else {
	auto* layout = new QHBoxLayout (this);

	layout->addWidget (canvas, 1);
	layout->addWidget (panel);
    }

    auto* history = new QHBoxLayout;

    m_undoButton = new QPushButton (Icons::icon ("undo", Colours::text, 12), QString ());
    m_repeatButton = new QPushButton (Icons::icon ("redo", Colours::text, 12), QString ());
    m_undoButton->setToolTip ("Undo");
    m_repeatButton->setToolTip ("Repeat");
    history->addWidget (m_undoButton);
    history->addWidget (m_repeatButton);
    connect (m_undoButton, &QPushButton::clicked, this, &MaskPaintDialog::undo);
    connect (m_repeatButton, &QPushButton::clicked, this, &MaskPaintDialog::repeat);

    auto* fill = new QPushButton (Icons::icon ("fill-drip", Colours::text, 12), " Clear");

    history->addWidget (fill);
    column->addWidget (formHeading ("Brush"));
    connect (fill, &QPushButton::clicked, this, &MaskPaintDialog::clear);

    // the brush types of the original's panel: an opacity or depth mask has Draw and Smooth, a flow mask Direction,
    // Smooth, Spin, Spread, Pinch and Fixed direction (with its angle), an rgb mask only its colour
    if (m_kind != Kind::Colour) {
	struct TypeButton {
	    const char* icon;
	    const char* label;
	    BrushType type;
	};

	const std::vector<TypeButton> kinds = m_kind == Kind::Flow
	    ? std::vector<TypeButton> { { "arrow-right", " Direction", BrushType::Draw },
					{ "tint", " Smooth", BrushType::Smooth },
					{ "sync-alt", " Spin", BrushType::Spin },
					{ "expand-arrows-alt", " Spread", BrushType::Spread },
					{ "compress-arrows-alt", " Pinch", BrushType::Pinch },
					{ "arrow-right", " Fixed direction", BrushType::FixedDirection } }
	    : std::vector<TypeButton> { { "paint-brush", " Draw", BrushType::Draw },
					{ "tint", " Smooth", BrushType::Smooth } };
	auto* group = new QButtonGroup (this);
	auto* type = new QGridLayout;
	int at = 0;

	column->addWidget (new QLabel ("Type"));

	for (const TypeButton& entry : kinds) {
	    auto* button = new QPushButton (Icons::icon (entry.icon, Colours::text, 12), entry.label);

	    button->setCheckable (true);
	    button->setChecked (entry.type == m_type);
	    group->addButton (button, at);
	    type->addWidget (button, at / 2, at % 2);
	    at++;
	}

	connect (group, &QButtonGroup::idClicked, this, [this, kinds] (int index) { m_type = kinds[index].type; });

	column->addLayout (type);

	if (m_kind == Kind::Flow) {
	    auto* angle = intSpin (-360, 360);
	    angle->setSuffix (" deg");
	    angle->setToolTip ("The angle of the Fixed direction brush");
	    column->addWidget (angle);
	    connect (angle, &QSpinBox::valueChanged, this, [this] (int degrees) { m_angle = degrees; });
	}
    }

    if (m_kind == Kind::Colour) {
	auto* swatch = new QPushButton ("Color");
	auto* dropper = new QPushButton (Icons::icon ("eye-dropper", Colours::text, 12), " Eye dropper");

	m_dropper = dropper;
	dropper->setCheckable (true);
	dropper->setToolTip ("Click the picture to take its colour");
	paintColourButton (swatch, m_colour);
	m_swatch = swatch;
	canvas->pick = [this, dropper, swatch, canvas] (QPointF at) {
	    if (!dropper->isChecked ()) {
		return false;
	    }

	    const QPointF inPicture (
		(at.x () - canvas->imageRect ().left ()) * m_picture.width () / canvas->imageRect ().width (),
		(at.y () - canvas->imageRect ().top ()) * m_picture.height () / canvas->imageRect ().height ()
	    );

	    if (m_picture.rect ().contains (inPicture.toPoint ())) {
		m_colour = m_picture.pixelColor (inPicture.toPoint ());
		m_colour.setAlpha (255);
		paintColourButton (swatch, m_colour);
	    }

	    dropper->setChecked (false);

	    return true;
	};
	column->addWidget (dropper);
	column->addWidget (swatch);
	connect (swatch, &QPushButton::clicked, this, [this, swatch] {
	    const QColor chosen = QColorDialog::getColor (m_colour, this, "Color");

	    if (chosen.isValid ()) {
		m_colour = chosen;
		paintColourButton (swatch, chosen);
	    }
	});
    }

    auto* grid = new QGridLayout;
    int row = 0;

    const auto control = [this, grid, &row] (
			     const QString& label, int low, int high, int value, const std::function<void (int)>& set
			 ) -> QSlider* {
	auto* bar = slider (low, high, value);
	auto* number = new QLabel (QString::number (value));

	number->setMinimumWidth (32);
	connect (bar, &QSlider::valueChanged, this, [number, set] (int now) {
	    number->setText (QString::number (now));
	    set (now);
	});
	grid->addWidget (new QLabel (label), row, 0);
	grid->addWidget (bar, row, 1);
	grid->addWidget (number, row, 2);
	row++;

	return bar;
    };

    m_sizeSlider = control ("Size", 1, std::max (512, m_mask.width ()), m_size, [this] (int now) { m_size = now; });
    m_opacitySlider = control ("Opacity", 1, 100, m_opacity, [this] (int now) { m_opacity = now; });
    m_hardnessSlider = control ("Hardness", 0, 100, m_hardness, [this] (int now) { m_hardness = now; });

    if (m_kind != Kind::Colour) {
	auto* swatch = new QLabel;

	swatch->setFixedSize (22, 22);

	const auto paintSwatch = [swatch] (int now) {
	    swatch->setStyleSheet (QString ("background-color: rgb(%1, %1, %1); border: 1px solid #555;").arg (now));
	};

	paintSwatch (m_amount);
	m_amountSlider
	    = control (m_kind == Kind::Flow ? "Strength" : "Amount", 0, 255, m_amount, [this, paintSwatch] (int now) {
		  m_amount = now;
		  paintSwatch (now);
	      });
	grid->addWidget (swatch, row - 1, 3);

	if (m_kind == Kind::Grey) {
	    m_dropper = new QPushButton (Icons::icon ("eye-dropper", Colours::text, 12), QString ());

	    m_dropper->setCheckable (true);
	    m_dropper->setToolTip ("Eye dropper: click the mask to take its value as the amount (I)");
	    grid->addWidget (m_dropper, row - 1, 4);
	    canvas->pick = [this, canvas] (QPointF at) {
		if (!m_dropper->isChecked ()) {
		    return false;
		}

		takeAmountAt (canvas->toImage (at));
		m_dropper->setChecked (false);

		return true;
	    };
	}
    }

    column->addLayout (grid);
    canvas->brushValues = [this] { return std::array<int, 3> { m_size, m_opacity, m_hardness }; };
    canvas->setBrushValues = [this] (int size, int opacity, int hardness) { applyBrush (size, opacity, hardness); };
    canvas->maskScale = [this, canvas] {
	return canvas->imageRect ().width () > 0 ? canvas->imageRect ().width () / m_mask.width () : 1.0;
    };

    column->addWidget (formHeading ("View"));

    auto* showMask = new QCheckBox ("Show mask");

    showMask->setChecked (true);
    showMask->setToolTip ("M");
    column->addWidget (showMask);
    QWidget* shortcuts = m_embedded ? m_panel : static_cast<QWidget*> (this);

    connect (new QShortcut (QKeySequence (Qt::Key_M), shortcuts), &QShortcut::activated, showMask, &QCheckBox::toggle);
    connect (new QShortcut (QKeySequence (Qt::Key_I), shortcuts), &QShortcut::activated, this, [this] {
	if (m_dropper != nullptr) {
	    m_dropper->toggle ();
	}
    });
    connect (showMask, &QCheckBox::toggled, this, [this] (bool on) {
	m_showMask = on;
	m_canvas->update ();
	emit changed ();
    });

    auto* opacityGrid = new QGridLayout;
    auto* maskOpacity = slider (10, 100, m_maskOpacity);

    opacityGrid->addWidget (new QLabel ("Mask opacity"), 0, 0);
    opacityGrid->addWidget (maskOpacity, 0, 1);
    column->addLayout (opacityGrid);
    connect (maskOpacity, &QSlider::valueChanged, this, [this] (int now) {
	m_maskOpacity = now;
	m_canvas->update ();
	emit changed ();
    });
    column->addStretch (1);
    column->addLayout (history);

    auto* buttons = okCancelBox (this);

    buttons->button (QDialogButtonBox::Ok)->setProperty ("primary", true);
    column->addWidget (buttons);
    refresh ();
}

void MaskPaintDialog::refresh () {
    m_undoButton->setEnabled (!m_undo.empty ());
    m_repeatButton->setEnabled (!m_redo.empty ());
    m_canvas->update ();
    emit changed ();
}

void MaskPaintDialog::remember () {
    constexpr qsizetype KEPT_BYTES = 256 * 1024 * 1024;

    m_undo.push_back (m_mask);

    if (m_undo.size () > std::clamp<size_t> (static_cast<size_t> (KEPT_BYTES / m_mask.sizeInBytes ()), 5, 30)) {
	m_undo.erase (m_undo.begin ());
	m_forgotten = true;
    }

    m_redo.clear ();
    refresh ();
}

void MaskPaintDialog::beginStroke () {
    remember ();
    m_lastDab.reset ();
}

void MaskPaintDialog::undo () {
    if (m_undo.empty ()) {
	return;
    }

    m_redo.push_back (m_mask);
    m_mask = m_undo.back ();
    m_undo.pop_back ();
    refresh ();
}

void MaskPaintDialog::repeat () {
    if (m_redo.empty ()) {
	return;
    }

    m_undo.push_back (m_mask);
    m_mask = m_redo.back ();
    m_redo.pop_back ();
    refresh ();
}

void MaskPaintDialog::clear () {
    remember ();

    if (m_kind == Kind::Grey) {
	m_mask.fill (m_amount);
    } else if (m_kind == Kind::Flow) {
	m_mask.fill (QColor (127, 127, 0));
    } else {
	m_mask.fill (m_colour);
    }

    refresh ();
}

void MaskPaintDialog::setBrush (int size, int opacity, int hardness) {
    m_size = qBound (1, size, 9999);
    m_opacity = qBound (1, opacity, 100);
    m_hardness = qBound (0, hardness, 100);
}

namespace {
    double smoothstep (double low, double high, double x) {
	const double t = std::clamp ((x - low) / (high - low), 0.0, 1.0);

	return t * t * (3.0 - 2.0 * t);
    }

    double sampleLinear (const QImage& image, int channels, int channel, double x, double y) {
	x -= 0.5;
	y -= 0.5;

	const int x0 = static_cast<int> (std::floor (x));
	const int y0 = static_cast<int> (std::floor (y));
	const double fx = x - x0;
	const double fy = y - y0;
	const auto pixel = [&] (int ix, int iy) {
	    ix = std::clamp (ix, 0, image.width () - 1);
	    iy = std::clamp (iy, 0, image.height () - 1);

	    return static_cast<double> (image.constScanLine (iy)[ix * channels + channel]);
	};

	return (pixel (x0, y0) * (1 - fx) + pixel (x0 + 1, y0) * fx) * (1 - fy)
	    + (pixel (x0, y0 + 1) * (1 - fx) + pixel (x0 + 1, y0 + 1) * fx) * fy;
    }
}

bool MaskPaintDialog::takeAmountAt (QPointF point) {
    if (m_kind != Kind::Grey || !m_mask.rect ().contains (point.toPoint ())) {
	return false;
    }

    const int value = m_mask.constScanLine (point.toPoint ().y ())[point.toPoint ().x ()];

    if (m_amountSlider != nullptr) {
	m_amountSlider->setValue (value);
    } else {
	m_amount = value;
    }

    return true;
}

void MaskPaintDialog::applyBrush (int size, int opacity, int hardness) {
    if (m_sizeSlider != nullptr) {
	m_sizeSlider->setValue (qBound (m_sizeSlider->minimum (), size, m_sizeSlider->maximum ()));
	m_opacitySlider->setValue (opacity);
	m_hardnessSlider->setValue (hardness);
    } else {
	setBrush (size, opacity, hardness);
    }
}

bool MaskPaintDialog::brushColour (QPointF point, double (&colour)[3], BrushType& type) {
    const bool grey = m_kind == Kind::Grey;
    const double value = m_amount / 255.0;

    colour[0] = colour[1] = colour[2] = value;
    type = m_type;

    if (m_kind == Kind::Colour) {
	colour[0] = m_colour.redF ();
	colour[1] = m_colour.greenF ();
	colour[2] = m_colour.blueF ();
	type = BrushType::Draw;
    } else if (grey && type != BrushType::Smooth) {
	type = BrushType::Draw;
    } else if (m_kind == Kind::Flow) {
	colour[2] = 0.0;

	switch (type) {
	    case BrushType::Draw:
		{
		    if (!m_lastDab) {
			m_lastDab = point;
			m_flowSmooth = QPointF ();

			return false;
		    }

		    const double scale = m_screenScale > 0.0 ? m_screenScale
			: m_canvas != nullptr && m_mask.width () > 0
			? static_cast<PaintCanvas*> (m_canvas)->imageRect ().width () / m_mask.width ()
			: 1.0;
		    const QPointF moved = (point - *m_lastDab) * scale;
		    const double distance = std::hypot (moved.x (), moved.y ());

		    if (distance < 0.001) {
			return false;
		    }

		    const double mix = std::clamp (distance / 20.0, 0.0, 1.0);

		    m_flowSmooth = m_flowSmooth * (1.0 - mix) + moved * mix;
		    m_lastDab = point;

		    const double length = std::hypot (m_flowSmooth.x (), m_flowSmooth.y ());

		    if (length < 1e-9) {
			return false;
		    }

		    colour[0] = 0.5 - 0.5 * value * m_flowSmooth.x () / length;
		    colour[1] = 0.5 - 0.5 * value * m_flowSmooth.y () / length;
		    break;
		}
	    case BrushType::FixedDirection:
		{
		    const double angle = m_angle * M_PI / 180.0;

		    colour[0] = 0.5 + 0.5 * value * std::sin (angle);
		    colour[1] = 0.5 + 0.5 * value * std::cos (angle);
		    break;
		}
	    default:
		break;
	}
    }

    return true;
}

// one dab is the original's editorpaintbrush shader run over the square around the brush: the feathered circle (the
// shader's four corner samples smoothstepped with a feather of half the size times the softness, at least half a pixel)
// is the alpha, translucent blending puts the colour of the brush type over the mask: Draw is the amount or colour, a
// flow stroke the way it went, Smooth four taps of the mask around the pixel (the amount * 10 pixels away), Spin /
// Spread / Pinch a direction around the middle of the brush, Fixed direction the angle's
void MaskPaintDialog::dab (QPointF point) {
    double colour[3];
    BrushType type = m_type;

    if (!brushColour (point, colour, type)) {
	return;
    }

    const bool grey = m_kind == Kind::Grey;
    const int channels = grey ? 1 : 4;
    const double value = m_amount / 255.0;

    const double half = m_size / 2.0;
    const double feather = std::max (0.5, m_size * 0.5 * (1.0 - m_hardness / 100.0));
    const double reach = half + feather + 2.0;
    const QRect area
	= QRect (
	      QPoint (
		  static_cast<int> (std::floor (point.x () - reach)), static_cast<int> (std::floor (point.y () - reach))
	      ),
	      QSize (static_cast<int> (std::ceil (reach * 2)) + 1, static_cast<int> (std::ceil (reach * 2)) + 1)
	)
	      .intersected (m_mask.rect ());
    const bool blur = type == BrushType::Smooth;
    const QRect region = area.adjusted (-8, -8, 8, 8).intersected (m_mask.rect ());
    const QImage source = blur ? m_mask.copy (region) : QImage ();
    const double texel = value * 10.0;
    const std::array<std::pair<double, double>, 4> corners {
	{ { -1.0, -1.0 }, { 1.0, -1.0 }, { 1.0, 1.0 }, { -1.0, 1.0 } }
    };
    const double near = 0.123317 / 0.318663;
    const double far = 0.195346 / 0.318663;

    for (int y = area.top (); y <= area.bottom (); y++) {
	uchar* line = m_mask.scanLine (y);

	for (int x = area.left (); x <= area.right (); x++) {
	    const double cx = x + 0.5;
	    const double cy = y + 0.5;
	    double blend = 0.0;

	    for (const auto& corner : corners) {
		const double distance = std::hypot (cx + corner.first - point.x (), cy + corner.second - point.y ());

		blend += smoothstep (distance - feather, distance + feather, half);
	    }

	    const double alpha = m_opacity / 100.0 * blend * 0.25;

	    if (alpha <= 0.0) {
		continue;
	    }

	    double goal[3] = { colour[0], colour[1], colour[2] };

	    if (blur) {
		const double ox = cx - region.left ();
		const double oy = cy - region.top ();

		for (int c = 0; c < (grey ? 1 : 3); c++) {
		    goal[c] = (sampleLinear (source, channels, c, ox - texel * near, oy - texel * near)
				   * 0.37579132710455257
			       + sampleLinear (source, channels, c, ox + texel * far, oy - texel * near)
				   * 0.23722688396633606
			       + sampleLinear (source, channels, c, ox - texel * near, oy + texel * far)
				   * 0.23722688396633606
			       + sampleLinear (source, channels, c, ox + texel * far, oy + texel * far)
				   * 0.14975490496277529)
			/ 255.0;
		}
	    } else if (
		m_kind == Kind::Flow
		&& (m_type == BrushType::Spin || m_type == BrushType::Spread || m_type == BrushType::Pinch)
	    ) {
		const double dx = (cx - point.x ()) / m_size;
		const double dy = (cy - point.y ()) / m_size;
		double toward[2];

		if (m_type == BrushType::Spin) {
		    toward[0] = -dy * 0.5 + 0.5;
		    toward[1] = dx * 0.5 + 0.5;
		} else {
		    const double sign = m_type == BrushType::Pinch ? 1.0 : -1.0;
		    double px = dx * sign;
		    double py = dy * sign;
		    double length = std::hypot (px, py);

		    if (length > 0.0) {
			px /= length;
			py /= length;
		    }

		    length = std::min (length, 1.0);
		    toward[0] = px * length * 0.5 + 0.5;
		    toward[1] = py * length * 0.5 + 0.5;
		}

		goal[0] = 0.5 + (toward[0] - 0.5) * value;
		goal[1] = 0.5 + (toward[1] - 0.5) * value;
		goal[2] = 0.0;
	    }

	    for (int c = 0; c < (grey ? 1 : 3); c++) {
		const double now = line[x * channels + c];
		const double target = goal[c] * 255.0;

		line[x * channels + c]
		    = static_cast<uchar> (std::clamp (std::lround (now + (target - now) * alpha), 0L, 255L));
	    }

	    if (!grey) {
		line[x * channels + 3] = 255;
	    }
	}
    }

    m_canvas->update ();
    emit changed ();
}
}

namespace Editor {
bool MaskPaintDialog::pickAt (QPointF maskPoint) {
    if (m_dropper == nullptr || !m_dropper->isChecked ()) {
	return false;
    }

    if (m_kind == Kind::Grey) {
	takeAmountAt (maskPoint);
    } else if (m_kind == Kind::Colour && m_mask.width () > 0 && m_mask.height () > 0) {
	const QPoint inPicture (
	    static_cast<int> (maskPoint.x () * m_picture.width () / m_mask.width ()),
	    static_cast<int> (maskPoint.y () * m_picture.height () / m_mask.height ())
	);

	if (m_picture.rect ().contains (inPicture)) {
	    m_colour = m_picture.pixelColor (inPicture);
	    m_colour.setAlpha (255);

	    if (m_swatch != nullptr) {
		paintColourButton (m_swatch, m_colour);
	    }
	}
    }

    m_dropper->setChecked (false);

    return true;
}

void MaskPaintDialog::strokeBegin (QPointF maskPoint, Qt::KeyboardModifiers modifiers, QPointF screenPoint) {
    if (modifiers & (Qt::ControlModifier | Qt::ShiftModifier)) {
	m_adjustFrom = screenPoint;
	m_adjustValues = { m_size, m_opacity, m_hardness };

	return;
    }

    if (pickAt (maskPoint)) {
	return;
    }

    beginStroke ();
    m_strokeLast = maskPoint;
    dab (maskPoint);
}

void MaskPaintDialog::strokeMove (QPointF maskPoint, Qt::KeyboardModifiers modifiers, QPointF screenPoint) {
    if (m_adjustFrom) {
	const double across = screenPoint.x () - m_adjustFrom->x ();
	const double down = screenPoint.y () - m_adjustFrom->y ();
	const bool control = modifiers & Qt::ControlModifier;
	const bool shift = modifiers & Qt::ShiftModifier;
	auto values = m_adjustValues;

	if (control && shift) {
	    values[2] = static_cast<int> (std::lround (m_adjustValues[2] + 0.25 * across));
	} else if (control) {
	    values[0] = static_cast<int> (std::lround (m_adjustValues[0] + across / std::max (m_screenScale, 1e-6)));
	    values[2] = static_cast<int> (std::lround (m_adjustValues[2] + 0.25 * down));
	} else if (shift) {
	    values[1] = static_cast<int> (std::lround (m_adjustValues[1] + 0.25 * across));
	}

	applyBrush (values[0], std::clamp (values[1], 1, 100), std::clamp (values[2], 0, 100));

	return;
    }

    if (!m_strokeLast) {
	return;
    }

    const double step = std::max (1.0, m_size * 0.2);
    const double length = std::hypot (maskPoint.x () - m_strokeLast->x (), maskPoint.y () - m_strokeLast->y ());
    const int dabs = static_cast<int> (length / step);

    for (int i = 1; i <= dabs; i++) {
	dab (*m_strokeLast + (maskPoint - *m_strokeLast) * (i * step / length));
    }

    if (dabs > 0) {
	m_strokeLast = *m_strokeLast + (maskPoint - *m_strokeLast) * (dabs * step / length);
    }
}

void MaskPaintDialog::strokeEnd () {
    m_strokeLast.reset ();
    m_adjustFrom.reset ();
}
}
