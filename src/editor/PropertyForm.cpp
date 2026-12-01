#include "PropertyForm.h"
#include "EditorHelpers.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "WallpaperEngine/Data/Utils/LowerCase.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDataStream>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMap>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "EditorTheme.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/AssetJson.h"

using nlohmann::json;

using WallpaperEngine::Editor::hasBoolean;
using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace {
    class RowReveal : public QObject {
    public:
	RowReveal (QWidget* row, QToolButton* button) : QObject (row), m_row (row), m_button (button) {
	    if (QMenu* menu = button->menu ()) {
		connect (menu, &QMenu::aboutToHide, this, [this] { m_button->setVisible (m_row->underMouse ()); });
	    }
	}

    protected:
	bool eventFilter (QObject* watched, QEvent* event) override {
	    if (watched == m_row && event->type () == QEvent::Enter) {
		m_button->show ();
	    } else if (
		watched == m_row && event->type () == QEvent::Leave
		&& !(m_button->menu () != nullptr && m_button->menu ()->isVisible ())
	    ) {
		m_button->hide ();
	    }

	    return false;
	}

    private:
	QWidget* m_row;
	QToolButton* m_button;
    };

    constexpr double PI = std::numbers::pi;

    const std::set<std::string>& hiddenKeys () {
	static const std::set<std::string> keys = { "id",
						    "name",
						    "origin",
						    "angles",
						    "scale",
						    "visible",
						    "image",
						    "particle",
						    "sound",
						    "model",
						    "text",
						    "light",
						    "effects",
						    "parent",
						    "dependencies",
						    "animationlayers",
						    "instanceoverride",
						    "camera",
						    "path",
						    "queuemode" };

	return keys;
    }

    QString titleOf (const json& object) {
	if (object.contains ("camera")) {
	    return "Camera";
	}

	if (object.contains ("particle")) {
	    return "Particle";
	}

	if (object.contains ("sound")) {
	    return "Sound";
	}

	if (object.contains ("light")) {
	    return "Light";
	}

	if (object.contains ("text")) {
	    return "Text Layer";
	}

	if (object.contains ("model")) {
	    return "Model";
	}

	return "Image Layer";
    }

    QString pathOf (const json& object) {
	for (const char* key : { "image", "particle", "model" }) {
	    if (object.contains (key) && object[key].is_string ()) {
		return QString::fromStdString (object[key].get<std::string> ());
	    }
	}

	if (object.contains ("sound") && object["sound"].is_array () && !object["sound"].empty ()
	    && object["sound"][0].is_string ()) {
	    return QString::fromStdString (object["sound"][0].get<std::string> ());
	}

	return {};
    }

    QHash<QString, QString>& installLabels () {
	static QHash<QString, QString> labels;

	return labels;
    }

    QString labelOf (const std::string& key, const json& object) {
	static const std::map<std::string, QString> names = { { "alpha", "Opacity" },
							      { "brightness", "Brightness" },
							      { "color", "Tint color" },
							      { "colorBlendMode", "Blend mode" },
							      { "blend", "Blend mode" },
							      { "alignment", "Alignment" },
							      { "castshadow", "Cast shadow" },
							      { "castvolumetrics", "Cast volumetrics" },
							      { "usecookie", "Project texture" },
							      { "perspective", "Perspective rendering" },
							      { "size", "Size" },
							      { "visible", "Visible" },
							      { "volume", "Volume" },
							      { "font", "Font" },
							      { "pointsize", "Point size" },
							      { "padding", "Padding" },
							      { "horizontalalign", "Horizontal alignment" },
							      { "verticalalign", "Vertical alignment" },
							      { "maxwidth", "Maximum width" },
							      { "limitrows", "Limit rows" },
							      { "anchor", "Anchor" },
							      { "disablepropagation", "Disable click propagation" },
							      { "solid", "Enable click events" } };

	if (const auto found = names.find (key); found != names.end ()) {
	    if (key == "size" && hasString (object, "image")
		&& object["image"].get<std::string> ().find ("solidlayer") != std::string::npos) {
		return "Resolution";
	    }

	    return found->second;
	}

	if (const auto known = installLabels ().constFind (QString::fromStdString (key).toLower ());
	    known != installLabels ().constEnd ()) {
	    return known.value ();
	}

	QString label = QString::fromStdString (key);

	label[0] = label[0].toUpper ();

	return label;
    }

    const char* AXIS_STYLES[] = { "color: #e02020;", "color: #20b020;", "color: #3060ff;", "color: #d5d8de;" };

    QString numberText (double value, int decimals = 5) {
	// as the original's fields show it: no trailing zeros
	QString text = QString::number (value, 'f', decimals);

	while (text.contains ('.') && (text.endsWith ('0') || text.endsWith ('.'))) {
	    text.chop (1);

	    if (!text.contains ('.')) {
		break;
	    }
	}

	return text;
    }

    bool isBound (const json& value) {
	return value.is_object ()
	    && (value.contains ("user") || value.contains ("script") || value.contains ("animation"));
    }
}

PropertyForm::PropertyForm (QWidget* parent) : QScrollArea (parent) {
    setWidgetResizable (true);
    setFrameShape (QFrame::NoFrame);
    setHorizontalScrollBarPolicy (Qt::ScrollBarAlwaysOff);
    setStyleSheet ("QScrollArea { background-color: #14161a; } QLabel { font-size: 11px; }");
    m_content = new QWidget;
    m_content->setObjectName ("propertyContent");
    m_content->setStyleSheet ("#propertyContent { background-color: #14161a; }");
    m_layout = new QVBoxLayout (m_content);
    m_layout->setContentsMargins (8, 10, 8, 10);
    m_layout->setSpacing (6);
    setWidget (m_content);
}

void PropertyForm::clear () {
    if (m_raw != nullptr) {
	m_raw->setParent (nullptr);
    }

    // a button's own toggled slot may be what rebuilds the form, and Qt 6.4's QAbstractButton::setChecked still reads
    // the button after the signal: the widgets go at the next pass of the event loop
    while (QLayoutItem* item = m_layout->takeAt (0)) {
	if (QWidget* widget = item->widget ()) {
	    widget->hide ();
	    widget->deleteLater ();
	}

	delete item;
    }

    m_lockButton = nullptr;
    m_updaters.clear ();
    m_signature.clear ();
}

void PropertyForm::loadLabels (const QString& localeFile) {
    auto& labels = installLabels ();

    labels.clear ();

    QFile file (localeFile);

    if (localeFile.isEmpty () || !file.open (QIODevice::ReadOnly)) {
	return;
    }

    const json strings = json::parse (file.readAll ().toStdString (), nullptr, false);
    const std::string prefix = "ui_editor_properties_";

    if (!strings.is_object ()) {
	return;
    }

    for (const auto& [key, value] : strings.items ()) {
	if (!key.starts_with (prefix) || !value.is_string ()) {
	    continue;
	}

	const std::string text = value.get<std::string> ();
	std::string name = key.substr (prefix.size ());

	if (text.empty () || text.size () > 40 || text.find ("{{") != std::string::npos
	    || text.find ('\n') != std::string::npos) {
	    continue;
	}

	name.erase (std::remove (name.begin (), name.end (), '_'), name.end ());
	labels.insert (QString::fromStdString (name), QString::fromStdString (text));
    }
}

void PropertyForm::setPointOfView (int cameraId) {
    m_pointOfView = cameraId;

    if (m_povButton == nullptr) {
	return;
    }

    const bool on = cameraId >= 0 && m_povButton->property ("camera").toInt () == cameraId;

    m_povButton->setText (on ? "Exit Camera POV" : "Edit Camera POV");
    m_povButton->setProperty ("primary", !on);
    m_povButton->setProperty ("success", on);
    m_povButton->style ()->unpolish (m_povButton);
    m_povButton->style ()->polish (m_povButton);
}

