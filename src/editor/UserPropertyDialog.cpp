#include "UserPropertyDialog.h"

#include <algorithm>
#include <vector>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/PropertyCondition.h"
#include "WallpaperEngine/Editor/UserProperty.h"

using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::numberField;
using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace {
    using nlohmann::json;
    namespace Rules = WallpaperEngine::Editor::UserProperty;
    namespace Condition = WallpaperEngine::Editor::PropertyCondition;

    enum Where { Everywhere, Scenes, Pages };

    struct Kind {
	const char* type = nullptr;
	const char* label = nullptr;
	Where where = Everywhere;
	bool layout = false;
    };

    bool isKey (const QString& key) { return QRegularExpression ("^[A-Za-z_][A-Za-z0-9_]*$").match (key).hasMatch (); }

    constexpr Kind KINDS[] = { { "bool", "Checkbox" },
			       { "color", "Color" },
			       { "combo", "Combo" },
			       { "directory", "Directory", Pages },
			       { "file", "File", Pages },
			       { "slider", "Slider" },
			       { "textinput", "Text" },
			       { "scenetexture", "Texture", Scenes },
			       { "usershortcut", "User shortcut", Scenes },
			       { "text", "Description", Everywhere, true },
			       { "divider", "Divider", Everywhere, true },
			       { "group", "Group", Everywhere, true },
			       { "groupend", "Group end", Everywhere, true },
			       { "image", "Image", Everywhere, true },
			       { "title", "Title", Everywhere, true } };

    constexpr const char* MARKDOWN
	= "Supported Markdown formatting:\n*text* creates italic text.\n**text** creates bold text.\n"
	  "~~text~~ creates strikethrough text.\n[Wallpaper Engine](www.wallpaperengine.io) creates a link.";

    QString swatchStyle (const std::string& value) {
	return QString (
		   "QPushButton { background-color: %1; min-width: 60px; min-height: 22px; border: 1px solid #3a3f4a; }"
	)
	    .arg (PropertyEditors::colourFromText (value, Qt::white).name ());
    }

    QComboBox* choice (std::initializer_list<std::pair<const char*, const char*>> entries) {
	auto* box = new QComboBox;

	for (const auto& [value, label] : entries) {
	    box->addItem (label, QString (value));
	}

	return box;
    }

    // a value the window does not know stays the chosen one
    void choose (QComboBox* box, const std::string& value) {
	const QString wanted = QString::fromStdString (value);

	if (box->findData (wanted) < 0) {
	    box->addItem (wanted, wanted);
	}

	box->setCurrentIndex (box->findData (wanted));
    }

    std::string chosen (const QComboBox* box) { return box->currentData ().toString ().toStdString (); }

    // the library's combos have numbers as option values as often as strings
    QString shown (const json& value) {
	return QString::fromStdString (
	    value.is_string ()     ? value.get<std::string> ()
		: value.is_null () ? std::string ()
				   : value.dump ()
	);
    }

    QString optionLine (const json& option) {
	const bool object = option.is_object ();

	return shown (object && option.contains ("label") ? option["label"] : json ()) + "="
	    + shown (object && option.contains ("value") ? option["value"] : json ());
    }

    json number (double value) {
	return value == std::floor (value) && std::abs (value) < 1e15 ? json (static_cast<int64_t> (value))
								      : json (value);
    }

    // the boxes show rounded numbers and nothing for a value of another kind: what was not touched stays as it is
    void enterNumber (json& out, const char* key, const QDoubleSpinBox* box, double fallback) {
	const auto stored = numberField<double> (out, key, fallback);

	if (const double now = enteredNumber (box, stored); now != stored || !out.contains (key)) {
	    out[key] = number (now);
	}
    }

    std::string plainText (const json& value) {
	return value.is_string () ? value.get<std::string> () : std::string ();
    }

    int placesOf (const json& property) {
	return std::clamp (static_cast<int> (numberField<double> (property, "precision", 1.0)) - 1, 0, 3);
    }
}

QFormLayout* UserPropertyDialog::page (const char* type) {
    auto* widget = new QWidget;

    m_pages[type] = m_fields->addWidget (widget);

    return new QFormLayout (widget);
}

