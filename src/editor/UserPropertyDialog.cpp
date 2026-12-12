#include "UserPropertyDialog.h"

#include <iterator>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <utility>

#include "EditorHelpers.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/AssetJson.h"

using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::intField;

namespace Editor {
namespace {
    using nlohmann::json;

    struct Kind {
	const char* type;
	const char* label;
	int page;
    };

    constexpr Kind KINDS[]
	= { { "slider", "Slider", 0 },   { "bool", "Checkbox", 1 },        { "color", "Color", 2 },
	    { "combo", "Combo box", 3 }, { "textinput", "Text input", 4 }, { "text", "Label", 5 },
	    { "file", "File", 6 },       { "directory", "Directory", 4 },  { "scenetexture", "Texture", 4 } };

    QDoubleSpinBox* spin (double value, double low = -1e9, double high = 1e9, int decimals = 4) {
	auto* box = doubleSpin (low, high, decimals, value);

	return box;
    }

    QString swatchStyle (const QString& value) {
	const QColor colour = PropertyEditors::colourFromText (value.toStdString (), Qt::white);

	return QString (
		   "QPushButton { background-color: %1; min-width: 60px; min-height: 22px; border: 1px solid #3a3f4a; }"
	)
	    .arg (colour.name ());
    }
}

void UserPropertyDialog::buildFieldPages (QVBoxLayout* layout) {
    m_fields = new QStackedWidget;
    layout->addWidget (m_fields);

    {
	auto* page = new QWidget;
	auto* grid = new QFormLayout (page);

	m_value = spin (0.0);
	m_min = spin (0.0);
	m_max = spin (100.0);
	m_step = spin (1.0, 0.0001, 1e6);
	grid->addRow ("Default Value", m_value);
	grid->addRow ("Minimum Value", m_min);
	grid->addRow ("Maximum Value", m_max);
	grid->addRow ("Step", m_step);
	m_precision = intSpin (0, 8);
	m_precision->setSpecialValueText ("automatic");
	grid->addRow ("Decimal Places", m_precision);
	m_fields->addWidget (page);
    }

    {
	m_checked = new QCheckBox ("On by default");
	m_fields->addWidget (m_checked);
    }

    {
	auto* page = new QWidget;
	auto* grid = new QFormLayout (page);

	m_colour = new QPushButton;
	grid->addRow ("Color", m_colour);
	connect (m_colour, &QPushButton::clicked, this, [this] {
	    const auto parsed = PropertyEditors::parseVector (m_colourValue.toStdString ());
	    const QColor start = parsed && parsed->size () >= 3
		? QColor::fromRgbF ((*parsed)[0], (*parsed)[1], (*parsed)[2])
		: QColor (Qt::white);
	    const QColor chosen = QColorDialog::getColor (start, this, "Color");

	    if (chosen.isValid ()) {
		m_colourValue = QString::fromStdString (
		    PropertyEditors::formatVector ({ chosen.redF (), chosen.greenF (), chosen.blueF () })
		);
		m_colour->setStyleSheet (swatchStyle (m_colourValue));
	    }
	});
	m_fields->addWidget (page);
    }

    {
	auto* page = new QWidget;
	auto* grid = new QFormLayout (page);

	m_options = new QPlainTextEdit;
	m_options->setPlaceholderText ("one option per line: label=value");
	m_options->setFixedHeight (96);
	m_comboValue = new QLineEdit;
	m_comboValue->setPlaceholderText ("the value of the option that is chosen by default");
	grid->addRow ("Options", m_options);
	grid->addRow ("Default", m_comboValue);
	m_fields->addWidget (page);
    }

    {
	auto* page = new QWidget;
	auto* grid = new QFormLayout (page);

	m_text = new QLineEdit;
	grid->addRow ("Default text", m_text);
	m_fields->addWidget (page);
    }

    m_fields->addWidget (new QLabel ("A label only shows its text in the property list, it holds no value."));

    {
	auto* page = new QWidget;
	auto* grid = new QFormLayout (page);

	m_fileType = new QLineEdit;
	m_fileType->setPlaceholderText ("file type, e.g. video (empty: any file)");
	m_filePath = new QLineEdit;
	grid->addRow ("File type", m_fileType);
	grid->addRow ("Default path", m_filePath);
	m_fields->addWidget (page);
    }
}

void UserPropertyDialog::showExisting (const json& existing) {
    const std::string type = existing.value ("type", std::string ("slider"));

    for (int i = 0; i < m_type->count (); i++) {
	if (m_type->itemData (i).toString ().toStdString () == type) {
	    m_type->setCurrentIndex (i);
	}
    }

    const json value = existing.contains ("value") ? existing["value"] : json ();

    if (type == "slider") {
	m_value->setValue (value.is_number () ? value.get<double> () : 0.0);
	m_min->setValue (existing.value ("min", 0.0));
	m_max->setValue (existing.value ("max", 100.0));
	m_step->setValue (existing.value ("step", 1.0));
	m_precision->setValue (intField (existing, "precision", 0));
    } else if (type == "bool") {
	m_checked->setChecked (value.is_boolean () && value.get<bool> ());
    } else if (type == "color") {
	m_colourValue = value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ("1 1 1");
    } else if (type == "combo") {
	QStringList lines;

	// the library's combos have numbers as option values as often as strings
	const auto shown = [] (const json& entry) {
	    return QString::fromStdString (
		entry.is_string ()     ? entry.get<std::string> ()
		    : entry.is_null () ? std::string ()
				       : entry.dump ()
	    );
	};

	for (const auto& option : existing.value ("options", json::array ())) {
	    const bool object = option.is_object ();

	    lines << shown (object && option.contains ("label") ? option["label"] : json ()) + "="
		    + shown (object && option.contains ("value") ? option["value"] : json ());
	}

	m_options->setPlainText (lines.join ('\n'));
	m_comboValue->setText (shown (value));
    } else if (type == "textinput" || type == "directory" || type == "scenetexture") {
	m_text->setText (value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ());
    } else if (type == "file") {
	m_filePath->setText (value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ());
	m_fileType->setText (QString::fromStdString (existing.value ("fileType", std::string ())));
    }
}

UserPropertyDialog::UserPropertyDialog (
    const std::string& name, const json& existing, QStringList taken, QWidget* parent
) : QDialog (parent), m_taken (std::move (taken)), m_editing (!name.empty ()) {
    setWindowTitle (m_editing ? "Edit Property" : "Add Property");
    setMinimumWidth (480);

    auto* layout = new QVBoxLayout (this);
    auto* form = new QFormLayout;

    m_name = new QLineEdit (QString::fromStdString (name));
    m_name->setReadOnly (m_editing);
    m_name->setPlaceholderText ("name used by layers and scripts, e.g. speed");
    m_label = new QLineEdit (
	hasString (existing, "text") ? QString::fromStdString (existing["text"].get<std::string> ()) : QString ()
    );
    m_label->setPlaceholderText ("shown in the wallpaper's property list");
    m_type = new QComboBox;

    for (const Kind& kind : KINDS) {
	m_type->addItem (kind.label, QString (kind.type));
    }

    form->addRow ("Type", m_type);
    form->addRow ("Title", m_label);
    form->addRow ("Key", m_name);
    layout->addLayout (form);

    m_existing = existing.is_object () ? existing : json::object ();

    this->buildFieldPages (layout);

    m_condition = new QLineEdit (
	hasString (m_existing, "condition") ? QString::fromStdString (m_existing["condition"].get<std::string> ())
					    : QString ()
    );
    m_condition->setPlaceholderText ("shown only while this is true, e.g. mode.value == 1");

    auto* conditionRow = new QFormLayout;

    conditionRow->addRow ("Display Condition", m_condition);
    layout->addLayout (conditionRow);

    auto* buttons = okCancelBox (this);

    m_ok = buttons->button (QDialogButtonBox::Ok);
    layout->addWidget (buttons);
    connect (m_type, &QComboBox::currentIndexChanged, this, &UserPropertyDialog::typeChanged);
    connect (m_name, &QLineEdit::textChanged, this, [this] { validate (); });

    this->showExisting (existing);
    alignForms ();

    m_colour->setStyleSheet (swatchStyle (m_colourValue));
    typeChanged (m_type->currentIndex ());
    validate ();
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

void UserPropertyDialog::typeChanged (int index) {
    m_fields->setCurrentIndex (KINDS[std::clamp (index, 0, static_cast<int> (std::size (KINDS)) - 1)].page);

    // the stack is as tall as the shown page, not the tallest one
    for (int page = 0; page < m_fields->count (); page++) {
	const auto policy = page == m_fields->currentIndex () ? QSizePolicy::Preferred : QSizePolicy::Ignored;

	m_fields->widget (page)->setSizePolicy (policy, policy);
    }

    adjustSize ();
}

void UserPropertyDialog::validate () {
    const QString text = m_name->text ().trimmed ();
    const bool valid = QRegularExpression ("^[A-Za-z_][A-Za-z0-9_]*$").match (text).hasMatch ()
	&& (m_editing || !m_taken.contains (text));

    m_ok->setEnabled (valid);
}

std::string UserPropertyDialog::name () const { return m_name->text ().trimmed ().toStdString (); }

json UserPropertyDialog::property () const {
    const std::string type = m_type->currentData ().toString ().toStdString ();
    json out = m_existing;

    out["text"] = m_label->text ().toStdString ();
    out["type"] = type;

    if (m_condition->text ().trimmed ().isEmpty ()) {
	out.erase ("condition");
    } else {
	out["condition"] = m_condition->text ().trimmed ().toStdString ();
    }

    if (type == "slider") {
	out["value"] = m_value->value ();
	out["min"] = m_min->value ();
	out["max"] = m_max->value ();
	out["step"] = m_step->value ();
	out["fraction"] = std::abs (m_step->value () - std::round (m_step->value ())) > 1e-9
	    || std::abs (m_min->value () - std::round (m_min->value ())) > 1e-9 || m_precision->value () > 0;

	if (m_precision->value () > 0) {
	    out["precision"] = m_precision->value ();
	} else {
	    out.erase ("precision");
	}
    } else if (type == "bool") {
	out["value"] = m_checked->isChecked ();
    } else if (type == "color") {
	out["value"] = m_colourValue.toStdString ();
    } else if (type == "combo") {
	json options = json::array ();
	std::string first;

	const auto typed = [this] (const std::string& text) {
	    for (const auto& option : m_existing.value ("options", json::array ())) {
		if (hasNumber (option, "value") && option["value"].dump () == text) {
		    return option["value"];
		}
	    }

	    return json (text);
	};

	for (const QString& line : m_options->toPlainText ().split ('\n', Qt::SkipEmptyParts)) {
	    const int equals = line.indexOf ('=');
	    const QString label = equals >= 0 ? line.left (equals).trimmed () : line.trimmed ();
	    const QString value = equals >= 0 ? line.mid (equals + 1).trimmed () : line.trimmed ();

	    if (first.empty ()) {
		first = value.toStdString ();
	    }

	    options.push_back ({ { "label", label.toStdString () }, { "value", typed (value.toStdString ()) } });
	}

	out["options"] = options;
	out["value"] = typed (
	    m_comboValue->text ().trimmed ().isEmpty () ? first : m_comboValue->text ().trimmed ().toStdString ()
	);
    } else if (type == "textinput" || type == "directory" || type == "scenetexture") {
	out["value"] = m_text->text ().toStdString ();
    } else if (type == "file") {
	out["value"] = m_filePath->text ().toStdString ();

	if (m_fileType->text ().trimmed ().isEmpty ()) {
	    out.erase ("fileType");
	} else {
	    out["fileType"] = m_fileType->text ().trimmed ().toStdString ();
	}
    }

    return out;
}

std::optional<std::pair<std::string, json>>
UserPropertyDialog::ask (QWidget* parent, const std::string& name, const json& existing, const QStringList& taken) {
    UserPropertyDialog dialog (name, existing, taken, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return std::pair<std::string, json> { dialog.name (), dialog.property () };
}
}
