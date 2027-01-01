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
#include <QLineF>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#include "EditorHelpers.h"

namespace Editor {
using namespace WallpaperEngine::Editor;

class MaskCanvas : public QWidget {
public:
    explicit MaskCanvas (QImage source) : m_source (std::move (source)) {
	m_marks = QImage (m_source.size (), QImage::Format_Grayscale8);
	m_marks.fill (0);
	m_underlap = QImage (m_source.size (), QImage::Format_Grayscale8);
	m_underlap.fill (0);
	m_shown = m_source;
	setMouseTracking (true);
	setFocusPolicy (Qt::StrongFocus);
	setMinimumSize (520, 380);
    }

    enum Mode { Brush, Polygon, Box, Points };

    std::function<void ()> strokeDone;
    int tool = 0;
    int brush = 30;
    Mode mode = Brush;
    std::vector<std::pair<QPointF, bool>> points;
    std::optional<QRectF> box;

    void closePolygon () {
	if (m_corners.size () >= 3) {
	    QPainter painter (&m_marks);
	    m_overlayStale = true;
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

    [[nodiscard]] std::vector<uint8_t> marks () const { return bytesIn (m_marks); }

    void setMarks (const std::vector<uint8_t>& marks) { fill (m_marks, marks); }

    // Puppet Sheet Creation's painted underlap (tools 3 paint, 4 erase): the least share of the layer behind
    [[nodiscard]] std::vector<uint8_t> underlapMarks () const { return bytesIn (m_underlap); }

    void strokeUnderlap (QPointF at, bool on, double radius) {
	QPainter painter (&m_underlap);
	m_overlayStale = true;

	painter.setRenderHint (QPainter::Antialiasing, false);
	painter.setPen (Qt::NoPen);
	painter.setBrush (on ? QColor (255, 255, 255) : QColor (0, 0, 0));
	painter.drawEllipse (at, radius, radius);
	update ();
    }

    void setUnderlapMarks (const std::vector<uint8_t>& marks) { fill (m_underlap, marks); }

    void clearMarks () {
	m_marks.fill (0);
	m_underlap.fill (0);
	m_overlayStale = true;
	points.clear ();
	box.reset ();
	update ();
    }

    void stroke (QPointF at, int mark, double radius) {
	QPainter painter (&m_marks);
	m_overlayStale = true;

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
	const QRectF box = area (); //-V688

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
	    if (std::exchange (m_overlayStale, false)) {
		m_overlay = QImage (m_source.size (), QImage::Format_ARGB32);
		m_overlay.fill (Qt::transparent);

		for (int y = 0; y < m_source.height (); y++) {
		    const uchar* line = m_marks.constScanLine (y);
		    auto* out = reinterpret_cast<QRgb*> (m_overlay.scanLine (y));

		    for (int x = 0; x < m_source.width (); x++) {
			if (line[x] == 1) {
			    out[x] = qRgba (40, 220, 90, 150);
			} else if (line[x] == 2) {
			    out[x] = qRgba (230, 60, 60, 150);
			} else if (m_underlap.constScanLine (y)[x] != 0) {
			    out[x] = qRgba (60, 120, 240, 130);
			}
		    }
		}
	    }

	    painter.drawImage (box, m_overlay);
	}

	const double shown = box.width () / m_source.width ();
	const auto onScreen = [&box, shown] (QPointF at) {
	    return QPointF (box.left () + at.x () * shown, box.top () + at.y () * shown);
	};

	if (const auto drawn
	    = m_dragging ? std::optional<QRectF> (QRectF (m_dragStart, m_dragEnd).normalized ()) : this->box) {
	    painter.setPen (QPen (QColor (250, 200, 40), 2, Qt::DashLine));
	    painter.setBrush (Qt::NoBrush);
	    painter.drawRect (QRectF (onScreen (drawn->topLeft ()), onScreen (drawn->bottomRight ())));
	}

	for (const auto& [at, foreground] : points) {
	    painter.setPen (QPen (Qt::white, 2));
	    painter.setBrush (foreground ? QColor (40, 220, 90) : QColor (230, 60, 60));
	    painter.drawEllipse (onScreen (at), 6, 6);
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

	if (m_hover && brushing ()) {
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

	if (brushing ()) {
	    m_painting = true;
	    m_paintedAt.reset ();
	    paintAt (event->position ());

	    return;
	}

	const QPointF at = pictureAt (event->position ());

	if (mode == Polygon) {
	    addCorner (at);

	    return;
	}

	if (mode == Box) {
	    m_dragging = true;
	    m_dragStart = m_dragEnd = at;
	    update ();

	    return;
	}

	if (tool == 2) {
	    const double reach = 12.0 * m_source.width () / area ().width ();
	    const auto near = std::find_if (points.begin (), points.end (), [&at, reach] (const auto& point) {
		return QLineF (point.first, at).length () <= reach;
	    });

	    if (near != points.end ()) {
		points.erase (near);
	    }
	} else {
	    points.emplace_back (at, tool == 0);
	}

	update ();

	if (strokeDone) {
	    strokeDone ();
	}
    }

    void mouseDoubleClickEvent (QMouseEvent* event) override {
	if (!brushing () && mode == Polygon && event->button () == Qt::LeftButton) {
	    closePolygon ();
	} else if (brushing ()) {
	    mousePressEvent (event);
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
	} else if (m_dragging) {
	    m_dragEnd = pictureAt (event->position ());
	    update ();
	} else {
	    update ();
	}
    }

    void mouseReleaseEvent (QMouseEvent* event) override {
	if (event->button () == Qt::LeftButton && m_dragging) {
	    m_dragging = false;

	    const QRectF drawn = QRectF (m_dragStart, m_dragEnd).normalized ();

	    if (drawn.width () >= 2 && drawn.height () >= 2) {
		box = drawn;
	    }

	    update ();

	    if (strokeDone) {
		strokeDone ();
	    }
	} else if (event->button () == Qt::LeftButton && m_painting) {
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
    // the underlap has no box, points or polygon, like in WE
    [[nodiscard]] bool brushing () const { return mode == Brush || tool >= 3; }

    [[nodiscard]] std::vector<uint8_t> bytesIn (const QImage& marks) const {
	std::vector<uint8_t> out (static_cast<size_t> (m_source.width ()) * m_source.height ());

	for (int y = 0; y < m_source.height (); y++) {
	    std::copy_n (
		marks.constScanLine (y), m_source.width (),
		out.begin () + static_cast<ptrdiff_t> (y) * m_source.width ()
	    );
	}

	return out;
    }

    void fill (QImage& marks, const std::vector<uint8_t>& bytes) {
	if (bytes.size () != static_cast<size_t> (m_source.width ()) * m_source.height ()) {
	    return;
	}

	for (int y = 0; y < m_source.height (); y++) {
	    std::copy_n (
		bytes.begin () + static_cast<ptrdiff_t> (y) * m_source.width (), m_source.width (), marks.scanLine (y)
	    );
	}

	m_overlayStale = true;
	update ();
    }

    [[nodiscard]] QPointF pictureAt (QPointF widgetPoint) const {
	const QRectF box = area (); //-V688
	const double scale = box.width () / m_source.width ();

	return { (widgetPoint.x () - box.left ()) / scale, (widgetPoint.y () - box.top ()) / scale };
    }

    void paintAt (QPointF widgetPoint) {
	const QPointF at = pictureAt (widgetPoint);
	const QPointF from = std::exchange (m_paintedAt, at).value_or (at);
	const double length = QLineF (from, at).length ();
	const int steps = std::max (1, static_cast<int> (std::ceil (length / std::max (1.0, brush * 0.4))));

	// a fast hand moves further than the brush is wide
	for (int step = 1; step <= steps; step++) {
	    const QPointF place = from + (at - from) * step / steps;

	    if (tool >= 3) {
		strokeUnderlap (place, tool == 3, brush);
	    } else {
		stroke (place, tool == 0 ? 1 : tool == 1 ? 2 : 0, brush);
	    }
	}
    }

    QImage m_source;
    QImage m_underlap;
    QImage m_marks;
    QImage m_shown;
    bool m_withMarks = true;
    bool m_painting = false;
    std::optional<QPointF> m_paintedAt;
    bool m_dragging = false;
    bool m_hover = false;
    QPointF m_dragStart;
    QPointF m_dragEnd;
    QPointF m_cursor;
    std::vector<QPointF> m_corners;
    QImage m_overlay;
    bool m_overlayStale = true;
};

namespace {
    QSlider* slider (int low, int high, int value) {
	auto* bar = new QSlider (Qt::Horizontal);

	bar->setRange (low, high);
	bar->setValue (value);

	return bar;
    }
}

ForegroundSeparationDialog::ForegroundSeparationDialog (
    const TextureImage& image, QWidget* parent, const QString& assets
) : QDialog (parent), m_image (image) {
    setWindowTitle ("Foreground Separation");

    if (!assets.isEmpty () && AiSeparation::available (assets.toStdString ())) {
	m_models = std::make_unique<AiSeparation> (assets.toStdString (), image);
    }

    m_canvas = new MaskCanvas (imageFromTexture (image));
    m_mask.width = image.width;
    m_mask.height = image.height;
    m_mask.alpha.assign (static_cast<size_t> (image.width) * image.height, 0);

    auto* layout = new QHBoxLayout (this);
    auto* side = new QVBoxLayout;
    auto* editingBox = new QGroupBox ("Editing");
    auto* editingLayout = new QHBoxLayout (editingBox);
    auto* boxMode = new QRadioButton ("Bounding Box");
    auto* brushMode = new QRadioButton ("Brush");
    auto* pointsMode = new QRadioButton ("Prompt Points");
    auto* polygonMode = new QRadioButton ("Polygon");

    m_modes = { brushMode, polygonMode, boxMode, pointsMode };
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

    polygonMode->setToolTip ("Click the corners, double click or press Return to fill the shape with the mark");

    if (m_models) {
	boxMode->setChecked (true);
	m_canvas->mode = MaskCanvas::Box;
	editingLayout->addWidget (boxMode);
	editingLayout->addWidget (brushMode);
	editingLayout->addWidget (pointsMode);
    } else {
	brushMode->setChecked (true);
	editingLayout->addWidget (brushMode);
	boxMode->hide ();
	pointsMode->hide ();
    }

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
    m_underlapPaint = new QRadioButton ("Paint Underlap");
    m_underlapErase = new QRadioButton ("Erase Underlap");
    m_underlapPaint->setVisible (false);
    m_underlapErase->setVisible (false);
    brushLayout->addWidget (m_underlapPaint);
    brushLayout->addWidget (m_underlapErase);

    for (const auto& [button, tool] : { std::pair { m_underlapPaint, 3 }, std::pair { m_underlapErase, 4 } }) {
	connect (button, &QRadioButton::toggled, this, [this, tool] (bool on) {
	    if (on) {
		m_canvas->tool = tool;
		m_canvas->cancelPolygon ();
	    }
	});
    }

    brushLayout->addWidget (new QLabel ("Brush size"));
    brushLayout->addWidget (m_brushSize);
    brushLayout->addWidget (reset);

    m_view = new QComboBox;
    m_view->addItems ({ "Original", "Foreground", "Foreground & Original", "Background", "Mask" });
    m_view->setCurrentIndex (4);
    m_maskOpacity = slider (0, 100, 100);
    viewLayout->addRow (m_view);
    viewLayout->addRow ("Mask opacity", m_maskOpacity);

    m_auto = new QCheckBox ("Auto Recalculate");
    m_auto->setChecked (true);

    if (m_models) {
	const AiSeparationSettings defaults;

	m_tolerance = slider (-20, 20, defaults.maskBias);
	m_fillGaps = slider (0, 100, defaults.fillGaps);
	m_smoothing = slider (0, 5, defaults.smoothing);
	m_influence = slider (0, 100, defaults.maskInfluence);
	m_detail = slider (-10, 10, defaults.detail);
	m_sensitivity = slider (0, 100, defaults.detailSensitivity);
	m_paintPrompts = new QCheckBox ("Generate prompt points from paint mask");
	m_paintPrompts->setChecked (defaults.automaticPrompts);
	m_influence->setToolTip (
	    "Controls how closely segmentation follows the painted mask. Lower values allow automatic edge detection; "
	    "higher values follow the paint more precisely."
	);
	m_detail->setToolTip (
	    "Controls how far image edges may refine the segmentation boundary. Negative values remove foreground "
	    "detail; positive values add it."
	);
	m_sensitivity->setToolTip (
	    "Controls how strongly lower-contrast image edges may adjust the segmentation boundary."
	);
	m_paintPrompts->setToolTip (
	    "Disable this to use the painted regions only as mask input and place all point prompts manually. A "
	    "foreground point or bounding box is then required."
	);
	tuneLayout->addRow ("Mask tolerance", m_tolerance);
	tuneLayout->addRow ("Fill gaps", m_fillGaps);
	tuneLayout->addRow ("Smoothing", m_smoothing);
	tuneLayout->addRow ("Paint mask influence", m_influence);
	tuneLayout->addRow ("Detail", m_detail);
	tuneLayout->addRow ("Edge sensitivity", m_sensitivity);
	tuneLayout->addRow (m_paintPrompts);
    } else {
	m_tolerance = slider (0, 100, 50);
	m_quality = slider (1, 5, 3);
	m_fillGaps = slider (0, 100, 0);
	m_smoothing = slider (0, 100, 0);
	m_quality->setToolTip (
	    "Higher values increase quality slightly but significantly increase time to recalculate."
	);
	tuneLayout->addRow ("Mask tolerance", m_tolerance);
	tuneLayout->addRow ("Quality level", m_quality);
	tuneLayout->addRow ("Fill gaps", m_fillGaps);
	tuneLayout->addRow ("Smoothing", m_smoothing);
    }

    tuneLayout->addRow (m_auto);
    tuneLayout->addRow (recalc);

    m_transparent = new QCheckBox ("Transparent background");
    m_underlapRow = new QWidget;

    {
	auto* row = new QHBoxLayout (m_underlapRow);

	m_underlap = new QSlider (Qt::Horizontal);
	m_underlap->setRange (0, 100);
	m_underlap->setValue (50);
	m_underlap->setToolTip ("How far the hidden part of the layer behind is rebuilt under the other one.");
	row->setContentsMargins (0, 0, 0, 0);
	row->addWidget (new QLabel ("Underlap amount"));
	row->addWidget (m_underlap, 1);
	m_underlapRow->setVisible (false);
    }

    if (m_models) {
	auto* hint = new QLabel (
	    "Draw a box around the object. Use the brush to mark missing foreground or unwanted background."
	);

	hint->setWordWrap (true);
	side->addWidget (hint);
    }

    side->addWidget (editingBox);
    side->addWidget (brushBox);
    side->addWidget (viewBox);
    side->addWidget (tuneBox);
    side->addWidget (m_transparent);
    side->addWidget (m_underlapRow);
    side->addStretch (1);
    side->addWidget (buttons);
    layout->addWidget (m_canvas, 1);
    layout->addLayout (side);

    const auto refresh = [this] { showPicture (); };
    const auto recalculateIfAuto = [this] {
	if (m_auto->isChecked ()) {
	    recalculate ();
	}
    };
    const auto labelTools = [foreground, background, erase, brushBox] (bool points) {
	brushBox->setTitle (points ? "Prompt Points" : "Brush");
	foreground->setText (points ? "Add Foreground Point" : "Mark Foreground");
	background->setText (points ? "Add Background Point" : "Mark Background");
	erase->setText (points ? "Remove Point" : "Erase");
    };

    connect (foreground, &QRadioButton::toggled, this, [this] (bool on) { m_canvas->tool = on ? 0 : m_canvas->tool; });
    connect (background, &QRadioButton::toggled, this, [this] (bool on) { m_canvas->tool = on ? 1 : m_canvas->tool; });
    connect (erase, &QRadioButton::toggled, this, [this] (bool on) { m_canvas->tool = on ? 2 : m_canvas->tool; });

    for (const auto& [button, mode] :
	 { std::pair { boxMode, MaskCanvas::Box }, std::pair { brushMode, MaskCanvas::Brush },
	   std::pair { pointsMode, MaskCanvas::Points }, std::pair { polygonMode, MaskCanvas::Polygon } }) {
	connect (button, &QRadioButton::toggled, this, [this, mode, labelTools] (bool on) {
	    if (!on) {
		return;
	    }

	    m_canvas->mode = mode;
	    m_canvas->cancelPolygon ();
	    labelTools (mode == MaskCanvas::Points);

	    if (mode == MaskCanvas::Polygon) {
		m_canvas->setFocus ();
	    }
	});
    }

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

    auto* settle = new QTimer (this);

    settle->setSingleShot (true);
    settle->setInterval (400);
    connect (settle, &QTimer::timeout, this, recalculateIfAuto);

    for (QSlider* bar : { m_tolerance, m_quality, m_fillGaps, m_smoothing, m_influence, m_detail, m_sensitivity }) {
	if (bar == nullptr) {
	    continue;
	}

	connect (bar, &QSlider::sliderReleased, this, recalculateIfAuto);
	// the keys and a click beside the handle move it without a release
	connect (bar, &QSlider::valueChanged, settle, [bar, settle] {
	    if (bar->hasFocus () && !bar->isSliderDown ()) {
		settle->start ();
	    }
	});
    }

    if (m_paintPrompts != nullptr) {
	connect (m_paintPrompts, &QCheckBox::toggled, this, recalculateIfAuto);
    }

    m_canvas->strokeDone = recalculateIfAuto;
    connect (buttons, &QDialogButtonBox::accepted, this, [this] {
	if (m_limb
	    || QMessageBox::question (
		   this, "Confirm Foreground Separation",
		   "The existing image layer will be replaced with the new background image and a new layer with the "
		   "foreground image will be added.\n\nDo you want to continue?"
	       ) == QMessageBox::Yes) {
	    accept ();
	}
    });
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize (1040, m_models ? 760 : 640);
    refresh ();
}

ForegroundSeparationDialog::~ForegroundSeparationDialog () = default;

void ForegroundSeparationDialog::showPicture () {
    const int view = m_view->currentIndex ();

    m_canvas->setShown (picture (view), view == 0 || view == 4);
}

QImage ForegroundSeparationDialog::picture (int mode) const {
    const QImage& original = m_canvas->source ();
    QImage out (original.size (), QImage::Format_RGBA8888);
    const double opacity = m_maskOpacity->value () / 100.0;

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

void ForegroundSeparationDialog::addPoint (QPointF at, bool foreground) {
    m_canvas->points.emplace_back (at, foreground);
    m_canvas->update ();
}

void ForegroundSeparationDialog::setBox (const QRectF& box) {
    m_canvas->box = box.normalized ();
    m_canvas->update ();
}

nlohmann::json ForegroundSeparationDialog::state () const {
    static constexpr std::array<const char*, 4> Names = { "brush", "polygon", "rectangle", "points" };
    const auto width = static_cast<double> (m_image.width), height = static_cast<double> (m_image.height);
    nlohmann::json made = { { "editMode", Names[static_cast<size_t> (m_canvas->mode)] } };

    if (m_canvas->mode == MaskCanvas::Polygon) {
	made["grabCut"] = false;
	made["polys"] = nlohmann::json::array ();
    }

    if (m_canvas->box) {
	made["box"] = { { "x0", m_canvas->box->left () / width },
			{ "y0", m_canvas->box->top () / height },
			{ "x1", m_canvas->box->right () / width },
			{ "y1", m_canvas->box->bottom () / height } };
    }

    if (!m_canvas->points.empty ()) {
	made["points"] = nlohmann::json::array ();

	for (const auto& [at, foreground] : m_canvas->points) {
	    made["points"].push_back (
		{ { "x", at.x () / width }, { "y", at.y () / height }, { "foreground", foreground } }
	    );
	}
    }

    return made;
}

void ForegroundSeparationDialog::loadState (
    const nlohmann::json& state, const SeparationMask& mask, const std::vector<uint8_t>& underlap,
    const std::vector<uint8_t>& marks
) {
    const auto width = static_cast<double> (m_image.width), height = static_cast<double> (m_image.height);
    const auto number = [] (const nlohmann::json& value, const char* key) {
	return value.contains (key) && value[key].is_number () ? value[key].get<double> () : 0.0;
    };

    if (!state.is_object ()) {
	return;
    }

    if (const auto box = state.find ("box"); box != state.end () && box->is_object ()) {
	setBox (QRectF (
	    QPointF (number (*box, "x0") * width, number (*box, "y0") * height),
	    QPointF (number (*box, "x1") * width, number (*box, "y1") * height)
	));
    }

    for (const auto& point : state.value ("points", nlohmann::json::array ())) {
	if (point.is_object () && point.contains ("x") && point.contains ("y")) {
	    addPoint (
		QPointF (number (point, "x") * width, number (point, "y") * height), point.value ("foreground", true)
	    );
	}
    }

    // WE's loadState: polygons pick the polygon mode, else the stored one, else a box picks the rectangle mode
    const std::string mode = state.contains ("polys")                   ? std::string ("polygon")
	: state.contains ("editMode") && state["editMode"].is_string () ? state["editMode"].get<std::string> ()
	: state.contains ("box")                                        ? std::string ("rectangle")
									: std::string ("brush");
    const int index = mode == "polygon" ? MaskCanvas::Polygon
	: mode == "rectangle"           ? MaskCanvas::Box
	: mode == "points"              ? MaskCanvas::Points
					: MaskCanvas::Brush;

    if (m_modes[static_cast<size_t> (index)] != nullptr && !m_modes[static_cast<size_t> (index)]->isHidden ()) {
	m_modes[static_cast<size_t> (index)]->setChecked (true);
    }

    if (mask.width == m_image.width && mask.height == m_image.height
	&& mask.alpha.size () == static_cast<size_t> (m_image.width) * m_image.height) {
	m_mask = mask;
    }

    m_canvas->setUnderlapMarks (underlap);
    m_canvas->setMarks (marks);
    showPicture ();
}

void ForegroundSeparationDialog::setSettings (const SeparationSettings& settings) {
    if (m_quality == nullptr) {
	return;
    }

    m_tolerance->setValue (settings.tolerance);
    m_quality->setValue (settings.quality);
    m_fillGaps->setValue (settings.fillGaps);
    m_smoothing->setValue (settings.smoothing);
}

void ForegroundSeparationDialog::setModelSettings (const AiSeparationSettings& settings) {
    if (m_influence == nullptr) {
	return;
    }

    m_tolerance->setValue (settings.maskBias);
    m_fillGaps->setValue (settings.fillGaps);
    m_smoothing->setValue (settings.smoothing);
    m_influence->setValue (settings.maskInfluence);
    m_detail->setValue (settings.detail);
    m_sensitivity->setValue (settings.detailSensitivity);
    m_paintPrompts->setChecked (settings.automaticPrompts);
}

AiSeparationSettings ForegroundSeparationDialog::modelSettings () const {
    AiSeparationSettings settings;

    settings.maskBias = m_tolerance->value ();
    settings.fillGaps = m_fillGaps->value ();
    settings.smoothing = m_smoothing->value ();
    settings.maskInfluence = m_influence->value ();
    settings.detail = m_detail->value ();
    settings.detailSensitivity = m_sensitivity->value ();
    settings.automaticPrompts = m_paintPrompts->isChecked ();
    settings.sheet = m_sheet.has_value ();

    return settings;
}

void ForegroundSeparationDialog::recalculate () {
    QApplication::setOverrideCursor (Qt::WaitCursor);

    if (m_models) {
	const auto width = static_cast<float> (m_image.width), height = static_cast<float> (m_image.height);
	std::vector<SeparationPoint> points;
	std::optional<SeparationBox> box;

	points.reserve (m_canvas->points.size ());
	for (const auto& [at, foreground] : m_canvas->points) {
	    points.push_back (
		{ static_cast<float> (at.x ()) / width, static_cast<float> (at.y ()) / height, foreground }
	    );
	}

	if (m_canvas->box) {
	    box = SeparationBox { static_cast<float> (m_canvas->box->left ()) / width,
				  static_cast<float> (m_canvas->box->top ()) / height,
				  static_cast<float> (m_canvas->box->right ()) / width,
				  static_cast<float> (m_canvas->box->bottom ()) / height };
	}

	try {
	    m_mask = m_models->separate (m_canvas->marks (), points, box, modelSettings ());
	} catch (const std::exception& failure) {
	    QApplication::restoreOverrideCursor ();
	    QMessageBox::warning (
		this, "Foreground Separation", QString ("The models failed: %1").arg (failure.what ())
	    );

	    return;
	}
    } else {
	SeparationSettings settings;

	settings.tolerance = m_tolerance->value ();
	settings.quality = m_quality->value ();
	settings.fillGaps = m_fillGaps->value ();
	settings.smoothing = m_smoothing->value ();
	m_mask = separateForeground (m_image, m_canvas->marks (), settings);
    }

    showPicture ();
    QApplication::restoreOverrideCursor ();
}

void ForegroundSeparationDialog::setSheet (bool backgroundLimb) {
    m_limb = true;

    if (!m_models) {
	return;
    }

    m_sheet = SheetSettings { m_underlap->value (), backgroundLimb, true };
    m_transparent->setChecked (true);
    m_transparent->setVisible (false);
    m_underlapRow->setVisible (true);
    m_underlapPaint->setVisible (true);
    m_underlapErase->setVisible (true);

    // WE's sheet defaults: mask bias 1 instead of -1
    m_tolerance->setValue (1);
}

std::vector<uint8_t> ForegroundSeparationDialog::marks () const { return m_canvas->marks (); }

std::vector<uint8_t> ForegroundSeparationDialog::underlapMarks () const { return m_canvas->underlapMarks (); }

void ForegroundSeparationDialog::setUnderlapAmount (int amount) { m_underlap->setValue (std::clamp (amount, 0, 100)); }

int ForegroundSeparationDialog::underlapAmount () const { return m_underlap->value (); }

std::optional<SheetLayers> ForegroundSeparationDialog::sheetResult () const {
    if (!m_models || !m_sheet || m_mask.alpha.empty ()
	|| *std::max_element (m_mask.alpha.begin (), m_mask.alpha.end ()) == 0) {
	return std::nullopt;
    }

    QApplication::setOverrideCursor (Qt::WaitCursor);

    try {
	SheetSettings settings = *m_sheet;

	settings.underlapAmount = m_underlap->value ();

	SheetLayers made = m_models->sheetLayers (m_mask, m_canvas->underlapMarks (), settings);

	QApplication::restoreOverrideCursor ();

	return made;
    } catch (const std::exception&) {
	QApplication::restoreOverrideCursor ();

	return std::nullopt;
    }
}

std::optional<ForegroundSeparationDialog::Result> ForegroundSeparationDialog::result () const {
    if (m_mask.alpha.empty () || *std::max_element (m_mask.alpha.begin (), m_mask.alpha.end ()) == 0) {
	return std::nullopt;
    }

    if (const auto layers = sheetResult ()) {
	return Result { layers->foreground, layers->background };
    }

    if (m_models && !m_transparent->isChecked ()) {
	QApplication::setOverrideCursor (Qt::WaitCursor);

	try {
	    Result made { foregroundOf (m_image, m_mask), m_models->background (m_mask) };

	    QApplication::restoreOverrideCursor ();

	    return made;
	} catch (const std::exception&) {
	    QApplication::restoreOverrideCursor ();
	}
    }

    return Result { foregroundOf (m_image, m_mask), backgroundWithout (m_image, m_mask, m_transparent->isChecked ()) };
}
}
