#include "OpenProjectDialog.h"

#include <algorithm>

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

#include <nlohmann/json.hpp>
#include <utility>

#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/FileIo.h"

using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace fs = std::filesystem;

namespace {
    nlohmann::json readProject (const fs::path& folder) {
	return nlohmann::json::parse (
	    WallpaperEngine::Editor::readText (folder / "project.json"), nullptr, false, true
	);
    }
}

std::vector<OpenProjectDialog::Entry> OpenProjectDialog::list (const fs::path& workspace) {
    std::vector<Entry> entries;
    std::error_code failure;

    for (const auto& entry : fs::directory_iterator (workspace, failure)) {
	const std::string name = entry.path ().filename ().string ();

	if (!entry.is_directory (failure) || name.empty () || name[0] == '.'
	    || !fs::exists (entry.path () / "project.json", failure)) {
	    continue;
	}

	const auto project = readProject (entry.path ());

	if (!fs::exists (entry.path () / "scene.json", failure)
	    && !(project.is_object () && project.contains ("file"))) {
	    continue;
	}

	const std::string title = hasString (project, "title") ? project["title"].get<std::string> () : name;

	entries.push_back (
	    { entry.path (), QString::fromStdString (title),
	      fs::last_write_time (entry.path () / "project.json", failure) }
	);
    }

    std::sort (entries.begin (), entries.end (), [] (const Entry& a, const Entry& b) { return a.changed > b.changed; });

    return entries;
}

bool OpenProjectDialog::deletable (const fs::path& workspace, const fs::path& folder) {
    std::error_code failure;
    const auto root = fs::weakly_canonical (workspace, failure);
    const auto target = fs::weakly_canonical (folder, failure);
    const auto relative = target.lexically_relative (root);

    return !relative.empty () && relative != "." && *relative.begin () != ".."
	&& std::distance (relative.begin (), relative.end ()) == 1;
}

OpenProjectDialog::OpenProjectDialog (fs::path workspace, QWidget* parent, fs::path open) :
    QDialog (parent), m_workspace (std::move (workspace)), m_open (std::move (open)) {
    setWindowTitle ("Open Wallpaper");
    resize (720, 480);

    auto* layout = new QVBoxLayout (this);

    m_list = new QListWidget;
    m_list->setViewMode (QListView::IconMode);
    m_list->setIconSize (QSize (160, 90));
    m_list->setGridSize (QSize (190, 130));
    m_list->setResizeMode (QListView::Adjust);
    m_list->setMovement (QListView::Static);
    m_list->setWordWrap (true);
    layout->addWidget (m_list, 1);

    auto* buttons = new QHBoxLayout;
    auto* remove = new QPushButton (" Delete");
    auto* box = okCancelBox (this);

    remove->setProperty ("danger", true);
    buttons->addWidget (remove);
    buttons->addStretch (1);
    buttons->addWidget (box);
    layout->addLayout (buttons);
    connect (remove, &QPushButton::clicked, this, &OpenProjectDialog::removeCurrent);
    connect (m_list, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    fill ();
}

void OpenProjectDialog::fill () {
    m_list->clear ();

    for (const Entry& entry : list (m_workspace)) {
	const auto project = readProject (entry.folder);
	const std::string preview = stringField (project, "preview");
	QPixmap picture (QString::fromStdString ((entry.folder / preview).string ()));
	auto* item = new QListWidgetItem (
	    picture.isNull () ? QIcon ()
			      : QIcon (picture.scaled (QSize (160, 90), Qt::KeepAspectRatio, Qt::SmoothTransformation)),
	    entry.title
	);

	item->setData (Qt::UserRole, QString::fromStdString (entry.folder.string ()));
	item->setToolTip (QString::fromStdString (entry.folder.string ()));
	m_list->addItem (item);
    }

    if (m_list->count () > 0) {
	m_list->setCurrentRow (0);
    }
}

void OpenProjectDialog::removeCurrent () {
    const QListWidgetItem* item = m_list->currentItem ();

    if (item == nullptr) {
	return;
    }

    const fs::path folder = item->data (Qt::UserRole).toString ().toStdString ();

    if (!deletable (m_workspace, folder)) {
	QMessageBox::information (
	    this, "Delete", "Only wallpapers in the editor's projects folder can be deleted here."
	);

	return;
    }

    if (std::error_code failure; !m_open.empty () && fs::equivalent (folder, m_open, failure)) {
	QMessageBox::information (
	    this, "Delete", "This wallpaper is open in the editor. Open another one first, then it can be deleted."
	);

	return;
    }

    if (QMessageBox::question (
	    this, "Confirm Deletion",
	    "Are you sure that you want to permanently delete the project:\n\n" + item->text ()
		+ " ?\n\nYou will not be able to update or use this project after deleting it."
	)
	!= QMessageBox::Yes) {
	return;
    }

    std::error_code failure;

    fs::remove_all (folder, failure);

    if (failure) {
	QMessageBox::warning (
	    this, "Delete", "The folder could not be removed: " + QString::fromStdString (failure.message ())
	);
    }

    fill ();
}

std::optional<fs::path> OpenProjectDialog::chosen () const {
    const QListWidgetItem* item = m_list->currentItem ();

    if (item == nullptr) {
	return std::nullopt;
    }

    return fs::path (item->data (Qt::UserRole).toString ().toStdString ());
}
}
