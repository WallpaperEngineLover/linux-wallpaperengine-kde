#pragma once

#include <filesystem>
#include <vector>

#include <QDialog>
#include <QString>

namespace Editor {
// The window the original editor opens with: a blue Create Wallpaper tile (click it to pick a file, or drop one on the
// window), the recent wallpapers, Use a Template, View all Projects, the documentation and Cancel.
class WelcomeDialog : public QDialog {
    Q_OBJECT

public:
    struct Choice {
	enum Kind { None, CreateFile, Recent, Template, ViewAll } kind = None;
	QString path;
    };

    explicit WelcomeDialog (const std::vector<std::filesystem::path>& recent, QWidget* parent = nullptr);

    [[nodiscard]] Choice choice () const { return m_choice; }

    static Choice ask (QWidget* parent, const std::vector<std::filesystem::path>& recent);

protected:
    void dragEnterEvent (QDragEnterEvent* event) override;
    void dropEvent (QDropEvent* event) override;

private:
    void finish (Choice::Kind kind, const QString& path = {});

    Choice m_choice;
};
}
