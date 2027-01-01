#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include <QDialog>

#include "WallpaperEngine/Editor/PropertyTranslations.h"

class QComboBox;
class QGridLayout;
class QLabel;
class QPushButton;

namespace Editor {
class TranslationsDialog : public QDialog {
    Q_OBJECT

public:
    // `locales` is the installation's folder of interface texts (ui_<language>.json): the languages there are, and the
    // built-in texts a property can use
    TranslationsDialog (
	const nlohmann::json& properties, const nlohmann::json& localization, const QString& locales,
	QWidget* parent = nullptr
    );

    [[nodiscard]] std::pair<nlohmann::json, nlohmann::json> result () const { return m_texts.result (); }
    void selectLanguage (const QString& language);

private:
    struct Row {
	QComboBox* mode = nullptr;
	QWidget* name = nullptr;
	QWidget* text = nullptr;
	QComboBox* builtIn = nullptr;
    };

    void addRow (QGridLayout* grid, size_t slot);
    void fill ();
    void check ();
    [[nodiscard]] QString language () const;
    [[nodiscard]] static std::map<QString, QString> builtInTexts (const QString& file);

    WallpaperEngine::Editor::PropertyTranslations m_texts;
    std::map<QString, QString> m_builtIn;
    std::vector<Row> m_rows;
    QComboBox* m_language = nullptr;
    QLabel* m_state = nullptr;
    QPushButton* m_ok = nullptr;
    bool m_filling = false;
};
}
