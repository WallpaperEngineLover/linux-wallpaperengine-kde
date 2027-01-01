#include "ParticleEditorDialog.h"

#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "EditorTheme.h"
#include "PreviewRenderer.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PanelSchema.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"

using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::listField;
using WallpaperEngine::Editor::stringField;

namespace Editor {
using nlohmann::json;
namespace Schema = WallpaperEngine::Editor::PanelSchema;

namespace {
    constexpr int MATERIAL_ROLE = Qt::UserRole + 3;

    void addUsedFiles (
	WallpaperEngine::Editor::ProjectBuilder& project, const json& particle,
	const std::function<std::vector<uint8_t> (const QString&)>& file, int depth = 0
    ) {
	const auto add = [&project, &file] (const std::string& path) {
	    const std::vector<uint8_t> bytes
		= path.empty () ? std::vector<uint8_t> {} : file (QString::fromStdString (path));

	    if (!bytes.empty ()) {
		project.addFile (path, bytes);
	    }

	    return json::parse (bytes.begin (), bytes.end (), nullptr, false, true);
	};
	const json material = add (stringField (particle, "material"));

	if (material.is_object () && material.contains ("passes") && material["passes"].is_array ()) {
	    for (const json& pass : material["passes"]) {
		if (!pass.is_object () || !pass.contains ("textures") || !pass["textures"].is_array ()) {
		    continue;
		}

		for (const json& texture : pass["textures"]) {
		    if (texture.is_string ()) {
			add ("materials/" + texture.get<std::string> () + ".tex");
			add ("materials/" + texture.get<std::string> () + ".tex-json");
		    }
		}
	    }
	}

	if (depth < 8 && particle.contains ("children") && particle["children"].is_array ()) {
	    for (const json& child : particle["children"]) {
		if (const json system = add (stringField (child, "name")); system.is_object ()) {
		    addUsedFiles (project, system, file, depth + 1);
		}
	    }
	}
    }
}

namespace {
    // the files spell keys as one lowercase word ("maxcount", "velocitymin"): split into these, longest first, or left
    // as they are when a piece does not match
    QString readableKey (const QString& key) {
	static const QStringList words = [] {
	    QStringList list {
		"acceleration", "additive",  "alignment", "amplitude",  "angular",    "animation", "attractor",
		"blend",        "boids",     "bounds",    "brightness", "center",     "children",  "collision",
		"color",        "control",   "count",     "cursor",     "damping",    "decay",     "delay",
		"density",      "direction", "distance",  "drag",       "duration",   "emitter",   "end",
		"exponent",     "fade",      "falloff",   "flags",      "force",      "frequency", "friction",
		"gravity",      "height",    "id",        "in",         "inherit",    "initial",   "instance",
		"interval",     "length",    "life",      "lifetime",   "limit",      "line",      "map",
		"mask",         "mass",      "material",  "max",        "min",        "mode",      "model",
		"movement",     "name",      "noise",     "offset",     "operator",   "origin",    "out",
		"override",     "parent",    "periodic",  "phase",      "point",      "position",  "probability",
		"radius",       "random",    "range",     "rate",       "reduction",  "remap",     "render",
		"renderer",     "repeat",    "rope",      "rotation",   "scale",      "segments",  "sequence",
		"size",         "spawn",     "speed",     "spheres",    "start",      "strength",  "subdivision",
		"texture",      "threshold", "time",      "trail",      "turbulence", "type",      "uv",
		"value",        "velocity",  "visible",   "width",      "worldspace",
	    };
	    std::ranges::sort (list, [] (const QString& a, const QString& b) { return a.size () > b.size (); });
	    return list;
	}();
	QStringList parts;
	int at = 0;

	while (at < key.size ()) {
	    if (key[at].isDigit ()) {
		int end = at;

		while (end < key.size () && key[end].isDigit ()) {
		    end++;
		}

		parts << key.mid (at, end - at);
		at = end;
		continue;
	    }

	    const auto found = std::ranges::find_if (words, [&] (const QString& word) {
		return QStringView (key).sliced (at).startsWith (word);
	    });

	    if (found == words.end ()) {
		return key;
	    }

	    parts << *found;
	    at += static_cast<int> (found->size ());
	}

	if (parts.isEmpty ()) {
	    return key;
	}

	parts[0][0] = parts[0][0].toUpper ();
	return parts.join (' ');
    }

    // only the painting changes: the cell keeps the key, which is what is read back and edited
    class KeyDelegate : public QStyledItemDelegate {
    public:
	using QStyledItemDelegate::QStyledItemDelegate;

	[[nodiscard]] QString displayText (const QVariant& value, const QLocale&) const override {
	    const QString key = value.toString ();
	    auto found = m_readable.find (key);

	    if (found == m_readable.end ()) {
		found = m_readable.insert (key, readableKey (key));
	    }

	    return *found;
	}

    private:
	// asked at every paint of a cell
	mutable QHash<QString, QString> m_readable;
    };

    // what a table row stands for, on its first cell; a row without a schema row is a plain key of the file
    constexpr int ROW_INDEX = Qt::UserRole;
    // the value is the original's default, the file does not have the key
    constexpr int ROW_UNSET = Qt::UserRole + 1;

    const QColor UNSET_TEXT (0x8a, 0x8a, 0x8a);

    constexpr int CONTROL_POINTS = 8;

    // the groups of the original's Particle Editor, in its order
    const char* const SECTIONS[] = { "renderer", "emitter", "initializer", "operator", "children", "controlpoint" };
    const char* const SECTION_TITLES[]
	= { "Renderers", "Emitters", "Initializers", "Operators", "Children", "Control Points" };

