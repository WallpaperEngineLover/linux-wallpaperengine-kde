#include "AppearancesDialog.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "TopologyDialog.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"

using nlohmann::json;
namespace Edit = WallpaperEngine::Editor::AppearanceEdit;
namespace PuppetMesh = WallpaperEngine::Editor::PuppetMesh;
using WallpaperEngine::Editor::PuppetAppearances::Sheet;

namespace Editor {
namespace {
    QLabel* help (const QString& text) {
	auto* label = new QLabel (text);

	label->setWordWrap (true);
	label->setStyleSheet ("color: #9aa0ab;");

	return label;
    }

    QImage cutOut (const QImage& picture, const Sheet& sheet, const std::vector<uint32_t>& shapes) {
	QImage cut = picture.convertToFormat (QImage::Format_RGBA8888);

	for (int y = 0; y < cut.height (); y++) {
	    auto* row = reinterpret_cast<QRgb*> (cut.scanLine (y));

	    for (int x = 0; x < cut.width (); x++) {
		const uint32_t label = sheet.labels[static_cast<size_t> (y) * static_cast<size_t> (sheet.width) + x];

		if (label == 0 || std::ranges::find (shapes, label) == shapes.end ()) {
		    row[x] = 0;
		}
	    }
	}

	return cut;
    }

    QPointF offsetOf (const json& entry) {
	const QStringList parts
	    = QString::fromStdString (WallpaperEngine::Editor::stringField (entry, "offset", "0 0")).split (' ');

	return { parts.value (0).toDouble (), parts.value (1).toDouble () };
    }

    uint64_t idOf (const json& object, const char* key = "id") {
	return object.contains (key) && object[key].is_number_integer () ? object[key].get<uint64_t> () : 0;
    }
}

class SheetCanvas : public QWidget {
public:
    SheetCanvas (QImage picture, const Sheet& sheet) : m_picture (std::move (picture)), m_sheet (sheet) {
	setMouseTracking (true);
	setMinimumSize (420, 240);
    }

    std::vector<uint32_t> selected;
    std::function<void ()> changed;

protected:
    void paintEvent (QPaintEvent* /*event*/) override {
	QPainter painter (this);
	const QRectF area = place ();

	painter.fillRect (rect (), QColor (20, 22, 26));
	painter.setRenderHint (QPainter::SmoothPixmapTransform);
	painter.drawImage (area, m_picture);

	const double scale = area.width () / std::max (1, m_picture.width ());

	for (size_t i = 0; i < m_sheet.shapes.size (); i++) {
	    const auto label = static_cast<uint32_t> (i + 1);
	    const bool chosen = std::ranges::find (selected, label) != selected.end ();

	    if (!chosen && label != m_hovered) {
		continue;
	    }

	    const auto& shape = m_sheet.shapes[i];
	    const QRectF box (
		area.x () + shape.x * scale, area.y () + shape.y * scale, shape.width * scale, shape.height * scale
	    );

	    painter.setPen (QPen (chosen ? QColor (80, 200, 255) : QColor (255, 210, 80), 2));
	    painter.setBrush (chosen ? QColor (80, 200, 255, 50) : QColor (255, 210, 80, 40));
	    painter.drawRect (box);
	}
    }

    void mouseMoveEvent (QMouseEvent* event) override {
	const uint32_t label = labelAt (event->position ());

	if (label != m_hovered) {
	    m_hovered = label;
	    update ();
	}
    }

    void leaveEvent (QEvent* /*event*/) override {
	m_hovered = 0;
	update ();
    }

    void mousePressEvent (QMouseEvent* event) override {
	const uint32_t label = labelAt (event->position ());

	if (event->button () != Qt::LeftButton) {
	    return;
	}

	if (!(event->modifiers () & Qt::ShiftModifier)) {
	    selected.clear ();
	}

	if (const auto found = std::ranges::find (selected, label); found != selected.end ()) {
	    selected.erase (found);
	} else if (label != 0) {
	    selected.push_back (label);
	}

	update ();

	if (changed) {
	    changed ();
	}
    }

private:
    [[nodiscard]] QRectF place () const {
	const QSizeF size = QSizeF (m_picture.size ()).scaled (this->size (), Qt::KeepAspectRatio);

	return { QPointF ((width () - size.width ()) / 2.0, (height () - size.height ()) / 2.0), size };
    }

