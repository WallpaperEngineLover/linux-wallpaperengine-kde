#include "PuppetSheetDialog.h"

#include <algorithm>
#include <tuple>

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <utility>

#include "EditorHelpers.h"
#include "ForegroundSeparationDialog.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/ForegroundSeparation.h"

using namespace WallpaperEngine::Editor;

namespace Editor {
namespace {
    // the picture, scaled to fit; a click answers where in its uv
    class PivotPicker : public QDialog {
    public:
	PivotPicker (const TextureImage& picture, std::optional<std::array<float, 2>> start, QWidget* parent) :
	    QDialog (parent), m_uv (start) {
	    setWindowTitle ("Set Pivot");

	    m_picture = QPixmap::fromImage (imageFromTexture (picture))
			    .scaled (640, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	    setFixedSize (m_picture.width (), m_picture.height () + 28);
	}

	[[nodiscard]] std::optional<std::array<float, 2>> uv () const { return m_uv; }

    protected:
	void paintEvent (QPaintEvent*) override {
	    QPainter painter (this);

	    painter.fillRect (rect (), QColor (40, 40, 40));
	    painter.drawPixmap (0, 0, m_picture);
	    painter.setPen (Qt::white);
	    painter.drawText (6, m_picture.height () + 19, "Click where the limb turns.");

	    if (m_uv) {
		const QPointF at ((*m_uv)[0] * m_picture.width (), (*m_uv)[1] * m_picture.height ());

		painter.setPen (QPen (QColor (255, 80, 60), 2));
		painter.drawEllipse (at, 6, 6);
		painter.drawLine (at - QPointF (10, 0), at + QPointF (10, 0));
		painter.drawLine (at - QPointF (0, 10), at + QPointF (0, 10));
	    }
	}

	void mousePressEvent (QMouseEvent* event) override {
	    const QPointF at = event->position ();

	    if (at.y () >= m_picture.height ()) {
		return;
	    }

	    m_uv = std::array<float, 2> { static_cast<float> (std::clamp (at.x () / m_picture.width (), 0.0, 1.0)),
					  static_cast<float> (std::clamp (at.y () / m_picture.height (), 0.0, 1.0)) };
	    update ();
	}

	void mouseDoubleClickEvent (QMouseEvent* event) override {
	    mousePressEvent (event);
	    accept ();
	}

    private:
	QPixmap m_picture;
	std::optional<std::array<float, 2>> m_uv;
    };
}

PuppetSheetDialog::PuppetSheetDialog (const TextureImage& image, QWidget* parent, QString assets) :
    QDialog (parent), m_assets (std::move (assets)) {
    setWindowTitle ("Puppet Sheet Creation");
    resize (520, 420);

    Node body;

    body.label = "Body";
    body.id = "sheet_body";
    body.done = true;
    body.foreground = image;
    m_nodes.push_back (body);

    auto* layout = new QVBoxLayout (this);
    auto* hint = new QLabel (
	"Cut every limb out of the picture: select a limb, press Separate and mark it. Add Limb puts a limb under the "
	"selected one. Set Pivot marks where a limb turns: it gets a bone there (double click to take a point)."
    );

    hint->setWordWrap (true);
    layout->addWidget (hint);

    m_tree = new QTreeWidget;
    m_tree->setHeaderLabels ({ "Hierarchy", "Cut", "Pivot" });
    m_tree->setRootIsDecorated (false);
    layout->addWidget (m_tree, 1);

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton ("Add Limb");

    m_remove = new QPushButton ("Remove Limb");
    m_separate = new QPushButton ("Separate...");
    m_pivot = new QPushButton ("Set Pivot...");
    m_behind = new QCheckBox ("Background limb");
    m_smooth = new QCheckBox ("Smooth joint weights");
    row->addWidget (add);
    row->addWidget (m_remove);
    row->addStretch ();
    row->addWidget (m_smooth);
    row->addWidget (m_behind);
    row->addWidget (m_pivot);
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
    connect (m_pivot, &QPushButton::clicked, this, [this] { pickPivot (); });
    connect (m_smooth, &QCheckBox::toggled, this, [this] (bool on) {
	if (selected () > 0) {
	    setSmoothJointWeights (selected (), on);
	}
    });
    connect (m_behind, &QCheckBox::toggled, this, [this] (bool on) {
	if (selected () > 0) {
	    setBackground (selected (), on);
	}
    });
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

const TextureImage* PuppetSheetDialog::sourceOf (int index) const {
    if (index <= 0 || index >= static_cast<int> (m_nodes.size ())) {
	return nullptr;
    }

    const auto siblings = childrenOf (m_nodes[static_cast<size_t> (index)].parent);
    const auto at = std::find (siblings.begin (), siblings.end (), index);
    const Node& from = at == siblings.begin ()
	? m_nodes[static_cast<size_t> (m_nodes[static_cast<size_t> (index)].parent)]
	: m_nodes[static_cast<size_t> (*(at - 1))];
    const TextureImage& picture = at == siblings.begin () ? from.foreground : from.background;

    if (!from.done || picture.width <= 0) {
	return nullptr;
    }

    return &picture;
}

void PuppetSheetDialog::forget (int index) {
    Node& node = m_nodes[static_cast<size_t> (index)];

    if (index > 0) {
	node.done = false;
	node.foreground = {};
	node.background = {};
	node.fill.clear ();
    }

    for (const int child : childrenOf (index)) {
	forget (child);
    }

    if (index > 0) {
	forgetNext (index);
    }
}

void PuppetSheetDialog::forgetNext (int index) {
    const auto siblings = childrenOf (m_nodes[static_cast<size_t> (index)].parent);
    const auto at = std::find (siblings.begin (), siblings.end (), index);

    if (at + 1 != siblings.end ()) {
	forget (*(at + 1));
    }
}

int PuppetSheetDialog::addLimb (int parent, const QString& name) {
    Node node;

    node.label = name;
    node.id = "sheet_limb_" + std::to_string (m_nextLimb++);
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

    forgetNext (index);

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
    node.cut = mask;
    node.done = true;
    refresh ();

    return true;
}

bool PuppetSheetDialog::separate (
    int index, const SeparationMask& mask, const SheetLayers& layers, const std::vector<uint8_t>& underlapMask
) {
    const auto source = sourceOf (index);

    if (!source || layers.foreground.width != source->width || layers.foreground.height != source->height
	|| layers.background.width != source->width || layers.background.height != source->height) {
	return false;
    }

    forget (index);

    Node& node = m_nodes[static_cast<size_t> (index)];

    node.foreground = layers.foreground;
    node.background = layers.background;
    node.fill = layers.fill;
    node.fillOnForeground = node.behind;
    node.cut = mask;
    node.underlapMask = underlapMask;
    node.done = true;
    refresh ();

    return true;
}

std::map<std::string, std::vector<TextureImage>> PuppetSheetDialog::depthFills () const {
    std::map<std::string, std::vector<TextureImage>> made;
    // the cut a picture came from: (node, its foreground or background); the body's own picture is node 0's foreground
    const auto from = [this] (int node) -> std::pair<int, bool> {
	const int parent = m_nodes[static_cast<size_t> (node)].parent;
	const auto siblings = childrenOf (parent);
	const auto at = std::find (siblings.begin (), siblings.end (), node);

	return at == siblings.begin () ? std::pair { parent, true } : std::pair { *(at - 1), false };
    };
    const auto collect = [&] (const std::string& id, int node, bool foreground) {
	std::vector<TextureImage> fills;

	for (int guard = 0; node > 0 && guard < 10000; guard++) {
	    const Node& cut = m_nodes[static_cast<size_t> (node)];

	    if (!cut.fill.empty () && cut.fillOnForeground == foreground) {
		const int width = cut.foreground.width, height = cut.foreground.height;
		TextureImage mask { width, height,
				    std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 255) };

		for (size_t i = 0; i < cut.fill.size () && i * 4 + 3 < mask.rgba.size (); i++) {
		    mask.rgba[i * 4 + 3] = cut.fill[i];
		}

		fills.push_back (std::move (mask));
	    }

	    std::tie (node, foreground) = from (node);
	}

	if (!fills.empty ()) {
	    made[id] = std::move (fills);
	}
    };

    eachPiece ([this, &collect] (int piece, int cut, bool leaf) { collect (idOf (piece), cut, leaf); });

    return made;
}

void PuppetSheetDialog::eachPiece (const std::function<void (int piece, int cut, bool leaf)>& visit) const {
    std::vector<int> parents;

    for (size_t i = 1; i < m_nodes.size (); i++) {
	const int parent = m_nodes[i].parent;

	if (std::find (parents.begin (), parents.end (), parent) == parents.end ()) {
	    parents.push_back (parent);
	    visit (parent, childrenOf (parent).back (), false);
	}

	if (childrenOf (static_cast<int> (i)).empty ()) {
	    visit (static_cast<int> (i), static_cast<int> (i), true);
	}
    }
}

void PuppetSheetDialog::separateSelected () {
    const int index = selected ();
    const auto source = sourceOf (index);

    if (!source) {
	QMessageBox::information (this, "Puppet Sheet Creation", "The limbs before this one have to be cut first.");

	return;
    }

    ForegroundSeparationDialog dialog (*source, this, m_assets);
    Node& node = m_nodes[static_cast<size_t> (index)];

    dialog.setSheet (node.behind);
    dialog.setUnderlapAmount (node.underlap);
    dialog.setModelSettings (m_settings);

    if (!node.cut.alpha.empty ()) {
	dialog.loadState (node.state, node.cut, node.underlapMask, node.marks);
    }

    askBeforeLosing (&dialog, [&dialog] {
	return std::tuple { dialog.state (), dialog.marks (), dialog.underlapMarks () };
    });

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    if (dialog.usesModels ()) {
	m_settings = dialog.modelSettings ();
    }

    const auto layers = dialog.sheetResult ();

    // the limb keeps its last cut, and what it was made with
    if (!(layers ? separate (index, dialog.mask (), *layers, dialog.underlapMarks ())
		 : separate (index, dialog.mask ()))) {
	QMessageBox::information (this, "Puppet Sheet Creation", "Nothing was marked as foreground.");

	return;
    }

    node.underlap = dialog.underlapAmount ();
    node.state = dialog.state ();
    node.marks = dialog.marks ();
}

bool PuppetSheetDialog::complete () const {
    return m_nodes.size () > 1
	&& std::all_of (m_nodes.begin (), m_nodes.end (), [] (const Node& node) { return node.done; });
}

std::vector<WallpaperEngine::Editor::SheetSource> PuppetSheetDialog::sources () const {
    std::vector<WallpaperEngine::Editor::SheetSource> out;
    const auto add = [this, &out] (int node, const TextureImage& picture) {
	WallpaperEngine::Editor::SheetSource source;

	source.id = idOf (node);
	source.image = picture;
	source.anchor = true;
	source.pivot = m_nodes[static_cast<size_t> (node)].pivot;
	out.push_back (std::move (source));
    };

    // a parent goes in with what its last limb left of it, a limb without limbs with its own cut
    eachPiece ([this, &add] (int piece, int cut, bool leaf) {
	const Node& node = m_nodes[static_cast<size_t> (cut)];

	add (piece, leaf ? node.foreground : node.background);
    });

    return out;
}

std::string PuppetSheetDialog::idOf (int node) const { return m_nodes[static_cast<size_t> (node)].id; }

std::vector<PuppetSheetDialog::SavedLimb> PuppetSheetDialog::saved () const {
    std::vector<SavedLimb> out;
    const auto all = limbs ();

    for (size_t i = 0; i < m_nodes.size (); i++) {
	const Node& node = m_nodes[i];

	out.push_back ({ all[i], node.cut, node.state, node.underlap, node.underlapMask, node.marks });
    }

    return out;
}

namespace {
    SeparationMask cutFromPrompts (
	AiSeparation& models, const nlohmann::json& state, const std::vector<uint8_t>& marks,
	AiSeparationSettings settings
    ) {
	const auto number
	    = [] (const nlohmann::json& node, const char* key) { return numberField<float> (node, key, 0.0f); };
	std::vector<SeparationPoint> points;
	std::optional<SeparationBox> box;

	if (const auto found = state.find ("box"); found != state.end () && found->is_object ()) {
	    box = SeparationBox { number (*found, "x0"), number (*found, "y0"), number (*found, "x1"),
				  number (*found, "y1") };
	}

	for (const auto& point : state.value ("points", nlohmann::json::array ())) {
	    points.push_back ({ number (point, "x"), number (point, "y"), boolField (point, "foreground", true) });
	}

	settings.sheet = true;
	settings.segment = boolField (state, "grabCut", true);

	return models.separate (marks, points, box, settings);
    }
}

bool PuppetSheetDialog::hasModels () const {
    return !m_assets.isEmpty () && AiSeparation::available (m_assets.toStdString ());
}

bool PuppetSheetDialog::cutAgain (int index) {
    const Node& node = m_nodes[static_cast<size_t> (index)];
    const auto source = sourceOf (index);
    const bool models = hasModels ();

    if (!source || (node.cut.alpha.empty () && !models)) {
	return false;
    }

    SeparationMask cut = node.cut;
    const std::vector<uint8_t> underlap = node.underlapMask;

    if (models) {
	try {
	    AiSeparation helper (m_assets.toStdString (), *source);

	    if (cut.alpha.empty ()) {
		cut = cutFromPrompts (helper, node.state, node.marks, m_settings);
	    }

	    if (separate (
		    index, cut, helper.sheetLayers (cut, underlap, { node.underlap, node.behind, true }), underlap
		)) {
		return true;
	    }
	} catch (const std::exception&) { }
    }

    return separate (index, cut);
}

bool PuppetSheetDialog::restore (const std::vector<SavedLimb>& limbs, int nextLimbId) {
    if (limbs.empty () || limbs.front ().limb.id != "sheet_body") {
	return false;
    }

    m_nodes.resize (1);
    m_nodes.front ().label = QString::fromStdString (limbs.front ().limb.name);

    for (size_t i = 1; i < limbs.size (); i++) {
	const auto& saved = limbs[i];
	int parent = -1;

	for (size_t k = 0; k < m_nodes.size (); k++) {
	    if (m_nodes[k].id == saved.limb.parent) {
		parent = static_cast<int> (k);
	    }
	}

	if (parent < 0) {
	    return false;
	}

	Node node;

	node.label = QString::fromStdString (saved.limb.name);
	node.id = saved.limb.id;
	node.parent = parent;
	node.depth = m_nodes[static_cast<size_t> (parent)].depth + 1;
	node.pivot = saved.limb.pivot;
	node.behind = saved.limb.background;
	node.smooth = saved.limb.smoothJointWeights;
	node.underlap = saved.underlap;
	node.state = saved.state;
	node.marks = saved.marks;
	node.cut = saved.cut;

	if (const TextureImage& body = m_nodes.front ().foreground;
	    saved.underlapMask.size () == static_cast<size_t> (body.width) * static_cast<size_t> (body.height)) {
	    node.underlapMask = saved.underlapMask;
	}

	m_nodes.push_back (std::move (node));
    }

    m_nextLimb = std::max (nextLimbId, static_cast<int> (m_nodes.size ()));

    // the cuts again, in order: each limb's source is what the ones before it left
    bool all = true;

    for (size_t i = 1; i < limbs.size (); i++) {
	all = cutAgain (static_cast<int> (i)) && all;
    }

    refresh ();

    return all;
}

std::vector<WallpaperEngine::Editor::SheetLimb> PuppetSheetDialog::limbs () const {
    std::vector<WallpaperEngine::Editor::SheetLimb> out;

    for (size_t i = 0; i < m_nodes.size (); i++) {
	const Node& node = m_nodes[i];

	out.push_back (
	    { idOf (static_cast<int> (i)), node.parent < 0 ? std::string () : idOf (node.parent),
	      node.label.toStdString (), i == 0 ? std::nullopt : node.pivot, i > 0 && node.behind,
	      i == 0 || node.smooth }
	);
    }

    return out;
}

QStringList PuppetSheetDialog::withoutPivot () const {
    QStringList names;

    for (size_t i = 1; i < m_nodes.size (); i++) {
	if (!m_nodes[i].pivot) {
	    names << m_nodes[i].label;
	}
    }

    return names;
}

void PuppetSheetDialog::setPivot (int index, std::array<float, 2> uv) {
    if (index > 0 && index < static_cast<int> (m_nodes.size ())) {
	m_nodes[static_cast<size_t> (index)].pivot = uv;
	refresh ();
    }
}

void PuppetSheetDialog::setBackground (int index, bool behind) {
    if (index <= 0 || index >= static_cast<int> (m_nodes.size ())
	|| m_nodes[static_cast<size_t> (index)].behind == behind) {
	return;
    }

    std::vector<int> cuts;

    for (auto i = static_cast<size_t> (index); i < m_nodes.size (); i++) {
	if (m_nodes[i].done) {
	    cuts.push_back (static_cast<int> (i));
	}
    }

    m_nodes[static_cast<size_t> (index)].behind = behind;

    // the models rebuild the hidden part on the other side now, and later limbs are cut from what this one leaves
    if (m_nodes[static_cast<size_t> (index)].done && hasModels ()) {
	QApplication::setOverrideCursor (Qt::WaitCursor);

	for (const int cut : cuts) {
	    if (cut == index || !m_nodes[static_cast<size_t> (cut)].done) {
		cutAgain (cut);
	    }
	}

	QApplication::restoreOverrideCursor ();
    }

    refresh ();
}

void PuppetSheetDialog::setSmoothJointWeights (int index, bool smooth) {
    if (index > 0 && index < static_cast<int> (m_nodes.size ())) {
	m_nodes[static_cast<size_t> (index)].smooth = smooth;
    }
}

void PuppetSheetDialog::pickPivot () {
    const int index = selected ();

    if (index <= 0) {
	return;
    }

    PivotPicker picker (m_nodes.front ().foreground, m_nodes[static_cast<size_t> (index)].pivot, this);

    if (picker.exec () == QDialog::Accepted && picker.uv ()) {
	setPivot (index, *picker.uv ());
    }
}

void PuppetSheetDialog::refresh () {
    const int keep = selected ();

    m_tree->blockSignals (true);
    m_tree->clear ();

    for (const Node& node : m_nodes) {
	auto* item = new QTreeWidgetItem (m_tree);

	item->setText (0, QString (node.depth * 3, ' ') + node.label);
	item->setText (1, node.parent < 0 ? QString () : node.done ? "yes" : "no");
	item->setText (
	    2,
	    node.parent < 0  ? QString ()
		: node.pivot ? (node.behind ? "set, behind" : "set")
			     : (node.behind ? "-, behind" : "-")
	);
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
    m_separate->setEnabled (index > 0 && sourceOf (index) != nullptr);
    m_pivot->setEnabled (index > 0);
    m_behind->setEnabled (index > 0);
    m_smooth->setEnabled (index > 0);
    m_smooth->blockSignals (true);
    m_smooth->setChecked (index <= 0 || m_nodes[static_cast<size_t> (index)].smooth);
    m_smooth->blockSignals (false);
    m_behind->blockSignals (true);
    m_behind->setChecked (index > 0 && m_nodes[static_cast<size_t> (index)].behind);
    m_behind->blockSignals (false);
    m_ok->setEnabled (complete ());
    m_status->setText (
	m_nodes.size () == 1 ? "Add a limb to start."
	    : complete ()    ? "All limbs are cut."
			     : "Every limb has to be cut before the sheet is made."
    );
}
}
