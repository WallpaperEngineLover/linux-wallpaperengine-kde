#pragma once

#include <optional>
#include <vector>

#include <QDialog>

#include "WallpaperEngine/Editor/WallpaperSource.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QTimer;

namespace Editor {
// A list of wallpapers (a Workshop library, a backup folder) to start from: filter by title or id, previews loaded a
// few at a time so a big library opens at once, wallpapers that cannot be edited greyed out (and hidden by default)
class WallpaperPicker : public QDialog {
    Q_OBJECT

public:
    WallpaperPicker (
	const QString& title, std::vector<WallpaperEngine::Editor::WallpaperSource::Item> items,
	QWidget* parent = nullptr
    );

    [[nodiscard]] std::optional<WallpaperEngine::Editor::WallpaperSource::Item> chosen () const;
    static std::vector<size_t> visibleRows (
	const std::vector<WallpaperEngine::Editor::WallpaperSource::Item>& items, const QString& filter,
	bool editableOnly
    );

private:
    void refill ();
    void loadSomeIcons ();

    std::vector<WallpaperEngine::Editor::WallpaperSource::Item> m_items;
    QLineEdit* m_filter = nullptr;
    QCheckBox* m_editableOnly = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_count = nullptr;
    QTimer* m_iconTimer = nullptr;
    size_t m_nextIcon = 0;
};
}
