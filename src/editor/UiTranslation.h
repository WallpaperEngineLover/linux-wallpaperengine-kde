#pragma once

#include <QObject>
#include <QString>

#include "WallpaperEngine/Editor/Translator.h"

class QAction;
class QWidget;

namespace Editor {
// Puts the texts of the editor's widgets into the language of the install's locale files as the widgets are shown
// (`WallpaperEngine::Editor::Translator` finds the original's string for an English label). Menus, buttons, labels,
// tabs, tree headers, tool tips and window titles are translated; items of lists and combo boxes hold data and are left
// alone.
class UiTranslation : public QObject {
    Q_OBJECT

public:
    static bool install (const QString& assets, const QString& code);
    static void uninstall ();
    static QStringList languages (const QString& assets);
    static QString saved ();
    static void save (const QString& code);

    bool eventFilter (QObject* object, QEvent* event) override;
    void translateWidget (QWidget* widget);
    [[nodiscard]] QString translate (const QString& text) const;

private:
    explicit UiTranslation (WallpaperEngine::Editor::Translator translator);
    void translateAction (QAction* action) const;

    WallpaperEngine::Editor::Translator m_translator;
};
}