    [[nodiscard]] uint32_t labelAt (QPointF at) const {
	const QRectF area = place ();
	const double scale = area.width () / std::max (1, m_picture.width ());
	const int x = static_cast<int> (std::floor ((at.x () - area.x ()) / scale));
	const int y = static_cast<int> (std::floor ((at.y () - area.y ()) / scale));

	return x < 0 || y < 0 || x >= m_sheet.width || y >= m_sheet.height
	    ? 0
	    : m_sheet.labels[static_cast<size_t> (y) * static_cast<size_t> (m_sheet.width) + static_cast<size_t> (x)];
    }

    QImage m_picture;
    const Sheet& m_sheet;
    uint32_t m_hovered = 0;
};

class AlignmentCanvas : public QWidget {
public:
    AlignmentCanvas () { setMinimumSize (420, 200); }

    struct Layer {
	QImage picture;
	QPointF offset;
    };

    std::function<void (double, double)> moved;

    void showMesh (std::vector<QPolygonF> triangles) {
	m_triangles = std::move (triangles);
	update ();
    }

    void show (const Layer& reference, const Layer& drawing, QRectF area, QPointF alignment, bool movable) {
	m_reference = reference;
	m_drawing = drawing;
	m_alignment = alignment;
	m_movable = movable;

	if (m_area.isNull ()) {
	    m_area = area;
	}

	update ();
    }

    void resetView () {
	m_area = QRectF ();
	m_zoom = 1.0;
	m_pan = QPointF ();
    }

protected:
    void paintEvent (QPaintEvent* /*event*/) override {
	QPainter painter (this);

	painter.fillRect (rect (), QColor (20, 22, 26));

	if (m_area.isNull ()) {
	    return;
	}

	const double scale = this->scale ();

	painter.setRenderHint (QPainter::SmoothPixmapTransform);
	painter.translate (QPointF (width () / 2.0, height () / 2.0) + m_pan);
	painter.scale (scale, scale);
	painter.translate (-m_area.center ());
	painter.setOpacity (0.25);
	painter.drawImage (-m_reference.offset, m_reference.picture);
	painter.setOpacity (1.0);
	painter.drawImage (-m_drawing.offset, m_drawing.picture);

	QPen pen (QColor (80, 150, 255));

	pen.setCosmetic (true);
	painter.setRenderHint (QPainter::Antialiasing);
	painter.setPen (pen);
	painter.setBrush (Qt::NoBrush);

	for (const QPolygonF& triangle : m_triangles) {
	    painter.drawPolygon (triangle);
	}
    }

    void mousePressEvent (QMouseEvent* event) override {
	m_from = event->position ();
	m_startPan = m_pan;
	m_startAlignment = m_alignment;
	m_dragging = false;
    }

    void mouseMoveEvent (QMouseEvent* event) override {
	const QPointF way = event->position () - m_from;

	// one pixel here can be ten on a large sheet
	m_dragging = m_dragging || way.manhattanLength () >= 4.0;

	if (event->buttons () & Qt::RightButton) {
	    m_pan = m_startPan + way;
	    update ();
	} else if ((event->buttons () & Qt::LeftButton) && m_dragging && m_movable && moved) {
	    moved (
		std::round (m_startAlignment.x () + way.x () / scale ()),
		std::round (m_startAlignment.y () + way.y () / scale ())
	    );
	}
    }

    void wheelEvent (QWheelEvent* event) override {
	m_zoom = std::clamp (m_zoom * wheelZoom (*event, 1.1), 0.1, 10.0);
	update ();
	event->accept ();
    }

private:
    [[nodiscard]] double scale () const {
	const double fit = std::min (width () / (m_area.width () + 16.0), height () / (m_area.height () + 16.0));

	return m_zoom * fit;
    }

