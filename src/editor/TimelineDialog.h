#pragma once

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

namespace Editor {
class TimelineView;

class TimelineDialog : public QDialog {
    Q_OBJECT

public:
    TimelineDialog (
	const QString& label, const nlohmann::json& value, const nlohmann::json& animation, nlohmann::json global,
	QWidget* parent = nullptr
    );

    [[nodiscard]] nlohmann::json animation () const;

    // null for an animation that was taken off
    static std::optional<nlohmann::json> ask (
	QWidget* parent, const QString& label, const nlohmann::json& value, const nlohmann::json& animation,
	const nlohmann::json& global
    );
    static std::optional<nlohmann::json> askPath (QWidget* parent, const nlohmann::json& path);
    static std::optional<nlohmann::json> askOptions (QWidget* parent, const nlohmann::json& options);

    [[nodiscard]] TimelineView* timeline () const { return m_timeline; }
    void setGlobal (bool on);

    // the number of components a value has (1 for a number, 2 to 4 for a vector string); 0 when it cannot be animated
    static int componentsOf (const nlohmann::json& value);

private:
    QFormLayout* buildSettingsForm (const nlohmann::json& animation);
    void loadKeys (const nlohmann::json& value);
    void buildButtons (QVBoxLayout* layout);
    void applyClock ();
    [[nodiscard]] nlohmann::json options () const;

    int m_components = 1;
    QLineEdit* m_name = nullptr;
    QDoubleSpinBox* m_fps = nullptr;
    QSpinBox* m_length = nullptr;
    QComboBox* m_mode = nullptr;
    QCheckBox* m_wrap = nullptr;
    QCheckBox* m_paused = nullptr;
    nlohmann::json m_events = nlohmann::json::array ();
    // what the file says besides the keys stays (relative keys, linked animations, the rate)
    nlohmann::json m_animation;
    nlohmann::json m_global;
    bool m_removed = false;
    QComboBox* m_scope = nullptr;
    TimelineView* m_timeline = nullptr;
};
}
