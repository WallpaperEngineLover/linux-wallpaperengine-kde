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
    if (object.is_object () && object.contains (key) && object[key].is_string ()) {
	return parseVector (object[key].get<std::string> ());
    }

    return std::nullopt;
}

QColor colourFromText (const std::string& text, const QColor& fallback);
QColor colourFromValues (const std::vector<double>& values, const QColor& fallback);
std::string formatColour (const QColor& colour);

enum class Kind { Bool, Integer, Number, Vector, Color, Text, Json };

Kind kindOf (const std::string& key, const nlohmann::json& value);

std::optional<nlohmann::json> edit (QWidget* parent, const QString& key, const nlohmann::json& current);
}