    const std::map<std::string, std::map<std::string, const char*>>& templates () {
	static const std::map<std::string, std::map<std::string, const char*>> table = {
	    { "emitter",
	      { { "sphererandom",
		  R"({"name": "sphererandom", "rate": 20, "origin": "0 0 0", "directions": "1 1 0", "distancemin": 0, "distancemax": 256})" },
		{ "boxrandom",
		  R"({"name": "boxrandom", "rate": 20, "origin": "0 0 0", "directions": "1 1 0", "distancemin": "0 0 0", "distancemax": "256 256 0"})" },
		{ "layerimage", R"({"name": "layerimage", "rate": 20})" },
		{ "layerpath", R"({"name": "layerpath", "rate": 20})" } } },
	    { "initializer",
	      { { "lifetimerandom", R"({"name": "lifetimerandom", "min": 3, "max": 5})" },
		{ "sizerandom", R"({"name": "sizerandom", "min": 50, "max": 200})" },
		{ "alpharandom", R"({"name": "alpharandom", "min": 1, "max": 1})" },
		{ "velocityrandom", R"({"name": "velocityrandom", "min": "-50 -50 0", "max": "50 50 0"})" },
		{ "colorrandom", R"({"name": "colorrandom", "min": "255 255 255", "max": "255 255 255"})" },
		{ "hsvcolorrandom", R"({"name": "hsvcolorrandom", "huemin": 0, "huemax": 1, "huesteps": 12})" },
		{ "rotationrandom", R"({"name": "rotationrandom"})" },
		{ "angularvelocityrandom", R"({"name": "angularvelocityrandom"})" },
		{ "turbulentvelocityrandom", R"({"name": "turbulentvelocityrandom"})" },
		{ "positionoffsetrandom", R"({"name": "positionoffsetrandom", "directions": "1 1 0"})" },
		{ "mapsequencearoundcontrolpoint", R"({"name": "mapsequencearoundcontrolpoint", "count": 0})" },
		{ "mapsequencebetweencontrolpoints", R"({"name": "mapsequencebetweencontrolpoints", "count": 64})" },
		{ "colorlist", R"({"name": "colorlist"})" },
		{ "remapinitialvalue", R"({"name": "remapinitialvalue"})" },
		{ "inheritinitialvaluefromevent", R"({"name": "inheritinitialvaluefromevent"})" },
		{ "inheritcontrolpointvelocity", R"({"name": "inheritcontrolpointvelocity"})" } } },
	    { "operator",
	      { { "movement", R"({"name": "movement", "gravity": "0 0 0", "drag": 0})" },
		{ "angularmovement", R"({"name": "angularmovement"})" },
		{ "alphafade", R"({"name": "alphafade", "fadeintime": 0.5, "fadeouttime": 0.5})" },
		{ "alphachange", R"({"name": "alphachange"})" },
		{ "sizechange", R"({"name": "sizechange"})" },
		{ "colorchange", R"({"name": "colorchange"})" },
		{ "turbulence", R"({"name": "turbulence"})" },
		{ "vortex_v2",
		  R"({"name": "vortex_v2", "distanceinner": 0, "distanceouter": 32, "speedinner": 0, "speedouter": 3000})" },
		{ "controlpointattract", R"({"name": "controlpointattract", "scale": -10})" },
		{ "oscillatealpha", R"({"name": "oscillatealpha"})" },
		{ "oscillatesize", R"({"name": "oscillatesize"})" },
		{ "oscillateposition", R"({"name": "oscillateposition"})" },
		{ "capvelocity", R"({"name": "capvelocity", "maxspeed": 5})" },
		{ "reducemovementnearcontrolpoint", R"({"name": "reducemovementnearcontrolpoint"})" },
		{ "maintaindistancetocontrolpoint", R"({"name": "maintaindistancetocontrolpoint"})" },
		{ "maintaindistancebetweencontrolpoints", R"({"name": "maintaindistancebetweencontrolpoints"})" },
		{ "collisionsphere",
		  R"({"name": "collisionsphere", "origin": "0 0 0", "radius": 100, "collisionbehavior": "stop"})" },
		{ "boids", R"({"name": "boids"})" },
		{ "remapvalue", R"({"name": "remapvalue"})" },
		{ "inheritvaluefromevent", R"({"name": "inheritvaluefromevent"})" },
		{ "collisionplane", R"({"name": "collisionplane"})" },
		{ "collisionbounds", R"({"name": "collisionbounds"})" },
		{ "collisionquad", R"({"name": "collisionquad"})" },
		{ "collisionmodel", R"({"name": "collisionmodel"})" },
		{ "collisionmodelstatic", R"({"name": "collisionmodelstatic"})" },
		{ "collisionbox", R"({"name": "collisionbox"})" },
		{ "movementpath", R"({"name": "movementpath"})" },
		{ "forcepath", R"({"name": "forcepath"})" },
		{ "vortex", R"({"name": "vortex"})" } } },
	    { "renderer",
	      { { "sprite", R"({"name": "sprite"})" },
		{ "spritetrail", R"({"name": "spritetrail"})" },
		{ "rope", R"({"name": "rope"})" },
		{ "ropetrail", R"({"name": "ropetrail"})" } } },
	    { "children", {} },
	    { "controlpoint", {} },
	};

	return table;
    }
}

namespace {
    class ElementTree : public QTreeWidget {
    public:
	std::function<void (const QString& section, int from, int to)> moved;

    protected:
	void dropEvent (QDropEvent* event) override {
	    QTreeWidgetItem* dragged = currentItem ();
	    QTreeWidgetItem* over = itemAt (event->position ().toPoint ());
	    const auto position = dropIndicatorPosition ();

	    event->setDropAction (Qt::IgnoreAction);
	    event->ignore ();

	    if (dragged == nullptr || over == nullptr || dragged->parent () == nullptr || !moved) {
		return;
	    }

	    const QString section = dragged->data (0, Qt::UserRole).toString ();
	    QTreeWidgetItem* heading = over->parent () != nullptr ? over->parent () : over;

	    if (section.isEmpty () || heading->data (0, Qt::UserRole).toString () != section) {
		return;
	    }

	    const int from = dragged->data (0, Qt::UserRole + 2).toInt ();
	    int to = heading->childCount ();

	    if (over->parent () != nullptr) {
		to = over->data (0, Qt::UserRole + 2).toInt ();

		if (position == QAbstractItemView::BelowItem) {
		    to++;
		}
	    }

	    if (to > from) {
		to--;
	    }

	    if (to != from) {
		moved (section, from, to);
	    }
	}
    };
}

namespace {
    using Options = std::vector<std::pair<QString, QString>>;

    class OptionDelegate : public QStyledItemDelegate {
    public:
	OptionDelegate (
	    std::function<Options (int)> options, std::function<std::optional<std::pair<int, int>> (int)> range,
	    QObject* parent
	) : QStyledItemDelegate (parent), m_options (std::move (options)), m_range (std::move (range)) { }

	QWidget*
	createEditor (QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
	    if (const auto range = m_range (index.row ())) {
		auto* row = new QWidget (parent);
		auto* layout = new QHBoxLayout (row);
		auto* slider = new QSlider (Qt::Horizontal);
		auto* spin = new QSpinBox;

		layout->setContentsMargins (2, 0, 2, 0);
		slider->setRange (range->first, range->second);
		spin->setRange (range->first, range->second);
		layout->addWidget (slider, 1);
		layout->addWidget (spin);
		QObject::connect (slider, &QSlider::valueChanged, spin, &QSpinBox::setValue);
		QObject::connect (spin, &QSpinBox::valueChanged, slider, &QSlider::setValue);
		// the table only sees the row lose the focus, not the two in it
		QObject::connect (
		    spin, &QSpinBox::valueChanged, this, [row, delegate = const_cast<OptionDelegate*> (this)] {
			if (row->property ("shown").isValid ()) {
			    row->setProperty ("moved", true);
			    emit delegate->commitData (row);
			}
		    }
		);
		row->setProperty ("slider", QVariant::fromValue (static_cast<QObject*> (spin)));

		return row;
	    }

	    const Options options = m_options (index.row ());

	    if (options.empty ()) {
		return QStyledItemDelegate::createEditor (parent, option, index);
	    }

	    auto* box = new QComboBox (parent);
	    const QString current = index.data (Qt::EditRole).toString ();
	    bool known = false;

	    for (const auto& [value, title] : options) {
		box->addItem (title, value);
		known = known || value == current;
	    }

	    if (!known && !current.isEmpty ()) {
		box->addItem (current, current);
	    }

	    box->setCurrentIndex (std::max (0, box->findData (current)));

	    return box;
	}

	void initStyleOption (QStyleOptionViewItem* option, const QModelIndex& index) const override {
	    QStyledItemDelegate::initStyleOption (option, index);

	    for (const auto& [value, title] : m_options (index.row ())) {
		if (value == index.data (Qt::EditRole).toString ()) {
		    option->text = title;
		}
	    }
	}

	void setEditorData (QWidget* editor, const QModelIndex& index) const override {
	    if (auto* spin = qobject_cast<QSpinBox*> (editor->property ("slider").value<QObject*> ())) {
		editor->setProperty ("shown", QVariant ());
		spin->setValue (index.data (Qt::EditRole).toString ().toInt ());
		editor->setProperty ("shown", spin->value ());
	    } else if (auto* box = qobject_cast<QComboBox*> (editor)) {
		box->setCurrentIndex (std::max (0, box->findData (index.data (Qt::EditRole).toString ())));
	    } else {
		QStyledItemDelegate::setEditorData (editor, index);
	    }
	}

