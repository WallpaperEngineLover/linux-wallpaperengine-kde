#pragma once

#include <map>
#include <optional>
#include <string>

#include <QDialog>

#include <nlohmann/json.hpp>

class QCheckBox;
class QVBoxLayout;
class QFormLayout;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;
class QTableWidget;

namespace Editor {
class TimelineDialog : public QDialog {
    Q_OBJECT

public:
    TimelineDialog (
	const QString& label, const nlohmann::json& value, const nlohmann::json& animation, QWidget* parent = nullptr
    );

    [[nodiscard]] nlohmann::json animation () const;

    static std::optional<nlohmann::json>
    ask (QWidget* parent, const QString& label, const nlohmann::json& value, const nlohmann::json& animation);

    // the number of components a value has (1 for a number, 2 to 4 for a vector string); 0 when it cannot be animated
    static int componentsOf (const nlohmann::json& value);

private:
    QFormLayout* buildSettingsForm (const nlohmann::json& animation);
    void buildKeyTable (QVBoxLayout* layout);
    void loadKeys (const nlohmann::json& animation, const nlohmann::json& value);
    void buildButtons (QVBoxLayout* layout);
    void addKey (int frame, const std::vector<double>& values);

    int m_components = 1;
    QLineEdit* m_name = nullptr;
    QDoubleSpinBox* m_fps = nullptr;
    QSpinBox* m_length = nullptr;
    QComboBox* m_mode = nullptr;
    QCheckBox* m_wrap = nullptr;
    QCheckBox* m_paused = nullptr;
    nlohmann::json m_events = nlohmann::json::array ();
    std::map<std::pair<int, int>, nlohmann::json> m_keyExtras;
    QTableWidget* m_table = nullptr;
};
}
