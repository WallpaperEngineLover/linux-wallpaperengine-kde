#pragma once

#include <optional>
#include <vector>

#include <QDialog>

#include <nlohmann/json.hpp>

class QTableWidget;

namespace Editor {
class AnimationEventsDialog : public QDialog {
    Q_OBJECT

public:
    explicit AnimationEventsDialog (const nlohmann::json& events, QWidget* parent = nullptr);

    [[nodiscard]] nlohmann::json events () const;

    static std::optional<nlohmann::json> ask (QWidget* parent, const nlohmann::json& events);

private:
    QTableWidget* m_table = nullptr;
    std::vector<nlohmann::json> m_events;
    std::vector<nlohmann::json> m_unknown;
};
}
