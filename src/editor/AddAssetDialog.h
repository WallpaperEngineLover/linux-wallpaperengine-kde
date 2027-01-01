#pragma once

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include <QDialog>
#include <QIcon>
#include <QString>

class QIcon;
class QLabel;
class QLineEdit;
class QListWidgetItem;
class QHBoxLayout;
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
    // a button that works on the chosen entry, off for the ones `takes` refuses
    void addEntryButton (
	const QString& label, std::function<bool (const QString& id)> takes, std::function<void (const QString& id)> run
    );
    void finishWith (const QString& id);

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
    [[nodiscard]] QIcon tileIcon (const Entry& entry);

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
    QHBoxLayout* m_buttons = nullptr;
    std::vector<std::pair<QPushButton*, std::function<bool (const QString&)>>> m_entryButtons;
    std::function<void ()> m_browseHandler;
    QString m_filter;
    std::multimap<QString, QListWidgetItem*> m_tiles;
    std::map<QString, QIcon> m_icons;
    // the gallery is made when it is shown
    bool m_galleryStale = false;
    std::optional<QString> m_picked;
};
}