void PropertyForm::setLocked (bool locked) {
    if (m_lockButton != nullptr) {
	m_lockButton->setChecked (locked);

	return;
    }

    m_locked = locked;
}

void PropertyForm::setObject (int id, const json* object, QWidget* raw) {
    m_raw = raw;

    if (object == nullptr) {
	clear ();
	m_id = -1;

	return;
    }

    std::string signature;

    for (const auto& [key, value] : object->items ()) {
	signature += key + (isBound (value) ? "!" : "") + ",";
    }

    signature += (object->contains ("dependencies") ? (*object)["dependencies"].dump () : std::string ()) + "|"
	+ std::to_string (m_imageEmitters);

    for (const auto& [layer, name] : m_candidates) {
	signature += "|" + std::to_string (layer) + name.toStdString ();
    }

    if (id == m_id && signature == m_signature) {
	refresh (*object);

	return;
    }

    clear ();
    m_id = id;
    m_locked = false;
    build (*object);
    m_signature = signature;
}

void PropertyForm::setScene (const json& root, QWidget* raw) {
    m_raw = raw;

    std::string signature = "scene:";

    for (const char* section : { "general", "camera" }) {
	if (root.contains (section) && root[section].is_object ()) {
	    for (const auto& [key, value] : root[section].items ()) {
		signature += std::string (section) + "." + key + (isBound (value) ? "!" : "") + ",";
	    }
	}
    }

    if (signature == m_signature) {
	for (const auto& [full, update] : m_updaters) {
	    const size_t dot = full.find ('.');

	    if (dot != std::string::npos && root.contains (full.substr (0, dot))
		&& root[full.substr (0, dot)].contains (full.substr (dot + 1))) {
		update (root[full.substr (0, dot)][full.substr (dot + 1)]);
	    }
	}

	return;
    }

    clear ();
    m_id = -2;
    buildScene (root);
    m_signature = signature;
}

void PropertyForm::buildScene (const json& root) {
    const auto section = [&root] (const char* name) -> const json* {
	return root.contains (name) && root[name].is_object () ? &root[name] : nullptr;
    };
    const json* general = section ("general");
    const auto heading = [this] (const QString& title) {
	auto* label = new QLabel (title);

	label->setStyleSheet ("font-size: 20px;");
	label->setContentsMargins (0, 10, 0, 0);
	m_layout->addWidget (label);
    };
    // one row for general.<key>: the file's value, or the default when the file has none (the original shows its fields
    // whether the file names them or not)
    const auto row = [this, general] (const std::string& key, const QString& label, const json& fallback) {
	const json value = general != nullptr && general->contains (key) ? (*general)[key] : fallback;
	const std::string full = "general." + key;

	if (isBound (value)) {
	    m_layout->addWidget (new QLabel (label + ": bound"));

	    return;
	}

	switch (PropertyEditors::kindOf (key, value)) {
	    case PropertyEditors::Kind::Bool:
		m_layout->addWidget (labelled (label, full, boolRow ("", full, value), true));
		break;
	    case PropertyEditors::Kind::Color:
		m_layout->addWidget (colourRow (label, full, value));
		break;
	    case PropertyEditors::Kind::Vector:
		m_layout->addWidget (vectorRow (label, full, value, false));
		break;
	    case PropertyEditors::Kind::Number:
	    case PropertyEditors::Kind::Integer:
		m_layout->addWidget (numberRow (label, full, value, false));
		break;
	    default:
		break;
	}
    };
    const auto on = [general] (const char* key) {
	return general != nullptr && general->contains (key) && (*general)[key].is_boolean ()
	    && (*general)[key].get<bool> ();
    };

    heading ("Bloom");

    auto* note = new QLabel (
	"Please note: Bloom effects require post-processing to be enabled in Wallpaper Engine performance settings."
    );

    note->setWordWrap (true);
    note->setStyleSheet ("font-style: italic;");
    m_layout->addWidget (note);
    row ("bloom", "Enabled", false);

    if (on ("bloom")) {
	row ("bloomstrength", "Strength", 2.0);
	row ("bloomthreshold", "Threshold", 0.65);
	row ("bloomtint", "Tint", "1.0 1.0 1.0");
    }

    heading ("General");
    row ("clearcolor", "Background color", "1.0 1.0 1.0");
    row ("ambientcolor", "Ambient color", "0.0 0.0 0.0");

    if (general != nullptr && general->contains ("skylightcolor")) {
	row ("skylightcolor", "Skylight color", "0.0 0.0 0.0");
    }

    heading ("Camera");
    row ("perspectiveoverridefov", "FOV", 95.0);
    row ("zoom", "Camera zoom", 1.0);
    row ("camerapreview", "Camera preview", false);
    heading ("Camera shake");
    row ("camerashake", "Enabled", false);

    if (on ("camerashake")) {
	row ("camerashakeamplitude", "Amplitude", 0.5);
	row ("camerashakeroughness", "Roughness", 1.0);
	row ("camerashakespeed", "Speed", 3.0);
    }

    heading ("Camera parallax");
    row ("cameraparallax", "Enabled", false);

    if (on ("cameraparallax")) {
	row ("cameraparallaxamount", "Amount", 0.5);
	row ("cameraparallaxdelay", "Delay", 0.1);
	row ("cameraparallaxmouseinfluence", "Mouse influence", 0.5);
    }

    if (m_raw != nullptr) {
	auto* group = new QPushButton (Icons::icon ("chevron-right", Colours::accent, 12), " All settings");

	group->setCheckable (true);
	group->setFlat (true);
	group->setStyleSheet (
	    "QPushButton { text-align: left; font-size: 14px; color: #e6e8ec; border: none; background: transparent; "
	    "padding: 8px 0 2px 0; }"
	);
	m_layout->addWidget (group);
	m_raw->setMinimumHeight (200);
	m_raw->setParent (m_content);
	m_raw->setVisible (false);
	m_layout->addWidget (m_raw);
	connect (group, &QPushButton::toggled, this, [group, raw = m_raw] (bool open) {
	    group->setIcon (Icons::icon (open ? "chevron-down" : "chevron-right", Colours::accent, 12));
	    raw->setVisible (open);
	});
    }

    m_layout->addStretch (1);
}

void PropertyForm::refresh (const json& object) {
    const json overrides = instanceOverrides (object);

    for (const auto& [key, update] : m_updaters) {
	if (key.starts_with (INSTANCE_PREFIX)) {
	    const std::string field = key.substr (INSTANCE_PREFIX.size ());

	    update (
		overrides.contains (field) ? overrides[field]
		    : field == "colorn"    ? json ("1.0 1.0 1.0")
					   : json (1.0)
	    );
	} else if (object.contains (key)) {
	    update (object[key]);
	}
    }
}

void PropertyForm::setConnectionContext (
    int imageEmitters, const std::vector<std::pair<int, QString>>& candidates,
    std::function<QPixmap (const QString&)> texturePicture, int collisionModels,
    const std::vector<std::pair<int, QString>>& puppets
) {
    m_imageEmitters = imageEmitters;
    m_candidates = candidates;
    m_texturePicture = std::move (texturePicture);
    m_collisionModels = collisionModels;
    m_puppets = puppets;
}

namespace {
    class ConnectionTile : public QLabel {
    public:
	std::function<void (int)> dropped;

	ConnectionTile () { setAcceptDrops (true); }

    protected:
	void dragEnterEvent (QDragEnterEvent* event) override {
	    if (event->mimeData ()->hasFormat ("application/x-qabstractitemmodeldatalist")) {
		event->acceptProposedAction ();
	    }
	}