void UserPropertyDialog::buildFieldPages (QVBoxLayout* layout) {
    m_fields = new QStackedWidget;
    layout->addWidget (m_fields);
    m_fields->addWidget (new QWidget);

    auto* slider = page ("slider");

    m_value = doubleSpin (-1e9, 1e9, 4);
    m_min = doubleSpin (-1e9, 1e9, 4);
    m_max = doubleSpin (-1e9, 1e9, 4);
    m_fraction = new QCheckBox;
    m_places = intSpin (0, 3);
    slider->addRow ("Default Value", m_value);
    slider->addRow ("Minimum Value", m_min);
    slider->addRow ("Maximum Value", m_max);
    slider->addRow ("Fraction", m_fraction);
    slider->addRow ("Decimal Places", m_places);
    connect (m_fraction, &QCheckBox::toggled, this, [this, slider] (bool on) { slider->setRowVisible (m_places, on); });

    m_checked = new QCheckBox;
    page ("bool")->addRow ("Default Value", m_checked);

    m_colour = new QPushButton;
    page ("color")->addRow ("Default Value", m_colour);
    connect (m_colour, &QPushButton::clicked, this, [this] { pickColour ("value", m_colour); });

    auto* combo = page ("combo");

    m_options = new QPlainTextEdit;
    m_options->setPlaceholderText ("one option per line: label=value");
    m_options->setFixedHeight (96);
    m_comboValue = new QLineEdit;
    m_comboValue->setPlaceholderText ("the value of the option that is chosen by default");
    combo->addRow ("Default Value", m_comboValue);
    combo->addRow ("Options", m_options);
    connect (m_options, &QPlainTextEdit::textChanged, this, &UserPropertyDialog::validate);

    m_text = new QLineEdit;
    page ("textinput")->addRow ("Default Value", m_text);

    auto* description = page ("text");

    m_description = new QPlainTextEdit;
    m_description->setToolTip (MARKDOWN);
    m_alert = choice (
	{ { "none", "None" },
	  { "success", "Success" },
	  { "info", "Info" },
	  { "warning", "Warning" },
	  { "danger", "Danger" } }
    );
    description->addRow ("Text", m_description);
    description->addRow ("Style", m_alert);

    m_fileType = choice ({ { "", "" }, { "image", "Image" }, { "video", "Video" } });
    page ("file")->addRow ("File type", m_fileType);

    auto* directory = page ("directory");

    m_directoryType = choice ({ { "", "" }, { "image", "Image" }, { "video", "Video" } });
    m_fetch = choice ({ { "ondemand", "On demand" }, { "fetchall", "All" } });
    directory->addRow ("File type", m_directoryType);
    directory->addRow ("Fetch mode", m_fetch);

    auto* divider = page ("divider");
    std::vector<Rules::DividerStyle> styles = Rules::dividerStyles ();

    std::ranges::sort (styles, [] (const auto& a, const auto& b) { return std::string_view (a.label) < b.label; });
    m_divider = new QComboBox;

    for (const auto& style : styles) {
	m_divider->addItem (style.label, QString (style.id));
    }

    m_dividerColourLabel = new QLabel;
    m_dividerColour = new QPushButton;
    m_hue = new QSlider (Qt::Horizontal);
    m_hue->setRange (0, 359);
    divider->addRow ("Style", m_divider);
    divider->addRow (m_dividerColourLabel, m_dividerColour);
    divider->addRow ("Hue shift", m_hue);
    connect (m_divider, &QComboBox::activated, this, [this] {
	// the same one again keeps its hue shift
	if (chosen (m_divider) == stringField (m_property, "style")) {
	    return;
	}

	m_property["style"] = chosen (m_divider);
	Rules::fitDivider (m_property, true);
	showDivider ();
    });
    connect (m_dividerColour, &QPushButton::clicked, this, [this] { pickColour ("color", m_dividerColour); });
    connect (m_hue, &QSlider::valueChanged, this, [this] (int degrees) {
	if (!m_showing) {
	    m_property["hue"] = degrees / 360.0;
	}
    });

    auto* picture = page ("image");

    m_picture = new QPushButton;
    m_picture->setMinimumHeight (96);
    m_alignment = choice ({ { "center", "Center" }, { "fit", "Fit horizontally" } });
    m_url = new QLineEdit;
    picture->addRow ("Image", m_picture);
    picture->addRow ("Alignment", m_alignment);
    picture->addRow ("URL (optional)", m_url);
    connect (m_picture, &QPushButton::clicked, this, [this] {
	const QString file
	    = QFileDialog::getOpenFileName (this, "Image", {}, "Pictures (*.png *.apng *.jpeg *.jpg *.gif *.webp)");
	QString problem;

	if (!file.isEmpty () && !usePicture (file, &problem)) {
	    QMessageBox::warning (this, "Image Cannot Be Imported", problem);
	}
    });
}

