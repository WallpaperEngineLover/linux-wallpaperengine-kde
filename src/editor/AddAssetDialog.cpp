#include "AddAssetDialog.h"

#include <QAction>
#include <QColor>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "EditorTheme.h"

namespace Editor {
namespace {
    constexpr int ID_ROLE = Qt::UserRole + 1;
    const QSize TILE_PICTURE (128, 72);

    QPushButton* switchButton (const QString& icon, const QString& text) {
	auto* button = new QPushButton (Icons::icon (icon, Colours::text, 14), text);

	button->setCheckable (true);
	button->setFlat (true);
	button->setCursor (Qt::PointingHandCursor);
	button->setStyleSheet (
	    "QPushButton { background-color: #2e323b; border: none; border-radius: 6px; padding: 4px; } "
	    "QPushButton:checked { "
	    "background-color: #7567f0; color: #ffffff; }"
	);

	return button;
    }
}

AddAssetDialog::AddAssetDialog (const QString& title, const std::vector<Group>& groups, QWidget* parent) :
    QDialog (parent), m_groups (groups) {
    setWindowTitle (title);
    setModal (true);
    resize (1100, 690);

    auto* layout = new QVBoxLayout (this);

    layout->setContentsMargins (0, 0, 0, 0);
    layout->setSpacing (0);

    auto* heading = new QLabel (title);

    heading->setStyleSheet (
	"font-size: 16px; font-weight: bold; padding: 18px 15px 14px 15px; border-bottom: 1px solid #2e323b;"
    );
    layout->addWidget (heading);

    auto* body = new QWidget;
    auto* column = new QVBoxLayout (body);
    auto* switcher = new QHBoxLayout;

    column->setContentsMargins (15, 15, 15, 8);
    switcher->setSpacing (0);
    m_galleryButton = switchButton ("images", "Gallery");
    m_listButton = switchButton ("list", "List");
    m_listButton->setChecked (true);
    switcher->addWidget (m_galleryButton);
    switcher->addWidget (m_listButton);

    auto* left = new QVBoxLayout;

    left->addLayout (switcher);
    m_search = new QLineEdit;
    m_search->setPlaceholderText ("Search");
    m_search->setMinimumHeight (30);
    left->addWidget (m_search);

    auto* clear
	= m_search->addAction (Icons::icon ("times-circle", QColor ("#e5575a"), 14), QLineEdit::TrailingPosition);

    clear->setVisible (false);
    clear->setToolTip ("Clear");
    connect (clear, &QAction::triggered, m_search, &QLineEdit::clear);
    connect (m_search, &QLineEdit::textChanged, clear, [clear] (const QString& text) {
	clear->setVisible (!text.isEmpty ());
    });

    m_stack = new QStackedWidget;
    m_list = new QTreeWidget;
    m_list->setHeaderHidden (true);
    m_list->setIndentation (0);
    m_list->setRootIsDecorated (false);
    m_list->setSelectionMode (QAbstractItemView::SingleSelection);
    m_list->setStyleSheet (
	"QTreeWidget { background: transparent; } QTreeWidget::item { padding: 3px 8px 3px 34px; color: #e6e8ec; } "
	"QTreeWidget::item:has-children { padding-left: 4px; color: #7567f0; } QTreeWidget::item:hover, "
	"QTreeWidget::item:selected { background-color: #7567f0; color: #ffffff; }"
    );
    m_stack->addWidget (m_list);

    auto* scroll = new QScrollArea;

    scroll->setWidgetResizable (true);
    scroll->setFrameShape (QFrame::NoFrame);
    m_gallery = new QWidget;
    scroll->setWidget (m_gallery);
    m_stack->addWidget (scroll);
    left->addWidget (m_stack, 1);

    auto* split = new QHBoxLayout;
    auto* detail = new QVBoxLayout;

    m_detailPicture = new QLabel;
    m_detailPicture->setAlignment (Qt::AlignTop | Qt::AlignLeft);
    m_detailText = new QLabel;
    m_detailText->setWordWrap (true);
    m_detailText->setAlignment (Qt::AlignTop | Qt::AlignLeft);
    m_detailText->setStyleSheet ("color: #e6e8ec; font-size: 13px;");
    detail->addWidget (m_detailPicture);
    detail->addWidget (m_detailText);
    detail->addStretch (1);
    split->addLayout (left, 5);
    split->addSpacing (20);
    split->addLayout (detail, 6);
    column->addLayout (split, 1);
    layout->addWidget (body, 1);

    auto* footer = new QFrame;
    auto* buttons = new QHBoxLayout (footer);
    auto* browse = new QPushButton ("Browse Workshop");

    footer->setStyleSheet ("QFrame { border-top: 1px solid #2e323b; }");
    buttons->setContentsMargins (15, 10, 15, 10);
    browse->setProperty ("success", true);
    browse->setEnabled (false);
    browse->setToolTip ("The Workshop is browsed in we_manager");
    m_browse = browse;
    m_buttons = buttons;
    connect (browse, &QPushButton::clicked, this, [this] {
	if (m_browseHandler) {
	    m_browseHandler ();
	}
    });
    m_ok = new QPushButton ("OK");
    m_ok->setProperty ("primary", true);
    // Return in the search field pressed the first button there is, the one of the gallery
    m_ok->setDefault (true);
    m_ok->setEnabled (false);
    m_ok->setMinimumWidth (100);

    auto* cancel = new QPushButton ("Cancel");

    cancel->setMinimumWidth (100);
    buttons->addWidget (browse);
    buttons->addStretch (1);
    buttons->addWidget (m_ok);
    buttons->addWidget (cancel);
    layout->addWidget (footer);

    connect (cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect (m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect (m_search, &QLineEdit::textChanged, this, &AddAssetDialog::filter);
    connect (m_galleryButton, &QPushButton::clicked, this, [this] {
	if (m_galleryStale) {
	    rebuildGallery ();
	}

	m_galleryButton->setChecked (true);
	m_listButton->setChecked (false);
	m_stack->setCurrentIndex (1);
    });
    connect (m_listButton, &QPushButton::clicked, this, [this] {
	m_listButton->setChecked (true);
	m_galleryButton->setChecked (false);
	m_stack->setCurrentIndex (0);
    });
    connect (m_list, &QTreeWidget::itemClicked, this, [this] (QTreeWidgetItem* item) {
	if (item->parent () == nullptr) {
	    item->setExpanded (!item->isExpanded ());
	    item->setIcon (
		0, Icons::icon (item->isExpanded () ? "chevron-down" : "chevron-right", Colours::accent, 12)
	    );

	    return;
	}

	choose (item->data (0, ID_ROLE).toString ());
    });
    connect (m_list, &QTreeWidget::itemSelectionChanged, this, [this] {
	for (const QTreeWidgetItem* item : m_list->selectedItems ()) {
	    choose (item->data (0, ID_ROLE).toString ());
	}
    });
    connect (m_list, &QTreeWidget::itemDoubleClicked, this, [this] (QTreeWidgetItem* item) {
	if (item->parent () != nullptr) {
	    choose (item->data (0, ID_ROLE).toString ());
	    accept ();
	}
    });

    filter ({});
}

void AddAssetDialog::filter (const QString& text) {
    m_filter = text.trimmed ();
    m_list->clear ();

    for (const Group& group : m_groups) {
	auto* heading = new QTreeWidgetItem (m_list, { group.title });
	int shown = 0;

	heading->setForeground (0, Colours::accent);
	heading->setIcon (0, Icons::icon ("chevron-down", Colours::accent, 12));
	heading->setFlags (Qt::ItemIsEnabled);

	QFont font = heading->font (0);

	font.setPixelSize (14);
	heading->setFont (0, font);

	for (const Entry& entry : group.entries) {
	    if (!m_filter.isEmpty () && !entry.label.contains (m_filter, Qt::CaseInsensitive)) {
		continue;
	    }

	    auto* row = new QTreeWidgetItem (heading, { entry.label });

	    row->setData (0, ID_ROLE, entry.id);
	    shown++;
	}

	if (shown == 0) {
	    delete heading;

	    continue;
	}

	heading->setExpanded (true);
    }

    m_galleryStale = true;

    if (m_stack->currentIndex () == 1) {
	rebuildGallery ();
    }
}

QIcon AddAssetDialog::tileIcon (const Entry& entry) {
    if (const auto known = m_icons.find (entry.picture); known != m_icons.end ()) {
	return known->second;
    }

    if (QPixmap picture; picture.load (entry.picture)) {
	const QIcon icon (picture.scaled (TILE_PICTURE, Qt::KeepAspectRatio, Qt::SmoothTransformation));

	return m_icons.emplace (entry.picture, icon).first->second;
    }

    // not there yet, `setPicture` brings it
    QPixmap tile (TILE_PICTURE);

    tile.fill (QColor ("#252830"));

    return QIcon (tile);
}

void AddAssetDialog::setPicture (const QString& id, const QString& path) {
    for (Group& group : m_groups) {
	for (Entry& entry : group.entries) {
	    if (entry.id == id) {
		entry.picture = path;

		if (m_picked == id) {
		    showDetail (id);
		}

		const auto [from, to] = m_tiles.equal_range (id);

		for (auto it = from; it != to; ++it) {
		    it->second->setIcon (tileIcon (entry));
		}
	    }
	}
    }
}

void AddAssetDialog::rebuildGallery () {
    m_galleryStale = false;
    m_tiles.clear ();

    if (auto* old = m_gallery->layout ()) {
	while (QLayoutItem* item = old->takeAt (0)) {
	    delete item->widget ();
	    delete item;
	}

	delete old;
    }

    auto* column = new QVBoxLayout (m_gallery);

    column->setContentsMargins (0, 0, 0, 0);

    for (const Group& group : m_groups) {
	std::vector<Entry> shown;

	for (const Entry& entry : group.entries) {
	    if (m_filter.isEmpty () || entry.label.contains (m_filter, Qt::CaseInsensitive)) {
		shown.push_back (entry);
	    }
	}

	if (shown.empty ()) {
	    continue;
	}

	auto* heading = new QLabel (group.title);

	heading->setStyleSheet ("color: #e6e8ec; font-size: 14px; padding: 8px 0 4px 0;");
	column->addWidget (heading);

	auto* cards = new QListWidget;
	const bool pictures = !shown.front ().picture.isEmpty ();

	cards->setViewMode (QListView::IconMode);
	cards->setResizeMode (QListView::Adjust);
	cards->setMovement (QListView::Static);
	cards->setGridSize (pictures ? QSize (140, 120) : QSize (124, 84));
	cards->setIconSize (pictures ? TILE_PICTURE : QSize (1, 1));
	cards->setSpacing (0);
	cards->setFrameShape (QFrame::NoFrame);
	cards->setWordWrap (true);
	cards->setStyleSheet (
	    "QListWidget { background: transparent; } QListWidget::item { background-color: #2e323b; color: #e6e8ec; "
	    "border-radius: 6px; margin: 2px; padding: 4px; } QListWidget::item:hover { background-color: #3a3f4a; } "
	    "QListWidget::item:selected { background-color: #7567f0; color: #ffffff; }"
	);

	for (const Entry& entry : shown) {
	    auto* card = new QListWidgetItem (entry.label, cards);

	    card->setData (ID_ROLE, entry.id);
	    card->setTextAlignment (Qt::AlignCenter);

	    if (pictures) {
		card->setIcon (tileIcon (entry));
		m_tiles.emplace (entry.id, card);
	    }
	}

	const int perRow = pictures ? 3 : 4;

	cards->setFixedHeight ((pictures ? 122 : 86) * ((static_cast<int> (shown.size ()) + perRow - 1) / perRow) + 4);
	connect (cards, &QListWidget::itemClicked, this, [this] (QListWidgetItem* item) {
	    choose (item->data (ID_ROLE).toString ());
	});
	connect (cards, &QListWidget::itemSelectionChanged, this, [this, cards] {
	    for (const QListWidgetItem* item : cards->selectedItems ()) {
		choose (item->data (ID_ROLE).toString ());
	    }
	});
	connect (cards, &QListWidget::itemDoubleClicked, this, [this] (QListWidgetItem* item) {
	    choose (item->data (ID_ROLE).toString ());
	    accept ();
	});
	column->addWidget (cards);
    }

    column->addStretch (1);
}

void AddAssetDialog::choose (const QString& id) {
    m_picked = id;
    m_ok->setEnabled (true);

    for (const auto& [button, takes] : m_entryButtons) {
	button->setEnabled (takes (id));
    }

    showDetail (id);
}

void AddAssetDialog::showDetail (const QString& id) {
    for (const Group& group : m_groups) {
	for (const Entry& entry : group.entries) {
	    if (entry.id != id) {
		continue;
	    }

	    QPixmap picture;

	    if (!entry.picture.isEmpty () && picture.load (entry.picture)) {
		m_detailPicture->setPixmap (picture.scaledToWidth (480, Qt::SmoothTransformation));
	    } else {
		m_detailPicture->clear ();
	    }

	    const QString badge = entry.tag.isEmpty ()
		? QString ()
		: " <span style='color: #f0ad4e;'>[" + entry.tag.toHtmlEscaped () + "]</span>";

	    m_detailText->setText (
		entry.hint.isEmpty () && badge.isEmpty () ? entry.label
							  : "<b>" + entry.label.toHtmlEscaped () + "</b>" + badge
			+ (entry.hint.isEmpty () ? QString () : "<br><br>" + entry.hint.toHtmlEscaped ())
	    );

	    return;
	}
    }
}

void AddAssetDialog::showGallery () { m_galleryButton->click (); }

void AddAssetDialog::setBrowseHandler (std::function<void ()> handler) {
    m_browseHandler = std::move (handler);
    m_browse->setEnabled (static_cast<bool> (m_browseHandler));
}

void AddAssetDialog::addEntryButton (
    const QString& label, std::function<bool (const QString&)> takes, std::function<void (const QString&)> run
) {
    auto* button = new QPushButton (label);

    button->setEnabled (takes ({}));
    m_buttons->insertWidget (static_cast<int> (m_entryButtons.size ()) + 1, button);
    connect (button, &QPushButton::clicked, this, [this, run = std::move (run)] {
	run (m_picked.value_or (QString ()));
    });
    m_entryButtons.emplace_back (button, std::move (takes));
}

void AddAssetDialog::finishWith (const QString& id) {
    m_picked = id;
    accept ();
}

std::optional<QString> AddAssetDialog::pick (QWidget* parent, const QString& title, const std::vector<Group>& groups) {
    AddAssetDialog dialog (title, groups, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.picked ();
}
}
