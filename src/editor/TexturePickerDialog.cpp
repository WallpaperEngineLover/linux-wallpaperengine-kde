#include "TexturePickerDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "EditorTheme.h"

namespace Editor {
namespace {
    constexpr int NAME_ROLE = Qt::UserRole + 1;
    const QSize TILE (128, 128);
}

TexturePickerDialog::TexturePickerDialog (
    const std::vector<Entry>& entries, std::function<QPixmap (const QString&)> pictureOf, QWidget* parent
) : QDialog (parent), m_entries (entries), m_pictureOf (std::move (pictureOf)) {
    setWindowTitle ("Select Texture");
    setModal (true);
    resize (980, 640);

    auto* layout = new QVBoxLayout (this);
    auto* heading = new QLabel ("Select Texture");

    heading->setStyleSheet ("font-size: 16px; padding: 4px 0 8px 0;");
    layout->addWidget (heading);
    m_search = new QLineEdit;
    m_search->setPlaceholderText ("Search");
    m_search->setMinimumHeight (30);
    layout->addWidget (m_search);

    m_list = new QListWidget;
    m_list->setViewMode (QListView::IconMode);
    m_list->setResizeMode (QListView::Adjust);
    m_list->setMovement (QListView::Static);
    m_list->setIconSize (TILE);
    m_list->setGridSize (QSize (142, 164));
    m_list->setWordWrap (true);
    m_list->setTextElideMode (Qt::ElideMiddle);
    m_list->setStyleSheet (
	"QListWidget { background: transparent; } QListWidget::item { color: #e6e8ec; } QListWidget::item:selected { "
	"background-color: #7567f0; }"
    );
    layout->addWidget (m_list, 1);

    auto* buttons = new QHBoxLayout;
    auto* file = new QPushButton ("Choose a file...");
    auto* cancel = new QPushButton ("Cancel");

    m_ok = new QPushButton ("OK");
    m_ok->setProperty ("primary", true);
    m_ok->setDefault (true);
    m_ok->setEnabled (false);
    buttons->addWidget (file);
    buttons->addStretch (1);
    buttons->addWidget (m_ok);
    buttons->addWidget (cancel);
    layout->addLayout (buttons);

    for (const Entry& entry : m_entries) {
	auto* item = new QListWidgetItem (entry.label, m_list);
	QPixmap blank (TILE);

	blank.fill (QColor ("#14161a"));
	item->setIcon (QIcon (blank));
	item->setData (NAME_ROLE, entry.name);
	item->setToolTip (entry.name);
    }

    m_timer = new QTimer (this);
    connect (m_timer, &QTimer::timeout, this, &TexturePickerDialog::fillSome);
    m_timer->start (15);

    connect (m_search, &QLineEdit::textChanged, this, &TexturePickerDialog::filter);
    connect (m_list, &QListWidget::itemClicked, this, [this] (QListWidgetItem* item) {
	select (item->data (NAME_ROLE).toString ());
    });
    connect (m_list, &QListWidget::itemSelectionChanged, this, [this] {
	for (const QListWidgetItem* item : m_list->selectedItems ()) {
	    select (item->data (NAME_ROLE).toString ());
	}
    });
    connect (m_list, &QListWidget::itemDoubleClicked, this, [this] (QListWidgetItem* item) {
	select (item->data (NAME_ROLE).toString ());
	accept ();
    });
    connect (m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect (cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect (file, &QPushButton::clicked, this, [this] {
	m_fileRequested = true;
	m_picked.reset ();
	reject ();
    });
}

int TexturePickerDialog::count () const { return m_list->count (); }

void TexturePickerDialog::select (const QString& name) {
    m_picked = name;
    m_ok->setEnabled (true);
}

void TexturePickerDialog::fillSome () {
    for (int done = 0; done < 6 && m_next < m_entries.size (); done++, m_next++) {
	const QPixmap picture = m_pictureOf ? m_pictureOf (m_entries[m_next].name) : QPixmap ();

	if (!picture.isNull () && static_cast<int> (m_next) < m_list->count ()) {
	    // gradients and other strips a few pixels high would be a line at the top of an empty tile: they fill it
	    const bool strip = picture.width () > 8 * picture.height () || picture.height () > 8 * picture.width ();
	    const QPixmap tile
		= picture.scaled (TILE, strip ? Qt::IgnoreAspectRatio : Qt::KeepAspectRatio, Qt::SmoothTransformation);

	    m_list->item (static_cast<int> (m_next))->setIcon (QIcon (tile));
	}
    }

    if (m_next >= m_entries.size ()) {
	m_timer->stop ();
    }
}

void TexturePickerDialog::finishPictures () {
    while (m_next < m_entries.size ()) {
	fillSome ();
    }
}

void TexturePickerDialog::filter (const QString& text) {
    for (int i = 0; i < m_list->count (); i++) {
	m_list->item (i)->setHidden (
	    !text.trimmed ().isEmpty () && !m_list->item (i)->text ().contains (text.trimmed (), Qt::CaseInsensitive)
	);
    }
}

QPixmap
TexturePickerDialog::grab (const std::vector<Entry>& entries, std::function<QPixmap (const QString&)> pictureOf) {
    TexturePickerDialog dialog (entries, std::move (pictureOf));

    dialog.show ();
    dialog.finishPictures ();

    return dialog.QWidget::grab ();
}
}
