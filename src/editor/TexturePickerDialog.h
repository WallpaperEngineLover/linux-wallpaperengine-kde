#pragma once

#include <functional>
#include <optional>
#include <vector>

#include <QDialog>
#include <QPixmap>
#include <QString>

class QLineEdit;
class QListWidget;
class QPushButton;
class QTimer;

namespace Editor {
// The original's "Select Texture" window: a search field over a grid of texture tiles (picture and file name), OK and
// Cancel. The pictures are made a few at a time after the window is up (`pictureOf` decodes a texture, the Wallpaper
// Engine assets hold a few hundred), and a button hands the choice to a file dialog for a picture of the user's own.
class TexturePickerDialog : public QDialog {
    Q_OBJECT

public:
    struct Entry {
	QString name;
	QString label;
    };

    TexturePickerDialog (
	const std::vector<Entry>& entries, std::function<QPixmap (const QString&)> pictureOf, QWidget* parent = nullptr
    );

    [[nodiscard]] std::optional<QString> picked () const { return m_picked; }
    [[nodiscard]] bool fileRequested () const { return m_fileRequested; }
    void select (const QString& name);
    [[nodiscard]] int count () const;
    void finishPictures ();

    static QPixmap grab (const std::vector<Entry>& entries, std::function<QPixmap (const QString&)> pictureOf);

private:
    void fillSome ();
    void filter (const QString& text);

    std::vector<Entry> m_entries;
    std::function<QPixmap (const QString&)> m_pictureOf;
    QListWidget* m_list = nullptr;
    QLineEdit* m_search = nullptr;
    QPushButton* m_ok = nullptr;
    QTimer* m_timer = nullptr;
    size_t m_next = 0;
    std::optional<QString> m_picked;
    bool m_fileRequested = false;
};
}