	void dropEvent (QDropEvent* event) override {
	    QByteArray bytes = event->mimeData ()->data ("application/x-qabstractitemmodeldatalist");
	    QDataStream stream (&bytes, QIODevice::ReadOnly);

	    while (!stream.atEnd ()) {
		int row = 0;
		int column = 0;
		QMap<int, QVariant> roles;

		stream >> row >> column >> roles;

		if (roles.contains (Qt::UserRole + 1) && dropped) {
		    dropped (roles.value (Qt::UserRole + 1).toInt ());
		    event->setDropAction (Qt::CopyAction);
		    event->accept ();

		    return;
		}
	    }
	}
    };
}

namespace {
    int connectionOf (const json& object, const char* type, int index, std::string* mask) {
	int connected = -1;

	if (object.contains ("dependencies") && object["dependencies"].is_array ()) {
	    for (const auto& record : object["dependencies"]) {
		if (record.is_object () && record.value ("type", std::string ()) == type
		    && record.value ("index", -1) == index && record.contains ("id")
		    && record["id"].is_number_integer ()) {
		    connected = record["id"].get<int> ();

		    if (mask != nullptr) {
			*mask = stringField (record, "mask");
		    }
		}
	    }
	}

	return connected;
    }
}

void PropertyForm::addConnectionTile (
    QVBoxLayout* column, const QString& label, int connected, const std::vector<std::pair<int, QString>>& candidates,
    const QString& none, const std::function<void (int)>& request
) {
    QString name;

    for (const auto& [layer, layerName] : candidates) {
	if (layer == connected) {
	    name = layerName;
	}
    }

    auto* row = new QWidget;
    auto* line = new QHBoxLayout (row);
    auto* tile = new ConnectionTile;
    auto* text = new QVBoxLayout;
    QPixmap picture (72, 72);

    picture.fill (QColor ("#1d2733"));

    {
	QPainter painter (&picture);

	if (connected < 0) {
	    painter.setPen (QPen (QColor (Qt::white), 6));
	    painter.drawLine (20, 20, 52, 52);
	    painter.drawLine (52, 20, 20, 52);
	} else {
	    painter.drawPixmap (18, 18, Icons::icon ("layer-group", Colours::text, 36).pixmap (36, 36));
	}
    }

    tile->setPixmap (picture);
    tile->dropped = [request] (int layer) { request (layer); };
    line->setContentsMargins (0, 4, 0, 4);
    line->addWidget (tile);

    text->addWidget (
	new QLabel (connected < 0 ? label : label + ": " + (name.isEmpty () ? QString::number (connected) : name))
    );

    if (connected < 0) {
	auto* hint = new QToolButton;

	hint->setText ("Drag && drop compatible layer here, or click to pick one");
	hint->setStyleSheet ("QToolButton { border: none; color: #9aa0ab; text-align: left; font-size: 11px; }");
	connect (hint, &QToolButton::clicked, this, [this, request, hint, candidates, none] {
	    QMenu menu;

	    for (const auto& [layer, layerName] : candidates) {
		menu.addAction (layerName)->setData (layer);
	    }

	    if (menu.actions ().isEmpty ()) {
		menu.addAction (none)->setEnabled (false);
	    }

	    if (QAction* picked = menu.exec (hint->mapToGlobal (QPoint (0, hint->height ())))) {
		if (picked->isEnabled ()) {
		    request (picked->data ().toInt ());
		}
	    }
	});
	text->addWidget (hint);
    }

    line->addLayout (text, 1);

    if (connected >= 0) {
	auto* remove = new QPushButton ("x");

	remove->setProperty ("danger", true);
	connect (remove, &QPushButton::clicked, this, [request] { request (-1); });
	line->addWidget (remove);
    }

    column->addWidget (row);
}