bool UserPropertyDialog::usePicture (const QString& file, QString* problem) {
    const auto refuse = [problem] (const QString& text) {
	if (problem != nullptr) {
	    *problem = text;
	}

	return false;
    };
    const QSize size = QImageReader (file).size ();

    if (!size.isValid ()) {
	return refuse ("The selected file could not be decoded as an image.");
    }

    if (std::max (size.width (), size.height ()) > Rules::PICTURE_SIDE) {
	return refuse (
	    QString (
		"The selected image has a resolution of %1 x %2 pixels.\n\nThe maximum resolution for a user "
		"property image is %3 x %3 pixels."
	    )
		.arg (size.width ())
		.arg (size.height ())
		.arg (Rules::PICTURE_SIDE)
	);
    }

    try {
	auto [path, bytes] = Rules::loadPicture (file.toStdString ());

	m_property["image"] = path;
	m_newPicture = std::move (bytes);
    } catch (const std::exception& failure) {
	return refuse (failure.what ());
    }

    showPicture ();
    validate ();

    return true;
}

void UserPropertyDialog::showSwatch (QPushButton* button, const std::string& colour) {
    button->setStyleSheet (swatchStyle (colour));
}

void UserPropertyDialog::pickColour (const char* key, QPushButton* button) {
    const QColor start = PropertyEditors::colourFromText (stringField (m_property, key, "1 1 1"), Qt::white);
    const QColor picked = QColorDialog::getColor (start, this, "Color");

    if (picked.isValid ()) {
	m_property[key] = PropertyEditors::formatVector ({ picked.redF (), picked.greenF (), picked.blueF () });
	showSwatch (button, stringField (m_property, key));
    }
}

void UserPropertyDialog::showDivider () {
    auto* form = qobject_cast<QFormLayout*> (m_divider->parentWidget ()->layout ());
    const std::string style = stringField (m_property, "style", "fade");

    choose (m_divider, style);
    m_dividerColourLabel->setText (style == "shimmer" ? "Sweep color" : style == "pulse" ? "Glow color" : "Color");
    showSwatch (m_dividerColour, stringField (m_property, "color", "1 1 1"));
    form->setRowVisible (m_dividerColour, m_property.contains ("color"));
    form->setRowVisible (m_hue, m_property.contains ("hue"));
    m_showing = true;
    m_hue->setValue (static_cast<int> (std::lround (numberField<double> (m_property, "hue", 0.0) * 360.0)) % 360);
    m_showing = false;
}

void UserPropertyDialog::showPicture () {
    const std::string path = stringField (m_property, "image", "");
    QByteArray bytes;
    QPixmap picture;

    if (m_newPicture) {
	bytes = QByteArray (
	    reinterpret_cast<const char*> (m_newPicture->data ()), static_cast<qsizetype> (m_newPicture->size ())
	);
    } else if (Rules::isPicturePath (path) && m_wallpaper.read) {
	bytes = QByteArray::fromStdString (m_wallpaper.read (path));
    }

    picture.loadFromData (bytes);

    m_picture->setIcon (picture.isNull () ? QIcon () : QIcon (picture));
    m_picture->setIconSize ({ 240, 88 });
    m_picture->setText (picture.isNull () ? "Click to import an image" : QString ());
}

