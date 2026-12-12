#pragma once

#include <optional>
#include <string>
#include <utility>

#include <QDialog>
#include <QStringList>

#include <nlohmann/json.hpp>

class QVBoxLayout;

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLineEdit;
class QSpinBox;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;

namespace Editor {
class UserPropertyDialog : public QDialog {
    Q_OBJECT

public:
    // `existing` is the property being edited (its name cannot change then), `taken` the names that are in use
    UserPropertyDialog (
	const std::string& name, const nlohmann::json& existing, QStringList taken, QWidget* parent = nullptr
    );

    [[nodiscard]] std::string name () const;
    [[nodiscard]] nlohmann::json property () const;

    static std::optional<std::pair<std::string, nlohmann::json>>
    ask (QWidget* parent, const std::string& name, const nlohmann::json& existing, const QStringList& taken);

private:
    void buildFieldPages (QVBoxLayout* layout);
    void showExisting (const nlohmann::json& existing);
    void alignForms ();
    void typeChanged (int index);
    void validate ();

    QStringList m_taken;
    bool m_editing = false;
    QLineEdit* m_name = nullptr;
    QLineEdit* m_label = nullptr;
    QComboBox* m_type = nullptr;
    QStackedWidget* m_fields = nullptr;
    QDoubleSpinBox* m_value = nullptr;
    QDoubleSpinBox* m_min = nullptr;
    QDoubleSpinBox* m_max = nullptr;
    QDoubleSpinBox* m_step = nullptr;
    QCheckBox* m_checked = nullptr;
    QPushButton* m_colour = nullptr;
    QString m_colourValue = "1 1 1";
    QPlainTextEdit* m_options = nullptr;
    QLineEdit* m_comboValue = nullptr;
    QLineEdit* m_condition = nullptr;
    QLineEdit* m_fileType = nullptr;
    QLineEdit* m_filePath = nullptr;
    QSpinBox* m_precision = nullptr;
    nlohmann::json m_existing = nlohmann::json::object ();
    QLineEdit* m_text = nullptr;
    QPushButton* m_ok = nullptr;
};
}
