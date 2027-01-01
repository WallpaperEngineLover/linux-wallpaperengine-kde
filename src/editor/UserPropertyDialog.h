#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <QDialog>
#include <QStringList>

#include <nlohmann/json.hpp>

class QVBoxLayout;
class QFormLayout;

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSlider;
class QSpinBox;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;

namespace Editor {
class UserPropertyDialog : public QDialog {
    Q_OBJECT

public:
    // the wallpaper the property is for: `read` gives a file of it, `properties` are what a condition can name
    struct Wallpaper {
	std::function<std::string (const std::string& path)> read;
	nlohmann::json properties = nlohmann::json::object ();
	bool scene = true;
    };

    struct Made {
	std::string name;
	nlohmann::json property;
	std::optional<std::vector<uint8_t>> picture;
    };

    // `existing` is the property being edited (its name cannot change then), `taken` the names that are in use
    UserPropertyDialog (
	const std::string& name, const nlohmann::json& existing, QStringList taken, Wallpaper wallpaper,
	QWidget* parent = nullptr
    );

    [[nodiscard]] std::string name () const;
    [[nodiscard]] nlohmann::json property () const;
    bool usePicture (const QString& file, QString* problem = nullptr);

    [[nodiscard]] Made made () const;

    static std::optional<Made> ask (
	QWidget* parent, const std::string& name, const nlohmann::json& existing, const QStringList& taken,
	const Wallpaper& wallpaper
    );

private:
    void buildFieldPages (QVBoxLayout* layout);
    QFormLayout* page (const char* type);
    void fillTypes (const std::string& existing);
    void showProperty ();
    void showDivider ();
    void showPicture ();
    void showSwatch (QPushButton* button, const std::string& colour);
    void pickColour (const char* key, QPushButton* button);
    void alignForms ();
    void typeChanged ();
    void validate ();
    [[nodiscard]] std::string type () const;

    QStringList m_taken;
    Wallpaper m_wallpaper;
    bool m_editing = false;
    bool m_ownName = false;
    bool m_showing = false;
    nlohmann::json m_property = nlohmann::json::object ();
    std::optional<std::vector<uint8_t>> m_newPicture;
    std::map<std::string, int> m_pages;
    QFormLayout* m_head = nullptr;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_label = nullptr;
    QComboBox* m_type = nullptr;
    QStackedWidget* m_fields = nullptr;
    QDoubleSpinBox* m_value = nullptr;
    QDoubleSpinBox* m_min = nullptr;
    QDoubleSpinBox* m_max = nullptr;
    QCheckBox* m_fraction = nullptr;
    QSpinBox* m_places = nullptr;
    QCheckBox* m_checked = nullptr;
    QPushButton* m_colour = nullptr;
    QPlainTextEdit* m_options = nullptr;
    QLineEdit* m_comboValue = nullptr;
    QLineEdit* m_text = nullptr;
    QPlainTextEdit* m_description = nullptr;
    QComboBox* m_alert = nullptr;
    QComboBox* m_fileType = nullptr;
    QComboBox* m_directoryType = nullptr;
    QComboBox* m_fetch = nullptr;
    QComboBox* m_divider = nullptr;
    QLabel* m_dividerColourLabel = nullptr;
    QPushButton* m_dividerColour = nullptr;
    QSlider* m_hue = nullptr;
    QPushButton* m_picture = nullptr;
    QComboBox* m_alignment = nullptr;
    QLineEdit* m_url = nullptr;
    QWidget* m_conditionBox = nullptr;
    QLineEdit* m_condition = nullptr;
    QLabel* m_conditionHint = nullptr;
    QPushButton* m_ok = nullptr;
};
}
