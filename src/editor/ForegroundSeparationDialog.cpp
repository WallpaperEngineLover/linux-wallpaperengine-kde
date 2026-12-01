#include "ForegroundSeparationDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace Editor {
using namespace WallpaperEngine::Editor;

class MaskCanvas : public QWidget {
public:
    explicit MaskCanvas (QImage source) : m_source (std::move (source)) {
	m_marks = QImage (m_source.size (), QImage::Format_Grayscale8);
	m_marks.fill (0);
	m_shown = m_source;
	setMouseTracking (true);
	setFocusPolicy (Qt::StrongFocus);
	setMinimumSize (520, 380);
    }

    std::function<void ()> strokeDone;
    int tool = 0;
    int brush = 30;
    bool polygon = false;

    void closePolygon () {
	if (m_corners.size () >= 3) {
	    QPainter painter (&m_marks);
	    QPolygonF shape;

	    for (const QPointF& corner : m_corners) {
		shape << corner;
	    }

	    const int mark = tool == 0 ? 1 : tool == 1 ? 2 : 0;

	    painter.setRenderHint (QPainter::Antialiasing, false);
	    painter.setPen (QPen (QColor (mark, mark, mark), 1));
	    painter.setBrush (QColor (mark, mark, mark));
	    painter.drawPolygon (shape);
	}

	const bool drawn = m_corners.size () >= 3;

	m_corners.clear ();
	update ();

	if (drawn && strokeDone) {
	    strokeDone ();
	}
    }

    void cancelPolygon () {
	m_corners.clear ();
	update ();
    }

    void addCorner (QPointF at) {
	m_corners.push_back (at);
	update ();
    }

    [[nodiscard]] const QImage& source () const { return m_source; }

    [[nodiscard]] std::vector<uint8_t> marks () const {
	std::vector<uint8_t> out (static_cast<size_t> (m_source.width ()) * m_source.height ());

	for (int y = 0; y < m_source.height (); y++) {
	    std::copy_n (
		m_marks.constScanLine (y), m_source.width (),
		out.begin () + static_cast<ptrdiff_t> (y) * m_source.width ()
	    );
	}

	return out;
    }

    void clearMarks () {
	m_marks.fill (0);
	update ();
    }

    void stroke (QPointF at, int mark, double radius) {
	QPainter painter (&m_marks);

	painter.setRenderHint (QPainter::Antialiasing, false);
	painter.setPen (Qt::NoPen);
	painter.setBrush (QColor (mark, mark, mark));
	painter.drawEllipse (at, radius, radius);
	update ();
    }

    void setShown (const QImage& image, bool withMarks) {
	m_shown = image;
	m_withMarks = withMarks;
	update ();
    }

    [[nodiscard]] QRectF area () const {
	const double scale = std::min (
	    static_cast<double> (width ()) / m_source.width (), static_cast<double> (height ()) / m_source.height ()
	);

	return { (width () - m_source.width () * scale) / 2.0, (height () - m_source.height () * scale) / 2.0,
		 m_source.width () * scale, m_source.height () * scale };
    }

protected:
    void paintEvent (QPaintEvent*) override {
	QPainter painter (this);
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

	painter.drawImage (box, m_shown);

	if (m_withMarks) {
	    QImage overlay (m_source.size (), QImage::Format_ARGB32);

	    overlay.fill (Qt::transparent);

	    for (int y = 0; y < m_source.height (); y++) {
		const uchar* line = m_marks.constScanLine (y);
		auto* out = reinterpret_cast<QRgb*> (overlay.scanLine (y));

		for (int x = 0; x < m_source.width (); x++) {
		    if (line[x] == 1) {
			out[x] = qRgba (40, 220, 90, 150);
		    } else if (line[x] == 2) {
			out[x] = qRgba (230, 60, 60, 150);
		    }
		}
	    }

	    painter.drawImage (box, overlay);
	}

	if (!m_corners.empty ()) {
	    const double scale = box.width () / m_source.width ();
	    QPolygonF outline;

	    for (const QPointF& corner : m_corners) {
		outline << QPointF (box.left () + corner.x () * scale, box.top () + corner.y () * scale);
	    }

	    painter.setPen (QPen (tool == 1 ? QColor (230, 60, 60) : QColor (40, 220, 90), 2));
	    painter.setBrush (Qt::NoBrush);
	    painter.drawPolyline (outline);

	    for (const QPointF& corner : outline) {
		painter.drawEllipse (corner, 3, 3);
	    }
	}

	if (m_hover && !polygon) {
	    const double scale = box.width () / m_source.width ();

	    painter.setPen (QPen (Qt::white, 1));
	    painter.setBrush (Qt::NoBrush);
	    painter.drawEllipse (m_cursor, brush * scale, brush * scale);
	}
    }