    Layer m_reference;
    Layer m_drawing;
    std::vector<QPolygonF> m_triangles;
    QRectF m_area;
    QPointF m_alignment;
    bool m_movable = false;
    bool m_dragging = false;
    double m_zoom = 1.0;
    QPointF m_pan;
    QPointF m_from;
    QPointF m_startPan;
    QPointF m_startAlignment;
};

AppearancesDialog::AppearancesDialog (
    const WallpaperEngine::Editor::TextureImage& image, const Setup& start, int clipFrames, QWidget* parent
) :
    QDialog (parent), m_mesh (start.mesh), m_groups (start.groups.is_array () ? start.groups : json::array ()),
    m_selections (Edit::selectionsFor (start.selections, m_groups)) {
    const std::vector<uint8_t> alpha = WallpaperEngine::Editor::sheetAlpha (image);

    m_sheet = WallpaperEngine::Editor::PuppetAppearances::shapesOf ({ image.width, image.height, alpha.data () });
    m_picture = imageFromTexture (image);
    m_canvas = new SheetCanvas (m_picture, m_sheet);
    m_alignment = new AlignmentCanvas;
    setWindowTitle ("Appearances");
    stayOnReturn (this);

    auto* side = new QVBoxLayout;

    side->addWidget (help (
	"Click a shape to select it. Shift-click to add or remove shapes, then create a part or add an appearance. "
	"Leave transparent space around each drawing."
    ));
    side->addWidget (help (
	QString ("Source sheet: %1 x %2 pixels. Larger sheets use more memory and take longer to process effects.")
	    .arg (m_sheet.width)
	    .arg (m_sheet.height)
    ));
    m_count = help ({});
    side->addWidget (m_count);
    buildGroupControls (side);
    buildAppearanceControls (side);
    buildKeyControls (side, clipFrames);
    m_frames->setValue (clipFrames > 0 ? clipFrames : start.frames);
    side->addStretch (1);

    auto* scroll = sidePanel (side);

    scroll->setMinimumWidth (320);

    auto* pictures = new QVBoxLayout;
    auto* body = new QHBoxLayout;
    auto* layout = new QVBoxLayout (this);
    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    m_warning = new QLabel;
    m_warning->setWordWrap (true);
    m_warning->setStyleSheet ("color: #e0a030;");
    pictures->addWidget (m_canvas, 1);
    pictures->addWidget (m_alignment, 1);
    body->addWidget (scroll);
    body->addLayout (pictures, 1);
    layout->addLayout (body, 1);
    layout->addWidget (m_warning);
    layout->addWidget (buttons);
    connect (buttons, &QDialogButtonBox::accepted, this, &AppearancesDialog::save);
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    m_canvas->changed = [this] { refresh (); };
    m_alignment->moved = [this] (double x, double y) { alignAppearance (x, y); };
    fillGroups ();
    selectGroup (m_groups.empty () ? -1 : 0);
    resize (980, 720);
}

void AppearancesDialog::buildGroupControls (QVBoxLayout* side) {
    m_create = new QPushButton ("Create appearance group from selection");
    m_groupList = new QListWidget;
    m_groupList->setMaximumHeight (90);
    side->addWidget (m_create);
    side->addWidget (m_groupList);
    m_groupBox = new QWidget;

    auto* box = new QVBoxLayout (m_groupBox);
    auto* remove = new QPushButton ("Remove appearance group");

    box->setContentsMargins (0, 0, 0, 0);
    m_groupName = new QLineEdit;
    m_mode = new QComboBox;
    m_mode->addItem ("Shared mesh (UV)", "uv");
    m_mode->addItem ("Separate meshes", "mesh");
    m_modeHelp = help ({});
    box->addWidget (new QLabel ("Name"));
    box->addWidget (m_groupName);
    box->addWidget (remove);
    box->addWidget (new QLabel ("Geometry"));
    box->addWidget (m_mode);
    box->addWidget (m_modeHelp);
    buildIslandControls (box);
    side->addWidget (m_groupBox);

    connect (m_create, &QPushButton::clicked, this, &AppearancesDialog::createGroup);
    connect (remove, &QPushButton::clicked, this, &AppearancesDialog::removeGroup);
    connect (m_groupList, &QListWidget::currentRowChanged, this, [this] (int row) {
	if (!m_filling) {
	    selectGroup (row);
	}
    });
    connect (m_groupName, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (group () != nullptr) {
	    (*group ())["name"] = text.toStdString ();
	    fillGroups ();
	}
    });
    connect (m_mode, &QComboBox::activated, this, [this] (int index) {
	// the same one again keeps the pieces that were picked by hand
	if (group () != nullptr
	    && (index == 1) != (WallpaperEngine::Editor::stringField (*group (), "type") == "mesh")) {
	    (*group ())["type"] = m_mode->itemData (index).toString ().toStdString ();
	    group ()->erase (PuppetMesh::PICKED);
	    refresh ();
	}
    });
}

