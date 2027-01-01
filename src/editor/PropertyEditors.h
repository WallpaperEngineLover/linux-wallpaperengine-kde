#pragma once

#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include <QColor>
#include <QString>

class QWidget;

namespace Editor::PropertyEditors {
std::optional<std::vector<double>> parseVector (const std::string& text);
std::string formatVector (const std::vector<double>& values);

inline std::optional<std::vector<double>> vectorField (const nlohmann::json& object, const char* key) {
    if (!object.is_object () || !object.contains (key)) {
	return std::nullopt;
    }

    const nlohmann::json& field = object[key];
    const nlohmann::json& value = field.is_object () && field.contains ("value") ? field["value"] : field;

    return value.is_string () ? parseVector (value.get<std::string> ()) : std::nullopt;
}

QColor colourFromText (const std::string& text, const QColor& fallback);
QColor colourFromValues (const std::vector<double>& values, const QColor& fallback);
std::string formatColour (const QColor& colour);

enum class Kind { Bool, Integer, Number, Vector, Color, Text, Json };

Kind kindOf (const std::string& key, const nlohmann::json& value);

QString panelLabel (const nlohmann::json& strings, const std::string& label);

std::optional<nlohmann::json> edit (QWidget* parent, const QString& key, const nlohmann::json& current);
}
