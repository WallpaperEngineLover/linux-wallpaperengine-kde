#include "WallpaperPicker.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QTimer>
#include <QVBoxLayout>

using WallpaperEngine::Editor::WallpaperSource::Item;

namespace Editor {
namespace {
    constexpr int ROW_ROLE = Qt::UserRole + 1;
}

WallpaperPicker::WallpaperPicker (const QString& title, std::vector<Item> items, QWidget* parent) :
    QDialog (parent), m_items (std::move (items)) {
    setWindowTitle (title);
    resize (640, 560);

    auto* layout = new QVBoxLayout (this);
    auto* top = new QHBoxLayout;

    m_filter = new QLineEdit;
    m_filter->setPlaceholderText ("Filter by title or id");
    m_filter->setClearButtonEnabled (true);
    m_editableOnly = new QCheckBox ("Only wallpapers I can edit");
    m_editableOnly->setChecked (true);
    top->addWidget (m_filter, 1);
    top->addWidget (m_editableOnly);
    layout->addLayout (top);

    m_list = new QListWidget;
    m_list->setIconSize ({ 96, 54 });
    m_list->setUniformItemSizes (true);
    layout->addWidget (m_list, 1);

    m_count = new QLabel;
    layout->addWidget (m_count);

    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    layout->addWidget (buttons);
    connect (buttons, &QDialogButtonBox::accepted, this, [this] {
	if (chosen ()) {
	    accept ();
	}
    });
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect (m_list, &QListWidget::itemDoubleClicked, this, [this] {
	if (chosen ()) {
	    accept ();
	}
    });
    connect (m_filter, &QLineEdit::textChanged, this, &WallpaperPicker::refill);
    connect (m_editableOnly, &QCheckBox::toggled, this, &WallpaperPicker::refill);

    m_iconTimer = new QTimer (this);
    m_iconTimer->setInterval (15);
    connect (m_iconTimer, &QTimer::timeout, this, &WallpaperPicker::loadSomeIcons);

    refill ();
}

std::vector<size_t>
WallpaperPicker::visibleRows (const std::vector<Item>& items, const QString& filter, bool editableOnly) {
    std::vector<size_t> rows;
    const QString needle = filter.trimmed ();

    for (size_t i = 0; i < items.size (); i++) {
	if (editableOnly && !items[i].editable) {
	    continue;
	}

	if (!needle.isEmpty () && !QString::fromStdString (items[i].title).contains (needle, Qt::CaseInsensitive)
	    && !QString::fromStdString (items[i].id).contains (needle, Qt::CaseInsensitive)) {
	    continue;
	}

	rows.push_back (i);
    }

    return rows;
}

void WallpaperPicker::refill () {
    m_list->clear ();
    m_nextIcon = 0;

    const auto rows = visibleRows (m_items, m_filter->text (), m_editableOnly->isChecked ());

    for (const size_t row : rows) {
	const Item& item = m_items[row];
	auto* entry = new QListWidgetItem (
	    QString::fromStdString (item.title) + "\n" + QString::fromStdString (item.id) + "  -  "
	    + QString::fromStdString (item.type)
	);

	entry->setData (ROW_ROLE, static_cast<int> (row));

	if (!item.editable) {
	    entry->setFlags (entry->flags () & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable));
	    entry->setToolTip (QString::fromStdString (item.reason));
	}

	m_list->addItem (entry);
    }

    m_count->setText (QString ("%1 of %2 wallpapers").arg (rows.size ()).arg (m_items.size ()));
    m_iconTimer->start ();
}

void WallpaperPicker::loadSomeIcons () {
    // a few previews per tick: decoding hundreds of pictures at once would freeze the dialog
    for (int done = 0; done < 8 && m_nextIcon < static_cast<size_t> (m_list->count ()); done++, m_nextIcon++) {
	auto* entry = m_list->item (static_cast<int> (m_nextIcon));
	const Item& item = m_items[static_cast<size_t> (entry->data (ROW_ROLE).toInt ())];

	if (!item.preview.empty ()) {
	    QPixmap picture (QString::fromStdString (item.preview.string ()));

	    if (!picture.isNull ()) {
		entry->setIcon (QIcon (picture.scaled (96, 54, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
	    }
	}
    }

    if (m_nextIcon >= static_cast<size_t> (m_list->count ())) {
	m_iconTimer->stop ();
    }
}

std::optional<Item> WallpaperPicker::chosen () const {
    const auto* entry = m_list->currentItem ();

    if (entry == nullptr || !(entry->flags () & Qt::ItemIsEnabled)) {
	return std::nullopt;
    }

    return m_items[static_cast<size_t> (entry->data (ROW_ROLE).toInt ())];
}
}