void AppearancesDialog::buildIslandControls (QVBoxLayout* box) {
    m_islandBox = new QWidget;

    auto* rows = new QVBoxLayout (m_islandBox);

    rows->setContentsMargins (0, 0, 0, 0);
    m_shared = new QListWidget;
    m_source = new QListWidget;
    m_sourceHelp = help (
	"Source-only geometry will no longer be visible or work as a clipping mask. Check any parts that use it as a "
	"mask."
    );
    m_automatic = new QPushButton ("Find from artwork");

    for (const auto& [list, title] : { std::pair { m_shared, "Shared geometry" },
				       std::pair { m_source, "Convert geometry to source-only artwork" } }) {
	list->setMaximumHeight (90);
	rows->addWidget (new QLabel (title));
	rows->addWidget (list);
	connect (list, &QListWidget::itemChanged, this, [this, list] (QListWidgetItem* item) {
	    if (!m_filling) {
		pickIsland (item->data (Qt::UserRole).toInt (), list == m_source, item->checkState () == Qt::Checked);
	    }
	});
    }

    rows->addWidget (m_sourceHelp);
    rows->addWidget (m_automatic);
    box->addWidget (m_islandBox);
    connect (m_automatic, &QPushButton::clicked, this, [this] {
	if (group () != nullptr) {
	    group ()->erase (PuppetMesh::PICKED);
	    refresh ();
	}
    });
}

void AppearancesDialog::pickIsland (int island, bool source, bool on) {
    if (group () == nullptr || m_mesh.empty ()) {
	return;
    }

    const json found = PuppetMesh::withIslands (json::array ({ *group () }), m_mesh, m_sheet)[0];
    auto shared = found["vertexislands"].get<std::set<int>> ();
    auto sources = found["sourceislands"].get<std::set<int>> ();

    // a piece can not be both, the compiler refuses that
    shared.erase (island);
    sources.erase (island);

    if (on) {
	(source ? sources : shared).insert (island);
    }

    PuppetMesh::pickIslands (*group (), shared, sources, m_mesh);
    refresh ();
}

void AppearancesDialog::showIslands () {
    std::vector<QPolygonF> lines;

    m_islandBox->setVisible (false);

    if (m_mesh.empty ()) {
	m_alignment->showMesh ({});

	return;
    }

    const bool separate = WallpaperEngine::Editor::stringField (*group (), "type") == "mesh";
    const auto [piece, count] = PuppetMesh::pieces (m_mesh);
    const json found = PuppetMesh::withIslands (json::array ({ *group () }), m_mesh, m_sheet)[0];
    const auto shown = (separate ? found["appearances"][static_cast<size_t> (m_appearance)] : found)["vertexislands"]
			   .get<std::set<int>> ();
    const auto sources = found["sourceislands"].get<std::set<int>> ();

    for (const auto& face : PuppetMesh::triangles (m_mesh)) {
	if (!shown.contains (PuppetMesh::FIRST_ISLAND + piece[face[0]])) {
	    continue;
	}

	QPolygonF triangle;

	for (const uint32_t point : face) {
	    const auto [x, y] = m_mesh.points[point];

	    triangle << QPointF (x + m_sheet.width / 2.0, m_sheet.height / 2.0 - y);
	}

	lines.push_back (separate ? triangle.translated (-offsetOf (*appearance ())) : triangle);
    }

    m_alignment->showMesh (std::move (lines));
    m_islandBox->setVisible (!separate);
    m_sourceHelp->setVisible (!sources.empty ());
    m_automatic->setEnabled (group ()->contains (PuppetMesh::PICKED));
    m_filling = true;

    for (const auto& [list, chosen] : { std::pair { m_shared, &shown }, std::pair { m_source, &sources } }) {
	while (list->count () < count) {
	    const int k = list->count ();
	    auto* item = new QListWidgetItem (QString ("Mesh %1").arg (k + 1));

	    item->setData (Qt::UserRole, PuppetMesh::FIRST_ISLAND + k);
	    list->addItem (item);
	}

	for (int k = 0; k < count; k++) {
	    list->item (k)->setCheckState (
		chosen->contains (PuppetMesh::FIRST_ISLAND + k) ? Qt::Checked : Qt::Unchecked
	    );
	}
    }

    m_filling = false;
}

