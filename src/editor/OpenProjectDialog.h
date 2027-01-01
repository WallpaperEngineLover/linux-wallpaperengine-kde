#pragma once

#include <filesystem>
#include <optional>
#include <vector>

#include <QDialog>

class QListWidget;

namespace Editor {
// The original's "Open Wallpaper" window: the editor's own projects (the folders of the projects folder that hold a
// scene or a video wallpaper), newest first, each with its preview picture and title, and a Delete button that removes
// a project's folder after the original's confirmation.
class OpenProjectDialog : public QDialog {
    Q_OBJECT

public:
    struct Entry {
	std::filesystem::path folder;
	QString title;
	std::filesystem::file_time_type changed;
    };

    // `open` is the project in the editor, which can not be deleted here
    explicit OpenProjectDialog (
	std::filesystem::path workspace, QWidget* parent = nullptr, std::filesystem::path open = {}
    );

    [[nodiscard]] std::optional<std::filesystem::path> chosen () const;

    static std::vector<Entry> list (const std::filesystem::path& workspace);
    static bool deletable (const std::filesystem::path& workspace, const std::filesystem::path& folder);

private:
    void fill ();
    void removeCurrent ();

    std::filesystem::path m_workspace;
    std::filesystem::path m_open;
    QListWidget* m_list = nullptr;
};
}