    void mousePressEvent (QMouseEvent* event) override {
	if (event->button () != Qt::LeftButton) {
	    return;
	}

	if (polygon) {
	    const QRectF box = area ();
	    const double scale = box.width () / m_source.width ();

	    addCorner (QPointF (
		(event->position ().x () - box.left ()) / scale, (event->position ().y () - box.top ()) / scale
	    ));

	    return;
	}

	m_painting = true;
	paintAt (event->position ());
    }

    void mouseDoubleClickEvent (QMouseEvent* event) override {
	if (polygon && event->button () == Qt::LeftButton) {
	    closePolygon ();
	}
    }

    void keyPressEvent (QKeyEvent* event) override {
	if (event->key () == Qt::Key_Return || event->key () == Qt::Key_Enter) {
	    closePolygon ();
	} else if (event->key () == Qt::Key_Escape && !m_corners.empty ()) {
	    cancelPolygon ();
	} else {
	    QWidget::keyPressEvent (event);
	}
    }

    void mouseMoveEvent (QMouseEvent* event) override {
	m_cursor = event->position ();
	m_hover = true;

	if (m_painting) {
	    paintAt (event->position ());
	} else {
	    update ();
	}
    }

    void mouseReleaseEvent (QMouseEvent* event) override {
	if (event->button () == Qt::LeftButton && m_painting) {
	    m_painting = false;

	    if (strokeDone) {
		strokeDone ();
	    }
	}
    }

    void leaveEvent (QEvent*) override {
	m_hover = false;
	update ();
    }

private:
    void paintAt (QPointF widgetPoint) {
	const QRectF box = area ();
	const double scale = box.width () / m_source.width ();
	const QPointF at ((widgetPoint.x () - box.left ()) / scale, (widgetPoint.y () - box.top ()) / scale);

	stroke (at, tool == 0 ? 1 : tool == 1 ? 2 : 0, brush);
    }

    QImage m_source;
    QImage m_marks;
    QImage m_shown;
    bool m_withMarks = true;
    bool m_painting = false;
    bool m_hover = false;
    QPointF m_cursor;
    std::vector<QPointF> m_corners;
};

namespace {
    QImage imageOf (const TextureImage& image) {
	return QImage (image.rgba.data (), image.width, image.height, image.width * 4, QImage::Format_RGBA8888).copy ();
    }

    QSlider* slider (int low, int high, int value) {
	auto* bar = new QSlider (Qt::Horizontal);

	bar->setRange (low, high);
	bar->setValue (value);

	return bar;
    }
}

