#pragma once

#include <optional>

#include <QDialog>

#include <nlohmann/json.hpp>

class QCheckBox;
class QPushButton;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QListWidget;
class QSpinBox;
class QTableWidget;

namespace Editor {
class CameraPathDialog : public QDialog {
    Q_OBJECT

public:
    explicit CameraPathDialog (const nlohmann::json& file, QWidget* parent = nullptr);

    [[nodiscard]] nlohmann::json file () const;
    static nlohmann::json newPath (
	const std::string& name, const std::vector<double>& eye, const std::vector<double>& centre,
	double seconds = 10.0
    );
    static size_t keyCount (const nlohmann::json& path);

    static std::optional<nlohmann::json> ask (QWidget* parent, const nlohmann::json& file);

private:
    void relabelPaths ();
    void addPath ();
    void duplicatePath ();
    void removePath ();
    void addKeyAfterLast ();
    void removeCurrentKey ();
    void showPath (int index);
    void commit ();
    void addKey (int frame, const std::vector<double>& values);

    nlohmann::json m_file;
    int m_current = -1;
    QListWidget* m_paths = nullptr;
    QLineEdit* m_name = nullptr;
    QCheckBox* m_visible = nullptr;
    QDoubleSpinBox* m_fps = nullptr;
    QSpinBox* m_length = nullptr;
    QComboBox* m_mode = nullptr;
    QCheckBox* m_wrap = nullptr;
    QCheckBox* m_paused = nullptr;
    QPushButton* m_eventsButton = nullptr;
    nlohmann::json m_events = nlohmann::json::array ();
    QTableWidget* m_keys = nullptr;
};
}