	void setModelData (QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override {
	    if (auto* spin = qobject_cast<QSpinBox*> (editor->property ("slider").value<QObject*> ())) {
		// a number the slider can not show stays in the file until it is moved
		if (editor->property ("moved").toBool ()) {
		    model->setData (index, QString::number (spin->value ()), Qt::EditRole);
		}
	    } else if (auto* box = qobject_cast<QComboBox*> (editor)) {
		model->setData (index, box->currentData ().toString (), Qt::EditRole);
	    } else {
		QStyledItemDelegate::setModelData (editor, model, index);
	    }
	}

    private:
	std::function<Options (int)> m_options;
	std::function<std::optional<std::pair<int, int>> (int)> m_range;
    };
}

QString ParticleEditorDialog::statsText () const { return m_stats != nullptr ? m_stats->text () : QString (); }

QStringList ParticleEditorDialog::statsRows (quint64 alive, quint64 capacity, quint64 bytes, double milliseconds) {
    return { QString::number (alive) + " / " + QString::number (capacity),
	     QString::number (static_cast<double> (bytes) / (1024.0 * 1024.0), 'f', 2),
	     QString::number (milliseconds, 'f', 3) };
}

json ParticleEditorDialog::templateOf (const std::string& section, const std::string& name) {
    const auto& table = templates ();

    if (const auto kind = table.find (section); kind != table.end ()) {
	if (const auto found = kind->second.find (name); found != kind->second.end ()) {
	    return json::parse (found->second);
	}
    }

    return json ();
}

std::vector<std::string> ParticleEditorDialog::namesOf (const std::string& section) {
    std::vector<std::string> names;

    if (const auto kind = templates ().find (section); kind != templates ().end ()) {
	for (const auto& [name, text] : kind->second) {
	    names.push_back (name);
	}
    }

    return names;
}

json ParticleEditorDialog::valueOf (const QString& text) {
    const json parsed = json::parse (text.trimmed ().toStdString (), nullptr, false);

    return parsed.is_discarded () ? json (text.toStdString ()) : parsed;
}

QString ParticleEditorDialog::textOf (const json& value) {
    if (value.is_string ()) {
	const std::string text = value.get<std::string> ();

	// a string that would read back as something else keeps its quotes
	return json::parse (text, nullptr, false).is_discarded () ? QString::fromStdString (text)
								  : QString::fromStdString (value.dump ());
    }

    return QString::fromStdString (value.dump ());
}

ParticleEditorDialog::ParticleEditorDialog (const json& particle, const QString& title, QWidget* parent) :
    QDialog (parent), m_data (particle.is_object () ? particle : json::object ()) {
    setWindowTitle ("Particle - " + title);
    resize (1240, 640);
    m_saved = m_data;

    auto* layout = new QVBoxLayout (this);

    buildHeader (layout);
    buildPanes (layout);
    buildFooter (layout);

    // Return in the list would press the first of them, New
    for (auto* button : findChildren<QPushButton*> ()) {
	button->setAutoDefault (false);
    }

    rebuildTree ();
}

void ParticleEditorDialog::buildHeader (QVBoxLayout* layout) {
    m_header = new QWidget;

    auto* headerLine = new QHBoxLayout (m_header);
    auto* files = new QComboBox;
    auto* newFile = new QPushButton (Icons::icon ("file", Colours::text, 12, true), QString ());
    auto* copyFile = new QPushButton (Icons::icon ("copy", Colours::text, 12), QString ());
    auto* deleteFile = new QPushButton (Icons::icon ("trash", Colours::text, 12), QString ());

    m_files = files;
    headerLine->setContentsMargins (0, 0, 0, 0);
    headerLine->addWidget (files, 1);
    headerLine->addWidget (newFile);
    headerLine->addWidget (copyFile);
    headerLine->addWidget (deleteFile);
    deleteFile->setProperty ("danger", true);
    newFile->setToolTip ("New particle system");
    copyFile->setToolTip ("Duplicate");
    deleteFile->setToolTip ("Delete");
    m_header->hide ();
    layout->addWidget (m_header);
    connect (files, &QComboBox::activated, this, [this, files] (int index) {
	switchTo (files->itemData (index).toString ());
    });
    connect (newFile, &QPushButton::clicked, this, [this] {
	bool ok = false;
	const QString name = QInputDialog::getText (
	    this, "New Particle", "Enter the name of the new particle system:", QLineEdit::Normal,
	    "new_particle_system", &ok
	);

	if (ok && !name.trimmed ().isEmpty () && m_host.create) {
	    const QString made = m_host.create (name.trimmed (), QString ());

	    if (!made.isEmpty ()) {
		m_host.files << made;
		switchTo (made);
	    }
	}
    });
    connect (copyFile, &QPushButton::clicked, this, [this] {
	bool ok = false;
	const QString name = QInputDialog::getText (
	    this, "Duplicate Particle", "Enter the name of the new particle system:", QLineEdit::Normal,
	    QFileInfo (m_host.current).completeBaseName () + "_copy", &ok
	);

	if (ok && !name.trimmed ().isEmpty () && m_host.create) {
	    saveCurrent ();

	    const QString made = m_host.create (name.trimmed (), m_host.current);

	    if (!made.isEmpty ()) {
		m_host.files << made;
		switchTo (made);
	    }
	}
    });
    connect (deleteFile, &QPushButton::clicked, this, [this] {
	if (m_host.current.isEmpty () || !m_host.remove
	    || QMessageBox::question (
		   this, "Delete Particle",
		   "Are you sure you want to delete the particle system "
		       + QFileInfo (m_host.current).completeBaseName () + "?"
	       ) != QMessageBox::Yes) {
	    return;
	}

	const QString gone = m_host.current;

	if (m_host.remove (gone)) {
	    m_host.files.removeAll (gone);
	    m_host.current.clear ();
	    m_data = json::object ();
	    // the layer the window was opened for goes on with its own
	    switchTo (m_host.files.contains (m_opened) ? m_opened : m_host.files.value (0));
	}
    });
}

void ParticleEditorDialog::buildPanes (QVBoxLayout* layout) {
    auto* split = new QSplitter;
    auto* left = new QWidget;
    auto* leftLayout = new QVBoxLayout (left);
    auto* right = new QWidget;
    auto* rightLayout = new QVBoxLayout (right);

    leftLayout->setContentsMargins (0, 0, 0, 0);
    rightLayout->setContentsMargins (0, 0, 0, 0);
    auto* elementTree = new ElementTree;

    m_tree = elementTree;
    m_tree->setHeaderHidden (true);
    m_tree->setDragEnabled (true);
    m_tree->setAcceptDrops (true);
    m_tree->setDropIndicatorShown (true);
    m_tree->setDragDropMode (QAbstractItemView::InternalMove);
    elementTree->moved = [this] (const QString& section, int from, int to) { dragElement (section, from, to); };
    leftLayout->addWidget (m_tree, 1);

    auto* treeButtons = new QHBoxLayout;
    auto* add = new QPushButton ("Add");
    auto* remove = new QPushButton ("Remove");
    auto* up = new QPushButton ("Up");
    auto* down = new QPushButton ("Down");

    for (auto* button : { add, remove, up, down }) {
	treeButtons->addWidget (button);
    }

    leftLayout->addLayout (treeButtons);

    m_table = new QTableWidget (0, 2);
    m_table->setHorizontalHeaderLabels ({ "Key", "Value" });
    m_table->setItemDelegateForColumn (0, new KeyDelegate (m_table));
    m_table->horizontalHeader ()->setSectionResizeMode (0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader ()->setSectionResizeMode (1, QHeaderView::Stretch);
    m_table->setItemDelegateForColumn (
	1,
	new OptionDelegate (
	    [this] (int row) -> Options {
		Options options;

		if (const Schema::Row* shown = schemaRow (row)) {
		    for (const auto& [value, label] : shown->options) {
			options.emplace_back (textOf (value), PropertyEditors::panelLabel (m_strings, label));
		    }
		}

		return options;
	    },
	    [this] (int row) -> std::optional<std::pair<int, int>> {
		const Schema::Row* shown = schemaRow (row);

		if (shown == nullptr || shown->kind != Schema::Kind::IntegerSlider) {
		    return std::nullopt;
		}

		return std::pair { static_cast<int> (shown->low), static_cast<int> (shown->high) };
	    },
	    m_table
	)
    );
    rightLayout->addWidget (m_table, 1);
    m_materialArea = new QScrollArea;
    m_materialArea->setWidgetResizable (true);
    m_materialArea->hide ();
    rightLayout->addWidget (m_materialArea, 1);

    m_keyButtons = new QWidget;

    auto* tableButtons = new QHBoxLayout (m_keyButtons);
    auto* addKey = new QPushButton ("Add Key");
    auto* removeKey = new QPushButton ("Remove Key");

    tableButtons->addWidget (addKey);
    tableButtons->addWidget (removeKey);
    tableButtons->addStretch (1);
    tableButtons->setContentsMargins (0, 0, 0, 0);
    rightLayout->addWidget (m_keyButtons);
    split->addWidget (left);
    split->addWidget (right);

    m_picture = new QLabel;
    m_picture->setMinimumWidth (320);
    m_picture->setAlignment (Qt::AlignCenter);
    m_picture->setStyleSheet ("background-color: #000;");
    m_pictureColumn = new QWidget;

    auto* pictureLayout = new QVBoxLayout (m_pictureColumn);

    pictureLayout->setContentsMargins (0, 0, 0, 0);
    pictureLayout->addWidget (m_picture, 1);
    buildViewportRow (pictureLayout);
    m_pictureColumn->hide ();
    split->addWidget (m_pictureColumn);
    split->setStretchFactor (1, 1);
    split->setSizes ({ 280, 440, 320 });

    m_previewTimer = new QTimer (this);
    m_previewTimer->setSingleShot (true);
    m_previewTimer->setInterval (600);
    connect (m_previewTimer, &QTimer::timeout, this, &ParticleEditorDialog::renderPreview);
    connect (m_table, &QTableWidget::itemChanged, this, [this] (QTableWidgetItem* item) {
	if (!m_filling) {
	    markEdited (item);
	    updateShownRows ();
	    schedulePreview ();
	}
    });
    layout->addWidget (split, 1);

    connect (m_tree, &QTreeWidget::currentItemChanged, this, [this] (QTreeWidgetItem* now, QTreeWidgetItem*) {
	showItem (now);
    });
    connect (addKey, &QPushButton::clicked, this, [this] {
	m_table->insertRow (m_table->rowCount ());
	m_table->setItem (m_table->rowCount () - 1, 0, new QTableWidgetItem);
	m_table->setItem (m_table->rowCount () - 1, 1, new QTableWidgetItem);
	m_table->editItem (m_table->item (m_table->rowCount () - 1, 0));
    });
    connect (removeKey, &QPushButton::clicked, this, [this] {
	const int row = m_table->currentRow ();

	if (row < 0) {
	    return;
	}

	if (const Schema::Row* shown = schemaRow (row)) {
	    if (shown->kind != Schema::Kind::Group) {
		resetKey (shown->key);
	    }
	} else {
	    m_table->removeRow (row);
	    schedulePreview ();
	}
    });
    connect (add, &QPushButton::clicked, this, [this] {
	QTreeWidgetItem* current = m_tree->currentItem ();
	const QString section = current != nullptr ? current->data (0, Qt::UserRole).toString () : QString ();

	if (section.isEmpty ()) {
	    return;
	}

	if (section == "controlpoint") {
	    addElement (section.toStdString (), "");

	    return;
	}

	if (section == "children") {
	    std::vector<Entry> files;

	    for (const QString& file : m_host.files) {
		if (file != m_host.current) {
		    files.push_back ({ file.toStdString (), QFileInfo (file).completeBaseName (), QString () });
		}
	    }

	    const std::string chosenFile = chooseElement ("children", files);
	    const QString file = QString::fromStdString (chosenFile);
	    const bool chosen = !chosenFile.empty ();

	    if (chosen && !file.isEmpty ()) {
		commit ();

		json child = { { "id", nextElementId () }, { "name", file.toStdString () } };

		if (!m_data.contains ("children") || !m_data["children"].is_array ()) {
		    m_data["children"] = json::array ();
		}

		m_data["children"].push_back (child);
		remember ();
		rebuildTree ("children", static_cast<int> (m_data["children"].size ()) - 1);
	    }

	    return;
	}

	const std::string name = chooseElement (section.toStdString ());

	if (!name.empty ()) {
	    addElement (section.toStdString (), name);
	}
    });
    m_tree->setContextMenuPolicy (Qt::CustomContextMenu);
    connect (m_tree, &QTreeWidget::customContextMenuRequested, this, [this] (const QPoint& at) {
	QTreeWidgetItem* item = m_tree->itemAt (at);

	if (item != nullptr && item->parent () != nullptr) {
	    m_tree->setCurrentItem (item);

	    QMenu menu;

	    menu.addAction ("Duplicate", this, [this] { duplicateElement (); });
	    menu.exec (m_tree->viewport ()->mapToGlobal (at));
	}
    });
    connect (remove, &QPushButton::clicked, this, &ParticleEditorDialog::removeElement);
    connect (up, &QPushButton::clicked, this, [this] { moveElement (-1); });
    connect (down, &QPushButton::clicked, this, [this] { moveElement (1); });
}

void ParticleEditorDialog::buildFooter (QVBoxLayout* layout) {
    // Apply and Close both keep the changes, like the original's two buttons (its Close saves the particle as well)
    auto* footer = new QHBoxLayout;
    auto* documentation = new QPushButton ("Documentation");
    auto* apply = new QPushButton ("Apply");
    auto* close = new QPushButton ("Close");

    m_undoButton = new QPushButton ("Undo");
    m_redoButton = new QPushButton ("Redo");
    m_history = { m_data };
    updateHistoryButtons ();
    connect (m_undoButton, &QPushButton::clicked, this, &ParticleEditorDialog::undo);
    connect (m_redoButton, &QPushButton::clicked, this, &ParticleEditorDialog::redo);
    connect (new QShortcut (QKeySequence::Undo, this), &QShortcut::activated, this, &ParticleEditorDialog::undo);
    connect (new QShortcut (QKeySequence::Redo, this), &QShortcut::activated, this, &ParticleEditorDialog::redo);
    apply->setProperty ("primary", true);
    footer->addWidget (documentation);
    footer->addWidget (m_undoButton);
    footer->addWidget (m_redoButton);
    footer->addStretch (1);
    footer->addWidget (apply);
    footer->addWidget (close);
    layout->addLayout (footer);

    const auto keep = [this] {
	commit ();
	accept ();
    };

    connect (apply, &QPushButton::clicked, this, keep);
    connect (close, &QPushButton::clicked, this, keep);
    connect (documentation, &QPushButton::clicked, this, [] {
	QDesktopServices::openUrl (QUrl (QString::fromStdString (documentationUrl ("general"))));
    });
}

QString ParticleEditorDialog::titleOf (const std::string& section, const json& element, size_t index) const {
    if (section == "controlpoint") {
	return QString ("Control point %1")
	    .arg (hasInteger (element, "id") ? element["id"].get<int> () : static_cast<int> (index));
    }

    const std::string name = stringField (element, "name");

    if (name.empty ()) {
	return QString ("%1 %2").arg (section.c_str ()).arg (index + 1);
    }

    if (section == "children") {
	return QFileInfo (QString::fromStdString (name)).completeBaseName ();
    }

    const auto known = m_strings.find ("ui_editor_particle_element_" + section + "_" + name);

    return known != m_strings.end () && known->is_string () ? QString::fromStdString (known->get<std::string> ())
							    : QString::fromStdString (name);
}

void ParticleEditorDialog::rebuildTree (const QString keepSection, int keepIndex) {
    m_filling = true;
    m_tree->clear ();
    m_shownSection.clear ();
    m_shownIndex = -1;
    m_shownSettings = false;

    auto* settings = new QTreeWidgetItem (m_tree, QStringList ("General"));

    settings->setData (0, Qt::UserRole + 1, true);

    if (m_host.material && hasString (m_data, "material")) {
	auto* material = new QTreeWidgetItem (settings, QStringList ("Material"));

	material->setData (0, MATERIAL_ROLE, true);
	settings->setExpanded (true);
    }

    QTreeWidgetItem* keep = nullptr;

    for (int i = 0; i < 6; i++) {
	const std::string section = SECTIONS[i];
	auto* heading = new QTreeWidgetItem (m_tree, QStringList (SECTION_TITLES[i]));

	heading->setData (0, Qt::UserRole, QString (SECTIONS[i]));

	if (!m_data.contains (section) || !m_data[section].is_array ()) {
	    continue;
	}

	for (size_t index = 0; index < m_data[section].size (); index++) {
	    const json& element = m_data[section][index];
	    auto* item = new QTreeWidgetItem (heading, QStringList (titleOf (section, element, index)));

	    item->setData (0, Qt::UserRole, QString (SECTIONS[i]));
	    item->setData (0, Qt::UserRole + 2, static_cast<int> (index));

	    if (keepSection == SECTIONS[i] && keepIndex == static_cast<int> (index)) {
		keep = item;
	    }
	}

	heading->setExpanded (true);
    }

    m_filling = false;
    m_tree->setCurrentItem (keep != nullptr ? keep : settings);
    schedulePreview ();
}

void ParticleEditorDialog::showItem (QTreeWidgetItem* item) {
    if (m_filling) {
	return;
    }

    commit ();
    m_filling = true;
    m_table->setRowCount (0);
    m_shownSection.clear ();
    m_shownIndex = -1;
    m_shownSettings = false;
    showTable (true);

    if (item != nullptr && item->data (0, MATERIAL_ROLE).toBool ()) {
	QWidget* panel = m_host.material (QString::fromStdString (stringField (m_data, "material")));

	m_materialArea->setWidget (panel != nullptr ? panel : new QLabel ("This material is not in the project"));
	showTable (false);
    } else if (item != nullptr && item->data (0, Qt::UserRole + 1).toBool ()) {
	m_shownSettings = true;
	fillRows ("general", {}, m_data);
    } else if (item != nullptr && item->parent () != nullptr) {
	m_shownSection = item->data (0, Qt::UserRole).toString ();
	m_shownIndex = item->data (0, Qt::UserRole + 2).toInt ();

	const std::string section = m_shownSection.toStdString ();
	const json& element = m_data[section][static_cast<size_t> (m_shownIndex)];

	if (element.is_object ()) {
	    fillRows (section, stringField (element, "name"), element);
	}
    }

    m_filling = false;
    updateShownRows ();
}

const Schema::Row* ParticleEditorDialog::schemaRow (int row) const {
    const QTableWidgetItem* item = m_table->item (row, 0);
    const QVariant index = item != nullptr ? item->data (ROW_INDEX) : QVariant ();

    return m_rows != nullptr && index.isValid () ? &(*m_rows)[index.toUInt ()] : nullptr;
}

// the original's rows of an element first (a key the file leaves out shows its default, dimmed), then every other key
// of the file as it is
void ParticleEditorDialog::fillRows (const std::string& section, const std::string& name, const json& values) {
    m_rows = &Schema::rowsOf (section, name);
    m_defaults = Schema::defaultsOf (section, name, m_host.flatScene);

    std::set<std::string> known;

    const auto add = [this] (const QString& label, const QString& tip) {
	const int row = m_table->rowCount ();
	auto* keyItem = new QTableWidgetItem (label);

	keyItem->setToolTip (tip);
	m_table->insertRow (row);
	m_table->setItem (row, 0, keyItem);

	return row;
    };

    for (size_t index = 0; index < m_rows->size (); index++) {
	const Schema::Row& shown = (*m_rows)[index];
	const int row = add (PropertyEditors::panelLabel (m_strings, shown.label), QString::fromStdString (shown.key));
	QTableWidgetItem* keyItem = m_table->item (row, 0);

	keyItem->setData (ROW_INDEX, static_cast<uint> (index));
	keyItem->setFlags (Qt::ItemIsEnabled | Qt::ItemIsSelectable);

	if (shown.kind == Schema::Kind::Group) {
	    QFont bold = m_table->font ();

	    bold.setBold (true);
	    keyItem->setFont (bold);
	    m_table->setSpan (row, 0, 1, 2);
	    continue;
	}

	known.insert (shown.key);

	const bool unset = !values.contains (shown.key);
	const json value = unset ? m_defaults.value (shown.key, json ()) : values[shown.key];
	auto* cell = new QTableWidgetItem;

	keyItem->setData (ROW_UNSET, unset);

	if (shown.kind == Schema::Kind::Flag || (shown.kind == Schema::Kind::Bool && (unset || value.is_boolean ()))) {
	    const bool on = shown.kind == Schema::Kind::Flag
		? value.is_number () && (static_cast<uint32_t> (value.get<int64_t> ()) & shown.bit) != 0
		: value.is_boolean () && value.get<bool> ();

	    cell->setFlags (Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
	    cell->setCheckState (on ? Qt::Checked : Qt::Unchecked);
	} else {
	    cell->setText (unset && value.is_null () ? QString () : textOf (value));
	}

	if (unset) {
	    cell->setForeground (UNSET_TEXT);
	}

	m_table->setItem (row, 1, cell);
    }

    for (const auto& [key, value] : values.items ()) {
	if (known.contains (key) || (m_shownSettings && value.is_array ())) {
	    continue;
	}

	const QString text = QString::fromStdString (key);

	m_table->setItem (add (text, text), 1, new QTableWidgetItem (textOf (value)));
    }
}

void ParticleEditorDialog::markEdited (QTableWidgetItem* item) {
    if (item == nullptr || item->column () != 1) {
	return;
    }

    const Schema::Row* shown = schemaRow (item->row ());

    if (shown == nullptr) {
	return;
    }

    m_filling = true;

    const QString dotted = item->text ().replace (',', '.');

    if (valueOf (dotted).is_number () || PropertyEditors::parseVector (dotted.toStdString ())) {
	item->setText (dotted);
    }

    // the rows of one key (the bits of the flags, the number and vector form of a remap range) share whether it is set
    for (int row = 0; row < m_table->rowCount (); row++) {
	const Schema::Row* other = schemaRow (row);

	if (other == nullptr || other->kind == Schema::Kind::Group || other->key != shown->key) {
	    continue;
	}

	m_table->item (row, 0)->setData (ROW_UNSET, false);
	m_table->item (row, 1)->setForeground (QBrush ());

	if (other->kind != Schema::Kind::Flag && row != item->row ()) {
	    m_table->item (row, 1)->setText (item->text ());
	}
    }

    m_filling = false;
}

json ParticleEditorDialog::tableValues (bool withDefaults) const {
    json values = json::object ();

    for (int row = 0; row < m_table->rowCount (); row++) {
	const QTableWidgetItem* keyItem = m_table->item (row, 0);
	const QTableWidgetItem* cell = m_table->item (row, 1);

	if (keyItem == nullptr || cell == nullptr) {
	    continue;
	}

	const Schema::Row* shown = schemaRow (row);

	if (shown == nullptr) {
	    if (const std::string key = keyItem->text ().trimmed ().toStdString (); !key.empty ()) {
		values[key] = valueOf (cell->text ());
	    }

	    continue;
	}

	if (keyItem->data (ROW_UNSET).toBool () && !withDefaults) {
	    continue;
	}

	const bool checkable = cell->data (Qt::CheckStateRole).isValid ();

	if (shown->kind == Schema::Kind::Flag) {
	    const json flags = values.value (shown->key, json (0));
	    const auto bits = flags.is_number () ? static_cast<uint32_t> (flags.get<int64_t> ()) : 0u;

	    values[shown->key] = cell->checkState () == Qt::Checked ? bits | shown->bit : bits;
	} else if (checkable) {
	    values[shown->key] = cell->checkState () == Qt::Checked;
	} else if (!cell->text ().isEmpty ()) {
	    values[shown->key] = valueOf (cell->text ());
	}
    }

    return values;
}

void ParticleEditorDialog::resetKey (const std::string& key) {
    commit ();

    json& values = m_shownSettings ? m_data : m_data[m_shownSection.toStdString ()][static_cast<size_t> (m_shownIndex)];

    values.erase (key);
    remember ();

    const QString section = m_shownSection;
    const int index = m_shownIndex;

    m_shownSettings = false;
    m_shownIndex = -1;
    rebuildTree (section, index);
}

void ParticleEditorDialog::updateShownRows () {
    const json values = tableValues (true);

    for (int row = 0; row < m_table->rowCount (); row++) {
	const Schema::Row* shown = schemaRow (row);

	m_table->setRowHidden (row, shown != nullptr && !Schema::shown (*shown, values));
    }
}

void ParticleEditorDialog::commit () {
    if (m_filling || (!m_shownSettings && m_shownIndex < 0)) {
	return;
    }

    const std::string section = m_shownSection.toStdString ();
    json values = tableValues (false);
    const auto keepOtherBits = [this, &values] (const json& before) {
	std::map<std::string, uint32_t> shownBits;

	// an empty cell is a key that was taken out, unless the file has an empty text there
	for (const Schema::Row& row : *m_rows) {
	    if (row.kind != Schema::Kind::Group && before.is_object () && !values.contains (row.key)
		&& before.contains (row.key) && before[row.key] == "") {
		values[row.key] = "";
	    }
	}

	for (const Schema::Row& row : *m_rows) {
	    if (row.kind == Schema::Kind::Flag) {
		shownBits[row.key] |= row.bit;
	    }
	}

	// bits the window has no row for, and a flags value that is no number (bound to a user property)
	for (const auto& [key, bits] : shownBits) {
	    if (!before.is_object () || !before.contains (key) || !values.contains (key)) {
		continue;
	    }

	    if (!before[key].is_number ()) {
		values[key] = before[key];
	    } else {
		values[key]
		    = (static_cast<uint32_t> (before[key].get<int64_t> ()) & ~bits) | values[key].get<uint32_t> ();
	    }
	}
    };

    if (m_shownSettings) {
	json kept = json::object ();

	for (const auto& [key, value] : m_data.items ()) {
	    if (value.is_array ()) {
		kept[key] = value;
	    }
	}

	keepOtherBits (m_data);

	for (const auto& [key, value] : values.items ()) {
	    kept[key] = value;
	}

	m_data = kept;
	remember ();

	return;
    }

    json& list = m_data[section];

    if (list.is_array () && m_shownIndex >= 0 && m_shownIndex < static_cast<int> (list.size ())) {
	json& element = list[static_cast<size_t> (m_shownIndex)];

	keepOtherBits (element);
	element = values;

	// not the current item: a click makes the next one current before this one is stored
	for (int i = 0; hasString (values, "name") && i < m_tree->topLevelItemCount (); i++) {
	    QTreeWidgetItem* heading = m_tree->topLevelItem (i);

	    if (QTreeWidgetItem* row = heading->child (m_shownIndex);
		row != nullptr && heading->data (0, Qt::UserRole).toString () == m_shownSection) {
		row->setText (0, titleOf (section, values, static_cast<size_t> (m_shownIndex)));
	    }
	}

	remember ();
    }
}

void ParticleEditorDialog::remember () {
    if (m_restoring) {
	return;
    }

    if (!m_history.empty () && m_history[m_historyAt] == m_data) {
	return;
    }

    m_history.resize (m_history.empty () ? 0 : m_historyAt + 1);
    m_history.push_back (m_data);

    if (m_history.size () > 300) {
	m_history.erase (m_history.begin ());
    }

    m_historyAt = m_history.size () - 1;
    updateHistoryButtons ();
}

void ParticleEditorDialog::updateHistoryButtons () {
    if (m_undoButton != nullptr) {
	m_undoButton->setEnabled (canUndo ());
	m_redoButton->setEnabled (canRedo ());
    }
}

void ParticleEditorDialog::restoreHistory () {
    m_restoring = true;
    m_data = m_history[m_historyAt];
    rebuildTree (m_shownSection, m_shownIndex);
    m_restoring = false;
    updateHistoryButtons ();
}

void ParticleEditorDialog::undo () {
    commit ();

    if (canUndo ()) {
	m_historyAt--;
	restoreHistory ();
    }
}

void ParticleEditorDialog::redo () {
    commit ();

    if (canRedo ()) {
	m_historyAt++;
	restoreHistory ();
    }
}

// the library's particle files number their renderers, initializers, emitters, operators and children with one counter
// (the first renderer is 1); control points have their own 0.. numbers
int ParticleEditorDialog::nextElementId () const {
    int highest = 0;

    for (const char* section : { "renderer", "emitter", "initializer", "operator", "children" }) {
	if (!m_data.contains (section) || !m_data[section].is_array ()) {
	    continue;
	}

	for (const auto& element : m_data[section]) {
	    if (hasInteger (element, "id")) {
		highest = std::max (highest, element["id"].get<int> ());
	    }
	}
    }

    return highest + 1;
}

// an element names a control point by its number, one without it does nothing
bool ParticleEditorDialog::giveId (const std::string& section, json& element) {
    if (section != "controlpoint") {
	element["id"] = nextElementId ();

	return true;
    }

    std::set<int> taken;

    for (const json& point : listField (m_data, "controlpoint")) {
	taken.insert (intField (point, "id", -1));
    }

    for (int id = 0; id < CONTROL_POINTS; id++) {
	if (!taken.contains (id)) {
	    element["id"] = id;

	    return true;
	}
    }

    QMessageBox::information (
	this, "Control Points", QString ("A particle system has at most %1 control points.").arg (CONTROL_POINTS)
    );

    return false;
}

void ParticleEditorDialog::addElement (const std::string& section, const std::string& name) {
    commit ();

    json element = name.empty () ? json::object () : templateOf (section, name);

    if (element.is_null ()) {
	element = { { "name", name } };
    }

    if (element.is_object () && !element.contains ("id") && !giveId (section, element)) {
	return;
    }

    if (!m_data.contains (section) || !m_data[section].is_array ()) {
	m_data[section] = json::array ();
    }

    m_data[section].push_back (element);
    remember ();
    rebuildTree (QString::fromStdString (section), static_cast<int> (m_data[section].size ()) - 1);
}

void ParticleEditorDialog::removeElement () {
    if (m_shownIndex < 0) {
	return;
    }

    const std::string section = m_shownSection.toStdString ();
    const int index = m_shownIndex;

    m_shownIndex = -1;
    m_data[section].erase (static_cast<size_t> (index));

    if (m_data[section].empty ()) {
	m_data.erase (section);
    }

    remember ();
    rebuildTree (QString::fromStdString (section), std::max (0, index - 1));
}

void ParticleEditorDialog::moveElement (int delta) {
    if (m_shownIndex < 0) {
	return;
    }

    commit ();

    const std::string section = m_shownSection.toStdString ();
    const int target = m_shownIndex + delta;
    json& list = m_data[section];

    if (target < 0 || target >= static_cast<int> (list.size ())) {
	return;
    }

    std::swap (list[static_cast<size_t> (m_shownIndex)], list[static_cast<size_t> (target)]);
    remember ();
    rebuildTree (QString::fromStdString (section), target);
}

void ParticleEditorDialog::dragElement (const QString& section, int from, int to) {
    commit ();

    json& list = m_data[section.toStdString ()];

    if (!list.is_array () || from < 0 || to < 0 || static_cast<size_t> (from) >= list.size ()
	|| static_cast<size_t> (to) >= list.size ()) {
	return;
    }

    json moved = std::move (list[static_cast<size_t> (from)]);

    list.erase (list.begin () + from);
    list.insert (list.begin () + to, std::move (moved));
    remember ();
    rebuildTree (section, to);
}

json ParticleEditorDialog::particle () const { return m_data; }

void ParticleEditorDialog::setLocale (const QString& file) {
    m_locale = file;

    QFile in (file);

    if (!file.isEmpty () && in.open (QIODevice::ReadOnly)) {
	const json strings = json::parse (in.readAll ().toStdString (), nullptr, false);

	m_strings = strings.is_object () ? strings : json::object ();
    }

    if (m_tree != nullptr) {
	rebuildTree ();
    }
}

std::vector<ParticleEditorDialog::Entry>
ParticleEditorDialog::catalogue (const std::string& section, const QString& locale) {
    std::vector<Entry> entries;
    QFile file (locale);

    if (!locale.isEmpty () && file.open (QIODevice::ReadOnly)) {
	const auto strings = nlohmann::ordered_json::parse (file.readAll ().toStdString (), nullptr, false);
	const std::string prefix = "ui_editor_particle_element_" + section + "_";

	if (strings.is_object ()) {
	    for (const auto& [key, value] : strings.items ()) {
		const std::string suffix = "_description";

		if (!key.starts_with (prefix) || !value.is_string ()
		    || (key.size () > suffix.size () && key.ends_with (suffix))) {
		    continue;
		}

		const std::string name = key.substr (prefix.size ());

		if (templateOf (section, name).is_null ()) {
		    continue;
		}

		const auto description = strings.find (key + suffix);

		entries.push_back (
		    { name, QString::fromStdString (value.get<std::string> ()),
		      description != strings.end () && description->is_string ()
			  ? QString::fromStdString (description->get<std::string> ())
			  : QString () }
		);
	    }
	}
    }

    if (entries.empty ()) {
	for (const std::string& name : namesOf (section)) {
	    entries.push_back ({ name, QString::fromStdString (name), QString () });
	}
    }

    return entries;
}

// the Add window of the original: "Add <kind>", what the kind is, and every element with its name and a line about it
// `var_url_editor_particleeditor_<section>` of the install's var_en-us.json
std::string ParticleEditorDialog::documentationUrl (const std::string& section) {
    static const std::map<std::string, std::string> pages = {
	{ "renderer", "https://docs.wallpaperengine.io/en/scene/particles/component/renderer.html" },
	{ "emitter", "https://docs.wallpaperengine.io/en/scene/particles/component/emitter.html" },
	{ "initializer", "https://docs.wallpaperengine.io/en/scene/particles/component/initializer.html" },
	{ "operator", "https://docs.wallpaperengine.io/en/scene/particles/component/operator.html" },
	{ "children", "https://docs.wallpaperengine.io/en/scene/particles/component/children.html" },
	{ "general", "https://docs.wallpaperengine.io/en/scene/particles/introduction.html" },
    };
    const auto found = pages.find (section);

    return found != pages.end () ? found->second : pages.at ("general");
}

std::string ParticleEditorDialog::chooseElement (const std::string& section, std::optional<std::vector<Entry>> given) {
    static const std::map<std::string, std::pair<const char*, const char*>> texts = {
	{ "emitter", { "Add Emitter", "Select an emitter that creates new particles." } },
	{ "initializer", { "Add Initializer", "Select an initializer that is applied when a particle spawns." } },
	{ "operator", { "Add Operator", "Select an operator that simulates the particle over time." } },
	{ "renderer", { "Add Renderer", "Select a renderer that controls the way particles are displayed." } },
	{ "children", { "Add Child", "Select an existing particle system as a child." } },
    };
    const auto text = texts.find (section);
    const auto entries = given ? *given : catalogue (section, m_locale);

    QDialog window (this);
    auto* layout = new QVBoxLayout (&window);
    auto* list = new QListWidget;
    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Cancel);

    window.setWindowTitle (text != texts.end () ? text->second.first : "Add");
    window.resize (520, 520);

    if (text != texts.end ()) {
	layout->addWidget (new QLabel (text->second.second));
    }

    for (const Entry& entry : entries) {
	auto* item
	    = new QListWidgetItem (entry.description.isEmpty () ? entry.title : entry.title + "\n" + entry.description);

	item->setData (Qt::UserRole, QString::fromStdString (entry.name));
	list->addItem (item);
    }

    layout->addWidget (list, 1);

    // the link at the bottom of the original's window: the documentation page of the section
    auto* documentation = new QPushButton ("Documentation");

    documentation->setFlat (true);
    documentation->setCursor (Qt::PointingHandCursor);
    connect (documentation, &QPushButton::clicked, &window, [section] {
	QDesktopServices::openUrl (QUrl (QString::fromStdString (documentationUrl (section))));
    });
    layout->addWidget (documentation, 0, Qt::AlignLeft);
    layout->addWidget (buttons);

    std::string chosen;

    connect (list, &QListWidget::itemActivated, &window, [&chosen, &window] (QListWidgetItem* item) {
	chosen = item->data (Qt::UserRole).toString ().toStdString ();
	window.accept ();
    });
    connect (buttons, &QDialogButtonBox::rejected, &window, &QDialog::reject);
    window.exec ();

    return chosen;
}

ParticleEditorDialog::~ParticleEditorDialog () = default;

void ParticleEditorDialog::setPreview (const QString& engine, const QString& assets) {
    m_renderer = std::make_unique<PreviewRenderer> ();
    m_renderer->setEngine (engine);
    m_renderer->setAssets (assets);
    m_renderer->setLive (true);
    m_renderer->setDelayFrames (30);

    if (!m_renderer->problem ().isEmpty ()) {
	m_renderer.reset ();

	return;
    }

    m_pictureColumn->show ();
    m_stats = new QLabel (m_picture);
    m_stats->setStyleSheet ("background-color: rgba(255, 255, 255, 80); color: #000; padding: 2px 4px;");
    m_stats->setTextFormat (Qt::RichText);
    m_stats->hide ();
    connect (m_renderer.get (), &PreviewRenderer::rendered, this, [this] (const QImage& image) {
	m_image = image;
	drawPicture ();

	// the engine's numbers of the picture just drawn, top right like the original's overlay
	if (const auto stats = m_renderer->engineStats (); stats.valid) {
	    const QStringList rows
		= statsRows (stats.particles, stats.particleCapacity, stats.particleBytes, stats.particleMilliseconds);
	    const QStringList labels { "Particle count:", "Particle memory (MB):", "Particle simulation time (ms):" };
	    QString html = "<table cellspacing='0' cellpadding='1'>";

	    for (int i = 0; i < rows.size (); i++) {
		html += "<tr><td>" + labels[i] + "</td><td align='right'>&nbsp;&nbsp;" + rows[i] + "</td></tr>";
	    }

	    m_stats->setText (html + "</table>");
	    m_stats->adjustSize ();
	    m_stats->move (std::max (0, m_picture->width () - m_stats->width () - 6), 6);
	    m_stats->setVisible (m_viewport.stats);
	}
    });
    schedulePreview ();
}

QImage ParticleEditorDialog::shownPicture () const { return m_picture->pixmap ().toImage (); }

bool ParticleEditorDialog::hasPicture () const { return m_picture != nullptr && !m_picture->pixmap ().isNull (); }

void ParticleEditorDialog::schedulePreview () {
    if (m_renderer != nullptr) {
	m_previewTimer->start ();
    }
}

void ParticleEditorDialog::buildViewportRow (QVBoxLayout* layout) {
    auto* row = new QHBoxLayout;
    auto* reset = new QPushButton ("Reset");

    m_statsBox = new QCheckBox ("Show Stats");
    m_axisBox = new QCheckBox ("Show Axis");
    m_colourButton = new QPushButton;
    m_colourButton->setFixedSize (46, 26);
    m_colourButton->setToolTip ("Color");

    for (QWidget* one : std::initializer_list<QWidget*> { m_statsBox, m_axisBox, m_colourButton, reset }) {
	row->addWidget (one);
    }

    row->addStretch (1);
    layout->addLayout (row);
    connect (m_statsBox, &QCheckBox::toggled, this, [this] (bool on) {
	auto viewport = m_viewport;

	viewport.stats = on;
	setViewport (viewport);
    });
    connect (m_axisBox, &QCheckBox::toggled, this, [this] (bool on) {
	auto viewport = m_viewport;

	viewport.axis = on;
	setViewport (viewport);
    });
    connect (m_colourButton, &QPushButton::clicked, this, [this] {
	auto viewport = m_viewport;

	viewport.colour = QColorDialog::getColor (m_viewport.colour, this, "Color");

	if (viewport.colour.isValid ()) {
	    setViewport (viewport);
	}
    });
    connect (reset, &QPushButton::clicked, this, [this] { setViewport ({}); });
    setViewport ({});
}

void ParticleEditorDialog::setViewport (const Viewport& viewport) {
    const bool repaint = viewport.colour != m_viewport.colour;

    m_viewport = viewport;

    const QSignalBlocker statsBlocker (m_statsBox);
    const QSignalBlocker axisBlocker (m_axisBox);

    m_statsBox->setChecked (viewport.stats);
    m_axisBox->setChecked (viewport.axis);
    m_colourButton->setStyleSheet ("background-color: " + viewport.colour.name () + ";");

    if (m_stats != nullptr) {
	m_stats->setVisible (viewport.stats && !m_stats->text ().isEmpty ());
    }

    drawPicture ();

    if (repaint) {
	schedulePreview ();
    }
}

void ParticleEditorDialog::drawPicture () {
    if (m_image.isNull ()) {
	return;
    }

    QPixmap shown
	= QPixmap::fromImage (m_image).scaled (m_picture->size (), Qt::KeepAspectRatio, Qt::SmoothTransformation);

    if (m_viewport.axis) {
	QPainter painter (&shown);
	const QPointF middle = QRectF (shown.rect ()).center ();
	const double length = shown.height () / 6.0;

	painter.setRenderHint (QPainter::Antialiasing);
	painter.setPen (QPen (QColor (230, 60, 60), 2));
	painter.drawLine (middle, middle + QPointF (length, 0.0));
	painter.setPen (QPen (QColor (70, 200, 70), 2));
	painter.drawLine (middle, middle - QPointF (0.0, length));
    }

    m_picture->setPixmap (shown);
}

void ParticleEditorDialog::showTable (bool on) {
    m_table->setVisible (on);
    m_keyButtons->setVisible (on);
    m_materialArea->setVisible (!on);
}

void ParticleEditorDialog::showMaterial () {
    if (QTreeWidgetItem* general = m_tree->topLevelItem (0); general != nullptr && general->childCount () > 0) {
	m_tree->setCurrentItem (general->child (0));
    }
}

void ParticleEditorDialog::renderPreview () {
    if (m_renderer == nullptr) {
	return;
    }

    commit ();

    auto project = WallpaperEngine::Editor::ProjectBuilder::create2D ("particle", 1920, 1080);
    const std::string text = m_data.dump (1, '\t');

    const QColor& back = m_viewport.colour;

    project.scene ().setGeneral (
	"clearcolor",
	WallpaperEngine::Editor::ObjectTemplates::vector3 (
	    static_cast<float> (back.redF ()), static_cast<float> (back.greenF ()), static_cast<float> (back.blueF ())
	)
    );

    if (m_host.file) {
	addUsedFiles (project, m_data, m_host.file);
    }

    project.addFile ("particles/preview.json", std::vector<uint8_t> (text.begin (), text.end ()));
    project.scene ().addObject (WallpaperEngine::Editor::ObjectTemplates::particleSystem ("preview", 960.0f, 540.0f));
    m_renderer->render (project, std::nullopt, QSize (640, 360));
}

void ParticleEditorDialog::setHost (const Host& host) {
    m_host = host;
    m_opened = host.current;
    m_header->setVisible (!host.files.isEmpty ());
    m_files->clear ();

    for (const QString& file : host.files) {
	m_files->addItem (QFileInfo (file).completeBaseName (), file);
    }

    m_files->setCurrentIndex (m_files->findData (host.current));
    rebuildTree ();
}

bool ParticleEditorDialog::edited () const { return m_data != m_saved; }

// a file that was only looked at, or could not be read, stays as it is
void ParticleEditorDialog::saveCurrent () {
    commit ();

    if (!m_host.current.isEmpty () && m_host.save && edited ()) {
	m_host.save (m_host.current, m_data);
	m_saved = m_data;
    }
}

// Escape and the window's own button do what Close does, like in the original
void ParticleEditorDialog::reject () {
    // an open cell gives its value when it loses the focus
    m_tree->setFocus ();
    commit ();
    accept ();
}

void ParticleEditorDialog::switchTo (const QString& file) {
    saveCurrent ();
    m_host.current = file;

    const json loaded = !file.isEmpty () && m_host.load ? m_host.load (file) : json::object ();

    m_data = loaded.is_object () ? loaded : json::object ();
    m_saved = m_data;
    m_history = { m_data };
    m_historyAt = 0;
    updateHistoryButtons ();
    m_files->clear ();

    for (const QString& known : m_host.files) {
	m_files->addItem (QFileInfo (known).completeBaseName (), known);
    }

    m_files->setCurrentIndex (m_files->findData (file));
    rebuildTree ();
    setWindowTitle ("Particle - " + QFileInfo (file).completeBaseName ());
}

void ParticleEditorDialog::duplicateElement () {
    QTreeWidgetItem* item = m_tree->currentItem ();

    if (item == nullptr || item->parent () == nullptr) {
	return;
    }

    commit ();

    const std::string section = item->data (0, Qt::UserRole).toString ().toStdString ();
    const int index = item->data (0, Qt::UserRole + 2).toInt ();

    if (!m_data.contains (section) || !m_data[section].is_array () || index < 0
	|| static_cast<size_t> (index) >= m_data[section].size ()) {
	return;
    }

    json copy = m_data[section][static_cast<size_t> (index)];

    if (copy.is_object () && !giveId (section, copy)) {
	return;
    }

    m_data[section].insert (m_data[section].begin () + index + 1, copy);
    remember ();
    rebuildTree (QString::fromStdString (section), index + 1);
}
}