void UserPropertyDialog::showProperty () {
    const json value = m_property.contains ("value") ? m_property["value"] : json ();
    const std::string text = plainText (value);

    m_value->setValue (value.is_number () ? value.get<double> () : 0.0);
    m_min->setValue (numberField<double> (m_property, "min", 0.0));
    m_max->setValue (numberField<double> (m_property, "max", 1.0));
    m_fraction->setChecked (m_property.value ("fraction", json (false)) == true);
    m_places->setValue (placesOf (m_property));
    emit m_fraction->toggled (m_fraction->isChecked ());
    m_checked->setChecked (value.is_boolean () && value.get<bool> ());
    showSwatch (m_colour, text);
    m_text->setText (QString::fromStdString (text));
    m_comboValue->setText (shown (value));

    QStringList lines;

    for (const auto& option : m_property.value ("options", json::array ())) {
	lines << optionLine (option);
    }

    m_options->setPlainText (lines.join ('\n'));
    m_description->setPlainText (QString::fromStdString (stringField (m_property, "text", "")));
    choose (m_alert, stringField (m_property, "alerttype", "none"));
    choose (m_fileType, stringField (m_property, "fileType", ""));
    choose (m_directoryType, stringField (m_property, "fileType", ""));
    choose (m_fetch, stringField (m_property, "mode", "ondemand"));
    choose (m_alignment, stringField (m_property, "alignment", "center"));
    m_url->setText (QString::fromStdString (stringField (m_property, "url", "")));

    if (type () == "divider") {
	Rules::fitDivider (m_property);
    }

    showDivider ();
    showPicture ();
}

void UserPropertyDialog::fillTypes (const std::string& existing) {
    bool layout = false;

    for (const Kind& kind : KINDS) {
	const bool fits = kind.where == Everywhere || (kind.where == Scenes) == m_wallpaper.scene;

	if (!fits && existing != kind.type) {
	    continue;
	}

	if (kind.layout && !layout) {
	    m_type->insertSeparator (m_type->count ());
	    layout = true;
	}

	m_type->addItem (kind.label, QString (kind.type));
    }

    if (!existing.empty () && m_type->findData (QString::fromStdString (existing)) < 0) {
	m_type->addItem (QString::fromStdString (existing), QString::fromStdString (existing));
    }
}

UserPropertyDialog::UserPropertyDialog (
    const std::string& name, const json& existing, QStringList taken, Wallpaper wallpaper, QWidget* parent
) :
    QDialog (parent), m_taken (std::move (taken)), m_wallpaper (std::move (wallpaper)), m_editing (!name.empty ()),
    m_property (existing.is_object () ? existing : json::object ()) {
    setWindowTitle (m_editing ? "Edit Property" : "Add Property");
    setMinimumWidth (480);

    if (!m_editing) {
	m_property["text"] = "New Property";
	Rules::setType (m_property, "bool");
    }

    auto* layout = new QVBoxLayout (this);

    m_head = new QFormLayout;
    m_name = new QLineEdit (QString::fromStdString (m_editing ? name : Rules::keyOf ("New Property")));
    m_name->setReadOnly (m_editing);
    m_name->setPlaceholderText ("name used by layers and scripts, e.g. speed");
    m_label = new QLineEdit (QString::fromStdString (stringField (m_property, "text", "")));
    m_label->setPlaceholderText ("shown in the wallpaper's property list");
    m_label->setToolTip (MARKDOWN);
    m_type = new QComboBox;

    if (!m_property.contains ("type")) {
	m_type->addItem ("None", QString (""));
    }

    fillTypes (stringField (m_property, "type", ""));
    choose (m_type, stringField (m_property, "type", ""));
    m_head->addRow ("Type", m_type);
    m_head->addRow ("Title", m_label);
    m_head->addRow ("Key", m_name);
    layout->addLayout (m_head);
    buildFieldPages (layout);

    m_conditionBox = new QWidget;

    auto* conditionRow = new QFormLayout (m_conditionBox);

    m_condition = new QLineEdit (QString::fromStdString (stringField (m_property, "condition", "")));
    m_condition->setPlaceholderText ("otherkey.value == true");
    m_conditionHint = new QLabel (
	"Invalid or unsupported condition. Conditions that cannot be evaluated are ignored and do not hide this "
	"property."
    );
    m_conditionHint->setWordWrap (true);
    m_conditionHint->setStyleSheet ("color: #e0a030;");
    conditionRow->addRow ("Display Condition", m_condition);
    conditionRow->addRow (m_conditionHint);
    layout->addWidget (m_conditionBox);

    auto* buttons = okCancelBox (this);

    m_ok = buttons->button (QDialogButtonBox::Ok);
    layout->addWidget (buttons);
    connect (m_type, &QComboBox::activated, this, [this] {
	const std::string before = stringField (m_property, "type", "");

	// the same one again keeps what was entered for it
	if (type () == before) {
	    return;
	}

	// the title and the description are one text
	const QString text = before == "text" ? m_description->toPlainText () : m_label->text ();

	m_label->setText (text);
	m_property["text"] = text.toStdString ();
	Rules::setType (m_property, type ());
	m_newPicture.reset ();
	showProperty ();
	typeChanged ();
    });
    connect (m_name, &QLineEdit::textEdited, this, [this] { m_ownName = true; });
    connect (m_name, &QLineEdit::textChanged, this, [this] { validate (); });
    connect (m_condition, &QLineEdit::textChanged, this, [this] { validate (); });
    connect (m_label, &QLineEdit::textEdited, this, [this] (const QString& text) {
	if (!m_editing && !m_ownName) {
	    m_name->setText (QString::fromStdString (Rules::keyOf (text.toStdString ())));
	}
    });

    showProperty ();
    alignForms ();
    typeChanged ();
}

