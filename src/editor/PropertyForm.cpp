#include "PropertyForm.h"
#include "EditorHelpers.h"

#include <algorithm>
#include <array>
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
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/PanelSchema.h"
#include "WallpaperEngine/Editor/PathEdit.h"
#include "WallpaperEngine/Editor/PropertyBinding.h"

using nlohmann::json;

using WallpaperEngine::Editor::hasBoolean;
using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace Schema = WallpaperEngine::Editor::PanelSchema;
using PropertyEditors::panelLabel;

namespace {
    constexpr char ROW_KEY[] = "rowKey";
    const QString DIFFERENT = "\u2014";

    // a scene that does not say so is bloomed, neither shaken nor moved by the pointer
    bool generalSwitch (const json& root, const std::string& key) {
	const json* general = root.contains ("general") && root["general"].is_object () ? &root["general"] : nullptr;

	return general != nullptr && general->contains (key)
	    ? WallpaperEngine::Editor::PropertyBinding::plain ((*general)[key]) == true
	    : key == "bloom";
    }

    class FocusLeft : public QObject {
    public:
	FocusLeft (QWidget* watched, std::function<void ()> left) : QObject (watched), m_left (std::move (left)) { }

    protected:
	bool eventFilter (QObject* watched, QEvent* event) override {
	    if (event->type () == QEvent::FocusOut) {
		m_left ();
	    }

	    return QObject::eventFilter (watched, event);
	}

    private:
	std::function<void ()> m_left;
    };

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
						    "locktransforms",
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

	if (object.contains ("path")) {
	    return "Path";
	}

	return object.contains ("image") ? "Image Layer" : "Transform";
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

    json& installStrings () {
	static json strings = json::object ();

	return strings;
    }