void PropertyForm::addEmitterMaskRow (QVBoxLayout* column, int index, const std::string& mask) {
    auto* maskRow = new QWidget;
    auto* maskLine = new QHBoxLayout (maskRow);
    auto* maskTile = new QLabel;
    auto* maskText = new QVBoxLayout;
    QPixmap maskPicture (72, 72);
    const QPixmap made
	= !mask.empty () && m_texturePicture ? m_texturePicture (QString::fromStdString (mask)) : QPixmap ();

    maskPicture.fill (QColor ("#1d2733"));

    if (!made.isNull ()) {
	maskPicture = made.scaled (72, 72, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else if (mask.empty ()) {
	QPainter painter (&maskPicture);

	painter.setPen (QPen (QColor (Qt::white), 6));
	painter.drawLine (20, 20, 52, 52);
	painter.drawLine (52, 20, 20, 52);
    }

    maskTile->setPixmap (maskPicture);
    maskLine->setContentsMargins (0, 4, 0, 4);
    maskLine->addWidget (maskTile);
    maskText->addWidget (new QLabel ("Opacity mask"));

    auto* paint = new QPushButton (Icons::icon ("paint-brush", Colours::text, 12), " Paint");
    auto* pick = new QPushButton (Icons::icon ("folder-open", Colours::text, 12), QString ());
    auto* buttons = new QHBoxLayout;

    paint->setProperty ("primary", true);
    paint->setMinimumHeight (24);
    pick->setMinimumHeight (24);
    pick->setToolTip (mask.empty () ? "Choose a texture" : QString::fromStdString (mask));
    connect (paint, &QPushButton::clicked, this, [this, index] { emit emitterMaskPaintRequested (index); });
    connect (pick, &QPushButton::clicked, this, [this, index] { emit emitterMaskRequested (index); });
    buttons->addWidget (paint, 1);
    buttons->addWidget (pick);
    maskText->addLayout (buttons);
    maskLine->addLayout (maskText, 1);

    if (!mask.empty ()) {
	auto* clear = new QPushButton ("x");

	clear->setProperty ("danger", true);
	connect (clear, &QPushButton::clicked, this, [this, index] { emit emitterMaskCleared (index); });
	maskLine->addWidget (clear);
    }

    column->addWidget (maskRow);
}

QWidget* PropertyForm::connectionsBlock (const json& object) {
    auto* block = new QWidget;
    auto* column = new QVBoxLayout (block);

    column->setContentsMargins (0, 0, 0, 0);

    if (m_imageEmitters <= 0 && m_collisionModels <= 0) {
	return block;
    }

    auto* heading = new QLabel ("Layer Connections");

    heading->setStyleSheet ("font-size: 20px;");
    heading->setContentsMargins (0, 10, 0, 0);
    column->addWidget (heading);

    for (int index = 0; index < m_imageEmitters; index++) {
	std::string mask;
	const int connected = connectionOf (object, "emitterimage", index, &mask);
	const QString label
	    = m_imageEmitters > 1 ? QString ("Image emitter %1").arg (index + 1) : QString ("Image emitter");

	addConnectionTile (
	    column, label, connected, m_candidates, "No image layer to connect",
	    [this, index] (int layer) { emit emitterConnectionRequested (index, layer); }
	);

	if (connected >= 0) {
	    addEmitterMaskRow (column, index, mask);
	}
    }

    for (int index = 0; index < m_collisionModels; index++) {
	const int connected = connectionOf (object, "collisionmodel", index, nullptr);
	const QString label
	    = m_collisionModels > 1 ? QString ("Collision model %1").arg (index + 1) : QString ("Collision model");

	addConnectionTile (
	    column, label, connected, m_puppets, "No puppet layer to connect",
	    [this, index] (int layer) { emit collisionConnectionRequested (index, layer); }
	);
    }

    return block;
}

QWidget* PropertyForm::instanceBlock (const json& object) {
    auto* block = new QWidget;
    auto* column = new QVBoxLayout (block);
    auto* heading = new QLabel ("Particle Instance");
    auto* reset = new QPushButton ("Reset");
    const json overrides = instanceOverrides (object);

    column->setContentsMargins (0, 0, 0, 0);
    heading->setStyleSheet ("font-size: 20px;");
    heading->setContentsMargins (0, 10, 0, 0);
    reset->setMinimumHeight (26);
    connect (reset, &QPushButton::clicked, this, [this] { emit resetInstanceRequested (); });
    column->addWidget (heading);
    column->addWidget (reset);

    const auto value = [&overrides] (const char* key, const json& fallback) {
	return overrides.contains (key) ? overrides[key] : fallback;
    };

    column->addWidget (colourRow ("Color", INSTANCE_PREFIX + "colorn", value ("colorn", json ("1.0 1.0 1.0"))));

    for (const auto& [key, label, high] : { std::tuple<const char*, const char*, double> { "alpha", "Opacity", 1.0 },
					    { "rate", "Playback rate", 5.0 },
					    { "speed", "Speed", 5.0 },
					    { "size", "Size", 5.0 },
					    { "count", "Count", 2.0 },
					    { "lifetime", "Lifetime", 2.0 } }) {
	column->addWidget (numberRow (label, INSTANCE_PREFIX + key, value (key, json (1.0)), true, 0.0, high));
    }

    return block;
}

QWidget* PropertyForm::labelled (const QString& label, const std::string& key, QWidget* field, bool bindable) {
    auto* row = new QWidget;
    auto* column = new QVBoxLayout (row);
    auto* head = new QHBoxLayout;
    auto* name = new QLabel (label);

    column->setContentsMargins (0, 0, 0, 4);
    column->setSpacing (3);
    head->setContentsMargins (0, 0, 0, 0);
    head->addWidget (name, 1);

    const bool inline_ = qobject_cast<QCheckBox*> (field) != nullptr;

    if (inline_) {
	head->addWidget (field);
    }

    if (bindable) {
	auto* cog = new QToolButton;

	cog->setIcon (Icons::icon ("more", Colours::text, 14));
	cog->setToolTip ("Bind to a user property, a timeline animation or a script");
	cog->setAutoRaise (true);
	cog->setSizePolicy (QSizePolicy::Fixed, QSizePolicy::Fixed);
	cog->setProperty ("revealed", false);
	cog->setPopupMode (QToolButton::InstantPopup);

	auto* menu = new QMenu (cog);

	menu->addAction (Icons::icon ("user", Colours::text, 14), "Bind User Property", this, [this, key] {
	    emit bindUserPropertyRequested (QString::fromStdString (key));
	});

	menu->addAction (Icons::icon ("film", Colours::text, 14), "Bind Timeline Animation", this, [this, key] {
	    emit bindAnimationRequested (QString::fromStdString (key));
	});
	menu->addAction (Icons::icon ("code", Colours::text, 14), "Bind Script", this, [this, key] {
	    emit bindScriptRequested (QString::fromStdString (key));
	});

	cog->setMenu (menu);
	head->addWidget (cog);

	auto retain = cog->sizePolicy ();

	retain.setRetainSizeWhenHidden (true);
	cog->setSizePolicy (retain);
	cog->hide ();
	row->installEventFilter (new RowReveal (row, cog));
    }

    column->addLayout (head);

    if (!inline_) {
	column->addWidget (field);
    }

    return row;
}

QWidget* PropertyForm::fontRow (const json& value) {
    static const std::pair<const char*, const char*> SYSTEM[]
	= { { "systemfont_arial", "Arial" },       { "systemfont_calibri", "Calibri" },
	    { "systemfont_cambria", "Cambria" },   { "systemfont_comicsans", "Comic Sans" },
	    { "systemfont_consolas", "Consolas" }, { "systemfont_sansserif", "Sans serif" },
	    { "systemfont_segoe", "Segoe UI" },    { "systemfont_verdana", "Verdana" } };
    auto* box = new QComboBox;
    const QString current = value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ();

    for (const auto& [id, name] : SYSTEM) {
	box->addItem (name, QString (id));
    }

    box->insertSeparator (box->count ());

    for (const QString& path : m_fontChoices) {
	box->addItem (QFileInfo (path).completeBaseName (), path);
    }

    if (!current.isEmpty () && box->findData (current) < 0) {
	box->addItem (
	    QFileInfo (current).completeBaseName ().isEmpty () ? current : QFileInfo (current).completeBaseName (),
	    current
	);
    }

    box->insertSeparator (box->count ());
    box->addItem ("Import Font File...", QString ("\x01import"));
    box->setCurrentIndex (std::max (0, box->findData (current)));
    connect (box, &QComboBox::activated, this, [this, box] (int index) {
	const QString chosen = box->itemData (index).toString ();

	if (chosen == "\x01import") {
	    emit importFontRequested ();

	    return;
	}

	emit valueChanged ("font", json (chosen.toStdString ()));
    });
    m_updaters["font"] = [box] (const json& now) {
	const QSignalBlocker blocker (box);

	if (now.is_string () && box->findData (QString::fromStdString (now.get<std::string> ())) >= 0) {
	    box->setCurrentIndex (box->findData (QString::fromStdString (now.get<std::string> ())));
	}
    };

    return labelled ("Font", "font", box, false);
}

QWidget* PropertyForm::textRow (const QString& label, const std::string& key, const json& value) {
    auto* edit = new QLineEdit (
	value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString::fromStdString (value.dump ())
    );

    connect (edit, &QLineEdit::editingFinished, this, [this, edit, key] {
	emit valueChanged (QString::fromStdString (key), json (edit->text ().toStdString ()));
    });
    m_updaters[key] = [edit] (const json& now) {
	const QSignalBlocker blocker (edit);

	if (!edit->hasFocus ()) {
	    edit->setText (
		now.is_string () ? QString::fromStdString (now.get<std::string> ())
				 : QString::fromStdString (now.dump ())
	    );
	}
    };

    return labelled (label, key, edit, false);
}

QWidget* PropertyForm::vectorRow (const QString& label, const std::string& key, const json& value, bool angles) {
    const auto numbers = value.is_string () ? PropertyEditors::parseVector (value.get<std::string> ()) : std::nullopt;
    const size_t count = numbers ? std::min<size_t> (numbers->size (), 4) : 3;
    auto* holder = new QWidget;
    auto* line = new QHBoxLayout (holder);
    std::vector<QLineEdit*> edits;

    line->setContentsMargins (0, 0, 0, 0);
    line->setSpacing (2);

    static const char* const letters[] = { "X", "Y", "Z", "W" };
    const bool colourOrder = false;

    for (size_t i = 0; i < count; i++) {
	auto* letter = new QLabel (letters[i]);
	auto* edit = new QLineEdit;

	letter->setStyleSheet (AXIS_STYLES[colourOrder ? 3 : i]);
	edit->setMinimumWidth (36);
	edit->setFixedHeight (22);
	line->addWidget (letter);
	line->addWidget (edit, 1);
	edits.push_back (edit);
    }

    const auto show = [edits, angles] (const json& now) {
	const auto parsed = now.is_string () ? PropertyEditors::parseVector (now.get<std::string> ()) : std::nullopt;

	for (size_t i = 0; i < edits.size (); i++) {
	    const QSignalBlocker blocker (edits[i]);

	    if (parsed && i < parsed->size () && !edits[i]->hasFocus ()) {
		// the original shows angles in degrees and writes radians
		edits[i]->setText (angles ? numberText ((*parsed)[i] * 180.0 / PI, 3) : numberText ((*parsed)[i]));
	    }
	}
    };

    show (value);
    m_updaters[key] = show;

    for (QLineEdit* edit : edits) {
	connect (edit, &QLineEdit::editingFinished, this, [this, edits, key, angles, count] {
	    std::vector<double> values;

	    for (size_t i = 0; i < count; i++) {
		bool ok = false;
		const double typed = edits[i]->text ().trimmed ().replace (',', '.').toDouble (&ok);

		if (!ok) {
		    return;
		}

		values.push_back (angles ? typed * PI / 180.0 : typed);
	    }

	    emit valueChanged (QString::fromStdString (key), json (PropertyEditors::formatVector (values)));
	});
    }

    return labelled (label, key, holder);
}

QWidget* PropertyForm::numberRow (
    const QString& label, const std::string& key, const json& value, bool slider, double low, double high
) {
    auto* holder = new QWidget;
    auto* line = new QHBoxLayout (holder);
    auto* edit = new QLineEdit;

    line->setContentsMargins (0, 0, 0, 0);
    edit->setFixedHeight (22);
    edit->setFixedWidth (58);

    const auto show = [edit] (const json& now) {
	const QSignalBlocker blocker (edit);

	if (!edit->hasFocus ()) {
	    edit->setText (now.is_number () ? numberText (now.get<double> ()) : QString::fromStdString (now.dump ()));
	}
    };

    show (value);

    QSlider* bar = nullptr;

    if (slider) {
	bar = new QSlider (Qt::Horizontal);
	bar->setRange (0, 1000);
	line->addWidget (bar, 1);
    }

    line->addWidget (edit, bar == nullptr ? 1 : 0);

    const auto announce = [this, key, edit] {
	bool ok = false;
	const double typed = edit->text ().trimmed ().replace (',', '.').toDouble (&ok);

	if (ok) {
	    emit valueChanged (QString::fromStdString (key), json (typed));
	}
    };

    connect (edit, &QLineEdit::editingFinished, this, announce);

    if (bar != nullptr) {
	const auto place = [bar, low, high] (const json& now) {
	    const QSignalBlocker blocker (bar);

	    bar->setValue (
		now.is_number ()
		    ? static_cast<int> ((std::clamp (now.get<double> (), low, high) - low) / (high - low) * 1000.0)
		    : 0
	    );
	};

	place (value);
	connect (bar, &QSlider::valueChanged, this, [this, key, edit, low, high] (int position) {
	    const double now = low + position / 1000.0 * (high - low);
	    const QSignalBlocker blocker (edit);

	    edit->setText (numberText (now));
	    emit valueChanged (QString::fromStdString (key), json (now));
	});
	m_updaters[key] = [show, place] (const json& now) {
	    show (now);
	    place (now);
	};
    } else {
	m_updaters[key] = show;
    }

    return labelled (label, key, holder);
}

QWidget* PropertyForm::boolRow (const QString& label, const std::string& key, const json& value) {
    auto* box = new QCheckBox (label);

    box->setChecked (value.get<bool> ());
    connect (box, &QCheckBox::toggled, this, [this, key] (bool on) {
	emit valueChanged (QString::fromStdString (key), json (on));
    });
    m_updaters[key] = [box] (const json& now) {
	const QSignalBlocker blocker (box);

	box->setChecked (now.is_boolean () && now.get<bool> ());
    };

    return box;
}

QWidget* PropertyForm::colourRow (const QString& label, const std::string& key, const json& value) {
    auto* button = new QPushButton;

    button->setFixedSize (46, 26);

    const auto paint = [button] (const json& now) {
	const QColor colour
	    = PropertyEditors::colourFromText (now.is_string () ? now.get<std::string> () : std::string (), Qt::white);

	button->setStyleSheet (QString (
	    "QPushButton { background-color: #2e323b; border: 1px solid #3a3f4a; padding: 3px; text-align: right; } "
	    "QPushButton::menu-indicator { image: none; }"
	));
	QPixmap picture (36, 16);

	picture.fill (Qt::transparent);

	{
	    QPainter painter (&picture);

	    painter.fillRect (0, 0, 20, 16, colour);
	    painter.drawPixmap (24, 3, Icons::icon ("caret-down", Colours::text, 10).pixmap (10, 10));
	}

	button->setText (QString ());
	button->setIcon (QIcon (picture));
	button->setIconSize (picture.size ());
    };

    paint (value);
    m_updaters[key] = paint;
    connect (button, &QPushButton::clicked, this, [this, key, button] {
	const QColor start
	    = PropertyEditors::colourFromText (button->property ("value").toString ().toStdString (), Qt::white);
	const QColor chosen = QColorDialog::getColor (start, this, "Color");

	if (chosen.isValid ()) {
	    emit valueChanged (QString::fromStdString (key), json (PropertyEditors::formatColour (chosen)));
	}
    });
    button->setProperty ("value", value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ());

    auto* holder = new QWidget;
    auto* line = new QHBoxLayout (holder);

    line->setContentsMargins (0, 0, 0, 0);
    line->addWidget (button);
    line->addStretch (1);

    const auto base = m_updaters[key];

    m_updaters[key] = [base, button] (const json& now) {
	base (now);
	button->setProperty ("value", now.is_string () ? QString::fromStdString (now.get<std::string> ()) : QString ());
    };

    return labelled (label, key, holder);
}

QWidget* PropertyForm::alignmentRow (const json& value) {
    auto* holder = new QWidget;
    auto* grid = new QGridLayout (holder);
    auto* group = new QButtonGroup (holder);
    const std::string current = value.is_string () ? value.get<std::string> () : std::string ("center");
    const struct {
	const char* token;
	const char* arrow;
    } cells[9] = { { "topleft", "\u2196" },    { "top", "\u2191" },    { "topright", "\u2197" },
		   { "left", "\u2190" },       { "center", "\u25cf" }, { "right", "\u2192" },
		   { "bottomleft", "\u2199" }, { "bottom", "\u2193" }, { "bottomright", "\u2198" } };
    auto* buttons = new std::vector<QToolButton*>;

    grid->setContentsMargins (0, 0, 0, 0);
    grid->setSpacing (4);
    grid->setColumnStretch (3, 1);

    for (int i = 0; i < 9; i++) {
	auto* button = new QToolButton;

	button->setText (QString::fromUtf8 (cells[i].arrow));
	button->setCheckable (true);
	button->setFixedSize (32, 26);
	button->setStyleSheet (
	    "QToolButton { background-color: #2e323b; border: none; } QToolButton:hover { background-color: #373c47; } "
	    "QToolButton:checked { background-color: #7567f0; }"
	);
	button->setChecked (current == cells[i].token || (i == 4 && current.empty ()));
	group->addButton (button, i);
	grid->addWidget (button, i / 3, i % 3);
	buttons->push_back (button);
	connect (button, &QToolButton::clicked, this, [this, token = std::string (cells[i].token)] {
	    emit valueChanged ("alignment", json (token));
	});
    }

    connect (holder, &QObject::destroyed, holder, [buttons] { delete buttons; });
    m_updaters["alignment"]
	= [buttons,
	   cells = std::vector<std::string> { "topleft", "top", "topright", "left", "center", "right", "bottomleft",
					      "bottom", "bottomright" }] (const json& now) {
	      const std::string token = now.is_string () ? now.get<std::string> () : std::string ("center");

	      for (size_t i = 0; i < buttons->size (); i++) {
		  const QSignalBlocker blocker ((*buttons)[i]);

		  (*buttons)[i]->setChecked (cells[i] == token);
	      }
	  };

    return holder;
}

QWidget* PropertyForm::blendRow (const std::string& key, const json& value) {
    auto* combo = new QComboBox;
    const QStringList modes = { "Normal", "Additive", "Translucent", "Disabled", "Multiply", "Screen", "Overlay" };

    combo->addItems (modes);

    const std::map<std::string, int> known
	= { { "normal", 0 },   { "additive", 1 }, { "translucent", 2 }, { "disabled", 3 },
	    { "multiply", 4 }, { "screen", 5 },   { "overlay", 6 } };
    const auto select = [combo, known] (const json& now) {
	const QSignalBlocker blocker (combo);
	const std::string text
	    = WallpaperEngine::Data::Utils::lowerCase (now.is_string () ? now.get<std::string> () : std::string ());

	const auto found = known.find (text);

	combo->setCurrentIndex (found == known.end () ? 0 : found->second);
    };

    select (value);
    m_updaters[key] = select;
    connect (combo, &QComboBox::activated, this, [this, key, modes] (int index) {
	const std::string text = WallpaperEngine::Data::Utils::lowerCase (modes[index].toStdString ());

	emit valueChanged (QString::fromStdString (key), json (text));
    });

    return labelled ("Blend mode", key, combo, false);
}

QWidget* PropertyForm::lightTypeRow (const json& value) {
    auto* combo = new QComboBox;
    const std::string current = value.is_string () ? value.get<std::string> () : std::string ();

    combo->addItem ("Point light", "lpoint");
    combo->addItem ("Spot light", "lspot");

    if (m_perspective || current == "ltube") {
	combo->addItem ("Tube light", "ltube");
    }

    combo->addItem ("Directional light", "ldirectional");

    const auto select = [combo] (const json& now) {
	const QSignalBlocker blocker (combo);
	const int at
	    = combo->findData (QString::fromStdString (now.is_string () ? now.get<std::string> () : std::string ()));

	combo->setCurrentIndex (at < 0 ? 0 : at);
    };

    select (value);
    m_updaters["light"] = select;
    connect (combo, &QComboBox::activated, this, [this, combo] (int index) {
	emit valueChanged ("light", json (combo->itemData (index).toString ().toStdString ()));
    });

    return labelled ("Type", "light", combo, false);
}

QWidget* PropertyForm::effectsBox (const json& object) {
    auto* box = new QWidget;
    auto* column = new QVBoxLayout (box);
    auto* title = new QLabel ("Effects");
    auto* buttons = new QHBoxLayout;
    auto* add = new QPushButton (Icons::icon ("plus", Qt::white, 12), " Add");
    auto* edit = new QPushButton (Icons::icon ("pencil-alt", Qt::white, 12), " Edit");
    auto* list = new QListWidget;

    column->setContentsMargins (0, 8, 0, 0);
    column->setSpacing (0);
    title->setStyleSheet ("font-size: 20px;");
    add->setProperty ("primary", true);
    edit->setProperty ("primary", true);
    buttons->setSpacing (0);
    buttons->addWidget (add);
    buttons->addWidget (edit);
    list->setFixedHeight (120);
    list->setStyleSheet ("QListWidget { border: 1px solid #2e323b; border-radius: 6px; }");

    if (object.contains ("effects") && object["effects"].is_array ()) {
	for (const auto& effect : object["effects"]) {
	    std::string name = stringField (effect, "name", std::string ("effect"));

	    list->addItem (QString::fromStdString (name));
	}
    }

    list->setContextMenuPolicy (Qt::CustomContextMenu);
    connect (list, &QListWidget::customContextMenuRequested, this, [this, list] (const QPoint& where) {
	if (list->itemAt (where) != nullptr) {
	    emit effectMenuRequested (list->row (list->itemAt (where)), list->viewport ()->mapToGlobal (where));
	}
    });
    column->addWidget (title);
    column->addSpacing (6);
    column->addLayout (buttons);
    column->addWidget (list);
    connect (add, &QPushButton::clicked, this, &PropertyForm::addEffectRequested);
    connect (edit, &QPushButton::clicked, this, &PropertyForm::editEffectsRequested);

    return box;
}

void PropertyForm::buildTitleLine (const json& object) {
    auto* head = new QWidget;
    auto* line = new QHBoxLayout (head);
    auto* title = new QLabel (titleOf (object));

    line->setContentsMargins (0, 0, 0, 0);
    title->setStyleSheet ("font-size: 20px;");
    line->addWidget (title, 1);

    const bool shown = !hasBoolean (object, "visible") || object["visible"].get<bool> ();
    auto* eye = new QToolButton;
    auto* lock = new QToolButton;
    auto* cog = new QToolButton;

    eye->setCheckable (true);
    eye->setChecked (shown);
    eye->setIcon (Icons::toggleIcon ("eye-slash", Colours::accent, Colours::accent, 18));
    eye->setIcon (Icons::toggleIcon ("eye-slash", Colours::accent, Colours::accent, 18));
    lock->setCheckable (true);
    m_lockButton = lock;
    lock->setIcon (Icons::toggleIcon ("unlock", Colours::accent, Colours::accent, 18));

    // the lock is the layer's `locktransforms`, saved with the scene like the original does
    if (hasBoolean (object, "locktransforms") && object["locktransforms"].get<bool> ()) {
	lock->setChecked (true);
	m_locked = true;
    }

    cog->setIcon (Icons::icon ("more", Colours::text, 16));

    const auto drawEye
	= [eye] (bool on) { eye->setIcon (Icons::icon (on ? "eye" : "eye-slash", Colours::accent, 18)); };

    drawEye (shown);
    connect (eye, &QToolButton::toggled, this, [this, drawEye] (bool on) {
	drawEye (on);
	emit visibleToggled (on);
    });
    connect (lock, &QToolButton::toggled, this, [this, lock] (bool on) {
	lock->setIcon (Icons::icon (on ? "lock" : "unlock", Colours::accent, 18));
	m_locked = on;
	emit valueChanged ("locktransforms", json (on));
    });
    lock->setIcon (Icons::icon ("unlock", Colours::accent, 18));

    for (QToolButton* button : { eye, lock, cog }) {
	line->addWidget (button);
    }

    m_layout->addWidget (head);

    if (const QString path = pathOf (object); !path.isEmpty ()) {
	auto* label = new QLabel (path);

	label->setStyleSheet ("font-style: italic;");
	label->setAlignment (Qt::AlignHCenter);
	m_layout->addWidget (label);
    }
}

void PropertyForm::buildSoundRows (const json& object) {
    if (object.contains ("sound") && object["sound"].is_array ()) {
	auto* heading = new QLabel ("Sound files");
	auto* list = new QListWidget;
	auto* buttons = new QHBoxLayout;
	auto* add = new QPushButton (Icons::icon ("plus", Qt::white, 12), " Add");
	auto* remove = new QPushButton (Icons::icon ("trash", Colours::text, 12), " Remove");

	heading->setStyleSheet ("font-size: 20px;");
	heading->setContentsMargins (0, 10, 0, 0);
	add->setProperty ("primary", true);

	for (const auto& file : object["sound"]) {
	    if (file.is_string ()) {
		list->addItem (QString::fromStdString (file.get<std::string> ()));
	    }
	}

	list->setFixedHeight (84);
	buttons->addWidget (add);
	buttons->addWidget (remove);
	connect (add, &QPushButton::clicked, this, &PropertyForm::addSoundRequested);
	connect (remove, &QPushButton::clicked, this, [this, list] {
	    if (list->currentRow () >= 0) {
		emit removeSoundRequested (list->currentRow ());
	    }
	});
	m_layout->addWidget (heading);
	m_layout->addWidget (list);
	m_layout->addLayout (buttons);
    }
}

void PropertyForm::buildTextRow (const json& object) {
    if (object.contains ("text")) {
	const json& text = object["text"];
	const bool wrapped = text.is_object ();
	const json shown = wrapped ? (text.contains ("value") ? text["value"] : json ("")) : text;

	if (shown.is_string ()) {
	    auto* edit = new QPlainTextEdit (QString::fromStdString (shown.get<std::string> ()));
	    auto* pause = new QTimer (edit);

	    edit->setFixedHeight (64);
	    pause->setSingleShot (true);
	    pause->setInterval (600);
	    connect (edit, &QPlainTextEdit::textChanged, pause, qOverload<> (&QTimer::start));
	    connect (pause, &QTimer::timeout, this, [this, edit, text, wrapped] {
		json now = edit->toPlainText ().toStdString ();

		if (wrapped) {
		    json copy = text;

		    copy["value"] = now;
		    now = copy;
		}

		emit valueChanged ("text", now);
	    });
	    m_updaters["text"] = [edit, wrapped] (const json& now) {
		const json inner
		    = wrapped && now.is_object () ? (now.contains ("value") ? now["value"] : json ("")) : now;

		if (inner.is_string () && QString::fromStdString (inner.get<std::string> ()) != edit->toPlainText ()) {
		    const QSignalBlocker blocker (edit);

		    edit->setPlainText (QString::fromStdString (inner.get<std::string> ()));
		}
	    };
	    m_layout->addWidget (labelled ("Text", "text", edit, false));
	}
    }
}

void PropertyForm::buildParticleSection (const json& object) {
    if (hasString (object, "particle")) {
	const QString file = QString::fromStdString (object["particle"].get<std::string> ());
	auto* heading = new QLabel ("Particle System");
	auto* name = new QLabel (QFileInfo (file).completeBaseName ());
	auto* edit = new QPushButton ("Edit");

	heading->setStyleSheet ("font-size: 20px;");
	heading->setContentsMargins (0, 10, 0, 0);
	edit->setProperty ("primary", true);
	edit->setMinimumHeight (26);
	connect (edit, &QPushButton::clicked, this, [this, file] { emit editParticleRequested (file); });
	m_layout->addWidget (heading);
	m_layout->addWidget (name);
	m_layout->addWidget (edit);
	m_layout->addWidget (connectionsBlock (object));
	m_layout->addWidget (instanceBlock (object));
    } else {
	// an image layer has the original's puppet warp button: the layer's picture with a chain of bones
	if (object.contains ("image") && !object.contains ("light") && object.contains ("id")
	    && object["id"].is_number_integer ()) {
	    auto* puppet = new QPushButton (Icons::icon ("person", Colours::text, 12), " Edit Puppet Warp");
	    const int id = object["id"].get<int> ();

	    connect (puppet, &QPushButton::clicked, this, [this, id] { emit editPuppetWarpRequested (id); });
	    m_layout->addWidget (puppet);
	}

	// a 3D model layer has the original's Configure Model button (the Model Editor)
	if (hasString (object, "model") && !object.contains ("image") && hasInteger (object, "id")) {
	    auto* configure = new QPushButton (" Configure Model");
	    const int id = object["id"].get<int> ();

	    connect (configure, &QPushButton::clicked, this, [this, id] { emit configureModelRequested (id); });
	    m_layout->addWidget (configure);
	}

	m_layout->addWidget (effectsBox (object));
    }
}

void PropertyForm::buildCameraPaths (const json& object) {
    if (object.contains ("camera")) {
	auto* heading = new QLabel ("Paths");

	heading->setStyleSheet ("font-size: 20px; padding-top: 10px;");
	m_layout->addWidget (heading);

	auto* mode = new QComboBox;
	const std::string current = stringField (object, "queuemode", std::string ("random"));

	mode->addItem ("Random", "random");
	mode->addItem ("Sequential", "sequential");
	mode->setCurrentIndex (current == "sequential" ? 1 : 0);
	connect (mode, &QComboBox::activated, this, [this, mode] (int index) {
	    emit valueChanged ("queuemode", json (mode->itemData (index).toString ().toStdString ()));
	});
	m_updaters["queuemode"] = [mode] (const json& now) {
	    const QSignalBlocker blocker (mode);

	    mode->setCurrentIndex (now.is_string () && now.get<std::string> () == "sequential" ? 1 : 0);
	};
	m_layout->addWidget (labelled ("Path queue mode", "queuemode", mode, false));

	auto* buttons = new QWidget;
	auto* row = new QHBoxLayout (buttons);
	auto* addPath = new QPushButton (Icons::icon ("plus", Colours::text, 12), " Add");
	auto* editPaths = new QPushButton (Icons::icon ("pencil-alt", Colours::text, 12), " Edit");

	row->setContentsMargins (0, 0, 0, 0);
	row->addWidget (addPath);
	row->addWidget (editPaths);
	connect (addPath, &QPushButton::clicked, this, [this] { emit cameraPathsRequested (true); });
	connect (editPaths, &QPushButton::clicked, this, [this] { emit cameraPathsRequested (false); });
	m_layout->addWidget (buttons);

	auto* list = new QListWidget;

	list->setMinimumHeight (120);
	list->setStyleSheet ("QListWidget { border: 1px solid #2e323b; border-radius: 6px; }");

	for (const QString& name : m_pathNames) {
	    list->addItem (name);
	}

	m_layout->addWidget (list);
    }
}

void PropertyForm::buildCopyPasteButtons (const json& object) {
    // all of the layer's values to another layer of the same kind (the original's Copy and Paste buttons: the name and
    // the place go too)
    {
	auto* line = new QFrame;
	auto* buttons = new QWidget;
	auto* row = new QHBoxLayout (buttons);
	auto* copy = new QPushButton (Icons::icon ("copy", Colours::text, 12), " Copy");
	auto* paste = new QPushButton (Icons::icon ("paste", Colours::text, 12), " Paste");

	line->setFrameShape (QFrame::HLine);
	line->setStyleSheet ("color: #7567f0;");
	row->setContentsMargins (0, 0, 0, 0);
	row->addWidget (copy);
	row->addWidget (paste);
	connect (copy, &QPushButton::clicked, this, &PropertyForm::copyPropertiesRequested);
	connect (paste, &QPushButton::clicked, this, &PropertyForm::pastePropertiesRequested);
	m_layout->addWidget (line);
	m_layout->addWidget (buttons);
    }
}

void PropertyForm::build (const json& object) {
    buildTitleLine (object);

    // ---- the rows, in the order the original has them
    if (object.contains ("name")) {
	m_layout->addWidget (textRow ("Name", "name", object["name"]));
    }

    buildSoundRows (object);

    buildTextRow (object);
    buildTransformRows (object);

    // a light's kind sits under the transform, like the original's Type
    if (hasString (object, "light")) {
	m_layout->addWidget (lightTypeRow (object["light"]));
    }

    buildCameraButton (object);
    buildPropertyRows (object);
    buildLightExtras (object);
    buildImageLayerTail (object);

    buildCameraPaths (object);

    buildCopyPasteButtons (object);
    buildRawTable ();

    m_layout->addStretch (1);
}

void PropertyForm::buildTransformRows (const json& object) {
    // an object with a position always shows its angles and scale, the defaults when the file leaves them out (the
    // original does)
    for (const auto& [key, label, angles, fallback] :
	 { std::tuple<const char*, const char*, bool, const char*> { "origin", "Origin", false, "0.0 0.0 0.0" },
	   { "angles", "Angles", true, "0.0 0.0 0.0" },
	   { "scale", "Scale", false, "1.0 1.0 1.0" } }) {
	if (object.contains (key) && object[key].is_string ()) {
	    m_layout->addWidget (vectorRow (label, key, object[key], angles));
	} else if (!object.contains (key) && hasString (object, "origin")) {
	    m_layout->addWidget (vectorRow (label, key, json (fallback), angles));
	}
    }
}

void PropertyForm::buildCameraButton (const json& object) {
    if (object.contains ("camera") && hasInteger (object, "id")) {
	const int cameraId = object["id"].get<int> ();
	auto* button = new QPushButton;

	button->setMinimumHeight (26);
	button->setProperty ("camera", cameraId);
	m_povButton = button;
	setPointOfView (m_pointOfView);
	connect (button, &QPushButton::clicked, this, [this, cameraId] {
	    const bool on = m_pointOfView != cameraId;

	    m_pointOfView = on ? cameraId : -1;
	    setPointOfView (m_pointOfView);
	    emit pointOfViewToggled (on);
	});
	m_layout->addWidget (button);
    }
}

void PropertyForm::addPropertyRow (const json& object, const std::string& key, const json& value) {
    const bool imageLayer = object.contains ("image");
    static const std::set<std::string> miscellaneous { "perspective", "solid", "disablepropagation", "ledsource" };

    if (hiddenKeys ().count (key) > 0
	|| (imageLayer && (key == "alignment" || miscellaneous.count (key) > 0) && !isBound (value))) {
	return;
    }

    if (isBound (value)) {
	addBoundRow (object, key, value);

	return;
    }

    const auto kind = PropertyEditors::kindOf (key, value);

    if (key == "blend" || key == "colorBlendMode") {
	m_layout->addWidget (blendRow (key, value));
    } else if (kind == PropertyEditors::Kind::Bool) {
	m_layout->addWidget (boolRow (labelOf (key, object), key, value));
    } else if (kind == PropertyEditors::Kind::Color) {
	m_layout->addWidget (colourRow (labelOf (key, object), key, value));
    } else if (kind == PropertyEditors::Kind::Vector) {
	m_layout->addWidget (vectorRow (labelOf (key, object), key, value, false));
    } else if (kind == PropertyEditors::Kind::Number || kind == PropertyEditors::Kind::Integer) {
	m_layout->addWidget (numberRow (labelOf (key, object), key, value, key == "alpha"));
    } else if (kind == PropertyEditors::Kind::Text) {
	m_layout->addWidget (
	    key == "font" && object.contains ("text") ? fontRow (value) : textRow (labelOf (key, object), key, value)
	);
    }
}

void PropertyForm::addBoundRow (const json& object, const std::string& key, const json& value) {
    auto* bound
	= new QLabel (labelOf (key, object) + ": bound (" + QString::fromStdString (value.dump ()).left (60) + ")");

    bound->setWordWrap (true);
    m_layout->addWidget (bound);

    if (value.contains ("animation")) {
	auto* editAnimation = new QPushButton (Icons::icon ("film", Colours::text, 12), " Edit Animation");

	connect (editAnimation, &QPushButton::clicked, this, [this, key] {
	    emit bindAnimationRequested (QString::fromStdString (key));
	});
	m_layout->addWidget (editAnimation, 0, Qt::AlignLeft);
    }

    if (value.contains ("script")) {
	auto* editScript = new QPushButton (Icons::icon ("code", Colours::text, 12), " Edit Script");

	connect (editScript, &QPushButton::clicked, this, [this, key] {
	    emit bindScriptRequested (QString::fromStdString (key));
	});
	m_layout->addWidget (editScript, 0, Qt::AlignLeft);
    }
}

// the original's order for a layer: blend mode and resolution, then the Effects box, then tint, opacity and the rest
void PropertyForm::buildPropertyRows (const json& object) {
    const bool imageLayer = object.contains ("image");
    const std::set<std::string> beforeEffects { "blend", "colorBlendMode", "size" };

    for (const auto& [key, value] : object.items ()) {
	if (beforeEffects.count (key) > 0) {
	    addPropertyRow (object, key, value);
	}
    }

    buildParticleSection (object);

    const std::set<std::string> tintAndOpacity { "color", "alpha" };

    if (imageLayer) {
	addPropertyRow (object, "color", object.contains ("color") ? object["color"] : json ("1.0 1.0 1.0"));
	addPropertyRow (object, "alpha", object.contains ("alpha") ? object["alpha"] : json (1.0));
    }

    for (const auto& [key, value] : object.items ()) {
	if (beforeEffects.count (key) == 0 && !(imageLayer && tintAndOpacity.count (key) > 0)) {
	    addPropertyRow (object, key, value);
	}
    }
}

void PropertyForm::buildLightExtras (const json& object) {
    if (hasString (object, "light")) {
	const std::string kind = object["light"].get<std::string> ();

	for (const auto& [key, label, offered] :
	     { std::tuple<const char*, const char*, bool> { "castvolumetrics", "Cast volumetrics",
							    kind == "lpoint" || kind == "lspot" },
	       { "usecookie", "Project texture", kind == "lspot" } }) {
	    if (offered && !object.contains (key)) {
		m_layout->addWidget (boolRow (label, key, json (false)));
	    }
	}

	if (kind == "lspot") {
	    const std::string cookie = object.value ("cookie", std::string ("cookie/flashlight1"));
	    auto* pick = new QPushButton (QString ("Texture: ") + QString::fromStdString (cookie));

	    pick->setToolTip ("The picture a spot light projects (Project texture); flashlight1 is the default");
	    connect (pick, &QPushButton::clicked, this, &PropertyForm::cookieRequested);
	    m_updaters["cookie"] = [pick] (const json& now) {
		pick->setText (
		    QString ("Texture: ")
		    + QString::fromStdString (
			now.is_string () ? now.get<std::string> () : std::string ("cookie/flashlight1")
		    )
		);
	    };
	    m_layout->addWidget (pick);
	}
    }
}

void PropertyForm::buildImageLayerTail (const json& object) {
    if (!object.contains ("image")) {
	return;
    }

    m_layout->addWidget (labelled (
	"Alignment", "alignment", alignmentRow (object.contains ("alignment") ? object["alignment"] : json ("center")),
	false
    ));

    auto* heading = new QLabel ("Miscellaneous");

    heading->setStyleSheet ("font-size: 20px; padding-top: 10px;");
    m_layout->addWidget (heading);

    // (key, label, value when the file has none): clicks are on unless `solid` says otherwise
    for (const auto& [key, label, fallback] :
	 { std::tuple<const char*, const char*, bool> { "perspective", "Perspective rendering", false },
	   { "solid", "Enable click events", true },
	   { "disablepropagation", "Disable click propagation", false },
	   { "ledsource", "Limit iCUE && Chroma to this layer", false } }) {
	const json shown = object.contains (key) && object[key].is_boolean () ? object[key] : json (fallback);

	m_layout->addWidget (boolRow (label, key, shown));
    }
}

void PropertyForm::buildRawTable () {
    if (m_raw != nullptr) {
	auto* group = new QPushButton (Icons::icon ("chevron-right", Colours::accent, 12), " All properties");

	group->setCheckable (true);
	group->setFlat (true);
	group->setStyleSheet (
	    "QPushButton { text-align: left; font-size: 14px; color: #e6e8ec; border: none; background: transparent; "
	    "padding: 8px 0 2px 0; }"
	);
	m_layout->addWidget (group);
	m_raw->setMinimumHeight (200);
	m_raw->setParent (m_content);
	m_raw->setVisible (false);
	m_layout->addWidget (m_raw);
	connect (group, &QPushButton::toggled, this, [group, raw = m_raw] (bool open) {
	    group->setIcon (Icons::icon (open ? "chevron-down" : "chevron-right", Colours::accent, 12));
	    raw->setVisible (open);
	});
    }
}
}
