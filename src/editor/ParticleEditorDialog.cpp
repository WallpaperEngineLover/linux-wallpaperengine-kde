#include "ParticleEditorDialog.h"

#include <algorithm>
#include <functional>
#include <map>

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
#include <QPushButton>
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
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"

using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::stringField;

namespace Editor {
using nlohmann::json;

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
		{ "layerimage", R"({"name": "layerimage", "rate": 20})" } } },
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
		{ "collisionmodel", R"({"name": "collisionmodel"})" } } },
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

	    if (heading->data (0, Qt::UserRole).toString () != section) {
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

    Options optionsOf (const std::string& element, const std::string& key, const json& strings) {
	static const std::vector<std::string> remapValues = { "lifetimefraction",
							      "maxlifetime",
							      "size",
							      "opacity",
							      "speed",
							      "rotation",
							      "angularspeed",
							      "distancetocontrolpoint",
							      "positionbetweentwocontrolpoints",
							      "runtime",
							      "timeofday",
							      "particlesystemtime",
							      "layertime",
							      "color",
							      "position",
							      "velocity",
							      "controlpoint",
							      "deltatocontrolpoint",
							      "directiontocontrolpoint",
							      "layerorigin" };
	static const std::vector<std::string> eventInputs
	    = { "setcolor",           "multiplycolor",     "setopacity",
		"multiplyopacity",    "setcoloropacity",   "multiplycoloropacity",
		"setvelocity",        "addvelocity",       "setsize",
		"multiplysize",       "setrotation",       "addrotation",
		"setangularvelocity", "addangularvelocity" };
	std::vector<std::string> values;
	std::string prefix;

	if (element == "remapvalue" || element == "remapinitialvalue") {
	    if (key == "input" || key == "output") {
		values = remapValues;
		prefix = "ui_editor_particle_remap_value_option_";
	    } else if (key == "operation") {
		values = { "remap", "multiply", "add", "subtract" };
		prefix = "ui_editor_particle_remap_value_operation_";
	    } else if (key == "transformfunction") {
		values = { "none", "sine", "square", "saw", "triangle", "simplexnoise", "fbmnoise" };
		prefix = "ui_editor_particle_remap_value_transform_function_";
	    } else if (key == "inputcomponent" || key == "outputcomponent") {
		values = { "all", "x", "y", "z", "sum", "average", "max", "min" };
	    }
	} else if (
	    (element == "inheritvaluefromevent" || element == "inheritinitialvaluefromevent") && key == "input"
	) {
	    values = eventInputs;
	    prefix = "ui_editor_particle_inherit_value_from_event_option_";
	} else if (element == "children" && key == "type") {
	    values = { "static", "eventfollow", "eventspawn", "eventdeath" };
	} else if (element.starts_with ("collision") && key == "collisionbehavior") {
	    values = { "bounce", "slide", "stop", "delete" };
	}

	Options options;

	for (const std::string& value : values) {
	    const auto title = strings.find (prefix + value);

	    options.emplace_back (
		QString::fromStdString (value),
		!prefix.empty () && title != strings.end () && title->is_string ()
		    ? QString::fromStdString (title->get<std::string> ())
		    : QString::fromStdString (value)
	    );
	}

	return options;
    }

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

	void setEditorData (QWidget* editor, const QModelIndex& index) const override {
	    if (auto* spin = editor->property ("slider").value<QObject*> ()) {
		qobject_cast<QSpinBox*> (spin)->setValue (index.data (Qt::EditRole).toString ().toInt ());
	    } else if (auto* box = qobject_cast<QComboBox*> (editor)) {
		box->setCurrentIndex (std::max (0, box->findData (index.data (Qt::EditRole).toString ())));
	    } else {
		QStyledItemDelegate::setEditorData (editor, index);
	    }
	}

	void setModelData (QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override {
	    if (auto* spin = editor->property ("slider").value<QObject*> ()) {
		model->setData (index, QString::number (qobject_cast<QSpinBox*> (spin)->value ()), Qt::EditRole);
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

std::optional<std::pair<int, int>> ParticleEditorDialog::sliderRange (const std::string& key) {
    if (key == "audioprocessingfrequencystart" || key == "audioprocessingfrequencyend") {
	return std::pair { 0, 15 };
    }

    return std::nullopt;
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

    auto* layout = new QVBoxLayout (this);

    buildHeader (layout);
    buildPanes (layout);
    buildFooter (layout);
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
	    commit ();
	    m_host.save (m_host.current, m_data);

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
	    switchTo (m_host.files.isEmpty () ? QString () : m_host.files.first ());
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
		if (m_shownSection.isEmpty () || m_shownIndex < 0 || m_table->item (row, 0) == nullptr) {
		    return {};
		}

		const json& element = m_data[m_shownSection.toStdString ()][static_cast<size_t> (m_shownIndex)];

		return optionsOf (
		    m_shownSection == "children" ? std::string ("children")
			: element.is_object ()   ? element.value ("name", std::string ())
						 : std::string (),
		    m_table->item (row, 0)->text ().trimmed ().toStdString (), m_strings
		);
	    },
	    [this] (int row) -> std::optional<std::pair<int, int>> {
		if (m_table->item (row, 0) == nullptr) {
		    return std::nullopt;
		}

		return sliderRange (m_table->item (row, 0)->text ().trimmed ().toStdString ());
	    },
	    m_table
	)
    );
    rightLayout->addWidget (m_table, 1);

    auto* tableButtons = new QHBoxLayout;
    auto* addKey = new QPushButton ("Add Key");
    auto* removeKey = new QPushButton ("Remove Key");

    tableButtons->addWidget (addKey);
    tableButtons->addWidget (removeKey);
    tableButtons->addStretch (1);
    rightLayout->addLayout (tableButtons);
    split->addWidget (left);
    split->addWidget (right);

    m_picture = new QLabel;
    m_picture->setMinimumWidth (320);
    m_picture->setAlignment (Qt::AlignCenter);
    m_picture->setStyleSheet ("background-color: #000;");
    m_picture->hide ();
    split->addWidget (m_picture);
    split->setStretchFactor (1, 1);
    split->setSizes ({ 280, 440, 320 });

    m_previewTimer = new QTimer (this);
    m_previewTimer->setSingleShot (true);
    m_previewTimer->setInterval (600);
    connect (m_previewTimer, &QTimer::timeout, this, &ParticleEditorDialog::renderPreview);
    connect (m_table, &QTableWidget::itemChanged, this, [this] {
	if (!m_filling) {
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
	if (m_table->currentRow () >= 0) {
	    m_table->removeRow (m_table->currentRow ());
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

void ParticleEditorDialog::rebuildTree (const QString& keepSection, int keepIndex) {
    m_filling = true;
    m_tree->clear ();
    m_shownSection.clear ();
    m_shownIndex = -1;
    m_shownSettings = false;

    auto* settings = new QTreeWidgetItem (m_tree, QStringList ("General"));

    settings->setData (0, Qt::UserRole + 1, true);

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

    const auto fill = [this] (const json& values, bool skipArrays) {
	for (const auto& [key, value] : values.items ()) {
	    if (skipArrays && value.is_array ()) {
		continue;
	    }

	    const int row = m_table->rowCount ();

	    m_table->insertRow (row);
	    auto* keyItem = new QTableWidgetItem (QString::fromStdString (key));

	    keyItem->setToolTip (keyItem->text ());
	    m_table->setItem (row, 0, keyItem);
	    m_table->setItem (row, 1, new QTableWidgetItem (textOf (value)));
	}
    };

    if (item != nullptr && item->data (0, Qt::UserRole + 1).toBool ()) {
	m_shownSettings = true;
	fill (m_data, true);
    } else if (item != nullptr && item->parent () != nullptr) {
	m_shownSection = item->data (0, Qt::UserRole).toString ();
	m_shownIndex = item->data (0, Qt::UserRole + 2).toInt ();

	const json& element = m_data[m_shownSection.toStdString ()][static_cast<size_t> (m_shownIndex)];

	if (element.is_object ()) {
	    fill (element, false);
	}
    }

    m_filling = false;
}

void ParticleEditorDialog::commit () {
    if (m_filling || (!m_shownSettings && m_shownIndex < 0)) {
	return;
    }

    json values = json::object ();

    for (int row = 0; row < m_table->rowCount (); row++) {
	if (m_table->item (row, 0) == nullptr || m_table->item (row, 1) == nullptr) {
	    continue;
	}

	const std::string key = m_table->item (row, 0)->text ().trimmed ().toStdString ();

	if (!key.empty ()) {
	    values[key] = valueOf (m_table->item (row, 1)->text ());
	}
    }

    if (m_shownSettings) {
	json kept = json::object ();

	for (const auto& [key, value] : m_data.items ()) {
	    if (value.is_array ()) {
		kept[key] = value;
	    }
	}

	for (const auto& [key, value] : values.items ()) {
	    kept[key] = value;
	}

	m_data = kept;
	remember ();

	return;
    }

    json& list = m_data[m_shownSection.toStdString ()];

    if (list.is_array () && m_shownIndex >= 0 && m_shownIndex < static_cast<int> (list.size ())) {
	list[static_cast<size_t> (m_shownIndex)] = values;

	if (QTreeWidgetItem* current = m_tree->currentItem (); current != nullptr && hasString (values, "name")) {
	    current->setText (0, QString::fromStdString (values["name"].get<std::string> ()));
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

void ParticleEditorDialog::addElement (const std::string& section, const std::string& name) {
    commit ();

    json element = name.empty () ? json::object () : templateOf (section, name);

    if (element.is_null ()) {
	element = { { "name", name } };
    }

    if (element.is_object () && section != "controlpoint" && !element.contains ("id")) {
	element["id"] = nextElementId ();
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

    m_picture->show ();
    m_stats = new QLabel (m_picture);
    m_stats->setStyleSheet ("background-color: rgba(255, 255, 255, 80); color: #000; padding: 2px 4px;");
    m_stats->setTextFormat (Qt::RichText);
    m_stats->hide ();
    connect (m_renderer.get (), &PreviewRenderer::rendered, this, [this] (const QImage& image) {
	m_picture->setPixmap (
	    QPixmap::fromImage (image).scaled (m_picture->size (), Qt::KeepAspectRatio, Qt::SmoothTransformation)
	);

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
	    m_stats->show ();
	}
    });
    schedulePreview ();
}

bool ParticleEditorDialog::hasPicture () const { return m_picture != nullptr && !m_picture->pixmap ().isNull (); }

void ParticleEditorDialog::schedulePreview () {
    if (m_renderer != nullptr) {
	m_previewTimer->start ();
    }
}

void ParticleEditorDialog::renderPreview () {
    if (m_renderer == nullptr) {
	return;
    }

    commit ();

    auto project = WallpaperEngine::Editor::ProjectBuilder::create2D ("particle", 1920, 1080);
    const std::string text = m_data.dump (1, '\t');

    project.scene ().setGeneral ("clearcolor", "0 0 0");
    project.addFile ("particles/preview.json", std::vector<uint8_t> (text.begin (), text.end ()));
    project.scene ().addObject (WallpaperEngine::Editor::ObjectTemplates::particleSystem ("preview", 960.0f, 540.0f));
    m_renderer->render (project, std::nullopt, QSize (640, 360));
}

void ParticleEditorDialog::setHost (const Host& host) {
    m_host = host;
    m_header->setVisible (!host.files.isEmpty ());
    m_files->clear ();

    for (const QString& file : host.files) {
	m_files->addItem (QFileInfo (file).completeBaseName (), file);
    }

    m_files->setCurrentIndex (m_files->findData (host.current));
}

void ParticleEditorDialog::switchTo (const QString& file) {
    commit ();

    if (!m_host.current.isEmpty () && m_host.save) {
	m_host.save (m_host.current, m_data);
    }

    m_host.current = file;

    const json loaded = !file.isEmpty () && m_host.load ? m_host.load (file) : json::object ();

    m_data = loaded.is_object () ? loaded : json::object ();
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

    if (copy.is_object () && section != "controlpoint") {
	copy.erase ("id");
	copy["id"] = nextElementId ();
    }

    m_data[section].insert (m_data[section].begin () + index + 1, copy);
    remember ();
    rebuildTree (QString::fromStdString (section), index + 1);
}
}