// the rows of each type live in their own form: one label width and no page margin keep every field in one column
void UserPropertyDialog::alignForms () {
    std::vector<QWidget*> labels;
    int width = 0;

    for (QFormLayout* form : findChildren<QFormLayout*> ()) {
	form->setContentsMargins (0, 0, 0, 0);
	form->setFormAlignment (Qt::AlignLeft | Qt::AlignTop);

	for (int row = 0; row < form->rowCount (); row++) {
	    if (QLayoutItem* item = form->itemAt (row, QFormLayout::LabelRole);
		item != nullptr && item->widget () != nullptr) {
		labels.push_back (item->widget ());
		width = std::max (width, item->widget ()->sizeHint ().width ());
	    }
	}
    }

    for (QWidget* label : labels) {
	label->setMinimumWidth (width);
    }
}

std::string UserPropertyDialog::type () const { return chosen (m_type); }

void UserPropertyDialog::typeChanged () {
    const std::string kind = type ();
    const bool titled = kind != "image" && kind != "divider" && kind != "groupend" && kind != "text";

    m_fields->setCurrentIndex (m_pages.contains (kind) ? m_pages[kind] : 0);
    m_head->setRowVisible (m_label, titled);

    const bool keyShown = titled && kind != "group" && kind != "title";

    m_head->setRowVisible (m_name, keyShown);

    // a key that is not shown can't be corrected
    if (!m_editing && !keyShown && !isKey (m_name->text ().trimmed ())) {
	m_name->setText (QString::fromStdString (Rules::keyOf (name ())));
    }

    m_conditionBox->setVisible (kind != "groupend");

    // the stack is as tall as the shown page, not the tallest one
    for (int page = 0; page < m_fields->count (); page++) {
	const auto policy = page == m_fields->currentIndex () ? QSizePolicy::Preferred : QSizePolicy::Ignored;

	m_fields->widget (page)->setSizePolicy (policy, policy);
    }

    adjustSize ();
    validate ();
}

void UserPropertyDialog::validate () {
    const std::string kind = type ();
    const std::string condition = m_condition->text ().trimmed ().toStdString ();
    const auto known = [this] (const std::string& other) -> std::optional<Condition::Value> {
	return m_wallpaper.properties.contains (other) || other == name () ? std::optional (Condition::Value (1.0))
									   : std::nullopt;
    };

    m_conditionHint->setVisible (!condition.empty () && !Condition::evaluate (condition, known));

    const bool named = isKey (m_name->text ().trimmed ());
    const bool filled = kind == "combo" ? !m_options->toPlainText ().trimmed ().isEmpty ()
	: kind == "image"               ? !stringField (m_property, "image", "").empty ()
					: true;

    m_ok->setEnabled ((m_editing || named) && filled);
}

std::string UserPropertyDialog::name () const { return m_name->text ().trimmed ().toStdString (); }