void AppearancesDialog::buildAppearanceControls (QVBoxLayout* side) {
    m_appearanceBox = new QWidget;

    auto* box = new QVBoxLayout (m_appearanceBox);
    auto* row = new QHBoxLayout;
    auto* place = new QHBoxLayout;
    auto* standard = new QPushButton ("Set as default");
    auto* resetView = new QPushButton ("Reset zoom");

    box->setContentsMargins (0, 0, 0, 0);
    m_add = new QPushButton ("Add appearance from selection");
    m_appearanceList = new QListWidget;
    m_appearanceList->setMaximumHeight (110);
    m_appearanceName = new QLineEdit;
    m_remove = new QPushButton ("Remove");
    m_replace = new QPushButton ("Replace with selected shapes");
    m_resetAlignment = new QPushButton ("Reset alignment");
    m_alignX = new QDoubleSpinBox;
    m_alignY = new QDoubleSpinBox;

    for (auto* number : { m_alignX, m_alignY }) {
	number->setRange (-16384.0, 16384.0);
	number->setDecimals (2);
	place->addWidget (number);
	connect (number, &QDoubleSpinBox::valueChanged, this, [this] {
	    if (!m_filling && appearance () != nullptr) {
		const auto [x, y] = Edit::alignment (*group (), *appearance (), m_sheet);

		alignAppearance (enteredNumber (m_alignX, x), enteredNumber (m_alignY, y));
	    }
	});
    }

    row->addWidget (standard);
    row->addWidget (m_remove);
    box->addWidget (m_add);
    box->addWidget (m_appearanceList);
    box->addWidget (new QLabel ("Name"));
    box->addWidget (m_appearanceName);
    box->addLayout (row);
    box->addWidget (m_replace);
    box->addWidget (new QLabel ("Alignment (pixels)"));
    box->addLayout (place);
    box->addWidget (m_resetAlignment);
    box->addWidget (resetView);
    box->addWidget (
	help ("Drag to align the appearance with the faint reference. Right-drag to pan and scroll to zoom.")
    );
    side->addWidget (m_appearanceBox);

    connect (m_add, &QPushButton::clicked, this, &AppearancesDialog::addAppearance);
    connect (m_remove, &QPushButton::clicked, this, &AppearancesDialog::removeAppearance);
    connect (m_resetAlignment, &QPushButton::clicked, this, [this] { alignAppearance (0.0, 0.0); });
    connect (resetView, &QPushButton::clicked, this, [this] {
	m_alignment->resetView ();
	refresh ();
    });
    connect (standard, &QPushButton::clicked, this, [this] {
	if (appearance () != nullptr) {
	    (*group ())["default"] = (*appearance ())["id"];
	    fillAppearances ();
	}
    });
    connect (m_replace, &QPushButton::clicked, this, [this] {
	if (appearance () != nullptr && !m_canvas->selected.empty ()) {
	    Edit::replaceShapes (*appearance (), m_canvas->selected, m_sheet);
	    m_alignment->resetView ();
	    refresh ();
	}
    });
    connect (m_appearanceList, &QListWidget::currentRowChanged, this, [this] (int index) {
	if (!m_filling) {
	    selectAppearance (index);
	}
    });
    connect (m_appearanceName, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (appearance () != nullptr) {
	    (*appearance ())["name"] = text.toStdString ();
	    fillAppearances ();
	    fillKeys ();
	}
    });
}

