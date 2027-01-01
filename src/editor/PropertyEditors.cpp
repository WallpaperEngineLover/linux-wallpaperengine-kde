#include "PropertyEditors.h"

#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/AssetJson.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QPlainTextEdit>
#include <QVBoxLayout>

using nlohmann::json;

namespace Editor::PropertyEditors {
std::optional<std::vector<double>> parseVector (const std::string& text) {
    std::istringstream in (text);
    std::vector<double> values;
    std::string part;

    while (in >> part) {
	size_t used = 0;
	double number = 0;

	try {
	    number = std::stod (part, &used);
	} catch (const std::exception&) {
	    return std::nullopt;
	}

	if (used != part.size ()) {
	    return std::nullopt;
	}

	values.push_back (number);
    }

    if (values.size () < 2 || values.size () > 4) {
	return std::nullopt;
    }

    return values;
}

std::string formatVector (const std::vector<double>& values) {
    std::string out;

    for (const double value : values) {
	char buffer[48];

	std::snprintf (buffer, sizeof (buffer), "%.5f", value);
	out += (out.empty () ? "" : " ") + std::string (buffer);
    }

    return out;
}

QColor colourFromValues (const std::vector<double>& values, const QColor& fallback) {
    if (values.size () < 3) {
	return fallback;
    }

    return QColor::fromRgbF (
	static_cast<float> (std::clamp (values[0], 0.0, 1.0)), static_cast<float> (std::clamp (values[1], 0.0, 1.0)),
	static_cast<float> (std::clamp (values[2], 0.0, 1.0))
    );
}

QColor colourFromText (const std::string& text, const QColor& fallback) {
    const auto parsed = parseVector (text);

    return parsed ? colourFromValues (*parsed, fallback) : fallback;
}

std::string formatColour (const QColor& colour) {
    return formatVector ({ colour.redF (), colour.greenF (), colour.blueF () });
}

Kind kindOf (const std::string& key, const json& value) {
    if (value.is_boolean ()) {
	return Kind::Bool;
    }

    if (value.is_number_integer ()) {
	return Kind::Integer;
    }

    if (value.is_number ()) {
	return Kind::Number;
    }

    if (value.is_string ()) {
	if (const auto vector = parseVector (value.get<std::string> ())) {
	    const bool colour = vector->size () == 3
		&& (key.find ("color") != std::string::npos || key.find ("colour") != std::string::npos);

	    return colour ? Kind::Color : Kind::Vector;
	}

	return Kind::Text;
    }

    return Kind::Json;
}

namespace {
    std::optional<json> editVector (QWidget* parent, const QString& key, const std::vector<double>& values) {
	QDialog dialog (parent);
	auto* form = new QFormLayout (&dialog);
	std::vector<QDoubleSpinBox*> boxes;
	static const char* axes[] = { "x", "y", "z", "w" };

	dialog.setWindowTitle (key);

	for (size_t i = 0; i < values.size (); i++) {
	    auto* box = doubleSpin (-1.0e9, 1.0e9, 5, values[i]);
	    form->addRow (axes[i], box);
	    boxes.push_back (box);
	}

	form->addRow (okCancelBox (&dialog));

	if (dialog.exec () != QDialog::Accepted) {
	    return std::nullopt;
	}

	std::vector<double> result;

	result.reserve (boxes.size ());
	for (const auto* box : boxes) {
	    result.push_back (box->value ());
	}

	return json (formatVector (result));
    }

    std::optional<json> editColor (QWidget* parent, const QString& key, const std::vector<double>& values) {
	const QColor start = colourFromValues (values, Qt::white);
	const QColor chosen = QColorDialog::getColor (start, parent, key);

	if (!chosen.isValid ()) {
	    return std::nullopt;
	}

	return json (formatColour (chosen));
    }

    std::optional<json> editJson (QWidget* parent, const QString& key, const json& current) {
	QDialog dialog (parent);
	auto* layout = new QVBoxLayout (&dialog);
	auto* text = new QPlainTextEdit (QString::fromStdString (current.dump (4)));
	auto* buttons = okCancelBox (&dialog);

	dialog.setWindowTitle (key);
	dialog.resize (520, 360);
	layout->addWidget (text);
	layout->addWidget (buttons);

	while (dialog.exec () == QDialog::Accepted) {
	    json parsed = json::parse (text->toPlainText ().toStdString (), nullptr, false);

	    if (!parsed.is_discarded ()) {
		return parsed;
	    }

	    text->setPlainText (text->toPlainText ());
	    dialog.setWindowTitle (key + " - not valid JSON");
	}

	return std::nullopt;
    }

    std::optional<json> editPlain (QWidget* parent, const std::string& keyName, const json& current) {
	const QString key = QString::fromStdString (keyName);

	switch (kindOf (keyName, current)) {
	    case Kind::Bool:
		return json (!current.get<bool> ());
	    case Kind::Integer:
		{
		    bool ok = false;
		    const int value
			= QInputDialog::getInt (parent, key, key, current.get<int> (), -2000000000, 2000000000, 1, &ok);

		    return ok ? std::optional<json> (value) : std::nullopt;
		}
	    case Kind::Number:
		{
		    bool ok = false;
		    const double value
			= QInputDialog::getDouble (parent, key, key, current.get<double> (), -1.0e12, 1.0e12, 6, &ok);

		    return ok ? std::optional<json> (value) : std::nullopt;
		}
	    case Kind::Vector:
		return editVector (parent, key, *parseVector (current.get<std::string> ()));
	    case Kind::Color:
		return editColor (parent, key, *parseVector (current.get<std::string> ()));
	    case Kind::Text:
		{
		    bool ok = false;
		    const QString text = QInputDialog::getText (
			parent, key, key, QLineEdit::Normal, QString::fromStdString (current.get<std::string> ()), &ok
		    );

		    return ok ? std::optional<json> (text.toStdString ()) : std::nullopt;
		}
	    case Kind::Json:
		break;
	}

	return editJson (parent, key, current);
    }
}

QString panelLabel (const json& strings, const std::string& label) {
    const std::string text = WallpaperEngine::Editor::stringField (strings, label.c_str ());

    if (!text.empty ()) {
	return QString::fromStdString (text);
    }

    static const std::string prefixes[] = { "ui_editor_particle_element_path_",
					    "ui_editor_particle_remap_value_option_",
					    "ui_editor_particle_remap_value_operation_",
					    "ui_editor_particle_remap_value_transform_function_",
					    "ui_editor_particle_inherit_value_from_event_option_",
					    "ui_editor_path_",
					    "ui_editor_properties_" };

    for (const std::string& prefix : prefixes) {
	if (label.starts_with (prefix)) {
	    QString plain = QString::fromStdString (label.substr (prefix.size ())).replace ('_', ' ');

	    plain[0] = plain[0].toUpper ();

	    return plain;
	}
    }

    return QString::fromStdString (label);
}

std::optional<json> edit (QWidget* parent, const QString& key, const json& current) {
    const std::string name = key.toStdString ();

    if (current.is_object () && current.contains ("value")
	&& (current.contains ("user") || current.contains ("script"))) {
	const auto inner = editPlain (parent, name, current["value"]);

	if (!inner) {
	    return std::nullopt;
	}

	json result = current;

	result["value"] = *inner;

	return result;
    }

    return editPlain (parent, name, current);
}
}
