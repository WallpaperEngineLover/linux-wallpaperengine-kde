#pragma once

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <QDialog>
#include <QString>

class QIcon;
class QLabel;
class QLineEdit;
class QListWidgetItem;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace Editor {
class AddAssetDialog : public QDialog {
    Q_OBJECT

public:
    struct Entry {
	QString label;
	QString id;
	QString hint;
	QString picture;
	QString tag;
    };

    struct Group {
	QString title;
	std::vector<Entry> entries;
    };

    AddAssetDialog (const QString& title, const std::vector<Group>& groups, QWidget* parent = nullptr);

    void setBrowseHandler (std::function<void ()> handler);

    [[nodiscard]] std::optional<QString> picked () const { return m_picked; }

    void showGallery ();

    void select (const QString& id) { choose (id); }

    void setPicture (const QString& id, const QString& path);

    static std::optional<QString> pick (QWidget* parent, const QString& title, const std::vector<Group>& groups);

private:
    void filter (const QString& text);
    void choose (const QString& id);
    void rebuildGallery ();
    void showDetail (const QString& id);
    [[nodiscard]] static QIcon tileIcon (const Entry& entry);

    std::vector<Group> m_groups;
    QStackedWidget* m_stack = nullptr;
    QTreeWidget* m_list = nullptr;
    QWidget* m_gallery = nullptr;
    QLineEdit* m_search = nullptr;
    QLabel* m_detailPicture = nullptr;
    QLabel* m_detailText = nullptr;
    QPushButton* m_galleryButton = nullptr;
    QPushButton* m_listButton = nullptr;
    QPushButton* m_ok = nullptr;
    QPushButton* m_browse = nullptr;
    std::function<void ()> m_browseHandler;
    QString m_filter;
    std::multimap<QString, QListWidgetItem*> m_tiles;
    std::optional<QString> m_picked;
};
}