void AppearancesDialog::buildKeyControls (QVBoxLayout* side, int clipFrames) {
    m_keyBox = new QWidget;

    auto* box = new QVBoxLayout (m_keyBox);
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton ("Add Key");
    auto* remove = new QPushButton ("Remove Key");
    auto* length = new QHBoxLayout;

    box->setContentsMargins (0, 0, 0, 0);
    m_keys = new QTableWidget (0, 2);
    m_keys->setHorizontalHeaderLabels ({ "Frame", "Appearance" });
    m_keys->horizontalHeader ()->setStretchLastSection (true);
    m_keys->verticalHeader ()->hide ();
    m_keys->setMaximumHeight (150);
    m_frames = new QSpinBox;
    m_frames->setRange (1, 100000);
    m_frames->setEnabled (clipFrames == 0);
    length->addWidget (new QLabel ("Length (frames)"), 1);
    length->addWidget (m_frames);
    row->addWidget (add);
    row->addWidget (remove);
    box->addWidget (formHeading ("Timeline"));
    box->addWidget (help ("Shows the chosen appearance from this frame on (30 frames per second, looping)."));
    box->addLayout (length);
    box->addWidget (m_keys);
    box->addLayout (row);
    side->addWidget (m_keyBox);

    connect (add, &QPushButton::clicked, this, [this] {
	int next = 0;

	for (const auto& key : track ()) {
	    next = std::max (next, key["frame"].get<int> () + 10);
	}

	const auto taken = [this] (int frame) {
	    return std::ranges::any_of (track (), [frame] (const json& key) { return key["frame"] == frame; });
	};

	next = std::min (next, m_frames->value ());

	while (next >= 0 && taken (next)) {
	    next--;
	}

	if (next >= 0) {
	    setKey (next, std::max (0, m_appearance));
	}
    });
    connect (remove, &QPushButton::clicked, this, [this] {
	json& keys = track ();

	if (const int at = m_keys->currentRow (); at >= 0 && static_cast<size_t> (at) < keys.size ()) {
	    keys.erase (keys.begin () + at);
	    fillKeys ();
	}
    });
}

json* AppearancesDialog::group () {
    return m_group >= 0 && static_cast<size_t> (m_group) < m_groups.size () ? &m_groups[static_cast<size_t> (m_group)]
									    : nullptr;
}

json* AppearancesDialog::appearance () {
    json* owner = group ();

    return owner != nullptr && m_appearance >= 0 && static_cast<size_t> (m_appearance) < (*owner)["appearances"].size ()
	? &(*owner)["appearances"][static_cast<size_t> (m_appearance)]
	: nullptr;
}

bool AppearancesDialog::onReference () {
    return appearance () != nullptr && idOf (*appearance ()) == idOf (*group (), "reference");
}

json& AppearancesDialog::track () {
    static json none;

    if (group () == nullptr) {
	none = json::array ();

	return none;
    }

    const uint64_t id = idOf (*group ());

    for (json& entry : m_selections) {
	if (idOf (entry) == id && entry["animation"].is_array ()) {
	    return entry["animation"];
	}
    }

    m_selections.push_back ({ { "id", id }, { "animation", json::array () } });

    return m_selections.back ()["animation"];
}

void AppearancesDialog::selectShapes (const std::vector<uint32_t>& shapes) {
    m_canvas->selected = shapes;
    m_canvas->update ();
    refresh ();
}

bool AppearancesDialog::createGroup () {
    const int made = Edit::addGroup (
	m_groups, m_canvas->selected, m_sheet, "Limb " + std::to_string (m_groups.size () + 1), "Reference", m_usedId
    );

    if (made >= 0) {
	fillGroups ();
	selectGroup (made);
    }

    return made >= 0;
}

bool AppearancesDialog::addAppearance () {
    if (group () == nullptr) {
	return false;
    }

    const int made = Edit::addAppearance (
	m_groups, static_cast<size_t> (m_group), m_canvas->selected, m_sheet,
	"Appearance " + std::to_string ((*group ())["appearances"].size () + 1), m_usedId
    );

    if (made >= 0) {
	selectAppearance (made);
    }

    return made >= 0;
}

void AppearancesDialog::removeGroup () {
    if (group () == nullptr) {
	return;
    }

    m_usedId = std::max (m_usedId, Edit::highestId (m_groups));
    m_groups.erase (m_groups.begin () + m_group);
    m_selections = Edit::selectionsFor (m_selections, m_groups);
    fillGroups ();
    selectGroup (m_groups.empty () ? -1 : 0);
}

void AppearancesDialog::removeAppearance () {
    m_usedId = std::max (m_usedId, Edit::highestId (m_groups));

    if (group () != nullptr && Edit::removeAppearance (*group (), static_cast<size_t> (std::max (0, m_appearance)))) {
	m_selections = Edit::selectionsFor (m_selections, m_groups);
	selectAppearance (0);
    }
}

void AppearancesDialog::selectGroup (int index) {
    m_group = index;
    m_alignment->resetView ();

    int shown = 0;

    if (group () != nullptr) {
	const json& list = (*group ())["appearances"];

	for (size_t i = 0; i < list.size (); i++) {
	    if (idOf (list[i]) == idOf (*group (), "default")) {
		shown = static_cast<int> (i);
	    }
	}
    }

    m_filling = true;
    m_groupList->setCurrentRow (index);
    m_filling = false;
    selectAppearance (group () != nullptr ? shown : -1);
}