    std::string panelOf (const json& object) {
	for (const char* kind : { "light", "text", "sound", "camera", "path", "sprite" }) {
	    if (object.contains (kind)) {
		return kind;
	    }
	}

	return {};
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
							      { "parallaxDepth", "Parallax depth" },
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

    constexpr char SHOWN[] = "shown";
    constexpr char STORED[] = "stored";

    void showText (QLineEdit* edit, const QString& text) {
	if (edit->text () != text) {
	    edit->setText (text);
	}

	edit->setProperty (SHOWN, text);
    }

    // a field that only has the focus still follows its value, an undo leaves the focus where it is
    bool typing (const QLineEdit* edit) {
	return edit->hasFocus () && edit->text () != edit->property (SHOWN).toString ();
    }

    // a field that was only passed through, or took Enter as it is, stores nothing: a number in it is rounded
    bool entered (QLineEdit* edit) {
	if (edit->text () == edit->property (SHOWN).toString ()) {
	    return false;
	}

	edit->setProperty (SHOWN, edit->text ());

	return true;
    }

    // what is no number does not stay in the field
    std::optional<double> enteredNumber (QLineEdit* edit) {
	bool ok = false;
	const double typed = edit->text ().trimmed ().replace (',', '.').toDouble (&ok);

	if (!ok) {
	    edit->setText (edit->property (SHOWN).toString ());
	}

	return ok && entered (edit) ? std::optional (typed) : std::nullopt;
    }

    bool isBound (const json& value) {
	return value.is_object ()
	    && (value.contains ("user") || value.contains ("script") || value.contains ("animation"));
    }

    // an animated value can be edited like a plain one, the timeline takes it as a key or keeps it for later
    bool isAnimated (const json& value) {
	return isBound (value) && !value.contains ("user") && !value.contains ("script") && value.contains ("value");
    }

    const json& plainOf (const json& value) { return isAnimated (value) ? value["value"] : value; }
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

    // a field that is hidden with a number not entered yet announces it: that is the number of another layer by now,
    // and would build the form again below this loop
    for (auto* field : m_content->findChildren<QLineEdit*> ()) {
	field->blockSignals (true);
    }

    // a button's own toggled slot may be what rebuilds the form, and Qt 6.4's QAbstractButton::setChecked still reads
    // the button after the signal: the widgets go at the next pass of the event loop
    m_clearing = true;

    while (QLayoutItem* item = m_layout->takeAt (0)) {
	if (QWidget* widget = item->widget ()) {
	    widget->hide ();
	    widget->deleteLater ();
	}

	delete item;
    }

    m_clearing = false;
    m_lockButton = nullptr;
    m_shared = false;
    m_updaters.clear ();
    m_shown.clear ();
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

    installStrings () = strings;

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

bool PropertyForm::holdsSlider () const {
    return std::ranges::any_of (findChildren<QSlider*> (), &QSlider::isSliderDown);
}

void PropertyForm::setObject (int id, const json* object, QWidget* raw) {
    m_raw = raw;

    if (object == nullptr) {
	clear ();
	m_id = -1;

	return;
    }

    if (id == m_id && holdsSlider ()) {
	if (!m_shared) {
	    refresh (*object);
	}

	return;
    }

    std::string signature;

    for (const auto& [key, value] : object->items ()) {
	signature += key + (isBound (value) ? "!" : "") + ",";
    }

    signature += (object->contains ("dependencies") ? (*object)["dependencies"].dump () : std::string ()) + "|"
	+ std::to_string (m_imageEmitters) + "," + std::to_string (m_collisionModels) + (m_particleReadsPath ? "p" : "")
	+ shownSignature (*object);

    for (const std::string& key : m_leftOut) {
	signature += "|" + key;
    }

    signature += "|" + m_instanceColour + "|" + pathOf (*object).toStdString ();

    if (object->contains ("sound")) {
	signature += (*object)["sound"].dump ();
    }

    for (const QString& name : m_pathNames) {
	signature += "|" + name.toStdString ();
    }

    for (const auto* layers : { &m_candidates, &m_puppets }) {
	for (const auto& [layer, name] : *layers) {
	    signature += "|" + std::to_string (layer) + name.toStdString ();
	}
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

    // these switches show the rows that belong to them
    for (const char* key : { "bloom", "camerashake", "cameraparallax" }) {
	signature += generalSwitch (root, key) ? '1' : '0';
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

	m_shown[full] = value;

	if (isBound (value)) {
	    m_layout->addWidget (boundRow (label, full, value));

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

    heading ("Bloom");

    auto* note = new QLabel (
	"Please note: Bloom effects require post-processing to be enabled in Wallpaper Engine performance settings."
    );

    note->setWordWrap (true);
    note->setStyleSheet ("font-style: italic;");
    m_layout->addWidget (note);
    row ("bloom", "Enabled", true);

    if (generalSwitch (root, "bloom")) {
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

    if (generalSwitch (root, "camerashake")) {
	row ("camerashakeamplitude", "Amplitude", 0.5);
	row ("camerashakeroughness", "Roughness", 1.0);
	row ("camerashakespeed", "Speed", 3.0);
    }

    heading ("Camera parallax");
    row ("cameraparallax", "Enabled", false);

    if (generalSwitch (root, "cameraparallax")) {
	row ("cameraparallaxamount", "Amount", 0.5);
	row ("cameraparallaxdelay", "Delay", 0.1);
	row ("cameraparallaxmouseinfluence", "Mouse influence", 0.5);
    }

    buildRawTable ("All settings");

    m_layout->addStretch (1);
}

void PropertyForm::refresh (const json& object) {
    const json overrides = instanceOverrides (object);

    for (const auto& [key, update] : m_updaters) {
	if (key.starts_with (INSTANCE_PREFIX)) {
	    const std::string field = key.substr (INSTANCE_PREFIX.size ());

	    update (
		overrides.contains (field) ? overrides[field]
		    : field == "colorn"    ? json (m_instanceColour)
					   : json (1.0)
	    );
	} else if (key.starts_with ("animationlayers.")) {
	    const auto target = WallpaperEngine::Editor::PropertyBinding::targetOf (key);

	    if (const json* value = WallpaperEngine::Editor::PropertyBinding::find (object, target)) {
		update (plainOf (*value));
	    }
	} else if (object.contains (key)) {
	    update (plainOf (object[key]));
	} else if (key == "colorBlendMode") {
	    update (json (0));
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
    tile->dropped = [request, candidates] (int layer) {
	if (std::ranges::find (candidates, layer, &std::pair<int, QString>::first) != candidates.end ()) {
	    request (layer);
	}
    };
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

    const auto add = [this, column] (const QString& label, const std::string& key, const json& shown, auto&& row) {
	m_shown[key] = shown;
	column->addWidget (isBound (shown) ? boundRow (label, key, shown) : row ());
    };
    const json colour = value ("colorn", json (m_instanceColour));

    add ("Color", INSTANCE_PREFIX + "colorn", colour, [&] {
	return colourRow ("Color", INSTANCE_PREFIX + "colorn", colour);
    });

    for (const auto& [key, label, high] : { std::tuple<const char*, const char*, double> { "alpha", "Opacity", 1.0 },
					    { "rate", "Playback rate", 5.0 },
					    { "speed", "Speed", 5.0 },
					    { "size", "Size", 5.0 },
					    { "count", "Count", 2.0 },
					    { "lifetime", "Lifetime", 2.0 } }) {
	const json shown = value (key, json (1.0));

	add (label, INSTANCE_PREFIX + key, shown, [&, label = label, high = high] {
	    return numberRow (label, INSTANCE_PREFIX + key, shown, true, 0.0, high);
	});
    }

    return block;
}

QWidget* PropertyForm::labelled (const QString& label, const std::string& key, QWidget* field, bool bindable) {
    auto* row = new QWidget;
    auto* column = new QVBoxLayout (row);
    auto* head = new QHBoxLayout;
    auto* name = new QLabel (label);

    row->setProperty (ROW_KEY, QString::fromStdString (key));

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

	connect (menu, &QMenu::aboutToShow, this, [this, menu, key] {
	    menu->clear ();
	    const auto shown = m_shown.find (key);

	    emit bindingMenuRequested (
		QString::fromStdString (key), menu, shown == m_shown.end () ? json () : shown->second
	    );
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
    box->setProperty ("font", current);
    connect (box, &QComboBox::activated, this, [this, box] (int index) {
	const QString chosen = box->itemData (index).toString ();

	if (chosen == "\x01import") {
	    box->setCurrentIndex (
		box->placeholderText () == DIFFERENT ? -1 : std::max (0, box->findData (box->property ("font")))
	    );
	    emit importFontRequested ();

	    return;
	}

	emit valueChanged ("font", json (chosen.toStdString ()));
    });
    m_updaters["font"] = [box] (const json& now) {
	const QSignalBlocker blocker (box);

	if (!now.is_string ()) {
	    return;
	}

	const QString font = QString::fromStdString (now.get<std::string> ());

	// one imported just now, it goes before the line above the import
	if (box->findData (font) < 0) {
	    box->insertItem (box->count () - 2, QFileInfo (font).completeBaseName (), font);
	}

	box->setCurrentIndex (box->findData (font));
	box->setProperty ("font", font);
    };

    return labelled ("Font", "font", box, false);
}

QWidget* PropertyForm::textRow (const QString& label, const std::string& key, const json& value) {
    auto* edit = new QLineEdit;
    const auto show = [edit] (const json& now) {
	const QSignalBlocker blocker (edit);

	if (!typing (edit)) {
	    showText (edit, QString::fromStdString (now.is_string () ? now.get<std::string> () : now.dump ()));
	}
    };

    show (value);
    connect (edit, &QLineEdit::editingFinished, this, [this, edit, key] {
	if (entered (edit)) {
	    emit valueChanged (QString::fromStdString (key), json (edit->text ().toStdString ()));
	}
    });
    m_updaters[key] = show;

    return labelled (label, key, edit, false);
}

QWidget* PropertyForm::vectorRow (const QString& label, const std::string& key, const json& value, bool angles) {
    const auto numbers = value.is_string () ? PropertyEditors::parseVector (value.get<std::string> ()) : std::nullopt;
    const size_t count = numbers ? std::min<size_t> (numbers->size (), 4) : 3;
    auto* holder = new QWidget;
    auto* line = new QHBoxLayout (holder);
    std::vector<QLineEdit*> edits;

    m_shown.try_emplace (key, value);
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

	for (size_t i = 0; parsed && i < edits.size () && i < parsed->size (); i++) {
	    const QSignalBlocker blocker (edits[i]);

	    edits[i]->setProperty (STORED, (*parsed)[i]);

	    if (!typing (edits[i])) {
		// the original shows angles in degrees and writes radians
		showText (edits[i], angles ? numberText ((*parsed)[i] * 180.0 / PI, 3) : numberText ((*parsed)[i]));
	    }
	}
    };

    show (value);
    m_updaters[key] = show;

    for (QLineEdit* edit : edits) {
	connect (edit, &QLineEdit::editingFinished, this, [this, edit, edits, key, angles] {
	    const auto number = enteredNumber (edit);

	    if (!number) {
		return;
	    }

	    const double typed = angles ? *number * PI / 180.0 : *number;

	    if (m_shared) {
		const auto at = std::find (edits.begin (), edits.end (), edit) - edits.begin ();

		emit componentChanged (QString::fromStdString (key), static_cast<int> (at), typed);

		return;
	    }

	    edit->setProperty (STORED, typed);

	    std::vector<double> values;

	    // the other fields show rounded numbers
	    for (const QLineEdit* field : edits) {
		if (!field->property (STORED).isValid ()) {
		    return;
		}

		values.push_back (field->property (STORED).toDouble ());
	    }

	    emit valueChanged (QString::fromStdString (key), json (PropertyEditors::formatVector (values)));
	});
    }

    return labelled (label, key, holder);
}

QWidget* PropertyForm::pivotRow (const QString& label, const std::string& key, const json& value) {
    static const std::array<const char*, 9> names { "Top left", "Top",         "Top right", "Left",        "Center",
						    "Right",    "Bottom left", "Bottom",    "Bottom right" };
    static const std::array<const char*, 9> signs { "\u2196", "\u2191", "\u2197", "\u2190", "\u25CF",
						    "\u2192", "\u2199", "\u2193", "\u2198" };
    auto* holder = new QWidget;
    auto* column = new QVBoxLayout (holder);
    auto* grid = new QGridLayout;
    std::vector<QToolButton*> anchors;

    column->setContentsMargins (0, 0, 0, 0);
    grid->setSpacing (2);
    column->addLayout (grid);
    column->addWidget (vectorRow (label, key, value, false));

    for (int i = 0; i < 9; i++) {
	auto* anchor = new QToolButton;

	anchor->setObjectName (QString ("anchor-%1").arg (i));
	anchor->setText (QString::fromUtf8 (signs[static_cast<size_t> (i)]));
	anchor->setToolTip (names[static_cast<size_t> (i)]);
	anchor->setCheckable (true);
	anchor->setFixedSize (26, 22);
	grid->addWidget (anchor, i / 3, i % 3);
	anchors.push_back (anchor);
    }

    grid->setColumnStretch (3, 1);

    const auto mark = [anchors] (const json& now) {
	const auto at = now.is_string () ? PropertyEditors::parseVector (now.get<std::string> ()) : std::nullopt;

	for (size_t i = 0; i < anchors.size (); i++) {
	    anchors[i]->setChecked (
		at && at->size () == 2 && (*at)[0] == static_cast<double> (i % 3) / 2.0
		&& (*at)[1] == static_cast<double> (i / 3) / 2.0
	    );
	}
    };
    const auto numbers = m_updaters[key];
    const auto update = [mark, numbers] (const json& now) {
	numbers (now);
	mark (now);
    };

    mark (value);
    m_updaters[key] = update;

    for (size_t i = 0; i < anchors.size (); i++) {
	connect (anchors[i], &QToolButton::clicked, this, [this, key, update, i] {
	    const json chosen = PropertyEditors::formatVector (
		{ static_cast<double> (i % 3) / 2.0, static_cast<double> (i / 3) / 2.0 }
	    );

	    update (chosen);
	    emit valueChanged (QString::fromStdString (key), chosen);
	});
    }

    return holder;
}

QWidget* PropertyForm::numberRow (
    const QString& label, const std::string& key, const json& value, bool slider, double low, double high, bool whole,
    double step
) {
    auto* holder = new QWidget;
    auto* line = new QHBoxLayout (holder);
    auto* edit = new QLineEdit;

    line->setContentsMargins (0, 0, 0, 0);
    edit->setFixedHeight (22);
    edit->setFixedWidth (58);

    const auto show = [edit] (const json& now) {
	const QSignalBlocker blocker (edit);

	if (!typing (edit)) {
	    showText (edit, now.is_number () ? numberText (now.get<double> ()) : QString::fromStdString (now.dump ()));
	}
    };

    show (value);
    m_shown.try_emplace (key, value);

    QSlider* bar = nullptr;

    if (slider) {
	bar = new QSlider (Qt::Horizontal);
	bar->setRange (0, 1000);
	line->addWidget (bar, 1);
    }

    line->addWidget (edit, bar == nullptr ? 1 : 0);

    const auto announce = [this, key, edit, whole] {
	if (const auto typed = enteredNumber (edit)) {
	    emit valueChanged (
		QString::fromStdString (key), whole ? json (static_cast<int> (std::lround (*typed))) : json (*typed)
	    );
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
	connect (bar, &QSlider::sliderPressed, this, &PropertyForm::sliderPressed);
	connect (bar, &QSlider::sliderReleased, this, &PropertyForm::sliderReleased);
	connect (bar, &QSlider::valueChanged, this, [this, key, edit, low, high, whole, step] (int position) {
	    const double reached = low + position / 1000.0 * (high - low);
	    const double exact = step > 0.0 ? std::round (reached / step) * step : reached;
	    const double now = whole ? std::round (exact) : exact;
	    const QSignalBlocker blocker (edit);

	    showText (edit, numberText (now));
	    emit valueChanged (QString::fromStdString (key), whole ? json (static_cast<int> (now)) : json (now));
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

    // with its own label it is a whole row
    if (!label.isEmpty ()) {
	box->setProperty (ROW_KEY, QString::fromStdString (key));
    }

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
    m_shown.try_emplace (key, value);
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

QWidget* PropertyForm::layerBlendRow (const json& value) {
    static const std::vector<std::pair<json, std::string>> modes = [] {
	std::vector<std::pair<json, std::string>> list;

	for (const auto& [name, mode] : WallpaperEngine::Editor::EffectPackager::pictureBlendModes ()) {
	    list.emplace_back (mode, "ui_editor_blending_" + name);
	}

	return list;
    }();

    // the engine reads anything but a number as normal
    return selectRow (
	panelLabel (installStrings (), "ui_editor_properties_blend_mode"), "colorBlendMode",
	value.is_number_integer () ? value : json (0), modes
    );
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

void PropertyForm::buildClips (const json& object) {
    const json layers = object.contains ("animationlayers") && object["animationlayers"].is_array ()
	? object["animationlayers"]
	: json::array ();

    if (m_clips.empty () && layers.empty ()) {
	return;
    }

    addHeading (panelLabel (
	installStrings (),
	object.contains ("model") ? "ui_editor_properties_skeletal_animation"
				  : "ui_editor_properties_puppet_warp_animation"
    ));

    auto* add = new QPushButton (Icons::icon ("plus", Qt::white, 12), " Add");
    auto* choices = new QMenu (add);

    add->setProperty ("primary", true);
    add->setEnabled (!m_clips.empty ());

    for (const auto& [id, name] : m_clips) {
	choices->addAction (QString::fromStdString (name), this, [this, id = id, name = name] {
	    // the menu goes with the form that is built anew
	    QTimer::singleShot (0, this, [this, id, name] { emit clipAdded (id, name); });
	});
    }

    add->setMenu (choices);
    m_layout->addWidget (add, 0, Qt::AlignLeft);

    for (const json& layer : layers) {
	const int id = WallpaperEngine::Editor::intField (layer, "id", -1);
	const std::string prefix = "animationlayers." + std::to_string (id) + ".";
	auto* head = new QWidget;
	auto* line = new QHBoxLayout (head);

	line->setContentsMargins (0, 6, 0, 0);
	line->addWidget (
	    new QLabel ("<b>" + QString::fromStdString (stringField (layer, "name", "")).toHtmlEscaped () + "</b>"), 1
	);

	for (const auto& [icon, tip, action] : { std::tuple { "clone", "Duplicate", ClipAction::Duplicate },
						 std::tuple { "times", "Remove", ClipAction::Remove } }) {
	    auto* button = new QToolButton;

	    button->setIcon (Icons::icon (icon, Colours::text, 12));
	    button->setToolTip (tip);
	    button->setAutoRaise (true);
	    connect (button, &QToolButton::clicked, this, [this, id, action = action] {
		QTimer::singleShot (0, this, [this, id, action] { emit clipActionRequested (id, action); });
	    });
	    line->addWidget (button);
	}

	m_layout->addWidget (head);

	const auto row = [&] (const char* key, const QString& label, const json& fallback) {
	    const std::string full = prefix + key;
	    const json value = layer.contains (key) ? layer[key] : fallback;

	    m_shown[full] = value;

	    if (isBound (value)) {
		m_layout->addWidget (boundRow (label, full, value));
	    } else if (fallback.is_boolean ()) {
		const json shown = WallpaperEngine::Editor::PropertyBinding::plain (value);

		m_layout->addWidget (
		    labelled (label, full, boolRow ("", full, shown.is_boolean () ? shown : fallback))
		);
	    } else {
		m_layout->addWidget (
		    numberRow (label, full, value, true, 0.0, std::string (key) == "rate" ? 2.0 : 1.0)
		);
	    }
	};

	m_shown[prefix + "name"] = stringField (layer, "name", "");
	m_layout->addWidget (textRow ("Name", prefix + "name", m_shown[prefix + "name"]));
	row ("visible", "Visible", true);
	row ("rate", "Rate", 1.0);
	row ("blend", "Blend", 1.0);
	row ("additive", "Additive", false);

	if (object.contains ("image") && hasInteger (object, "id")) {
	    auto* edit = new QPushButton (Icons::icon ("person", Colours::text, 12), " Edit Animation");

	    connect (edit, &QPushButton::clicked, this, [this, layer = object["id"].get<int> ()] {
		emit editPuppetWarpRequested (layer);
	    });
	    m_layout->addWidget (edit);
	}
    }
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
	    const QString name = m_effectTitle ? m_effectTitle (effect)
					       : QString::fromStdString (stringField (effect, "name", "effect"));
	    auto* item = new QListWidgetItem (name, list);
	    const json visible = effect.value ("visible", json (true));

	    item->setData (Qt::UserRole, WallpaperEngine::Editor::intField (effect, "id", -1));
	    item->setFlags (item->flags () | Qt::ItemIsUserCheckable);
	    item->setCheckState (
		(WallpaperEngine::Editor::PropertyBinding::plain (visible) == false) ? Qt::Unchecked : Qt::Checked
	    );
	}
    }

    connect (list, &QListWidget::itemChanged, this, [this] (QListWidgetItem* item) {
	const int id = item->data (Qt::UserRole).toInt ();
	const bool shown = item->checkState () == Qt::Checked;

	// the change rebuilds the list the item is in
	QTimer::singleShot (0, this, [this, id, shown] { emit effectShown (id, shown); });
    });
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

    const json visible = object.value ("visible", json (true));
    const bool shown = WallpaperEngine::Editor::PropertyBinding::plain (visible) != false;
    auto* eye = new QToolButton;
    auto* lock = new QToolButton;
    auto* cog = new QToolButton;

    eye->setObjectName ("layerEye");
    eye->setCheckable (true);
    eye->setChecked (shown);
    lock->setObjectName ("layerLock");
    lock->setCheckable (true);
    m_lockButton = lock;

    // the lock is the layer's `locktransforms`, saved with the scene like the original does
    if (hasBoolean (object, "locktransforms") && object["locktransforms"].get<bool> ()) {
	lock->setChecked (true);
	m_locked = true;
    }

    cog->setIcon (Icons::icon ("more", Colours::text, 16));

    const auto drawEye
	= [eye] (bool on) { eye->setIcon (Icons::icon (on ? "eye" : "eye-slash", Colours::accent, 18)); };

    const auto drawLock
	= [lock] (bool on) { lock->setIcon (Icons::icon (on ? "lock" : "unlock", Colours::accent, 18)); };

    drawEye (shown);
    drawLock (m_locked);
    connect (eye, &QToolButton::toggled, this, [this, drawEye] (bool on) {
	drawEye (on);
	emit visibleToggled (on);
    });
    connect (lock, &QToolButton::toggled, this, [this, drawLock] (bool on) {
	drawLock (on);
	m_locked = on;
	emit valueChanged ("locktransforms", json (on));
    });
    // the list of the layers has both as well, and most files name them already: no new key builds the form again
    m_updaters["visible"] = [eye, drawEye] (const json& now) {
	const QSignalBlocker blocker (eye);
	const bool on = WallpaperEngine::Editor::PropertyBinding::plain (now) != false;

	eye->setChecked (on);
	drawEye (on);
    };
    m_updaters["locktransforms"] = [this, lock, drawLock] (const json& now) {
	const QSignalBlocker blocker (lock);

	m_locked = now == true;
	lock->setChecked (m_locked);
	drawLock (m_locked);
    };

    for (QToolButton* button : { eye, lock, cog }) {
	line->addWidget (button);
    }

    // a user property has it to itself, like in the original
    eye->setHidden (WallpaperEngine::Editor::PropertyBinding::has (visible, "user"));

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
	auto* holder = new QWidget;
	auto* buttons = new QHBoxLayout (holder);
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
	buttons->setContentsMargins (0, 0, 0, 0);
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
	m_layout->addWidget (holder);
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
	    const auto store = [this, edit] { emit valueChanged ("text", json (edit->toPlainText ().toStdString ())); };

	    connect (pause, &QTimer::timeout, this, store);
	    // picking another layer takes the form away before the pause is over
	    edit->installEventFilter (new FocusLeft (edit, [this, pause, store] {
		if (pause->isActive () && !m_clearing) {
		    pause->stop ();
		    store ();
		}
	    }));
	    m_updaters["text"] = [edit, pause, wrapped] (const json& now) {
		const json inner
		    = wrapped && now.is_object () ? (now.contains ("value") ? now["value"] : json ("")) : now;

		if (!pause->isActive () && inner.is_string ()
		    && QString::fromStdString (inner.get<std::string> ()) != edit->toPlainText ()) {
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
	// an image layer of a 2D scene has the original's puppet warp button: the layer's picture with a chain of bones
	if (!m_perspective && object.contains ("image") && !object.contains ("light") && object.contains ("id")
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
	buildClips (object);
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
    buildPathPoints (object);

    buildCameraPaths (object);

    buildCopyPasteButtons (object);
    buildRawTable ("All properties");

    m_layout->addStretch (1);
}

QString PropertyForm::labelFor (const std::string& key, const json& object) { return labelOf (key, object); }

void PropertyForm::buildTransformRows (const json& object) {
    // an object with a position always shows its angles and scale, the defaults when the file leaves them out (the
    // original does)
    for (const auto& [key, label, angles, fallback] :
	 { std::tuple<const char*, const char*, bool, const char*> { "origin", "Origin", false, "0.0 0.0 0.0" },
	   { "angles", "Angles", true, "0.0 0.0 0.0" },
	   { "scale", "Scale", false, "1.0 1.0 1.0" } }) {
	if (object.contains (key) && plainOf (object[key]).is_string ()) {
	    m_layout->addWidget (vectorRow (label, key, plainOf (object[key]), angles));

	    if (isAnimated (object[key])) {
		addAnimationButton (key);
	    }
	} else if (!object.contains (key) && object.contains ("origin") && plainOf (object["origin"]).is_string ()) {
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

    if (hiddenKeys ().count (key) > 0 || m_leftOut.contains (key)
	|| (imageLayer && (key == "alignment" || miscellaneous.count (key) > 0) && !isBound (value))) {
	return;
    }

    if (isAnimated (value) && !value["value"].is_object ()) {
	addPropertyRow (object, key, value["value"]);
	addAnimationButton (key);

	return;
    }

    if (isBound (value)) {
	addBoundRow (object, key, value);

	return;
    }

    const auto kind = PropertyEditors::kindOf (key, value);

    if (key == "colorBlendMode") {
	m_layout->addWidget (layerBlendRow (value));
    } else if (key == "blend") {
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

void PropertyForm::addAnimationButton (const std::string& key) {
    auto* edit = new QPushButton (Icons::icon ("film", Colours::text, 12), " Edit Animation");

    connect (edit, &QPushButton::clicked, this, [this, key] {
	emit bindAnimationRequested (QString::fromStdString (key));
    });
    m_layout->addWidget (edit, 0, Qt::AlignLeft);
}

QWidget* PropertyForm::boundRow (const QString& label, const std::string& key, const json& value) {
    QStringList parts;

    for (const auto& [part, kind] : { std::pair { "user", "user property" }, std::pair { "animation", "animation" },
				      std::pair { "script", "script" } }) {
	if (value.contains (part)) {
	    parts << kind;
	}
    }

    auto* bound = new QLabel (
	QString::fromStdString (WallpaperEngine::Editor::PropertyBinding::plain (value).dump ()).left (60) + "  ["
	+ parts.join (", ") + "]"
    );

    bound->setWordWrap (true);
    return labelled (label, key, bound);
}

void PropertyForm::addBoundRow (const json& object, const std::string& key, const json& value) {
    m_layout->addWidget (boundRow (labelOf (key, object), key, value));

    if (value.contains ("animation")) {
	addAnimationButton (key);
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
    std::set<std::string> beforeEffects { "blend", "colorBlendMode" };

    if ((imageLayer || object.contains ("text")) && !object.contains ("colorBlendMode")) {
	addPropertyRow (object, "colorBlendMode", json (0));
    }

    if (!object.contains ("sprite")) {
	beforeEffects.insert ("size");
    }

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

    const bool placed
	= imageLayer || object.contains ("text") || object.contains ("particle") || object.contains ("model");

    if (placed && !object.contains ("parallaxDepth")) {
	addPropertyRow (object, "parallaxDepth", json ("1.00000 1.00000"));
    }

    std::set<std::string> handled;

    if (const std::string panel = panelOf (object); !panel.empty ()) {
	buildPanel (object, panel, handled);
    }

    if (object.contains ("sprite") && object["sprite"].is_string ()) {
	const QString path = QString::fromStdString (object["sprite"].get<std::string> ());

	if (QWidget* material = m_materialBlock ? m_materialBlock (path) : nullptr) {
	    addHeading ("Material");
	    m_layout->addWidget (material);
	}
    }

    buildPanel (object, "sort", handled);

    for (const auto& [key, value] : object.items ()) {
	if (beforeEffects.count (key) == 0 && handled.count (key) == 0 && !key.starts_with ("path")
	    && !(imageLayer && tintAndOpacity.count (key) > 0)) {
	    addPropertyRow (object, key, value);
	}
    }

    buildPathUse (object, handled);

    if (imageLayer) {
	auto* texture
	    = new QPushButton (panelLabel (installStrings (), "ui_editor_properties_advanced_texture_settings"));
	auto* material = new QPushButton (
	    panelLabel (installStrings (), "ui_editor_properties_lighting_and_reflection").replace ("&", "&&")
	);

	texture->setObjectName ("layerTexture");
	material->setObjectName ("layerMaterial");
	connect (texture, &QPushButton::clicked, this, &PropertyForm::layerTextureRequested);
	connect (material, &QPushButton::clicked, this, &PropertyForm::layerMaterialRequested);
	addHeading (panelLabel (installStrings (), "ui_editor_properties_materials"));
	m_layout->addWidget (texture);
	m_layout->addWidget (material);
    }
}

namespace {
    QList<QWidget*> fieldsOf (QWidget* row) {
	return qobject_cast<QCheckBox*> (row) != nullptr ? QList { row } : row->findChildren<QWidget*> ();
    }

    QStringList shownIn (QWidget* row) {
	QStringList fields;

	for (const auto* field : fieldsOf (row)) {
	    if (const auto* edit = qobject_cast<const QLineEdit*> (field)) {
		fields << edit->text ();
	    } else if (const auto* text = qobject_cast<const QPlainTextEdit*> (field)) {
		fields << text->toPlainText ();
	    } else if (const auto* combo = qobject_cast<const QComboBox*> (field)) {
		fields << combo->currentText ();
	    } else if (const auto* box = qobject_cast<const QAbstractButton*> (field); box && box->isCheckable ()) {
		fields << QString::number (box->isChecked ());
	    } else if (field->property ("value").isValid () && qobject_cast<const QPushButton*> (field)) {
		fields << field->property ("value").toString ();
	    } else {
		fields << QString ();
	    }
	}

	return fields;
    }

    void showDifference (QWidget* field) {
	const QSignalBlocker blocker (field);

	if (auto* edit = qobject_cast<QLineEdit*> (field)) {
	    showText (edit, DIFFERENT);
	} else if (auto* text = qobject_cast<QPlainTextEdit*> (field)) {
	    text->setPlainText (DIFFERENT);
	} else if (auto* combo = qobject_cast<QComboBox*> (field)) {
	    combo->setCurrentIndex (-1);
	    combo->setPlaceholderText (DIFFERENT);
	} else if (auto* box = qobject_cast<QCheckBox*> (field)) {
	    box->setTristate (true);
	    box->setCheckState (Qt::PartiallyChecked);
	    // half ticked counts as ticked: the click that ticks it is no toggle for Qt
	    QObject::connect (box, &QCheckBox::clicked, box, [box] {
		if (box->isTristate ()) {
		    box->setTristate (false);
		    emit box->toggled (box->isChecked ());
		}
	    });
	} else if (auto* button = qobject_cast<QPushButton*> (field); button && button->property ("value").isValid ()) {
	    button->setIcon (QIcon ());
	    button->setText (DIFFERENT);
	}
    }
}

void PropertyForm::takeContext (const PropertyForm& form) {
    m_materialBlock = form.m_materialBlock;
    m_instanceColour = form.m_instanceColour;
    m_pathNames = form.m_pathNames;
    m_perspective = form.m_perspective;
    m_hdr = form.m_hdr;
    m_transparentSorting = form.m_transparentSorting;
    m_fontChoices = form.m_fontChoices;
    m_paths = form.m_paths;
    m_particleReadsPath = form.m_particleReadsPath;
}

void PropertyForm::share (const std::vector<const PropertyForm*>& others, bool sameKind) {
    static const std::set<QString> TRANSFORM { "origin", "angles", "scale" };

    const auto rowsOf = [] (const PropertyForm& form) {
	std::map<QString, QWidget*> rows;

	for (int i = 0; i < form.m_layout->count (); i++) {
	    QWidget* widget = form.m_layout->itemAt (i)->widget ();

	    if (widget != nullptr && widget->property (ROW_KEY).isValid ()) {
		rows.emplace (widget->property (ROW_KEY).toString (), widget);
	    }
	}

	return rows;
    };
    std::vector<std::map<QString, QWidget*>> theirs;

    theirs.reserve (others.size ());
    for (const PropertyForm* other : others) {
	theirs.push_back (rowsOf (*other));
    }

    m_shared = true;
    // the next layer builds its rows anew
    m_signature.clear ();

    QWidget* heading = nullptr;

    for (int i = 0; i < m_layout->count (); i++) {
	QWidget* widget = m_layout->itemAt (i)->widget ();

	if (widget == nullptr) {
	    continue;
	}

	const QString key = widget->property (ROW_KEY).toString ();
	const bool kept = !key.isEmpty () && (sameKind || TRANSFORM.contains (key))
	    && std::all_of (theirs.begin (), theirs.end (), [&key] (const auto& rows) { return rows.contains (key); });

	if (!kept) {
	    // a heading stays when a row under it does
	    if (key.isEmpty () && qobject_cast<QLabel*> (widget) != nullptr) {
		heading = widget;
	    }

	    widget->hide ();

	    continue;
	}

	if (heading != nullptr) {
	    heading->show ();
	    heading = nullptr;
	}

	const auto fields = fieldsOf (widget);
	const QStringList mine = shownIn (widget);

	for (auto* cog : widget->findChildren<QToolButton*> ()) {
	    if (cog->menu () != nullptr) {
		cog->setMenu (nullptr);
		cog->setEnabled (false);
		cog->setIcon (QIcon ());
	    }
	}

	for (const auto& rows : theirs) {
	    const QStringList other = shownIn (rows.at (key));

	    for (qsizetype field = 0; field < fields.size (); field++) {
		if (mine.size () != other.size () || mine[field] != other[field]) {
		    showDifference (fields[field]);
		}
	    }
	}
    }

    auto* title = new QLabel (QString::number (others.size () + 1) + " layers");

    title->setObjectName ("sharedTitle");
    title->setStyleSheet ("font-size: 20px;");
    m_layout->insertWidget (0, title);
}

void PropertyForm::addHeading (const QString& text) {
    auto* heading = new QLabel (text);

    heading->setStyleSheet ("font-size: 20px; padding-top: 10px;");
    m_layout->addWidget (heading);
}

// a script or a user property has the progress to itself
void PropertyForm::addPathAnimation (const std::string& key, const json& value) {
    if (key != "pathprogress" && key != "pathdeformprogress") {
	return;
    }

    auto* animate = new QPushButton (Icons::icon ("film", Colours::text, 12), " Animate");

    animate->setObjectName ("animate-" + QString::fromStdString (key));
    animate->setEnabled (!value.is_object () || (!value.contains ("script") && !value.contains ("user")));
    connect (animate, &QPushButton::clicked, this, [this, key] {
	emit pathAnimationRequested (QString::fromStdString (key));
    });
    m_layout->addWidget (animate, 0, Qt::AlignLeft);
}

json PropertyForm::panelValues (const json& object, const std::string& name) const {
    json values = Schema::defaultsOf ("layer", name);

    for (const auto& [key, value] : object.items ()) {
	// no row depends on a list or a structure
	if (!value.is_array () && (!value.is_object () || value.contains ("value"))) {
	    values[key] = WallpaperEngine::Editor::PropertyBinding::plain (value);
	}
    }

    values["scene3d"] = m_perspective;
    values["text"] = object.contains ("text");
    values["hdr"] = m_hdr;

    if (name == "sort") {
	const bool volume = object.contains ("light") && values.contains ("castvolumetrics")
	    && values["castvolumetrics"].is_boolean () && values["castvolumetrics"].get<bool> ();

	values["sorted"] = m_perspective && m_transparentSorting
	    && (volume
		|| std::ranges::any_of (
		    std::array { "image", "text", "particle", "sprite", "model", "shape" },
		    [&object] (const char* kind) { return object.contains (kind); }
		));
    }

    return values;
}

// rows come and go with the values they depend on, the form is built again then
std::string PropertyForm::shownSignature (const json& object) const {
    std::string signature = "|" + std::to_string (m_pathEditing) + std::to_string (m_pathPoint);

    for (const std::string& name :
	 { panelOf (object), std::string ("sort"), std::string ("follow"), std::string ("deform") }) {
	const json values = panelValues (object, name);

	for (const Schema::Row& row : Schema::rowsOf ("layer", name)) {
	    signature += !Schema::shown (row, values) ? '0' : Schema::locked (row, values) ? '2' : '1';
	}
    }

    for (const auto& [id, name] : m_paths) {
	signature += std::to_string (id) + name.toStdString ();
    }

    signature += followable (object) ? "p" : "-";

    for (const char* key : { "pathsource", "pathdeformsource" }) {
	signature += object.contains (key) ? object[key].dump () : "-";
    }

    if (object.contains ("path")) {
	signature += object["path"].dump ();
    }

    const json overrides = instanceOverrides (object);

    for (const auto& [key, value] : overrides.items ()) {
	signature += isBound (value) ? "!" + key : "";
    }

    for (const json& layer : object.contains ("animationlayers") ? object["animationlayers"] : json::array ()) {
	signature += "|" + std::to_string (WallpaperEngine::Editor::intField (layer, "id", -1))
	    + stringField (layer, "name", "");

	for (const auto& [key, value] : layer.items ()) {
	    signature += isBound (value) ? "!" + key : "";
	}
    }

    for (const json& effect : object.contains ("effects") ? object["effects"] : json::array ()) {
	const json visible = effect.value ("visible", json (true));

	signature += (WallpaperEngine::Editor::PropertyBinding::plain (visible) == false) ? '0' : '1';
	signature += std::to_string (WallpaperEngine::Editor::intField (effect, "id", -1));
    }

    for (const auto& [id, name] : m_clips) {
	signature += "|" + std::to_string (id) + name;
    }

    return signature;
}

void PropertyForm::buildPanel (const json& object, const std::string& name, std::set<std::string>& handled) {
    const json values = panelValues (object, name);

    for (const Schema::Row& row : Schema::rowsOf ("layer", name)) {
	handled.insert (row.key);

	const QString label = panelLabel (installStrings (), row.label);

	if (row.kind == Schema::Kind::Group) {
	    addHeading (label);
	    continue;
	}

	if (!Schema::shown (row, values)) {
	    continue;
	}

	if (object.contains (row.key) && isBound (object[row.key])) {
	    addBoundRow (object, row.key, object[row.key]);
	    addPathAnimation (row.key, object[row.key]);
	    continue;
	}

	const json& value = values[row.key];
	const double high = m_perspective ? row.high : row.highFlat;

	QWidget* field = nullptr;

	switch (row.kind) {
	    case Schema::Kind::Bool:
		field = boolRow (label, row.key, value.is_boolean () ? value : json (false));
		break;
	    case Schema::Kind::Select:
		field = selectRow (label, row.key, value, row.options);
		break;
	    case Schema::Kind::Color:
		field = colourRow (label, row.key, value);
		break;
	    case Schema::Kind::Vector:
	    case Schema::Kind::Angles:
		if (name == "sprite" && row.key == "pivot") {
		    field = pivotRow (label, row.key, value);
		    break;
		}

		field = vectorRow (label, row.key, value, row.kind == Schema::Kind::Angles);
		break;
	    default:
		field = numberRow (
		    label, row.key, value, row.kind == Schema::Kind::Slider || row.kind == Schema::Kind::IntegerSlider,
		    row.low, high, row.kind == Schema::Kind::IntegerSlider || row.kind == Schema::Kind::Integer,
		    row.step
		);
		break;
	}

	field->setObjectName ("panel-" + QString::fromStdString (row.key));
	field->setEnabled (!Schema::locked (row, values));
	m_layout->addWidget (field);
	addPathAnimation (row.key, value);
    }
}

QWidget* PropertyForm::selectRow (
    const QString& label, const std::string& key, const json& value,
    const std::vector<std::pair<json, std::string>>& options
) {
    auto* combo = new QComboBox;

    for (const auto& [option, name] : options) {
	combo->addItem (panelLabel (installStrings (), name));
    }

    const auto select = [combo, options] (const json& now) {
	const QSignalBlocker blocker (combo);

	for (size_t index = 0; index < options.size (); index++) {
	    if (options[index].first == now) {
		combo->setCurrentIndex (static_cast<int> (index));

		return;
	    }
	}

	combo->setCurrentIndex (-1);
    };

    select (value);
    m_updaters[key] = select;
    connect (combo, &QComboBox::activated, this, [this, key, options] (int index) {
	emit valueChanged (QString::fromStdString (key), options[static_cast<size_t> (index)].first);
    });

    return labelled (label, key, combo, false);
}

QWidget* PropertyForm::pathSourceRow (const std::string& key, const json& object, bool parent) {
    auto* combo = new QComboBox;
    const int source = intField (object, key.c_str (), 0);
    const bool set = source > 0;
    const int current = set ? source : -1;

    combo->addItem (
	panelLabel (installStrings (), parent ? "ui_editor_path_parent_source" : "ui_editor_properties_none"), -1
    );

    for (const auto& [id, name] : m_paths) {
	combo->addItem (name, id);
    }

    if (set && combo->findData (current) < 0) {
	combo->addItem (panelLabel (installStrings (), "ui_editor_path_missing_source"), current);
    }

    combo->setCurrentIndex (combo->findData (current));
    connect (combo, &QComboBox::activated, this, [this, key, combo] (int index) {
	const int id = combo->itemData (index).toInt ();

	emit valueChanged (QString::fromStdString (key), id < 0 ? json () : json (id));
    });

    return labelled (panelLabel (installStrings (), "ui_editor_path_source"), key, combo, false);
}

bool PropertyForm::followable (const json& object) const {
    const int parent = intField (object, "parent", -1);

    return intField (object, "pathsource", 0) != 0
	|| std::ranges::any_of (m_paths, [parent] (const auto& path) { return path.first == parent; });
}

void PropertyForm::buildPathUse (const json& object, std::set<std::string>& handled) {
    const bool follows = object.contains ("pathfollow") || object.contains ("pathsource");
    const bool bends = object.contains ("pathdeform") || object.contains ("pathdeformsource");

    const bool deforms = object.contains ("image") || object.contains ("text");
    const bool offered = !m_paths.empty () || follows || bends;

    if (object.contains ("path") || object.contains ("camera") || (!offered && !deforms)) {
	return;
    }

    if (m_particleReadsPath) {
	int connected = -1;

	for (const auto& record : object.value ("dependencies", json::array ())) {
	    if (record.is_object () && stringField (record, "type") == "path" && record.value ("index", -1) == 0) {
		connected = record.value ("id", -1);
	    }
	}

	auto* combo = new QComboBox;

	combo->addItem (panelLabel (installStrings (), "ui_editor_properties_none"), -1);

	for (const auto& [id, name] : m_paths) {
	    combo->addItem (name, id);
	}

	combo->setCurrentIndex (std::max (0, combo->findData (connected)));
	connect (combo, &QComboBox::activated, this, [this, combo] (int index) {
	    emit pathConnectionRequested (combo->itemData (index).toInt ());
	});
	m_layout->addWidget (labelled (
	    panelLabel (installStrings (), "ui_editor_particle_element_path_source"), "dependencies", combo, false
	));
    }

    if (offered) {
	addHeading (panelLabel (installStrings (), "ui_editor_path_follow"));
	m_layout->addWidget (pathSourceRow ("pathsource", object, true));

	if (followable (object)) {
	    buildPanel (object, "follow", handled);
	} else {
	    for (const Schema::Row& row : Schema::rowsOf ("layer", "follow")) {
		handled.insert (row.key);
	    }
	}
    }

    if (deforms) {
	addHeading (panelLabel (installStrings (), "ui_editor_path_deformation"));
	m_layout->addWidget (pathSourceRow ("pathdeformsource", object, false));
	buildPanel (object, "deform", handled);
    }
}

void PropertyForm::buildPathPoints (const json& object) {
    if (!object.contains ("path")) {
	return;
    }

    const auto label
	= [] (const char* id) { return panelLabel (installStrings (), std::string ("ui_editor_path_") + id); };
    const auto data = WallpaperEngine::Editor::PathEdit::read (object["path"]);
    const int count = static_cast<int> (data.points.size ());
    const auto button = [this] (QHBoxLayout* line, const QString& text, PathAction action, int point, bool enabled) {
	auto* made = new QPushButton (text);

	made->setEnabled (enabled);
	connect (made, &QPushButton::clicked, this, [this, action, point] {
	    emit pathActionRequested (action, point);
	});
	line->addWidget (made);

	return made;
    };
    const auto row = [this] {
	auto* holder = new QWidget;
	auto* line = new QHBoxLayout (holder);

	line->setContentsMargins (0, 0, 0, 0);
	m_layout->addWidget (holder);

	return line;
    };

    addHeading (label ("editing"));
    button (row (), label (m_pathEditing ? "finish_editing" : "edit_scene"), PathAction::Edit, -1, true)
	->setProperty ("primary", !m_pathEditing);

    auto* whole = row ();

    button (whole, label (data.closed ? "open" : "close"), PathAction::ToggleClosed, -1, count > 1);
    button (whole, label ("reverse"), PathAction::Reverse, -1, count > 1);

    auto* motion = row ();
    json still = object["path"];

    button (motion, label ("animate_points"), PathAction::Animate, -1, count > 1);
    button (
	motion, label ("remove_animation"), PathAction::RemoveAnimation, -1,
	WallpaperEngine::Editor::PathEdit::removeAnimation (still)
    );
    addHeading (label ("points") + QString (" (%1)").arg (count));

    auto* list = new QComboBox;

    list->addItem ("-", -1);

    for (int index = 0; index < count; index++) {
	list->addItem (label ("point") + " " + QString::number (index + 1), index);
    }

    list->setCurrentIndex (std::max (0, list->findData (m_pathPoint)));
    connect (list, &QComboBox::activated, this, [this, list] (int index) {
	emit pathActionRequested (PathAction::Select, list->itemData (index).toInt ());
    });
    m_layout->addWidget (list);

    if (m_pathPoint >= 0 && m_pathPoint < count) {
	static const char* MODES[] = { "handles_auto", "handles_mirror", "handles_independent", "handles_corner" };
	const auto& point = data.points[static_cast<size_t> (m_pathPoint)];
	const bool own = point.mode == 1 || point.mode == 2;
	const auto field = [this, &label,
			    at = m_pathPoint] (const char* id, int part, const glm::vec3& value, bool enabled) {
	    const QString now = numberText (value.x, 4) + " " + numberText (value.y, 4) + " " + numberText (value.z, 4);
	    auto* edit = new QLineEdit (now);

	    edit->setEnabled (enabled);
	    connect (edit, &QLineEdit::editingFinished, this, [this, edit, at, part, shown = now] () mutable {
		if (!edit->isModified ()) {
		    return;
		}

		const QString text = edit->text ().replace (',', '.');
		const auto typed = PropertyEditors::parseVector (text.toStdString ());

		// what is no point is not taken, so it does not stay in the field either
		if (!typed || typed->size () != 3) {
		    edit->setText (shown);

		    return;
		}

		shown = text;
		edit->setModified (false);
		emit pathVectorChanged (at, part, shown);
	    });
	    m_layout->addWidget (labelled (
		part == 0 ? panelLabel (installStrings (), "ui_editor_properties_position") : label (id), "path", edit,
		false
	    ));
	};

	field ("point", 0, point.position, true);
	field ("incoming", 1, point.incoming, own);
	field ("outgoing", 2, point.outgoing, own);

	auto* actions = row ();

	button (actions, label (MODES[point.mode]), PathAction::CycleMode, m_pathPoint, true);
	button (actions, label ("reset_handles"), PathAction::ResetHandles, m_pathPoint, own);
	button (actions, label ("remove_point"), PathAction::Remove, m_pathPoint, count > 2);
    }
}

void PropertyForm::buildLightExtras (const json& object) {
    if (hasString (object, "light")) {
	const std::string kind = object["light"].get<std::string> ();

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

void PropertyForm::buildRawTable (const QString& title) {
    if (m_raw != nullptr) {
	auto* group = new QPushButton (Icons::icon ("chevron-right", Colours::accent, 12), " " + title);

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