json UserPropertyDialog::property () const {
    const std::string kind = type ();
    json out = m_property;

    if (!kind.empty ()) {
	out["type"] = kind;
    }

    if (kind == "text") {
	if (m_description->document ()->isModified () || !out.contains ("text")) {
	    out["text"] = m_description->toPlainText ().toStdString ();
	}
    } else if (m_label->text ().toStdString () != stringField (out, "text", "") || !out.contains ("text")) {
	out["text"] = m_label->text ().toStdString ();
    }

    if (const std::string condition = m_condition->text ().trimmed ().toStdString ();
	condition != stringField (out, "condition", "")) {
	if (condition.empty ()) {
	    out.erase ("condition");
	} else {
	    out["condition"] = condition;
	}
    }

    if (kind == "slider") {
	enterNumber (out, "value", m_value, 0.0);
	enterNumber (out, "min", m_min, 0.0);
	enterNumber (out, "max", m_max, 1.0);
	out["fraction"] = m_fraction->isChecked ();

	if (m_places->value () != placesOf (out) || !out.contains ("precision")) {
	    out["precision"] = m_places->value () + 1;
	}
    } else if (kind == "bool") {
	out["value"] = m_checked->isChecked ();
    } else if (kind == "combo") {
	json options = json::array ();
	const auto typed = [this] (const QString& text) {
	    for (const auto& option : m_property.value ("options", json::array ())) {
		if (hasNumber (option, "value") && option["value"].dump () == text.toStdString ()) {
		    return option["value"];
		}
	    }

	    return json (text.toStdString ());
	};

	const json before = m_property.value ("options", json::array ());

	for (const QString& line : m_options->toPlainText ().split ('\n', Qt::SkipEmptyParts)) {
	    const auto untouched = std::ranges::find_if (before, [&line] (const json& option) {
		return option.is_object () && optionLine (option) == line;
	    });

	    if (untouched != before.end ()) {
		options.push_back (*untouched);
		continue;
	    }

	    const int equals = line.indexOf ('=');
	    const QString label = equals >= 0 ? line.left (equals).trimmed () : line.trimmed ();
	    const QString value = equals >= 0 ? line.mid (equals + 1).trimmed () : line.trimmed ();

	    const auto same = std::ranges::find_if (before, [&value] (const json& option) {
		return option.is_object () && option.contains ("value") && shown (option["value"]) == value;
	    });
	    json option = same != before.end () ? *same : json::object ();

	    option["label"] = label.toStdString ();
	    option["value"] = typed (value);
	    options.push_back (std::move (option));
	}

	out["options"] = options;

	if (m_comboValue->text () != shown (out.value ("value", json ())) || !out.contains ("value")) {
	    out["value"] = typed (m_comboValue->text ().trimmed ());
	}
    } else if (kind == "textinput") {
	if (m_text->text ().toStdString () != plainText (out.value ("value", json ())) || !out.contains ("value")) {
	    out["value"] = m_text->text ().toStdString ();
	}
    } else if (kind == "text") {
	out["alerttype"] = chosen (m_alert);
    } else if (kind == "file" || kind == "directory") {
	const std::string files = chosen (kind == "file" ? m_fileType : m_directoryType);

	if (files.empty ()) {
	    out.erase ("fileType");
	} else {
	    out["fileType"] = files;
	}

	if (kind == "directory") {
	    out["mode"] = chosen (m_fetch);
	}
    } else if (kind == "image") {
	out["alignment"] = chosen (m_alignment);
	out["url"] = m_url->text ().trimmed ().toStdString ();
    }

    Rules::finish (out);

    return out;
}

UserPropertyDialog::Made UserPropertyDialog::made () const {
    std::string key = name ();

    // a number after one that is taken, like the original: the layout types do not even show their key
    for (int n = 1; !m_editing && m_taken.contains (QString::fromStdString (key)); n++) {
	key = name () + std::to_string (n);
    }

    return { .name = std::move (key), .property = property (), .picture = m_newPicture };
}

std::optional<UserPropertyDialog::Made> UserPropertyDialog::ask (
    QWidget* parent, const std::string& name, const json& existing, const QStringList& taken, const Wallpaper& wallpaper
) {
    UserPropertyDialog dialog (name, existing, taken, wallpaper, parent);

    askBeforeLosing (&dialog, [&dialog] { return std::pair { dialog.name (), dialog.property () }; });

    return dialog.exec () == QDialog::Accepted ? std::optional (dialog.made ()) : std::nullopt;
}
}