void AppearancesDialog::selectAppearance (int index) {
    m_appearance = index;

    if (appearance () != nullptr) {
	m_canvas->selected = Edit::shapesOf (*appearance (), m_sheet);
	m_canvas->update ();
    }

    fillAppearances ();
    fillKeys ();
    refresh ();
}

void AppearancesDialog::alignAppearance (double x, double y) {
    if (appearance () != nullptr) {
	Edit::align (*group (), *appearance (), m_sheet, x, y);
	refresh ();
    }
}

void AppearancesDialog::setKey (int frame, int index) {
    if (group () == nullptr || index < 0 || static_cast<size_t> (index) >= (*group ())["appearances"].size ()) {
	return;
    }

    json& keys = track ();
    const json value = (*group ())["appearances"][static_cast<size_t> (index)]["id"];
    const auto at = std::ranges::find_if (keys, [frame] (const json& key) { return key["frame"] >= frame; });

    if (at != keys.end () && (*at)["frame"] == frame) {
	(*at)["value"] = value;
    } else {
	keys.insert (at, json { { "frame", frame }, { "value", value } });
    }

    fillKeys ();
}

void AppearancesDialog::fillGroups () {
    const auto bad = Edit::unresolved (m_groups, m_sheet);

    m_filling = true;
    m_groupList->clear ();

    for (const auto& entry : m_groups) {
	const bool broken = std::ranges::any_of (entry["appearances"], [&bad] (const json& one) {
	    return bad.contains (idOf (one));
	});

	m_groupList->addItem (
	    QString::fromStdString (WallpaperEngine::Editor::stringField (entry, "name")) + (broken ? "  (!)" : "")
	);
    }

    m_groupList->setCurrentRow (m_group);
    m_filling = false;
}

void AppearancesDialog::fillAppearances () {
    const auto bad = Edit::unresolved (m_groups, m_sheet);

    m_filling = true;
    m_appearanceList->clear ();

    if (group () != nullptr) {
	for (const auto& entry : (*group ())["appearances"]) {
	    const bool standard = idOf (entry) == idOf (*group (), "default");

	    m_appearanceList->addItem (
		QString::fromStdString (WallpaperEngine::Editor::stringField (entry, "name"))
		+ (standard ? QString::fromUtf8 ("  \xe2\x98\x85") : QString ())
		+ (bad.contains (idOf (entry)) ? "  (!)" : "")
	    );
	}
    }

    m_appearanceList->setCurrentRow (m_appearance);
    m_filling = false;
}

void AppearancesDialog::fillKeys () {
    m_keys->setRowCount (0);

    if (group () == nullptr) {
	return;
    }

    const json& keys = track ();
    const json& list = (*group ())["appearances"];

    for (size_t i = 0; i < keys.size (); i++) {
	const int row = static_cast<int> (i);
	auto* frame = new QSpinBox;
	auto* choice = new QComboBox;

	frame->setRange (0, 100000);
	frame->setValue (keys[i]["frame"].get<int> ());
	frame->setKeyboardTracking (false);

	for (size_t k = 0; k < list.size (); k++) {
	    choice->addItem (QString::fromStdString (WallpaperEngine::Editor::stringField (list[k], "name")));

	    if (list[k]["id"] == keys[i]["value"]) {
		choice->setCurrentIndex (static_cast<int> (k));
	    }
	}

	m_keys->insertRow (row);
	m_keys->setCellWidget (row, 0, frame);
	m_keys->setCellWidget (row, 1, choice);
	connect (frame, &QSpinBox::editingFinished, this, [this, i, frame] {
	    json& now = track ();

	    if (i < now.size () && now[i]["frame"] != frame->value ()) {
		now[i]["frame"] = frame->value ();
		std::stable_sort (now.begin (), now.end (), [] (const json& a, const json& b) {
		    return a["frame"].get<int> () < b["frame"].get<int> ();
		});
		QMetaObject::invokeMethod (this, [this] { fillKeys (); }, Qt::QueuedConnection);
	    }
	});
	connect (choice, &QComboBox::activated, this, [this, i] (int index) {
	    json& now = track ();

	    if (i < now.size ()) {
		now[i]["value"] = (*group ())["appearances"][static_cast<size_t> (index)]["id"];
	    }
	});
    }
}

