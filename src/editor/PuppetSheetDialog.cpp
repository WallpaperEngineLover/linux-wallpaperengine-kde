#include "PuppetSheetDialog.h"

#include <algorithm>

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "ForegroundSeparationDialog.h"
#include "WallpaperEngine/Editor/ForegroundSeparation.h"

using namespace WallpaperEngine::Editor;

namespace Editor {
namespace {
    TextureImage cropToOpaque (const TextureImage& image) {
	int left = image.width;
	int top = image.height;
	int right = -1;
	int bottom = -1;

	for (int y = 0; y < image.height; y++) {
	    for (int x = 0; x < image.width; x++) {
		if (image.rgba[(static_cast<size_t> (y) * image.width + x) * 4 + 3] != 0) {
		    left = std::min (left, x);
		    right = std::max (right, x);
		    top = std::min (top, y);
		    bottom = std::max (bottom, y);
		}
	    }
	}

	if (right < left) {
	    return image;
	}

	TextureImage cut { right - left + 1, bottom - top + 1, {} };

	cut.rgba.resize (static_cast<size_t> (cut.width) * cut.height * 4);

	for (int y = 0; y < cut.height; y++) {
	    std::copy_n (
		image.rgba.begin () + ((static_cast<size_t> (y) + top) * image.width + left) * 4,
		static_cast<size_t> (cut.width) * 4, cut.rgba.begin () + static_cast<size_t> (y) * cut.width * 4
	    );
	}

	return cut;
    }
}

PuppetSheetDialog::PuppetSheetDialog (const TextureImage& image, QWidget* parent) : QDialog (parent) {
    setWindowTitle ("Puppet Sheet Creation");
    resize (520, 420);

    Node body;

    body.label = "Body";
    body.done = true;
    body.foreground = image;
    m_nodes.push_back (body);

    auto* layout = new QVBoxLayout (this);
    auto* hint = new QLabel (
	"Cut every limb out of the picture: select a limb, press Separate and mark it. Add Limb puts a limb under the "
	"selected one."
    );

    hint->setWordWrap (true);
    layout->addWidget (hint);

    m_tree = new QTreeWidget;
    m_tree->setHeaderLabels ({ "Hierarchy", "Cut" });
    m_tree->setRootIsDecorated (false);
    layout->addWidget (m_tree, 1);

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton ("Add Limb");

    m_remove = new QPushButton ("Remove Limb");
    m_separate = new QPushButton ("Separate...");
    row->addWidget (add);
    row->addWidget (m_remove);
    row->addStretch ();
    row->addWidget (m_separate);
    layout->addLayout (row);

    m_status = new QLabel;
    m_status->setWordWrap (true);
    layout->addWidget (m_status);

    auto* buttons = okCancelBox (this);

    m_ok = buttons->button (QDialogButtonBox::Ok);
    layout->addWidget (buttons);

    connect (add, &QPushButton::clicked, this, [this] {
	bool accepted = false;
	const QString name = QInputDialog::getText (
	    this, "Add Limb", "Enter name of character limb:", QLineEdit::Normal, {}, &accepted
	);

	if (accepted) {
	    const int index
		= addLimb (std::max (0, selected ()), name.trimmed ().isEmpty () ? "limb" : name.trimmed ());

	    m_tree->setCurrentItem (m_tree->topLevelItem (index));
	}
    });
    connect (m_remove, &QPushButton::clicked, this, [this] {
	const int index = selected ();

	if (index > 0
	    && QMessageBox::question (
		   this, "Remove Limb " + m_nodes[static_cast<size_t> (index)].label,
		   "Are you sure that you want to remove the limb " + m_nodes[static_cast<size_t> (index)].label + "?"
	       ) == QMessageBox::Yes) {
	    removeLimb (index);
	}
    });
    connect (m_separate, &QPushButton::clicked, this, [this] { separateSelected (); });
    connect (m_tree, &QTreeWidget::currentItemChanged, this, [this] { updateButtons (); });

    refresh ();
    m_tree->setCurrentItem (m_tree->topLevelItem (0));
}

int PuppetSheetDialog::selected () const {
    const auto* item = m_tree->currentItem ();

    return item != nullptr ? m_tree->indexOfTopLevelItem (const_cast<QTreeWidgetItem*> (item)) : -1;
}

std::vector<int> PuppetSheetDialog::childrenOf (int index) const {
    std::vector<int> children;

    for (size_t i = 0; i < m_nodes.size (); i++) {
	if (m_nodes[i].parent == index) {
	    children.push_back (static_cast<int> (i));
	}
    }

    return children;
}

std::optional<TextureImage> PuppetSheetDialog::sourceOf (int index) const {
    if (index <= 0 || index >= static_cast<int> (m_nodes.size ())) {
	return std::nullopt;
    }

    const auto siblings = childrenOf (m_nodes[static_cast<size_t> (index)].parent);
    const auto at = std::find (siblings.begin (), siblings.end (), index);
    const Node& from = at == siblings.begin ()
	? m_nodes[static_cast<size_t> (m_nodes[static_cast<size_t> (index)].parent)]
	: m_nodes[static_cast<size_t> (*(at - 1))];
    const TextureImage& picture = at == siblings.begin () ? from.foreground : from.background;

    if (!from.done || picture.width <= 0) {
	return std::nullopt;
    }

    return picture;
}

void PuppetSheetDialog::forget (int index) {
    Node& node = m_nodes[static_cast<size_t> (index)];

    if (index > 0) {
	node.done = false;
	node.foreground = {};
	node.background = {};
    }

    for (const int child : childrenOf (index)) {
	forget (child);
    }

    if (index > 0) {
	const auto siblings = childrenOf (node.parent);
	const auto at = std::find (siblings.begin (), siblings.end (), index);

	if (at + 1 != siblings.end ()) {
	    forget (*(at + 1));
	}
    }
}

int PuppetSheetDialog::addLimb (int parent, const QString& name) {
    Node node;

    node.label = name;
    node.parent = parent;
    node.depth = m_nodes[static_cast<size_t> (parent)].depth + 1;

    // after the parent's subtree, like the original's list
    size_t at = static_cast<size_t> (parent) + 1;

    while (at < m_nodes.size () && m_nodes[at].depth >= node.depth) {
	at++;
    }

    for (auto& other : m_nodes) {
	if (other.parent >= static_cast<int> (at)) {
	    other.parent++;
	}
    }

    m_nodes.insert (m_nodes.begin () + static_cast<std::ptrdiff_t> (at), node);
    refresh ();

    return static_cast<int> (at);
}

void PuppetSheetDialog::removeLimb (int index) {
    if (index <= 0 || index >= static_cast<int> (m_nodes.size ())) {
	return;
    }

    {
	const auto siblings = childrenOf (m_nodes[static_cast<size_t> (index)].parent);
	const auto at = std::find (siblings.begin (), siblings.end (), index);

	if (at + 1 != siblings.end ()) {
	    forget (*(at + 1));
	}
    }

    size_t end = static_cast<size_t> (index) + 1;

    while (end < m_nodes.size () && m_nodes[end].depth > m_nodes[static_cast<size_t> (index)].depth) {
	end++;
    }

    const int removed = static_cast<int> (end) - index;

    m_nodes.erase (m_nodes.begin () + index, m_nodes.begin () + static_cast<std::ptrdiff_t> (end));

    for (auto& other : m_nodes) {
	if (other.parent >= static_cast<int> (end)) {
	    other.parent -= removed;
	}
    }

    refresh ();
}

bool PuppetSheetDialog::separate (int index, const SeparationMask& mask) {
    const auto source = sourceOf (index);

    if (!source || mask.alpha.empty () || *std::max_element (mask.alpha.begin (), mask.alpha.end ()) == 0
	|| mask.width != source->width || mask.height != source->height) {
	return false;
    }

    forget (index);

    Node& node = m_nodes[static_cast<size_t> (index)];

    node.foreground = foregroundOf (*source, mask);
    node.background = backgroundWithout (*source, mask, true);
    node.done = true;
    refresh ();

    return true;
}

void PuppetSheetDialog::separateSelected () {
    const int index = selected ();
    const auto source = sourceOf (index);

    if (!source) {
	QMessageBox::information (this, "Puppet Sheet Creation", "The limbs before this one have to be cut first.");

	return;
    }

    ForegroundSeparationDialog dialog (*source, this);

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    if (!separate (index, dialog.mask ())) {
	QMessageBox::information (this, "Puppet Sheet Creation", "Nothing was marked as foreground.");
    }
}

bool PuppetSheetDialog::complete () const {
    return m_nodes.size () > 1
	&& std::all_of (m_nodes.begin (), m_nodes.end (), [] (const Node& node) { return node.done; });
}

std::vector<TextureImage> PuppetSheetDialog::limbs () const {
    std::vector<TextureImage> out;
    std::vector<int> parents;

    for (size_t i = 1; i < m_nodes.size (); i++) {
	const Node& node = m_nodes[i];
	const auto siblings = childrenOf (node.parent);

	if (std::find (parents.begin (), parents.end (), node.parent) == parents.end ()) {
	    parents.push_back (node.parent);
	    out.push_back (cropToOpaque (m_nodes[static_cast<size_t> (siblings.back ())].background));
	}

	if (childrenOf (static_cast<int> (i)).empty ()) {
	    out.push_back (cropToOpaque (node.foreground));
	}
    }

    return out;
}

void PuppetSheetDialog::refresh () {
    const int keep = selected ();

    m_tree->blockSignals (true);
    m_tree->clear ();

    for (const Node& node : m_nodes) {
	auto* item = new QTreeWidgetItem (m_tree);

	item->setText (0, QString (node.depth * 3, ' ') + node.label);
	item->setText (1, node.parent < 0 ? QString () : node.done ? "yes" : "no");
    }

    if (keep >= 0 && keep < static_cast<int> (m_nodes.size ())) {
	m_tree->setCurrentItem (m_tree->topLevelItem (keep));
    }

    m_tree->blockSignals (false);
    updateButtons ();
}

void PuppetSheetDialog::updateButtons () {
    const int index = selected ();

    m_remove->setEnabled (index > 0);
    m_separate->setEnabled (index > 0 && sourceOf (index).has_value ());
    m_ok->setEnabled (complete ());
    m_status->setText (
	m_nodes.size () == 1 ? "Add a limb to start."
	    : complete ()    ? "All limbs are cut."
			     : "Every limb has to be cut before the sheet is made."
    );
}
}