ForegroundSeparationDialog::ForegroundSeparationDialog (const TextureImage& image, QWidget* parent) :
    QDialog (parent), m_image (image) {
    setWindowTitle ("Foreground Separation");

    m_canvas = new MaskCanvas (imageOf (image));
    m_mask.width = image.width;
    m_mask.height = image.height;
    m_mask.alpha.assign (static_cast<size_t> (image.width) * image.height, 0);

    auto* layout = new QHBoxLayout (this);
    auto* side = new QVBoxLayout;
    auto* editingBox = new QGroupBox ("Editing");
    auto* editingLayout = new QHBoxLayout (editingBox);
    auto* brushMode = new QRadioButton ("Brush");
    auto* polygonMode = new QRadioButton ("Polygon");
    auto* brushBox = new QGroupBox ("Brush");
    auto* brushLayout = new QVBoxLayout (brushBox);
    auto* foreground = new QRadioButton ("Mark Foreground");
    auto* background = new QRadioButton ("Mark Background");
    auto* erase = new QRadioButton ("Erase");
    auto* reset = new QPushButton ("Reset Mask");
    auto* viewBox = new QGroupBox ("View");
    auto* viewLayout = new QFormLayout (viewBox);
    auto* tuneBox = new QGroupBox ("Fine-tuning");
    auto* tuneLayout = new QFormLayout (tuneBox);
    auto* recalc = new QPushButton ("Recalculate");
    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    brushMode->setChecked (true);
    polygonMode->setToolTip ("Click the corners, double click or press Return to fill the shape with the mark");
    editingLayout->addWidget (brushMode);
    editingLayout->addWidget (polygonMode);
    m_brushSize = slider (
	2, std::max (4, std::min (image.width, image.height) / 3),
	std::max (4, std::min (image.width, image.height) / 25)
    );
    m_canvas->brush = m_brushSize->value ();
    foreground->setChecked (true);
    brushLayout->addWidget (foreground);
    brushLayout->addWidget (background);
    brushLayout->addWidget (erase);
    brushLayout->addWidget (new QLabel ("Brush size"));
    brushLayout->addWidget (m_brushSize);
    brushLayout->addWidget (reset);

    m_view = new QComboBox;
    m_view->addItems ({ "Original", "Foreground", "Foreground & Original", "Background", "Mask" });
    m_view->setCurrentIndex (4);
    m_maskOpacity = slider (0, 100, 100);
    viewLayout->addRow (m_view);
    viewLayout->addRow ("Mask opacity", m_maskOpacity);

    m_tolerance = slider (0, 100, 50);
    m_quality = slider (1, 5, 3);
    m_fillGaps = slider (0, 100, 0);
    m_smoothing = slider (0, 100, 0);
    m_quality->setToolTip ("Higher values increase quality slightly but significantly increase time to recalculate.");
    m_auto = new QCheckBox ("Auto Recalculate");
    m_auto->setChecked (true);
    tuneLayout->addRow ("Mask tolerance", m_tolerance);
    tuneLayout->addRow ("Quality level", m_quality);
    tuneLayout->addRow ("Fill gaps", m_fillGaps);
    tuneLayout->addRow ("Smoothing", m_smoothing);
    tuneLayout->addRow (m_auto);
    tuneLayout->addRow (recalc);

    m_transparent = new QCheckBox ("Transparent background");
    side->addWidget (editingBox);
    side->addWidget (brushBox);
    side->addWidget (viewBox);
    side->addWidget (tuneBox);
    side->addWidget (m_transparent);
    side->addStretch (1);
    side->addWidget (buttons);
    layout->addWidget (m_canvas, 1);
    layout->addLayout (side);

    const auto refresh = [this] {
	m_canvas->setShown (
	    picture (m_view->currentIndex ()), m_view->currentIndex () == 0 || m_view->currentIndex () == 4
	);
    };

    connect (foreground, &QRadioButton::toggled, this, [this] (bool on) { m_canvas->tool = on ? 0 : m_canvas->tool; });
    connect (background, &QRadioButton::toggled, this, [this] (bool on) { m_canvas->tool = on ? 1 : m_canvas->tool; });
    connect (erase, &QRadioButton::toggled, this, [this] (bool on) { m_canvas->tool = on ? 2 : m_canvas->tool; });
    connect (polygonMode, &QRadioButton::toggled, this, [this] (bool on) {
	m_canvas->polygon = on;
	m_canvas->cancelPolygon ();

	if (on) {
	    m_canvas->setFocus ();
	}
    });
    connect (m_brushSize, &QSlider::valueChanged, this, [this] (int value) { m_canvas->brush = value; });
    connect (reset, &QPushButton::clicked, this, [this, refresh] {
	if (QMessageBox::question (this, "Reset Mask", "Are you sure that you want to reset the entire mask?")
	    == QMessageBox::Yes) {
	    m_canvas->clearMarks ();
	    m_mask.alpha.assign (m_mask.alpha.size (), 0);
	    refresh ();
	}
    });
    connect (m_view, &QComboBox::currentIndexChanged, this, refresh);
    connect (m_maskOpacity, &QSlider::valueChanged, this, refresh);
    connect (recalc, &QPushButton::clicked, this, [this] { recalculate (); });

    for (QSlider* bar : { m_tolerance, m_quality, m_fillGaps, m_smoothing }) {
	connect (bar, &QSlider::sliderReleased, this, [this] {
	    if (m_auto->isChecked ()) {
		recalculate ();
	    }
	});
    }

    m_canvas->strokeDone = [this] {
	if (m_auto->isChecked ()) {
	    recalculate ();
	}
    };
    connect (buttons, &QDialogButtonBox::accepted, this, [this] {
	if (QMessageBox::question (
		this, "Confirm Foreground Separation",
		"The existing image layer will be replaced with the new background image and a new layer with the "
		"foreground image will be added.\n\nDo you want to continue?"
	    )
	    == QMessageBox::Yes) {
	    accept ();
	}
    });
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize (1000, 640);
    refresh ();
}