void AppearancesDialog::refresh () {
    const bool any = !m_canvas->selected.empty ();

    m_count->setText (
	QString ("Shapes: %1 - Selected: %2").arg (m_sheet.shapes.size ()).arg (m_canvas->selected.size ())
    );
    m_create->setEnabled (any);
    m_add->setEnabled (any);
    m_replace->setEnabled (any);
    m_groupBox->setVisible (group () != nullptr);
    m_appearanceBox->setVisible (group () != nullptr);
    m_keyBox->setVisible (group () != nullptr);
    m_alignment->setVisible (group () != nullptr);
    m_warning->clear ();

    if (group () == nullptr || appearance () == nullptr) {
	return;
    }

    const bool mesh = WallpaperEngine::Editor::stringField (*group (), "type") == "mesh";
    const auto setText = [] (QLineEdit* edit, const json& object) {
	const QString text = QString::fromStdString (WallpaperEngine::Editor::stringField (object, "name"));

	if (edit->text () != text) {
	    edit->setText (text);
	}
    };
    const auto [x, y] = Edit::alignment (*group (), *appearance (), m_sheet);

    m_filling = true;
    setText (m_groupName, *group ());
    setText (m_appearanceName, *appearance ());
    m_mode->setCurrentIndex (mesh ? 1 : 0);
    m_modeHelp->setText (
	mesh ? "Each appearance has its own mesh and bone weights. Align the drawings here, then edit their weights in "
	       "Weights. Use separate parts for drawings that need different bone positions."
	     : "All appearances share one mesh and its bone weights. Each drawing must fit this mesh with transparent "
	       "space "
	       "around it."
    );
    showNumber (m_alignX, x);
    showNumber (m_alignY, y);
    m_filling = false;

    for (QWidget* widget : std::initializer_list<QWidget*> { m_alignX, m_alignY, m_resetAlignment, m_remove }) {
	widget->setEnabled (!onReference ());
    }

    const auto layerOf = [this] (const json& entry) {
	return AlignmentCanvas::Layer { cutOut (m_picture, m_sheet, Edit::shapesOf (entry, m_sheet)),
					offsetOf (entry) };
    };
    const json* reference = &(*group ())["appearances"][0];
    QRectF area;

    for (const auto& entry : (*group ())["appearances"]) {
	if (idOf (entry) == idOf (*group (), "reference")) {
	    reference = &entry;
	}

	for (const uint32_t label : Edit::shapesOf (entry, m_sheet)) {
	    const auto& shape = m_sheet.shapes[label - 1];

	    area |= QRectF (shape.x, shape.y, shape.width, shape.height).translated (-offsetOf (entry));
	}
    }

    showIslands ();
    m_alignment->show (layerOf (*reference), layerOf (*appearance ()), area, { x, y }, !onReference ());

    QStringList warnings;

    if (!m_mesh.empty ()) {
	if (const QString covered = coverageWarning (json::array ({ *group () }), m_mesh, m_sheet);
	    !covered.isEmpty ()) {
	    warnings << covered;
	}
    } else if (Edit::marginReached (*group (), m_sheet, 0)) {
	warnings
	    << (mesh ? "A mesh or its padding reaches other artwork or the sheet edge. Leave more transparent space "
		       "around each drawing."
		     : "An appearance's mesh reaches other artwork or the sheet edge. Leave more transparent space "
		       "around each drawing.");
    }

    if (!Edit::unresolved (m_groups, m_sheet).empty ()) {
	warnings
	    << "Fix missing or shared shape assignments before saving. Each shape can belong to only one appearance.";
    }

    m_warning->setText (warnings.join ('\n'));
}

QString AppearancesDialog::problem () const {
    const std::string drawings = Edit::problem (m_groups, m_sheet);

    return QString::fromStdString (
	drawings.empty () ? PuppetMesh::islandProblem (m_groups, m_mesh, m_sheet) : drawings
    );
}

AppearancesDialog::Setup AppearancesDialog::setup () const {
    return { m_groups, Edit::selectionsFor (m_selections, m_groups), m_frames->value () };
}

void AppearancesDialog::save () {
    if (const QString why = problem (); !why.isEmpty ()) {
	QMessageBox::warning (this, "Appearances", why);

	return;
    }

    accept ();
}
}