QImage ForegroundSeparationDialog::picture (int mode) const {
    const QImage& original = m_canvas->source ();
    QImage out (original.size (), QImage::Format_RGBA8888);
    const double opacity = m_maskOpacity != nullptr ? m_maskOpacity->value () / 100.0 : 1.0;

    for (int y = 0; y < original.height (); y++) {
	const auto* from = reinterpret_cast<const uint8_t*> (original.constScanLine (y));
	auto* to = out.scanLine (y);

	for (int x = 0; x < original.width (); x++) {
	    const uint8_t alpha = m_mask.alpha[static_cast<size_t> (y) * original.width () + x];
	    const int base = from[x * 4 + 3];

	    for (int c = 0; c < 3; c++) {
		to[x * 4 + c] = from[x * 4 + c];
	    }

	    switch (mode) {
		case 1:
		    to[x * 4 + 3] = static_cast<uint8_t> (base * alpha / 255);
		    break;
		case 2:
		    to[x * 4 + 3] = static_cast<uint8_t> (base * (80 + 175 * alpha / 255) / 255);
		    break;
		case 3:
		    to[x * 4 + 3] = static_cast<uint8_t> (base * (255 - alpha) / 255);
		    break;
		case 4:
		    to[x * 4] = to[x * 4 + 1] = to[x * 4 + 2]
			= static_cast<uint8_t> (alpha * opacity + 60 * (1.0 - opacity));
		    to[x * 4 + 3] = 255;
		    break;
		default:
		    to[x * 4 + 3] = static_cast<uint8_t> (base);
		    break;
	    }
	}
    }

    return out;
}

void ForegroundSeparationDialog::markDisc (QPointF centre, double radius, SeparationMark mark) {
    m_canvas->stroke (centre, static_cast<int> (mark), radius);
}

void ForegroundSeparationDialog::markPolygon (const std::vector<QPointF>& corners, SeparationMark mark) {
    m_canvas->tool = mark == SeparationMark::Foreground ? 0 : mark == SeparationMark::Background ? 1 : 2;

    for (const QPointF& corner : corners) {
	m_canvas->addCorner (corner);
    }

    m_canvas->closePolygon ();
}

void ForegroundSeparationDialog::setSettings (const SeparationSettings& settings) {
    m_tolerance->setValue (settings.tolerance);
    m_quality->setValue (settings.quality);
    m_fillGaps->setValue (settings.fillGaps);
    m_smoothing->setValue (settings.smoothing);
}

void ForegroundSeparationDialog::recalculate () {
    QApplication::setOverrideCursor (Qt::WaitCursor);

    SeparationSettings settings;

    settings.tolerance = m_tolerance->value ();
    settings.quality = m_quality->value ();
    settings.fillGaps = m_fillGaps->value ();
    settings.smoothing = m_smoothing->value ();
    m_mask = separateForeground (m_image, m_canvas->marks (), settings);
    m_canvas->setShown (
	picture (m_view->currentIndex ()), m_view->currentIndex () == 0 || m_view->currentIndex () == 4
    );
    QApplication::restoreOverrideCursor ();
}

std::optional<ForegroundSeparationDialog::Result> ForegroundSeparationDialog::result () const {
    if (m_mask.alpha.empty () || *std::max_element (m_mask.alpha.begin (), m_mask.alpha.end ()) == 0) {
	return std::nullopt;
    }

    return Result { foregroundOf (m_image, m_mask), backgroundWithout (m_image, m_mask, m_transparent->isChecked ()) };
}
}
