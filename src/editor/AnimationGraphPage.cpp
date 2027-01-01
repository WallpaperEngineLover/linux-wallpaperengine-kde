#include "AnimationGraphPage.h"

#include <algorithm>
#include <cmath>
#include <set>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "BlendPlaneCanvas.h"
#include "EditorHelpers.h"
#include "MachinePreview.h"
#include "StateMachineCanvas.h"
#include "WallpaperEngine/Editor/AssetJson.h"

using json = nlohmann::json;
using WallpaperEngine::Editor::listField;

namespace {
const char* const ParametersKey = "blendanimationparameters";
const char* const BlendsKey = "blendanimations";
const char* const MachinesKey = "animationstatemachines";
const char* const LayoutsKey = "animationstatemachinelayouts";

const std::vector<std::pair<int, const char*>> ExitTimings {
    { 0, "Immediately" },        { 1, "After current cycle" }, { 2, "After all repetitions" },
    { 4, "Next common marker" }, { 8, "Next marker named…" },  { 16, "At fixed source time" },
};
const std::vector<std::pair<int, const char*>> Easings {
    { 0, "Linear" }, { 32, "Ease in" }, { 64, "Ease out" }, { 128, "Ease in and out" }
};
const std::vector<std::pair<int, const char*>> DestinationStarts {
    { 0, "Beginning" },          { 0x100, "Fixed time" },    { 0x200, "Normalized offset" },
    { 0x400, "Preserve cycle" }, { 0x800, "Match markers" },
};
constexpr int ConsumeRequest = 0x1000;

QDoubleSpinBox* number (double low, double high, int decimals = 4) {
    auto* box = new QDoubleSpinBox;
    box->setRange (low, high);
    box->setDecimals (decimals);
    box->setSingleStep (0.1);
    return box;
}

json& arrayOf (json& object, const char* key) {
    if (!object.contains (key) || !object[key].is_array ()) {
	object[key] = json::array ();
    }

    return object[key];
}

std::string textOf (const json& value) {
    return value.is_string () ? value.get<std::string> () : value.is_number () ? value.dump () : std::string ();
}

std::string textOf (const json& object, const char* key) {
    return object.is_object () && object.contains (key) ? textOf (object[key]) : std::string ();
}

void countId (uint64_t& highest, const std::string& id) {
    if (!id.empty () && std::ranges::all_of (id, [] (char c) { return c >= '0' && c <= '9'; }) && id.size () < 19) {
	highest = std::max<uint64_t> (highest, std::stoull (id));
    }
}

void enterNumber (json& entry, const char* key, const QDoubleSpinBox* box, double fallback) {
    entry[key] = Editor::enteredNumber (box, WallpaperEngine::Editor::numberField<double> (entry, key, fallback));
}

void eraseFrom (json& list, const auto& gone) {
    json kept = json::array ();

    for (json& entry : list) {
	if (!gone (entry)) {
	    kept.push_back (std::move (entry));
	}
    }

    list = std::move (kept);
}

QString nameOf (const json& entry, const char* fallback) {
    const std::string name = textOf (entry, "name");
    return QString::fromStdString (name.empty () ? fallback : name);
}

std::string trimmedName (const json& entry) {
    return QString::fromStdString (textOf (entry, "name")).trimmed ().toStdString ();
}

json newState (const std::string& id, const std::string& name, const std::string& source) {
    return { { "id", id },
	     { "name", name },
	     { "source", source },
	     { "playbackrate", 1.0 },
	     { "minimumadditionalrepetitions", 0 },
	     { "maximumadditionalrepetitions", 0 },
	     { "flags", 0 },
	     { "entryevents", json::array () },
	     { "exitevents", json::array () } };
}

// the compiler drops entries that share a name
std::string freeName (const json& entries, const std::string& prefix) {
    size_t number = entries.size () + 1;

    while (std::ranges::any_of (entries, [&] (const json& entry) {
	return trimmedName (entry) == prefix + std::to_string (number);
    })) {
	number++;
    }

    return prefix + std::to_string (number);
}

// "a, b" -> [{"name": "a"}, {"name": "b"}] and back
json eventsFrom (const QString& text) {
    json events = json::array ();

    for (const QString& part : text.split (',', Qt::SkipEmptyParts)) {
	if (!part.trimmed ().isEmpty ()) {
	    events.push_back ({ { "name", part.trimmed ().toStdString () } });
	}
    }

    return events;
}

QString eventsText (const json& state, const char* key) {
    QStringList names;

    for (const json& event : listField (state, key)) {
	names << QString::fromStdString (textOf (event, "name"));
    }

    return names.join (", ");
}

bool isPlane (const json& blend) { return WallpaperEngine::Editor::numberField<double> (blend, "type", 0.0) == 1.0; }

// a damaged entry has nothing to show
void dropDamaged (json& entries) {
    entries.erase (
	std::remove_if (entries.begin (), entries.end (), [] (const json& entry) { return !entry.is_object (); }),
	entries.end ()
    );
}

void selectData (QComboBox* box, const QString& data) { box->setCurrentIndex (std::max (0, box->findData (data))); }

// an id that is gone shows as nothing chosen, so that the entry that takes its place can still be picked
void selectStored (QComboBox* box, const QString& id) { box->setCurrentIndex (box->findData (id)); }

std::string chosen (const QComboBox* box) { return box->currentData ().toString ().toStdString (); }

// with nothing chosen the id that is gone stays: what it names can come back with a file
void enterChoice (json& entry, const char* key, const QComboBox* box) {
    if (box->currentIndex () >= 0) {
	entry[key] = chosen (box);
    }
}

void enterEvents (json& state, const char* key, const QLineEdit* line) {
    if (line->text () != eventsText (state, key)) {
	state[key] = eventsFrom (line->text ());
    }
}

void selectFirstOf (QComboBox* box) {
    if (box->currentIndex () < 0) {
	const QSignalBlocker blocker (box);

	box->setCurrentIndex (0);
    }
}

void selectFlag (QComboBox* box, int value) { box->setCurrentIndex (std::max (0, box->findData (value))); }

QComboBox* flagCombo (const std::vector<std::pair<int, const char*>>& choices) {
    auto* box = new QComboBox;

    for (const auto& [value, label] : choices) {
	box->addItem (QString::fromUtf8 (label), value);
    }

    return box;
}

void fillEntries (QListWidget* list, const json& entries, const char* fallback) {
    const int keep = list->currentRow ();
    const QSignalBlocker blocker (list);

    list->clear ();

    for (const json& entry : entries) {
	list->addItem (nameOf (entry, fallback));
    }

    if (list->count () > 0) {
	list->setCurrentRow (std::clamp (keep, 0, list->count () - 1));
    }
}

QPushButton* button (const char* text, QWidget* parent, const std::function<void ()>& action) {
    auto* out = new QPushButton (text, parent);
    QObject::connect (out, &QPushButton::clicked, parent, action);
    return out;
}

QPushButton* rootMotionButton () {
    auto* out = new QPushButton ("Apply root motion");

    out->setCheckable (true);
    out->setChecked (true);

    return out;
}
}

namespace Editor {
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::numberField;

AnimationGraphPage::AnimationGraphPage (const json& editor, Sources sources, QWidget* parent) :
    QWidget (parent), m_sources (std::move (sources)) {
    if (editor.is_object ()) {
	for (const auto& [key, target] : { std::pair (ParametersKey, &m_parameters), std::pair (BlendsKey, &m_blends),
					   std::pair (MachinesKey, &m_machines) }) {
	    *target = listField (editor, key);
	    dropDamaged (*target);

	    for (json& entry : *target) {
		for (const char* inner : { "samples", "states", "transitions", "targets" }) {
		    if (entry.contains (inner) && entry[inner].is_array ()) {
			dropDamaged (entry[inner]);
		    }
		}
	    }
	}

	if (editor.contains (LayoutsKey) && editor[LayoutsKey].is_object ()) {
	    for (const json& entry : editor[LayoutsKey].value ("machines", json::array ())) {
		m_layouts[textOf (entry, "machine")]
		    = entry.is_object () ? entry.value ("nodes", json::array ()) : json ();
	    }
	}
    }

    auto* layout = new QVBoxLayout (this);
    auto* tabs = new QTabWidget;

    tabs->addTab (buildParameters (), "Blend parameters");
    tabs->addTab (buildBlends (), "Blend animations");
    tabs->addTab (buildMachines (), "State machines");
    layout->addWidget (tabs, 1);

    m_issues = new QLabel;
    m_issues->setWordWrap (true);
    m_issues->setTextInteractionFlags (Qt::TextSelectableByMouse);
    layout->addWidget (m_issues);

    refresh ();
}

AnimationGraphPage::~AnimationGraphPage () = default;

void AnimationGraphPage::store (json& editor) const {
    for (const auto& [key, list] : { std::pair (ParametersKey, &m_parameters), std::pair (BlendsKey, &m_blends),
				     std::pair (MachinesKey, &m_machines) }) {
	if (list->empty ()) {
	    editor.erase (key);
	} else {
	    editor[key] = *list;
	}
    }

    json layouts = json::array ();

    for (const json& machine : m_machines) {
	const auto known = m_layouts.find (textOf (machine, "id"));

	if (known != m_layouts.end () && known->second.is_array () && !known->second.empty ()) {
	    layouts.push_back ({ { "machine", known->first }, { "nodes", known->second } });
	}
    }

    if (layouts.empty ()) {
	editor.erase (LayoutsKey);
    } else {
	editor[LayoutsKey] = { { "version", 1 }, { "machines", std::move (layouts) } };
    }
}

std::string AnimationGraphPage::nextId () const {
    uint64_t highest = m_highestId;

    for (const json* list : { &m_parameters, &m_blends, &m_machines }) {
	for (const json& entry : *list) {
	    countId (highest, textOf (entry, "id"));

	    // what still names a removed entry must not get the next new one instead
	    for (const json& parameter : listField (entry, "parameters")) {
		countId (highest, textOf (parameter));
	    }

	    for (const char* inner : { "states", "transitions", "targets" }) {
		for (const json& part : listField (entry, inner)) {
		    countId (highest, textOf (part, "id"));

		    if ((intField (part, "flags") & 2) != 0) {
			countId (highest, textOf (part, "source"));
		    }
		}
	    }
	}
    }

    return std::to_string (highest + 1);
}

void AnimationGraphPage::holdIds () { m_highestId = std::stoull (nextId ()) - 1; }

void AnimationGraphPage::keepIdsOf (const json& layers) {
    for (const json& layer : layers) {
	for (const char* key : { "blendanimation", "statemachine", "target" }) {
	    countId (m_highestId, textOf (layer, key));
	}

	for (const json& set : listField (layer, "parameters")) {
	    countId (m_highestId, textOf (set, "id"));
	}
    }
}

namespace {
    template <typename Json> Json* entryAt (Json& entries, const QListWidget* list) {
	const int at = list->currentRow ();

	return at >= 0 && static_cast<size_t> (at) < entries.size () ? &entries[static_cast<size_t> (at)] : nullptr;
    }
}

json* AnimationGraphPage::currentParameter () { return entryAt (m_parameters, m_parameterList); }

json* AnimationGraphPage::currentBlend () { return entryAt (m_blends, m_blendList); }

json* AnimationGraphPage::currentMachine () { return entryAt (m_machines, m_machineList); }

json* AnimationGraphPage::currentEntry (QListWidget* list, const char* key) {
    json* machine = currentMachine ();

    return machine != nullptr && list->currentRow () >= 0 ? entryAt (arrayOf (*machine, key), list) : nullptr;
}

// the list of one of the graph's parts with its buttons; `entries` is a member
QListWidget* AnimationGraphPage::listColumn (
    QWidget* page, QHBoxLayout* row, const char* title, const char* addText, const std::function<void ()>& add,
    json& entries
) {
    auto* left = new QVBoxLayout;
    auto* list = new QListWidget;
    auto* buttons = new QHBoxLayout;

    left->addWidget (new QLabel (title));
    left->addWidget (list);
    buttons->addWidget (button (addText, page, add));
    buttons->addWidget (button ("Delete", page, [this, list, &entries] {
	const int at = list->currentRow ();

	if (at >= 0) {
	    holdIds ();
	    entries.erase (static_cast<size_t> (at));
	    refresh ();
	}
    }));
    left->addLayout (buttons);
    row->addLayout (left, 1);

    return list;
}

QWidget* AnimationGraphPage::buildParameters () {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* form = new QFormLayout;

    m_parameterList = listColumn (
	page, row, "Values that control animation blending", "Add blend parameter", [this] { addParameter (); },
	m_parameters
    );

    m_parameterName = new QLineEdit;
    m_parameterDefault = number (-1.0e6, 1.0e6);
    m_parameterMinimum = number (-1.0e6, 1.0e6);
    m_parameterMaximum = number (-1.0e6, 1.0e6);
    form->addRow ("Name", m_parameterName);
    form->addRow ("Default", m_parameterDefault);
    form->addRow ("Minimum", m_parameterMinimum);
    form->addRow ("Maximum", m_parameterMaximum);
    row->addLayout (form, 2);

    const auto edited = [this] {
	json* parameter = m_filling ? nullptr : currentParameter ();

	if (parameter == nullptr) {
	    return;
	}

	(*parameter)["name"] = m_parameterName->text ().toStdString ();
	enterNumber (*parameter, "default", m_parameterDefault, 0.0);
	enterNumber (*parameter, "minimum", m_parameterMinimum, 0.0);
	enterNumber (*parameter, "maximum", m_parameterMaximum, 1.0);
	changed ();
    };

    connect (m_parameterName, &QLineEdit::textEdited, this, edited);

    for (QDoubleSpinBox* box : { m_parameterDefault, m_parameterMinimum, m_parameterMaximum }) {
	connect (box, &QDoubleSpinBox::valueChanged, this, edited);
    }

    connect (m_parameterList, &QListWidget::currentRowChanged, this, [this] { showParameter (); });
    return page;
}

void AnimationGraphPage::addParameter () {
    m_parameters.push_back (
	{ { "id", nextId () },
	  { "name", freeName (m_parameters, "Parameter ") },
	  { "default", 0.0 },
	  { "minimum", 0.0 },
	  { "maximum", 1.0 } }
    );
    refresh ();
    m_parameterList->setCurrentRow (static_cast<int> (m_parameters.size ()) - 1);
}

void AnimationGraphPage::showParameter () {
    const json* parameter = currentParameter ();
    m_filling = true;

    for (QWidget* field : std::initializer_list<QWidget*> { m_parameterName, m_parameterDefault, m_parameterMinimum,
							    m_parameterMaximum }) {
	field->setEnabled (parameter != nullptr);
    }

    if (parameter != nullptr) {
	m_parameterName->setText (QString::fromStdString (textOf (*parameter, "name")));
	m_parameterDefault->setValue (numberField<double> (*parameter, "default", 0.0));
	m_parameterMinimum->setValue (numberField<double> (*parameter, "minimum", 0.0));
	m_parameterMaximum->setValue (numberField<double> (*parameter, "maximum", 1.0));
    }

    m_filling = false;
}

QWidget* AnimationGraphPage::buildBlends () {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* right = new QVBoxLayout;
    auto* form = new QFormLayout;

    m_blendList = listColumn (
	page, row, "Animations blended using shared parameters", "Add blend animation", [this] { addBlend (); },
	m_blends
    );

    m_blendName = new QLineEdit;
    m_blendType = new QComboBox;
    m_blendType->addItem ("1D blend", 0);
    m_blendType->addItem ("2D blend", 1);
    m_blendX = new QComboBox;
    m_blendY = new QComboBox;
    form->addRow ("Name", m_blendName);
    form->addRow ("Type", m_blendType);
    form->addRow ("Parameter X", m_blendX);
    form->addRow ("Parameter Y", m_blendY);
    right->addLayout (form);

    m_samples = new QTableWidget (0, 3);
    m_samples->setHorizontalHeaderLabels ({ "Animation", "X / threshold", "Y" });
    m_samples->horizontalHeader ()->setSectionResizeMode (0, QHeaderView::Stretch);
    m_plane = new BlendPlaneCanvas;
    m_planeTimer = new QTimer (this);
    m_planeTimer->setSingleShot (true);
    m_planeTimer->setInterval (60);
    connect (m_planeTimer, &QTimer::timeout, this, &AnimationGraphPage::changed);
    connect (m_plane, &BlendPlaneCanvas::moved, this, &AnimationGraphPage::moveSample);
    connect (m_plane, &BlendPlaneCanvas::dropped, this, &AnimationGraphPage::changed);
    connect (m_plane, &BlendPlaneCanvas::picked, this, [this] (int sample) { m_samples->setCurrentCell (sample, 1); });
    connect (m_plane, &BlendPlaneCanvas::valueDragged, this, [this] (int axis, double value) {
	const json* parameter = blendParameter (static_cast<size_t> (axis));

	if (parameter == nullptr) {
	    return;
	}

	const std::string id = textOf (*parameter, "id");
	const auto box = m_previewBoxes.find (id);

	if (box != m_previewBoxes.end ()) {
	    box->second->setValue (value);
	} else {
	    m_previewValues[id] = value;
	}
    });
    connect (m_samples, &QTableWidget::currentCellChanged, this, [this] (int row) { m_plane->setSelected (row); });
    right->addWidget (m_plane, 2);
    right->addWidget (m_samples, 1);

    auto* sampleButtons = new QHBoxLayout;
    sampleButtons->addWidget (button ("Add sample", page, [this] { addSample (); }));
    sampleButtons->addWidget (button ("Delete sample", page, [this] {
	json* blend = currentBlend ();
	const int at = m_samples->currentRow ();

	if (blend != nullptr && at >= 0 && static_cast<size_t> (at) < arrayOf (*blend, "samples").size ()) {
	    (*blend)["samples"].erase (static_cast<size_t> (at));
	    showSamples ();
	    changed ();
	}
    }));
    // the first sample is the one the others are timed by
    sampleButtons->addWidget (button ("Promote to timing master", page, [this] { promoteSample (); }));
    right->addLayout (sampleButtons);

    auto* play = new QHBoxLayout;
    auto* rootMotion = rootMotionButton ();

    m_blendPreviewButton = button ("Play", page, [this] {
	if (m_blendPreview) {
	    stopPreview ();
	} else {
	    startBlendPreview ();
	}
    });
    rootMotion->setToolTip ("Apply root motion in the blend animation preview");
    m_rootMotionButtons.push_back (rootMotion);
    connect (rootMotion, &QPushButton::toggled, this, &AnimationGraphPage::setRootMotion);
    m_blendPreviewState = new QLabel;
    m_blendPreviewState->setObjectName ("blendPreviewState");
    m_blendPreviewParameters = new QWidget;
    new QFormLayout (m_blendPreviewParameters);
    play->addWidget (m_blendPreviewButton);
    play->addWidget (rootMotion);
    play->addWidget (m_blendPreviewState, 1);
    right->addLayout (play);
    right->addWidget (m_blendPreviewParameters);
    row->addLayout (right, 2);

    const auto edited = [this] {
	json* blend = m_filling ? nullptr : currentBlend ();

	if (blend == nullptr) {
	    return;
	}

	const int type = m_blendType->currentData ().toInt ();
	const bool retyped = isPlane (*blend) != (type == 1);

	(*blend)["name"] = m_blendName->text ().toStdString ();
	(*blend)["type"] = type;

	if (retyped && type == 1) {
	    selectFirstOf (m_blendY);
	}

	const json& stored = listField (*blend, "parameters");
	json parameters = json::array ();

	for (const QComboBox* box : { m_blendX, m_blendY }) {
	    const size_t axis = parameters.size ();

	    if (axis <= static_cast<size_t> (type)) {
		parameters.push_back (
		    box->currentIndex () < 0 && axis < stored.size () ? stored[axis] : json (chosen (box))
		);
	    }
	}

	(*blend)["parameters"] = parameters;

	if (retyped) {
	    for (json& sample : arrayOf (*blend, "samples")) {
		if (type == 1) {
		    sample["x"] = numberField<double> (sample, "threshold", 0.0);
		    sample["y"] = 0.0;
		    sample.erase ("threshold");
		} else {
		    sample["threshold"] = numberField<double> (sample, "x", 0.0);
		    sample.erase ("x");
		    sample.erase ("y");
		}
	    }

	    showBlend ();
	}

	changed ();
    };

    connect (m_blendName, &QLineEdit::textEdited, this, edited);

    for (QComboBox* box : { m_blendType, m_blendX, m_blendY }) {
	connect (box, &QComboBox::currentIndexChanged, this, edited);
    }

    connect (m_blendList, &QListWidget::currentRowChanged, this, [this] {
	if (m_blendPreview) {
	    stopPreview ();
	}

	showBlend ();
    });
    connect (m_samples, &QTableWidget::cellChanged, this, [this] (int at, int column) {
	json* blend = m_filling ? nullptr : currentBlend ();

	if (blend == nullptr || column == 0 || static_cast<size_t> (at) >= arrayOf (*blend, "samples").size ()) {
	    return;
	}

	const bool plane = isPlane (*blend);

	if (!plane && column != 1) {
	    return;
	}

	json& sample = (*blend)["samples"][static_cast<size_t> (at)];
	const char* const key = !plane ? "threshold" : column == 1 ? "x" : "y";
	bool ok = false;
	const double value = m_samples->item (at, column)->text ().trimmed ().replace (',', '.').toDouble (&ok);

	ok = ok && std::isfinite (value);

	if (ok) {
	    sample[key] = value;
	}

	m_filling = true;
	m_samples->item (at, column)->setText (QString::number (numberField<double> (sample, key, 0.0)));
	m_filling = false;

	if (ok) {
	    changed ();
	}
    });
    return page;
}

const json* AnimationGraphPage::blendParameter (size_t axis) const {
    const json* blend = entryAt (m_blends, m_blendList);
    const json ids = blend != nullptr ? blend->value ("parameters", json::array ()) : json ();

    if (!ids.is_array () || axis >= ids.size ()) {
	return nullptr;
    }

    const std::string id = textOf (ids[axis]);
    const auto found
	= std::ranges::find_if (m_parameters, [&id] (const json& parameter) { return textOf (parameter, "id") == id; });

    return found != m_parameters.end () ? &*found : nullptr;
}

void AnimationGraphPage::addSample () {
    json* blend = currentBlend ();
    const auto sources = sourceList ();

    if (blend == nullptr || sources.empty ()) {
	return;
    }

    const json* x = blendParameter (0);
    const json* y = blendParameter (1);
    const json none;
    json& samples = arrayOf (*blend, "samples");
    json sample = { { "animation", std::to_string (sources.front ().first) } };

    if (isPlane (*blend)) {
	std::vector<WallpaperEngine::Editor::BlendPlace> taken;

	for (const json& other : samples) {
	    taken.emplace_back (numberField<double> (other, "x", 0.0), numberField<double> (other, "y", 0.0));
	}

	const auto place
	    = WallpaperEngine::Editor::freeBlendPlace (x != nullptr ? *x : none, y != nullptr ? *y : none, taken);

	sample["x"] = place.first;
	sample["y"] = place.second;
    } else {
	std::vector<double> taken;

	for (const json& other : samples) {
	    taken.push_back (numberField<double> (other, "threshold", 0.0));
	}

	sample["threshold"] = WallpaperEngine::Editor::freeThreshold (x != nullptr ? *x : none, taken);
    }

    samples.push_back (sample);
    showSamples ();
    m_samples->setCurrentCell (m_samples->rowCount () - 1, 1);
    changed ();
}

void AnimationGraphPage::moveSample (int sample, double x, double y) {
    json* blend = currentBlend ();

    if (blend == nullptr || static_cast<size_t> (sample) >= arrayOf (*blend, "samples").size ()) {
	return;
    }

    json& entry = (*blend)["samples"][static_cast<size_t> (sample)];
    const bool plane = isPlane (*blend);
    const bool filling = std::exchange (m_filling, true);

    entry[plane ? "x" : "threshold"] = x;
    m_samples->item (sample, 1)->setText (QString::number (x));

    if (plane) {
	entry["y"] = y;
	m_samples->item (sample, 2)->setText (QString::number (y));
    }

    m_filling = filling;

    m_planeTimer->start ();
}

void AnimationGraphPage::showPlane () {
    std::vector<BlendPlaneCanvas::Axis> axes;
    std::vector<BlendPlaneCanvas::Sample> samples;

    if (const json* shown = currentBlend ()) {
	const json& blend = *shown;
	const bool plane = isPlane (blend);
	const auto sources = sourceList ();

	for (size_t axis = 0; axis < (plane ? 2u : 1u); axis++) {
	    const json* found = blendParameter (axis);
	    const json parameter = found != nullptr ? *found : json ();
	    const auto range = WallpaperEngine::Editor::blendRange (parameter);
	    const auto kept = m_previewValues.find (textOf (parameter, "id"));

	    axes.push_back (
		{ range, found != nullptr ? nameOf (parameter, "New parameter") : QString ("Missing parameter"),
		  kept != m_previewValues.end () ? std::clamp (kept->second, range.minimum, range.maximum)
						 : WallpaperEngine::Editor::blendDefault (parameter) }
	    );
	}

	for (const json& sample : listField (blend, "samples")) {
	    const std::string id = textOf (sample, "animation");
	    const auto source = std::ranges::find_if (sources, [&id] (const auto& entry) {
		return std::to_string (entry.first) == id;
	    });

	    samples.push_back (
		{ numberField<double> (sample, plane ? "x" : "threshold", 0.0),
		  plane ? numberField<double> (sample, "y", 0.0) : 0.0,
		  source != sources.end () ? QString::fromStdString (source->second) : QString ("Missing animation") }
	    );
	}
    }

    m_plane->setSamples (std::move (axes), std::move (samples));
    m_plane->setSelected (m_samples->currentRow ());
}

// the compiler sorts the samples, so the mixed ones are found by their clip and place
void AnimationGraphPage::showMixed () {
    const json* blend = currentBlend ();
    std::set<int> active;

    if (blend != nullptr && m_preview != nullptr && m_blendPreview) {
	const json& samples = listField (*blend, "samples");
	const bool plane = isPlane (*blend);

	for (const auto& mixed : m_preview->mixed ()) {
	    int nearest = -1;
	    double least = 0.0;

	    for (size_t i = 0; i < samples.size (); i++) {
		const double away = std::hypot (
		    numberField<double> (samples[i], plane ? "x" : "threshold", 0.0) - mixed.x,
		    plane ? numberField<double> (samples[i], "y", 0.0) - mixed.y : 0.0
		);

		if (textOf (samples[i], "animation") == std::to_string (mixed.clip) && (nearest < 0 || away < least)) {
		    nearest = static_cast<int> (i);
		    least = away;
		}
	    }

	    if (nearest >= 0) {
		active.insert (nearest);
	    }
	}
    }

    m_plane->setActive (std::move (active));
}

void AnimationGraphPage::chooseBlendType (int type) { m_blendType->setCurrentIndex (type); }

void AnimationGraphPage::promoteSample () {
    json* blend = currentBlend ();
    const int at = m_samples->currentRow ();

    if (blend == nullptr || at <= 0 || static_cast<size_t> (at) >= arrayOf (*blend, "samples").size ()) {
	return;
    }

    json& samples = (*blend)["samples"];

    std::rotate (samples.begin (), samples.begin () + at, samples.begin () + at + 1);
    showSamples ();
    m_samples->setCurrentCell (0, 0);
    changed ();
}

void AnimationGraphPage::addBlend () {
    json blend = { { "id", nextId () },
		   { "name", freeName (m_blends, "Blend ") },
		   { "type", 0 },
		   { "parameters", json::array () },
		   { "samples", json::array () } };

    if (!m_parameters.empty ()) {
	blend["parameters"].push_back (textOf (m_parameters[0], "id"));
    }

    m_blends.push_back (blend);
    refresh ();
    m_blendList->setCurrentRow (static_cast<int> (m_blends.size ()) - 1);
}

void AnimationGraphPage::showBlend () {
    const json* blend = currentBlend ();
    m_filling = true;

    for (QWidget* field : std::initializer_list<QWidget*> { m_blendName, m_blendType, m_blendX, m_samples }) {
	field->setEnabled (blend != nullptr);
    }

    m_blendY->setEnabled (blend != nullptr && isPlane (*blend));

    if (blend != nullptr) {
	m_blendName->setText (QString::fromStdString (textOf (*blend, "name")));
	selectData (m_blendType, QString ());
	m_blendType->setCurrentIndex (isPlane (*blend) ? 1 : 0);

	const json& parameters = listField (*blend, "parameters");
	selectStored (m_blendX, !parameters.empty () ? QString::fromStdString (textOf (parameters[0])) : QString ());
	selectStored (m_blendY, parameters.size () > 1 ? QString::fromStdString (textOf (parameters[1])) : QString ());
    }

    m_filling = false;
    showSamples ();
}

void AnimationGraphPage::showSamples () {
    json* blend = currentBlend ();
    const auto sources = sourceList ();

    m_filling = true;
    m_samples->setRowCount (0);

    if (blend != nullptr) {
	const bool plane = isPlane (*blend);
	const json& samples = arrayOf (*blend, "samples");

	m_samples->setRowCount (static_cast<int> (samples.size ()));

	if (!samples.empty ()) {
	    auto* master = new QTableWidgetItem ("Master");

	    master->setToolTip ("Timing master: the other samples follow its length");
	    m_samples->setVerticalHeaderItem (0, master);
	}

	for (size_t k = 0; k < samples.size (); k++) {
	    const int at = static_cast<int> (k);
	    auto* animation = new QComboBox;

	    for (const auto& [id, name] : sources) {
		animation->addItem (QString::fromStdString (name), QString::number (id));
	    }

	    selectStored (animation, QString::fromStdString (textOf (samples[k], "animation")));
	    connect (animation, &QComboBox::currentIndexChanged, this, [this, animation, k] {
		json* owner = m_filling ? nullptr : currentBlend ();

		if (owner != nullptr && k < arrayOf (*owner, "samples").size ()) {
		    (*owner)["samples"][k]["animation"] = animation->currentData ().toString ().toStdString ();
		    changed ();
		}
	    });
	    m_samples->setCellWidget (at, 0, animation);
	    m_samples->setItem (
		at, 1,
		new QTableWidgetItem (
		    QString::number (numberField<double> (samples[k], plane ? "x" : "threshold", 0.0))
		)
	    );

	    auto* y = new QTableWidgetItem (
		plane ? QString::number (numberField<double> (samples[k], "y", 0.0)) : QString ()
	    );

	    if (!plane) {
		y->setFlags (Qt::NoItemFlags);
	    }

	    m_samples->setItem (at, 2, y);
	}
    }

    m_filling = false;
    showPlane ();
}

QWidget* AnimationGraphPage::buildMachines () {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* right = new QVBoxLayout;
    auto* form = new QFormLayout;

    m_machineList
	= listColumn (page, row, "State machines", "Create state machine", [this] { addMachine (); }, m_machines);

    m_machineName = new QLineEdit;
    m_defaultTarget = new QComboBox;
    m_defaultTarget->setObjectName ("defaultTarget");
    form->addRow ("Name", m_machineName);
    form->addRow ("Default target", m_defaultTarget);
    right->addLayout (form);

    auto* parts = new QTabWidget;
    parts->addTab (buildStates (), "States");
    parts->addTab (buildTransitions (), "Transitions");
    parts->addTab (buildTargets (), "Targets");

    auto* split = new QSplitter (Qt::Vertical);
    split->addWidget (buildGraph (parts));
    split->addWidget (parts);
    split->setStretchFactor (0, 3);
    split->setStretchFactor (1, 2);
    right->addWidget (split, 1);
    row->addLayout (right, 3);

    connect (m_machineName, &QLineEdit::textEdited, this, [this] {
	if (json* machine = m_filling ? nullptr : currentMachine ()) {
	    (*machine)["name"] = m_machineName->text ().toStdString ();
	    changed ();
	}
    });
    connect (m_defaultTarget, &QComboBox::currentIndexChanged, this, [this] {
	if (json* machine = m_filling ? nullptr : currentMachine ()) {
	    (*machine)["defaulttarget"] = m_defaultTarget->currentData ().toString ().toStdString ();
	    changed ();
	}
    });
    connect (m_machineList, &QListWidget::currentRowChanged, this, [this] {
	stopPreview ();
	showMachine ();
    });
    return page;
}

QWidget* AnimationGraphPage::buildGraph (QTabWidget* parts) {
    auto* page = new QWidget;
    auto* column = new QVBoxLayout (page);
    auto* tools = new QHBoxLayout;

    m_canvas = new StateMachineCanvas;
    m_canvas->setObjectName ("stateMachineCanvas");
    column->setContentsMargins (0, 0, 0, 0);
    tools->addWidget (button ("Arrange", page, [this] { m_canvas->arrange (); }));
    tools->addWidget (button ("Fit graph", page, [this] { m_canvas->fit (); }));
    tools->addStretch (1);
    column->addLayout (tools);
    column->addWidget (m_canvas, 1);
    column->addWidget (buildPreview ());

    connect (m_canvas, &StateMachineCanvas::statePicked, this, [this, parts] (int index) {
	parts->setCurrentIndex (0);
	m_stateList->setCurrentRow (index);
	m_canvas->setSelected (index, -1);
    });
    connect (m_canvas, &StateMachineCanvas::transitionPicked, this, [this, parts] (int index) {
	parts->setCurrentIndex (1);
	m_transitionList->setCurrentRow (index);
	m_canvas->setSelected (-1, index);
    });
    connect (m_canvas, &StateMachineCanvas::connected, this, &AnimationGraphPage::connectStates);
    connect (m_canvas, &StateMachineCanvas::layoutChanged, this, [this] {
	if (const json* machine = currentMachine ()) {
	    m_layouts[textOf (*machine, "id")] = m_canvas->nodes ();
	}
    });

    return page;
}

void AnimationGraphPage::connectStates (int from, int to, bool completion) {
    json* machine = currentMachine ();

    if (machine == nullptr) {
	return;
    }

    const json& states = arrayOf (*machine, "states");
    const json& targets = arrayOf (*machine, "targets");
    const std::string destination = textOf (states[static_cast<size_t> (to)], "id");
    json target;

    // a request goes to a target that enters the destination, the original assigns one there too
    if (!completion) {
	const auto entering = std::ranges::find_if (targets, [&destination] (const json& entry) {
	    return textOf (entry, "entrystate") == destination;
	});

	if (entering == targets.end ()) {
	    addTarget ();
	    arrayOf (*currentMachine (), "targets").back ()["entrystate"] = destination;
	    target = arrayOf (*currentMachine (), "targets").back ()["id"];
	} else {
	    target = (*entering)["id"];
	}
    }

    m_stateList->setCurrentRow (from);
    addTransition ();

    json& added = arrayOf (*currentMachine (), "transitions").back ();

    added["target"] = target;
    added["destination"] = destination;
    showMachine ();
    changed ();
}

void AnimationGraphPage::showGraph () {
    if (m_canvas == nullptr) {
	return;
    }

    const json* machine = currentMachine ();
    std::map<std::string, QString> sources;

    if (m_sources) {
	for (const auto& [id, name] : m_sources ()) {
	    sources[std::to_string (id)] = QString::fromStdString (name);
	}
    }

    for (const json& blend : m_blends) {
	sources[textOf (blend, "id")] = nameOf (blend, "Blend animation");
    }

    const auto known = machine != nullptr ? m_layouts.find (textOf (*machine, "id")) : m_layouts.end ();

    m_canvas->setMachine (
	machine != nullptr ? *machine : json::object (), known != m_layouts.end () ? known->second : json::array (),
	sources
    );
}

QWidget* AnimationGraphPage::buildPreview () {
    auto* page = new QWidget;
    auto* column = new QVBoxLayout (page);
    auto* play = new QHBoxLayout;
    auto* ask = new QHBoxLayout;
    auto* rootMotion = rootMotionButton ();

    column->setContentsMargins (0, 0, 0, 0);
    m_previewButton = button ("Play", page, [this] {
	if (m_preview == nullptr || m_blendPreview) {
	    startPreview ();
	} else {
	    stopPreview ();
	}
    });
    m_pauseButton = button ("Pause", page, [this] { setPaused (m_preview != nullptr && !m_preview->paused ()); });
    m_pauseButton->setToolTip ("Pause or resume the preview");
    m_restartButton = button ("Restart", page, [this] {
	if (m_preview != nullptr) {
	    m_preview->restart ();
	    beginTrace (m_preview->state ());
	    stepPreview (0.0f);
	}
    });
    m_restartButton->setToolTip ("Restart the preview from the initial target");
    rootMotion->setToolTip ("Apply root motion in the preview");
    m_rootMotionButtons.push_back (rootMotion);
    connect (rootMotion, &QPushButton::toggled, this, &AnimationGraphPage::setRootMotion);
    m_previewState = new QLabel;
    m_previewState->setObjectName ("machinePreviewState");
    play->addWidget (m_previewButton);
    play->addWidget (m_pauseButton);
    play->addWidget (m_restartButton);
    play->addWidget (rootMotion);
    play->addWidget (m_previewState, 1);

    m_initialTarget = new QComboBox;
    m_previewTarget = new QComboBox;
    m_requestButton = button ("Request", page, [this] { requestTarget (false); });
    m_requestButton->setToolTip ("Request this target, the transitions decide the way");
    m_forceButton = button ("Force", page, [this] { requestTarget (true); });
    m_forceButton->setToolTip ("Force this state immediately");
    m_routeButton = button ("Inspect route", page, [this] { inspectRoute (); });
    m_routeButton->setToolTip ("Show all possible routes without playback timing.");
    m_clearRouteButton = button ("Clear route", page, [this] { clearRoute (); });
    ask->addWidget (new QLabel ("Initial target"));
    ask->addWidget (m_initialTarget, 1);
    ask->addWidget (new QLabel ("Request target"));
    ask->addWidget (m_previewTarget, 1);
    ask->addWidget (m_requestButton);
    ask->addWidget (m_forceButton);
    ask->addWidget (m_routeButton);
    ask->addWidget (m_clearRouteButton);
    connect (m_initialTarget, &QComboBox::currentIndexChanged, this, [this] {
	if (!m_filling) {
	    clearRoute ();

	    if (m_preview != nullptr && !m_blendPreview) {
		startPreview ();
	    }
	}
    });

    m_previewQueue = new QLabel;
    m_previewQueue->setObjectName ("machinePreviewQueue");
    m_previewQueue->setWordWrap (true);
    m_previewParameters = new QWidget;
    new QFormLayout (m_previewParameters);
    column->addLayout (play);
    column->addLayout (ask);
    column->addWidget (m_previewQueue);
    column->addWidget (m_previewParameters);
    m_previewTimer = new QTimer (this);
    m_previewTimer->setInterval (16);
    stopPreview ();

    connect (m_previewTimer, &QTimer::timeout, this, [this] {
	stepPreview (static_cast<float> (m_previewClock.restart ()) / 1000.0f);
    });

    return page;
}

void AnimationGraphPage::fillPreviewTargets () {
    const json* machine = currentMachine ();
    const bool filling = std::exchange (m_filling, true);

    for (QComboBox* box : { m_initialTarget, m_previewTarget }) {
	const QVariant kept = box->currentData ();

	box->clear ();

	for (const json& target : machine != nullptr ? machine->value ("targets", json::array ()) : json::array ()) {
	    box->addItem (nameOf (target, "Unnamed"), QString::fromStdString (textOf (target, "id")));
	}

	const int same = box->findData (kept);

	if (same >= 0) {
	    box->setCurrentIndex (same);
	} else if (machine != nullptr) {
	    selectData (box, QString::fromStdString (textOf (*machine, "defaulttarget")));
	}
    }

    m_routeButton->setEnabled (m_previewTarget->count () > 0);
    m_filling = filling;
}

QString AnimationGraphPage::stateName (const std::string& id) const {
    if (const json* machine = entryAt (m_machines, m_machineList)) {
	for (const json& state : listField (*machine, "states")) {
	    if (textOf (state, "id") == id) {
		return nameOf (state, "Unnamed state");
	    }
	}
    }

    return QString::fromStdString (id);
}

void AnimationGraphPage::showPreviewParameters (QWidget* owner) {
    auto* form = static_cast<QFormLayout*> (owner->layout ());

    for (const auto& parameter : m_preview->parameters ()) {
	const auto kept = m_previewValues.find (parameter.id);
	const double start = kept != m_previewValues.end () ? kept->second : static_cast<double> (parameter.value);
	const double low = parameter.minimum, span = std::max (1e-9, static_cast<double> (parameter.maximum) - low);
	auto* row = new QWidget;
	auto* line = new QHBoxLayout (row);
	auto* slider = new QSlider (Qt::Horizontal);
	auto* value = number (parameter.minimum, parameter.maximum);

	slider->setRange (0, 1000);
	value->setSingleStep (span / 20.0);
	line->setContentsMargins (0, 0, 0, 0);
	line->addWidget (slider, 1);
	line->addWidget (value);
	form->addRow (QString::fromStdString (parameter.name), row);
	m_previewBoxes[parameter.id] = value;
	connect (slider, &QSlider::sliderMoved, value, [value, low, span] (int at) {
	    value->setValue (low + span * at / 1000.0);
	});
	connect (value, &QDoubleSpinBox::valueChanged, this, [this, slider, low, span, id = parameter.id] (double now) {
	    slider->setValue (static_cast<int> (std::lround ((now - low) / span * 1000.0)));
	    m_previewValues[id] = now;

	    for (size_t axis = 0; axis < 2; axis++) {
		if (const json* shown = blendParameter (axis); shown != nullptr && textOf (*shown, "id") == id) {
		    m_plane->setValue (axis, now);
		}
	    }

	    if (m_preview != nullptr) {
		m_preview->setParameter (id, static_cast<float> (now));
	    }
	});
	value->setValue (start);
	slider->setValue (static_cast<int> (std::lround ((value->value () - low) / span * 1000.0)));
	m_preview->setParameter (parameter.id, static_cast<float> (value->value ()));
    }
}

bool AnimationGraphPage::startPreview () {
    const json* machine = currentMachine ();

    stopPreview ();

    if (machine == nullptr || !previewSource) {
	return false;
    }

    auto preview = previewSource ();
    const std::string initial = m_initialTarget->currentData ().toString ().toStdString ();

    if (!preview->start (textOf (*machine, "id"), initial.empty () ? textOf (*machine, "defaulttarget") : initial)) {
	m_previewState->setText ("The compiler would leave this machine out, see the issues below");

	return false;
    }

    m_preview = std::move (preview);
    m_preview->setRootMotion (m_rootMotion);
    m_previewButton->setText ("Stop");
    clearRoute ();
    beginTrace (m_preview->state ());
    showPreviewParameters (m_previewParameters);

    for (QWidget* widget :
	 std::initializer_list<QWidget*> { m_requestButton, m_forceButton, m_pauseButton, m_restartButton }) {
	widget->setEnabled (true);
    }

    m_previewClock.start ();
    m_previewTimer->start ();
    stepPreview (0.0f);

    return true;
}

bool AnimationGraphPage::startBlendPreview () {
    const json* blend = currentBlend ();

    stopPreview ();

    if (blend == nullptr || !previewSource) {
	return false;
    }

    auto preview = previewSource ();

    if (!preview->startBlend (textOf (*blend, "id"))) {
	m_blendPreviewState->setText ("The compiler would leave this blend animation out, see the issues below");

	return false;
    }

    m_preview = std::move (preview);
    m_preview->setRootMotion (m_rootMotion);
    m_blendPreview = true;
    m_blendPreviewButton->setText ("Stop");
    showPreviewParameters (m_blendPreviewParameters);
    m_previewClock.start ();
    m_previewTimer->start ();
    stepPreview (0.0f);

    return true;
}

void AnimationGraphPage::stopPreview () {
    m_previewTimer->stop ();
    m_preview.reset ();
    m_previewBoxes.clear ();
    m_blendPreview = false;
    m_previewButton->setText ("Play");
    m_pauseButton->setText ("Pause");
    m_previewState->clear ();
    m_previewQueue->clear ();
    m_canvas->setLive ({});
    m_canvas->setWalked ({});
    m_canvas->setPending ({});

    for (QWidget* parameters : { m_previewParameters, m_blendPreviewParameters }) {
	auto* form = parameters != nullptr ? static_cast<QFormLayout*> (parameters->layout ()) : nullptr;

	while (form != nullptr && form->rowCount () > 0) {
	    form->removeRow (0);
	}
    }

    if (m_blendPreviewButton != nullptr) {
	m_blendPreviewButton->setText ("Play");
	m_blendPreviewState->clear ();
	showMixed ();
    }

    for (QWidget* widget :
	 std::initializer_list<QWidget*> { m_requestButton, m_forceButton, m_pauseButton, m_restartButton }) {
	widget->setEnabled (false);
    }
}

void AnimationGraphPage::setPaused (const bool on) {
    if (m_preview != nullptr) {
	m_preview->setPaused (on);
	m_pauseButton->setText (on ? "Resume" : "Pause");
    }
}

void AnimationGraphPage::setRootMotion (const bool on) {
    m_rootMotion = on;

    for (QPushButton* box : m_rootMotionButtons) {
	const QSignalBlocker blocker (box);

	box->setChecked (on);
    }

    if (m_preview != nullptr) {
	m_preview->setRootMotion (on);
    }
}

void AnimationGraphPage::beginTrace (const std::string& state) {
    static_cast<void> (m_preview->takeTrace ());
    m_trace.begin (state);
    m_walked = { { state }, {} };
    m_lastState = state;
}

void AnimationGraphPage::showPreviewStatus () {
    const auto status = m_preview->status ();
    const json& transitions = arrayOf (*currentMachine (), "transitions");

    for (const auto& entry : m_preview->takeTrace ()) {
	for (size_t at = 0; at < transitions.size () && !entry.transition.empty (); at++) {
	    if (textOf (transitions[at], "id") == entry.transition) {
		m_walked.steps.insert ({ at, m_lastState });
	    }
	}

	m_walked.states.insert (entry.state);
	m_trace.enter (entry.state);
	m_lastState = entry.state;
    }

    QStringList text { "Active state: " + stateName (status.state) };
    QStringList queue;

    if (status.requested) {
	QString target = QString::fromStdString (status.requestedTarget), timing;
	const int known = m_previewTarget->findData (target);

	for (const json& transition : transitions) {
	    if (textOf (transition, "id") == status.pendingTransition) {
		for (const auto& [flag, label] : ExitTimings) {
		    if (flag != 0 && flag == (intField (transition, "flags") & 31)) {
			timing = QString (", waiting: %1").arg (label);
		    }
		}
	    }
	}

	text << "requested " + (known >= 0 ? m_previewTarget->itemText (known) : target) + timing;
    }

    if (!status.outgoing.empty ()) {
	text << QString ("blending from %1, %2 %")
		    .arg (stateName (status.outgoing))
		    .arg (static_cast<int> (status.progress * 100.0f));
    }

    if (status.repetitions > 0) {
	text << QString ("%1 more repetitions").arg (status.repetitions);
    }

    text << (status.ended ? QString ("complete") : "frame " + QString::number (status.frame, 'f', 2));

    for (const std::string& state : m_trace.until (status.state)) {
	queue << stateName (state);
    }

    m_canvas->setLive (status.state);
    m_canvas->setWalked (m_walked);
    m_canvas->setPending (status.pendingTransition);
    m_previewState->setText (text.join (" \u00B7 "));
    m_previewQueue->setText ("Queue: " + queue.join (" -> "));
}

void AnimationGraphPage::stepPreview (float seconds) {
    if (m_preview == nullptr) {
	return;
    }

    m_preview->step (seconds);

    if (m_blendPreview) {
	const auto sources = sourceList ();
	QStringList mixed;

	for (const auto& [id, share] : m_preview->weights ()) {
	    const auto source = std::ranges::find (sources, id, &std::pair<uint32_t, std::string>::first);

	    mixed << QString ("%1 %2 %")
			 .arg (
			     source != sources.end () ? QString::fromStdString (source->second) : QString::number (id)
			 )
			 .arg (std::lround (share * 100.0f));
	}

	m_blendPreviewState->setText (
	    QString::number (m_preview->phase () * 100.0f, 'f', 1) + " % \u00B7 active samples: " + mixed.join (", ")
	);
	showMixed ();
    } else {
	showPreviewStatus ();
    }

    if (posed) {
	posed (m_preview->pose ());
    }
}

QString AnimationGraphPage::previewText () const {
    return (m_blendPreview ? m_blendPreviewState : m_previewQueue)->text ();
}

bool AnimationGraphPage::requestTarget (bool force) {
    if (m_preview == nullptr || m_blendPreview) {
	return false;
    }

    beginTrace (m_preview->state ());

    return m_preview->request (m_previewTarget->currentData ().toString ().toStdString (), force);
}

// the target that enters the state: the only one, or the one chosen if several do
bool AnimationGraphPage::requestState (const int index) {
    json* machine = currentMachine ();

    if (machine == nullptr || index < 0 || static_cast<size_t> (index) >= arrayOf (*machine, "states").size ()) {
	return false;
    }

    const std::string state = textOf ((*machine)["states"][static_cast<size_t> (index)], "id");
    std::vector<QString> entering;

    for (const json& target : arrayOf (*machine, "targets")) {
	if (textOf (target, "entrystate") == state) {
	    entering.push_back (QString::fromStdString (textOf (target, "id")));
	}
    }

    if (entering.size () == 1) {
	selectData (m_previewTarget, entering.front ());
    } else if (std::ranges::find (entering, m_previewTarget->currentData ().toString ()) == entering.end ()) {
	return false;
    }

    return requestTarget (false);
}

void AnimationGraphPage::forceState (const int index) {
    json* machine = currentMachine ();

    if (m_preview == nullptr || m_blendPreview || machine == nullptr || index < 0
	|| static_cast<size_t> (index) >= arrayOf (*machine, "states").size ()) {
	return;
    }

    m_preview->force (textOf ((*machine)["states"][static_cast<size_t> (index)], "id"));
    beginTrace (m_preview->state ());
    stepPreview (0.0f);
}

void AnimationGraphPage::inspectRoute () {
    const json* machine = currentMachine ();

    if (machine == nullptr) {
	return;
    }

    stopPreview ();

    const std::string target = m_previewTarget->currentData ().toString ().toStdString ();
    const std::string from = WallpaperEngine::Editor::graphEntryState (
	*machine, m_initialTarget->currentData ().toString ().toStdString ()
    );
    const auto route = WallpaperEngine::Editor::graphRoute (*machine, from, target);
    const std::string text = WallpaperEngine::Editor::graphRouteText (*machine, from, target);

    m_canvas->setRoute ({ route.states, route.steps });
    m_previewQueue->setText (
	text.empty () ? "The start state or target is missing." : "Route: " + QString::fromStdString (text)
    );
    m_clearRouteButton->setEnabled (true);
}

void AnimationGraphPage::clearRoute () {
    m_canvas->setRoute ({});
    m_clearRouteButton->setEnabled (false);

    if (m_preview == nullptr) {
	m_previewQueue->clear ();
    }
}

void AnimationGraphPage::choosePreviewTarget (int index) { m_previewTarget->setCurrentIndex (index); }

void AnimationGraphPage::hideEvent (QHideEvent* event) {
    stopPreview ();
    QWidget::hideEvent (event);
}

void AnimationGraphPage::addMachine () {
    // a machine starts with one state and the target that enters it
    const auto sources = sourceList ();
    const uint64_t first = std::stoull (nextId ());
    const std::string stateId = std::to_string (first + 1);
    const std::string targetId = std::to_string (first + 2);

    m_machines.push_back (
	{ { "id", std::to_string (first) },
	  { "name", freeName (m_machines, "State machine ") },
	  { "defaulttarget", targetId },
	  { "states", json::array () },
	  { "transitions", json::array () },
	  { "targets", json::array () } }
    );

    json& added = m_machines.back ();
    added["states"].push_back (
	newState (stateId, "State 1", sources.empty () ? "1" : std::to_string (sources.front ().first))
    );
    added["targets"].push_back ({ { "id", targetId }, { "name", "start" }, { "entrystate", stateId } });
    refresh ();
    m_machineList->setCurrentRow (static_cast<int> (m_machines.size ()) - 1);
}

void AnimationGraphPage::showMachine () {
    const json* machine = currentMachine ();
    m_filling = true;
    m_machineName->setEnabled (machine != nullptr);
    m_defaultTarget->setEnabled (machine != nullptr);

    if (machine != nullptr) {
	m_machineName->setText (QString::fromStdString (textOf (*machine, "name")));
    }

    m_filling = false;

    static const json none = json::array ();

    fillEntries (
	m_stateList, machine != nullptr && machine->contains ("states") ? (*machine)["states"] : none, "Unnamed state"
    );
    fillEntries (
	m_transitionList, machine != nullptr && machine->contains ("transitions") ? (*machine)["transitions"] : none,
	"Transition"
    );
    fillEntries (
	m_targetList, machine != nullptr && machine->contains ("targets") ? (*machine)["targets"] : none, "Unnamed"
    );
    fillChoices ();
    showState ();
    showTransition ();
    showTarget ();
    showGraph ();
    fillPreviewTargets ();
}

QWidget* AnimationGraphPage::buildStates () {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;

    m_stateList = new QListWidget;
    left->addWidget (m_stateList);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget (button ("Create state", page, [this] { addState (); }));
    buttons->addWidget (button ("Delete state", page, [this] { removeEntry (m_stateList, "states"); }));
    left->addLayout (buttons);

    auto* ask = new QHBoxLayout;
    auto* request = button ("Request", page, [this] { requestState (m_stateList->currentRow ()); });
    auto* force = button ("Force", page, [this] { forceState (m_stateList->currentRow ()); });

    request->setToolTip ("Request the target that enters this state in the preview");
    force->setToolTip ("Force this state immediately");
    ask->addWidget (request);
    ask->addWidget (force);
    left->addLayout (ask);
    row->addLayout (left, 1);

    m_stateName = new QLineEdit;
    m_stateKind = new QComboBox;
    m_stateKind->addItem ("Animation or clip", 0);
    m_stateKind->addItem ("Blend animation", 2);
    m_stateSource = new QComboBox;
    m_stateRate = number (0.0, 1000.0);
    m_stateMinimum = new QSpinBox;
    m_stateMaximum = new QSpinBox;
    m_stateMinimum->setRange (0, 1000000);
    m_stateMaximum->setRange (0, 1000000);
    m_stateResume = new QCheckBox ("Resume interrupted playback");
    m_stateResume->setToolTip ("Resume interrupted playback. Restart from the beginning after completion.");
    m_stateEntry = new QLineEdit;
    m_stateExit = new QLineEdit;
    m_stateEntry->setPlaceholderText ("event names, comma separated");
    m_stateExit->setPlaceholderText ("event names, comma separated");
    form->addRow ("Name", m_stateName);
    form->addRow ("Animation source", m_stateKind);
    form->addRow ("", m_stateSource);
    form->addRow ("Playback rate", m_stateRate);
    form->addRow ("Minimum additional repetitions", m_stateMinimum);
    form->addRow ("Maximum additional repetitions", m_stateMaximum);
    form->addRow ("", m_stateResume);
    form->addRow ("On enter", m_stateEntry);
    form->addRow ("On exit", m_stateExit);
    row->addLayout (form, 2);

    const auto edited = [this] {
	json* state = m_filling ? nullptr : currentEntry (m_stateList, "states");

	if (state == nullptr) {
	    return;
	}

	const int kind = m_stateKind->currentData ().toInt ();

	if (kind != (intField (*state, "flags") & 2)) {
	    (*state)["flags"] = (intField (*state, "flags") & 1) | kind;
	    (*state)["source"] = "";
	    fillChoices ();
	    selectFirstOf (m_stateSource);
	}

	(*state)["name"] = m_stateName->text ().toStdString ();
	enterChoice (*state, "source", m_stateSource);
	enterNumber (*state, "playbackrate", m_stateRate, 1.0);
	(*state)["minimumadditionalrepetitions"] = m_stateMinimum->value ();
	(*state)["maximumadditionalrepetitions"] = m_stateMaximum->value ();
	(*state)["flags"] = (m_stateResume->isChecked () ? 1 : 0) | kind;
	enterEvents (*state, "entryevents", m_stateEntry);
	enterEvents (*state, "exitevents", m_stateExit);
	changed ();
    };

    connect (m_stateName, &QLineEdit::textEdited, this, edited);
    connect (m_stateEntry, &QLineEdit::textEdited, this, edited);
    connect (m_stateExit, &QLineEdit::textEdited, this, edited);
    connect (m_stateKind, &QComboBox::currentIndexChanged, this, edited);
    connect (m_stateSource, &QComboBox::currentIndexChanged, this, edited);
    connect (m_stateRate, &QDoubleSpinBox::valueChanged, this, edited);
    connect (m_stateMinimum, &QSpinBox::valueChanged, this, edited);
    connect (m_stateMaximum, &QSpinBox::valueChanged, this, edited);
    connect (m_stateResume, &QCheckBox::toggled, this, edited);
    connect (m_stateList, &QListWidget::currentRowChanged, this, [this] { showState (); });
    return page;
}

void AnimationGraphPage::removeEntry (const QListWidget* list, const char* key) {
    json* machine = currentMachine ();
    const int at = list->currentRow ();

    if (machine != nullptr && at >= 0 && static_cast<size_t> (at) < arrayOf (*machine, key).size ()) {
	const std::string id = textOf ((*machine)[key][static_cast<size_t> (at)], "id");

	holdIds ();
	(*machine)[key].erase (static_cast<size_t> (at));

	if (list == m_stateList) {
	    dropState (*machine, id);
	} else if (list == m_targetList) {
	    dropTarget (*machine, id);
	}

	showMachine ();
	changed ();
    }
}

// what leads from or to a removed state or asks for a removed target goes with it, like in WE's editor
void AnimationGraphPage::dropState (json& machine, const std::string& id) {
    eraseFrom (arrayOf (machine, "transitions"), [&id] (json& transition) {
	json& sources = arrayOf (transition, "sources");

	eraseFrom (sources, [&id] (const json& source) { return textOf (source) == id; });

	return sources.empty () || textOf (transition, "destination") == id;
    });

    for (json& target : arrayOf (machine, "targets")) {
	if (textOf (target, "entrystate") == id) {
	    target["entrystate"] = "";
	}
    }

    if (const auto places = m_layouts.find (textOf (machine, "id"));
	places != m_layouts.end () && places->second.is_array ()) {
	eraseFrom (places->second, [&id] (const json& node) { return textOf (node, "state") == id; });
    }
}

void AnimationGraphPage::dropTarget (json& machine, const std::string& id) {
    eraseFrom (arrayOf (machine, "transitions"), [&id] (const json& transition) {
	return !id.empty () && textOf (transition, "target") == id;
    });

    if (textOf (machine, "defaulttarget") == id) {
	const json& targets = machine["targets"];

	machine["defaulttarget"] = targets.empty () ? std::string () : textOf (targets[0], "id");
    }
}

void AnimationGraphPage::addState () {
    json* machine = currentMachine ();
    const auto sources = sourceList ();

    if (machine == nullptr) {
	return;
    }

    json& states = arrayOf (*machine, "states");
    states.push_back (newState (
	nextId (), freeName (states, "State "), sources.empty () ? "1" : std::to_string (sources.front ().first)
    ));
    showMachine ();
    m_stateList->setCurrentRow (static_cast<int> (states.size ()) - 1);
    changed ();
}

void AnimationGraphPage::showState () {
    const json* state = currentEntry (m_stateList, "states");
    m_filling = true;

    for (QWidget* field :
	 std::initializer_list<QWidget*> { m_stateName, m_stateKind, m_stateSource, m_stateRate, m_stateMinimum,
					   m_stateMaximum, m_stateResume, m_stateEntry, m_stateExit }) {
	field->setEnabled (state != nullptr);
    }

    if (state != nullptr) {
	m_stateName->setText (QString::fromStdString (textOf (*state, "name")));
	selectFlag (m_stateKind, intField (*state, "flags") & 2);
	m_stateRate->setValue (numberField<double> (*state, "playbackrate", 1.0));
	m_stateMinimum->setValue (static_cast<int> (numberField<double> (*state, "minimumadditionalrepetitions", 0.0)));
	m_stateMaximum->setValue (static_cast<int> (numberField<double> (*state, "maximumadditionalrepetitions", 0.0)));
	m_stateResume->setChecked ((intField (*state, "flags") & 1) != 0);
	m_stateEntry->setText (eventsText (*state, "entryevents"));
	m_stateExit->setText (eventsText (*state, "exitevents"));
    }

    m_filling = false;
    fillChoices ();
}

QWidget* AnimationGraphPage::buildTransitions () {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;

    m_transitionList = new QListWidget;
    left->addWidget (m_transitionList);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget (button ("Add transition", page, [this] { addTransition (); }));
    buttons->addWidget (button ("Delete transition", page, [this] { removeEntry (m_transitionList, "transitions"); }));
    left->addLayout (buttons);
    row->addLayout (left, 1);

    m_transitionSources = new QListWidget;
    m_transitionSources->setMaximumHeight (110);
    m_transitionTarget = new QComboBox;
    m_transitionDestination = new QComboBox;
    m_transitionBlend = number (0.0, 1000.0, 3);
    m_transitionWeight = number (0.001, 1000.0, 3);
    m_transitionExit = flagCombo (ExitTimings);
    m_transitionMarker = new QLineEdit;
    m_transitionExitOffset = number (0.0, 100000.0, 3);
    m_transitionEasing = flagCombo (Easings);
    m_transitionStart = flagCombo (DestinationStarts);
    m_transitionStartOffset = number (0.0, 100000.0, 3);
    m_transitionConsume = new QCheckBox ("Consume the target request");
    m_transitionConsume->setToolTip (
	"Consume the target request when this transition is taken, marking it as fulfilled."
    );
    form->addRow ("Source states", m_transitionSources);
    form->addRow ("Request target", m_transitionTarget);
    form->addRow ("Destination", m_transitionDestination);
    form->addRow ("Blend duration", m_transitionBlend);
    form->addRow ("Weight", m_transitionWeight);
    form->addRow ("Exit timing", m_transitionExit);
    form->addRow ("Exit marker", m_transitionMarker);
    form->addRow ("Exit source time", m_transitionExitOffset);
    form->addRow ("Easing", m_transitionEasing);
    form->addRow ("Destination start", m_transitionStart);
    form->addRow ("Start offset", m_transitionStartOffset);
    form->addRow ("", m_transitionConsume);
    row->addLayout (form, 2);

    const auto edited = [this] {
	json* transition = m_filling ? nullptr : currentEntry (m_transitionList, "transitions");

	if (transition == nullptr) {
	    return;
	}

	json sources = json::array ();

	for (int k = 0; k < m_transitionSources->count (); k++) {
	    if (m_transitionSources->item (k)->checkState () == Qt::Checked) {
		sources.push_back (m_transitionSources->item (k)->data (Qt::UserRole).toString ().toStdString ());
	    }
	}

	const QString target = m_transitionTarget->currentData ().toString ();
	const bool gone = m_transitionTarget->currentIndex () < 0;
	const bool completion = !gone && target.isEmpty ();

	(*transition)["sources"] = sources;

	if (!gone) {
	    (*transition)["target"] = completion ? json () : json (target.toStdString ());
	}

	enterChoice (*transition, "destination", m_transitionDestination);
	enterNumber (*transition, "blendduration", m_transitionBlend, 0.0);
	enterNumber (*transition, "weight", m_transitionWeight, 1.0);
	(*transition)["exitmarker"] = m_transitionMarker->text ().toStdString ();
	enterNumber (*transition, "exitoffset", m_transitionExitOffset, 0.0);
	enterNumber (*transition, "destinationoffset", m_transitionStartOffset, 0.0);

	// a completion transition has no exit timing and no request to consume
	const int exit = completion ? 0 : m_transitionExit->currentData ().toInt ();
	const int consume = !completion && m_transitionConsume->isChecked () ? ConsumeRequest : 0;
	(*transition)["flags"]
	    = exit | m_transitionEasing->currentData ().toInt () | m_transitionStart->currentData ().toInt () | consume;

	m_transitionExit->setEnabled (!completion);
	m_transitionConsume->setEnabled (!completion);
	changed ();
    };

    connect (m_transitionSources, &QListWidget::itemChanged, this, edited);
    connect (m_transitionMarker, &QLineEdit::textEdited, this, edited);

    for (QComboBox* box :
	 { m_transitionTarget, m_transitionDestination, m_transitionExit, m_transitionEasing, m_transitionStart }) {
	connect (box, &QComboBox::currentIndexChanged, this, edited);
    }

    for (QDoubleSpinBox* box :
	 { m_transitionBlend, m_transitionWeight, m_transitionExitOffset, m_transitionStartOffset }) {
	connect (box, &QDoubleSpinBox::valueChanged, this, edited);
    }

    connect (m_transitionConsume, &QCheckBox::toggled, this, edited);
    connect (m_transitionList, &QListWidget::currentRowChanged, this, [this] { showTransition (); });
    return page;
}

void AnimationGraphPage::addTransition () {
    json* machine = currentMachine ();

    if (machine == nullptr || arrayOf (*machine, "states").empty ()) {
	return;
    }

    const json& states = (*machine)["states"];
    const int selected = std::max (0, m_stateList->currentRow ());
    const std::string from = textOf (states[std::min (static_cast<size_t> (selected), states.size () - 1)], "id");
    const std::string to
	= textOf (states[states.size () > 1 ? (static_cast<size_t> (selected) + 1) % states.size () : 0], "id");
    json& transitions = arrayOf (*machine, "transitions");

    transitions.push_back (
	{ { "id", nextId () },
	  { "name", "Transition " + std::to_string (transitions.size () + 1) },
	  { "sources", json::array ({ from }) },
	  { "target", json () },
	  { "destination", to },
	  { "blendduration", 0.3 },
	  { "weight", 1.0 },
	  { "flags", 0 },
	  { "exitoffset", 0.0 },
	  { "exitmarker", "" },
	  { "destinationoffset", 0.0 } }
    );
    showMachine ();
    m_transitionList->setCurrentRow (static_cast<int> (transitions.size ()) - 1);
    changed ();
}

void AnimationGraphPage::showTransition () {
    const json* transition = currentEntry (m_transitionList, "transitions");
    const json* machine = currentMachine ();
    m_filling = true;

    for (QWidget* field : std::initializer_list<QWidget*> {
	     m_transitionSources, m_transitionTarget, m_transitionDestination, m_transitionBlend, m_transitionWeight,
	     m_transitionExit, m_transitionMarker, m_transitionExitOffset, m_transitionEasing, m_transitionStart,
	     m_transitionStartOffset, m_transitionConsume }) {
	field->setEnabled (transition != nullptr);
    }

    m_transitionSources->clear ();

    if (transition != nullptr && machine != nullptr) {
	std::set<std::string> chosen;

	for (const json& source : listField (*transition, "sources")) {
	    chosen.insert (textOf (source));
	}

	for (const json& state : listField (*machine, "states")) {
	    auto* item = new QListWidgetItem (nameOf (state, "Unnamed state"));
	    const std::string id = textOf (state, "id");

	    item->setData (Qt::UserRole, QString::fromStdString (id));
	    item->setFlags (Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
	    item->setCheckState (chosen.contains (id) ? Qt::Checked : Qt::Unchecked);
	    m_transitionSources->addItem (item);
	}

	const int flags = intField (*transition, "flags");
	const bool completion = !transition->contains ("target") || (*transition)["target"].is_null ();

	selectStored (
	    m_transitionTarget, completion ? QString () : QString::fromStdString (textOf (*transition, "target"))
	);
	selectStored (m_transitionDestination, QString::fromStdString (textOf (*transition, "destination")));
	m_transitionBlend->setValue (numberField<double> (*transition, "blendduration", 0.0));
	m_transitionWeight->setValue (numberField<double> (*transition, "weight", 1.0));
	selectFlag (m_transitionExit, flags & 0x1F);
	m_transitionMarker->setText (QString::fromStdString (textOf (*transition, "exitmarker")));
	m_transitionExitOffset->setValue (numberField<double> (*transition, "exitoffset", 0.0));
	selectFlag (m_transitionEasing, flags & 0xE0);
	selectFlag (m_transitionStart, flags & 0xF00);
	m_transitionStartOffset->setValue (numberField<double> (*transition, "destinationoffset", 0.0));
	m_transitionConsume->setChecked ((flags & ConsumeRequest) != 0);
	m_transitionExit->setEnabled (!completion);
	m_transitionConsume->setEnabled (!completion);
    }

    m_filling = false;
}

QWidget* AnimationGraphPage::buildTargets () {
    auto* page = new QWidget;
    auto* row = new QHBoxLayout (page);
    auto* left = new QVBoxLayout;
    auto* form = new QFormLayout;

    left->addWidget (new QLabel ("Targets are named requests. Each has an entry state for starting playback."));
    m_targetList = new QListWidget;
    left->addWidget (m_targetList);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget (button ("Create target", page, [this] { addTarget (); }));
    buttons->addWidget (button ("Delete target", page, [this] { removeEntry (m_targetList, "targets"); }));
    left->addLayout (buttons);

    auto* focus = button ("Focus request routes", page, [this] {
	const json* target = currentEntry (m_targetList, "targets");

	m_canvas->focusTarget (target != nullptr ? textOf (*target, "id") : std::string ());
    });

    focus->setToolTip ("Dim every state and transition a request for this target does not use, again to show all");
    left->addWidget (focus);
    row->addLayout (left, 1);

    m_targetName = new QLineEdit;
    m_targetEntry = new QComboBox;
    form->addRow ("Name", m_targetName);
    form->addRow ("Entry state", m_targetEntry);
    row->addLayout (form, 2);

    const auto edited = [this] {
	json* target = m_filling ? nullptr : currentEntry (m_targetList, "targets");

	if (target != nullptr) {
	    (*target)["name"] = m_targetName->text ().toStdString ();
	    enterChoice (*target, "entrystate", m_targetEntry);
	    changed ();
	}
    };

    connect (m_targetName, &QLineEdit::textEdited, this, edited);
    connect (m_targetEntry, &QComboBox::currentIndexChanged, this, edited);
    connect (m_targetList, &QListWidget::currentRowChanged, this, [this] { showTarget (); });
    return page;
}

void AnimationGraphPage::addTarget () {
    json* machine = currentMachine ();

    if (machine == nullptr || arrayOf (*machine, "states").empty ()) {
	return;
    }

    json& targets = arrayOf (*machine, "targets");
    targets.push_back (
	{ { "id", nextId () },
	  { "name", freeName (targets, "target ") },
	  { "entrystate", textOf ((*machine)["states"][0], "id") } }
    );
    showMachine ();
    m_targetList->setCurrentRow (static_cast<int> (targets.size ()) - 1);
    changed ();
}

void AnimationGraphPage::showTarget () {
    const json* target = currentEntry (m_targetList, "targets");
    m_filling = true;
    m_targetName->setEnabled (target != nullptr);
    m_targetEntry->setEnabled (target != nullptr);

    if (target != nullptr) {
	m_targetName->setText (QString::fromStdString (textOf (*target, "name")));
	selectStored (m_targetEntry, QString::fromStdString (textOf (*target, "entrystate")));
    }

    m_filling = false;
}

void AnimationGraphPage::fillChoices () {
    const bool filling = m_filling;
    m_filling = true;

    const auto refill
	= [] (QComboBox* box, const std::vector<std::pair<QString, QString>>& choices, const QString& keep) {
	      const QSignalBlocker blocker (box);

	      box->clear ();

	      for (const auto& [label, data] : choices) {
		  box->addItem (label, data);
	      }

	      selectStored (box, keep);
	  };

    std::vector<std::pair<QString, QString>> parameters;

    for (const json& parameter : m_parameters) {
	parameters.emplace_back (
	    nameOf (parameter, "New parameter"), QString::fromStdString (textOf (parameter, "id"))
	);
    }

    refill (m_blendX, parameters, m_blendX->currentData ().toString ());
    refill (m_blendY, parameters, m_blendY->currentData ().toString ());

    const json* machine = currentMachine ();
    std::vector<std::pair<QString, QString>> states;
    std::vector<std::pair<QString, QString>> targets;

    if (machine != nullptr) {
	for (const json& state : listField (*machine, "states")) {
	    states.emplace_back (nameOf (state, "Unnamed state"), QString::fromStdString (textOf (state, "id")));
	}

	for (const json& target : listField (*machine, "targets")) {
	    targets.emplace_back (nameOf (target, "Unnamed"), QString::fromStdString (textOf (target, "id")));
	}
    }

    refill (
	m_defaultTarget, targets,
	machine != nullptr ? QString::fromStdString (textOf (*machine, "defaulttarget")) : QString ()
    );
    refill (m_targetEntry, states, m_targetEntry->currentData ().toString ());
    refill (m_transitionDestination, states, m_transitionDestination->currentData ().toString ());

    const json* transition = currentEntry (m_transitionList, "transitions");
    auto requests = targets;
    requests.insert (requests.begin (), { "Completion transition", QString () });
    refill (
	m_transitionTarget, requests,
	transition != nullptr ? QString::fromStdString (textOf (*transition, "target")) : QString ()
    );

    const json* state = currentEntry (m_stateList, "states");
    std::vector<std::pair<QString, QString>> sources;

    if (state != nullptr && (intField (*state, "flags") & 2) != 0) {
	for (const json& blend : m_blends) {
	    sources.emplace_back (nameOf (blend, "Blend animation"), QString::fromStdString (textOf (blend, "id")));
	}
    } else if (m_sources) {
	for (const auto& [id, name] : m_sources ()) {
	    sources.emplace_back (QString::fromStdString (name), QString::number (id));
	}
    }

    refill (m_stateSource, sources, state != nullptr ? QString::fromStdString (textOf (*state, "source")) : QString ());
    m_filling = filling;
}

void AnimationGraphPage::refresh () {
    fillEntries (m_parameterList, m_parameters, "New parameter");
    fillEntries (m_blendList, m_blends, "Blend animation");
    fillEntries (m_machineList, m_machines, "Unnamed machine");
    fillChoices ();
    showParameter ();
    showBlend ();
    showMachine ();
    changed ();
}

void AnimationGraphPage::relabel () {
    const auto rename = [] (QListWidget* list, const json& entries, const char* fallback) {
	for (int k = 0; k < list->count () && static_cast<size_t> (k) < entries.size (); k++) {
	    list->item (k)->setText (nameOf (entries[static_cast<size_t> (k)], fallback));
	}
    };

    rename (m_parameterList, m_parameters, "New parameter");
    rename (m_blendList, m_blends, "Blend animation");
    rename (m_machineList, m_machines, "Unnamed machine");

    if (const json* machine = currentMachine ()) {
	rename (m_stateList, listField (*machine, "states"), "Unnamed state");
	rename (m_transitionList, listField (*machine, "transitions"), "Transition");
	rename (m_targetList, listField (*machine, "targets"), "Unnamed");
    }

    const bool filling = std::exchange (m_filling, true);

    for (int k = 0; k < m_transitionSources->count (); k++) {
	QListWidgetItem* item = m_transitionSources->item (k);

	item->setText (stateName (item->data (Qt::UserRole).toString ().toStdString ()));
    }

    fillChoices ();
    m_filling = filling;
}

void AnimationGraphPage::changed () {
    const bool blend = m_blendPreview;
    const std::string state = m_preview != nullptr && !blend ? m_preview->state () : std::string ();

    m_planeTimer->stop ();
    relabel ();
    stopPreview ();
    showPlane ();
    showGraph ();
    fillPreviewTargets ();
    clearRoute ();

    if (blend) {
	startBlendPreview ();
    } else if (!state.empty () && startPreview () && m_preview->state () != state) {
	m_preview->force (state);
	beginTrace (m_preview->state ());
    }

    const auto found = issues ();
    QStringList lines;

    for (const std::string& line : found) {
	lines << QString::fromStdString (line);
    }

    m_issues->setText (
	lines.isEmpty ()
	    ? QString ()
	    : (found.size () == 1 ? "1 issue: " : QString::number (found.size ()) + " issues: ") + lines.join ("  ·  ")
    );
}

std::vector<std::string> AnimationGraphPage::issues () const {
    std::vector<std::string> out;
    std::set<std::string> names;
    std::map<std::string, std::pair<double, double>> ranges;
    std::set<std::string> sourceIds;
    const auto checkName
	= [&out] (
	      std::set<std::string>& seen, const std::string& name, const std::string& missing, const std::string& twice
	  ) {
	      if (name.empty ()) {
		  out.push_back (missing);
	      } else if (!seen.insert (name).second) {
		  out.push_back (twice);
	      }
	  };

    struct Playable {
	double duration = 0.0;
	std::set<std::string> markers;
    };
    std::map<std::string, Playable> clipsById;
    std::map<std::string, Playable> blendsById;

    if (clips) {
	for (const auto& clip : clips ()) {
	    clipsById[std::to_string (clip.id)]
		= { static_cast<float> (clip.length) / clip.fps, WallpaperEngine::Editor::markerNames (clip) };
	}
    }

    if (m_sources) {
	for (const auto& [id, name] : m_sources ()) {
	    sourceIds.insert (std::to_string (id));
	}
    }

    for (const json& parameter : m_parameters) {
	const std::string name = trimmedName (parameter);
	const auto low = numberField<double> (parameter, "minimum", 0.0);
	const auto high = numberField<double> (parameter, "maximum", 1.0);
	const auto value = numberField<double> (parameter, "default", 0.0);

	checkName (names, name, "The blend parameter needs a name.", "Blend parameter names must be unique.");

	if (!(low < high)) {
	    out.emplace_back ("The maximum must be greater than the minimum (" + name + ").");
	} else if (value < low || value > high) {
	    out.emplace_back ("The default value must be inside the parameter range (" + name + ").");
	}

	ranges[textOf (parameter, "id")] = { low, high };
    }

    std::set<std::string> blendIds;
    std::set<std::string> blendNames;

    for (const json& blend : m_blends) {
	const std::string name = trimmedName (blend);
	const bool plane = isPlane (blend);
	const json& parameters = listField (blend, "parameters");
	const json& samples = listField (blend, "samples");

	blendIds.insert (textOf (blend, "id"));

	checkName (blendNames, name, "The blend animation needs a name.", "Blend animation names must be unique.");

	if (samples.is_array () && !samples.empty ()) {
	    if (const auto first = clipsById.find (textOf (samples[0], "animation")); first != clipsById.end ()) {
		blendsById[textOf (blend, "id")] = first->second;
	    }
	}

	std::vector<std::string> axes;

	for (const json& parameter : parameters) {
	    axes.push_back (textOf (parameter));
	}

	if (axes.size () != (plane ? 2u : 1u)
	    || std::ranges::any_of (axes, [&ranges] (const std::string& id) { return !ranges.contains (id); })) {
	    out.emplace_back ("Select a parameter for each blend axis (" + name + ").");
	    continue;
	}

	if (plane && axes[0] == axes[1]) {
	    out.emplace_back ("A 2D blend must use two different parameters (" + name + ").");
	}

	if (samples.empty () || (plane && samples.size () < 3)) {
	    out.emplace_back (
		plane ? "A 2D blend requires at least three samples (" + name + ")."
		      : "The blend animation requires at least one sample (" + name + ")."
	    );
	}

	std::set<std::pair<double, double>> places;

	for (const json& sample : samples) {
	    const auto x = numberField<double> (sample, plane ? "x" : "threshold", 0.0);
	    const double y = plane ? numberField<double> (sample, "y", 0.0) : 0.0;

	    if (!sourceIds.empty () && !sourceIds.contains (textOf (sample, "animation"))) {
		out.emplace_back ("Every sample must reference an available animation or clip (" + name + ").");
	    }

	    if (!places.insert ({ x, y }).second) {
		out.emplace_back ("Every sample needs a unique position (" + name + ").");
	    }

	    if (x < ranges[axes[0]].first || x > ranges[axes[0]].second
		|| (plane && (y < ranges[axes[1]].first || y > ranges[axes[1]].second))) {
		out.emplace_back ("Every sample must be inside its parameter range (" + name + ").");
	    }
	}
    }

    std::set<std::string> machineNames;

    for (const json& machine : m_machines) {
	const std::string name = trimmedName (machine);
	const json& states = listField (machine, "states");
	const json& targets = listField (machine, "targets");
	std::set<std::string> stateIds;
	std::set<std::string> targetIds;
	std::set<std::string> stateNames;
	std::set<std::string> targetNames;
	std::map<std::string, const Playable*> played;

	checkName (machineNames, name, "A machine name is required.", "The machine name is duplicated (" + name + ").");

	if (states.empty ()) {
	    out.emplace_back ("At least one state is required (" + name + ").");
	}

	if (targets.empty ()) {
	    out.emplace_back ("At least one target is required (" + name + ").");
	}

	for (const json& state : states) {
	    const bool blend = (intField (state, "flags") & 2) != 0;
	    const std::string source = textOf (state, "source");

	    const auto& playable = blend ? blendsById : clipsById;

	    stateIds.insert (textOf (state, "id"));

	    if (const auto found = playable.find (source); found != playable.end ()) {
		played[textOf (state, "id")] = &found->second;
	    }

	    const std::string stateName = trimmedName (state);

	    checkName (
		stateNames, stateName, "A state name is required (" + name + ").",
		"The state name is duplicated (" + stateName + ")."
	    );

	    if ((blend && !blendIds.contains (source))
		|| (!blend && !sourceIds.empty () && !sourceIds.contains (source))) {
		out.emplace_back (
		    "The animation source is missing or cannot be played (" + textOf (state, "name") + ")."
		);
	    }

	    if (!(numberField<double> (state, "playbackrate", 1.0) > 0.0)) {
		out.emplace_back ("Enter a playback rate greater than 0 (" + textOf (state, "name") + ").");
	    }

	    if (numberField<double> (state, "maximumadditionalrepetitions", 0.0)
		< numberField<double> (state, "minimumadditionalrepetitions", 0.0)) {
		out.emplace_back (
		    "Maximum repetitions must not be below the minimum (" + textOf (state, "name") + ")."
		);
	    }
	}

	for (const json& target : targets) {
	    targetIds.insert (textOf (target, "id"));

	    const std::string targetName = trimmedName (target);

	    checkName (
		targetNames, targetName, "A target name is required (" + name + ").",
		"The target name is duplicated (" + targetName + ")."
	    );

	    if (!stateIds.contains (textOf (target, "entrystate"))) {
		out.emplace_back ("The entry state is missing (" + textOf (target, "name") + ").");
	    }
	}

	if (!targets.empty () && !targetIds.contains (textOf (machine, "defaulttarget"))) {
	    out.emplace_back ("The default target is missing (" + name + ").");
	}

	for (const json& transition : listField (machine, "transitions")) {
	    const json& sources = listField (transition, "sources");
	    const bool completion = !transition.contains ("target") || transition["target"].is_null ();
	    const int flags = intField (transition, "flags");
	    const std::string label = textOf (transition, "name").empty () ? "transition " + textOf (transition, "id")
									   : textOf (transition, "name");

	    if (sources.empty ()) {
		out.emplace_back ("At least one source state is required (" + label + ").");
	    } else if (completion && sources.size () != 1) {
		out.emplace_back ("A completion transition must have exactly one source state (" + label + ").");
	    }

	    if (!stateIds.contains (textOf (transition, "destination"))) {
		out.emplace_back ("The destination state is missing (" + label + ").");
	    }

	    if (!completion && !targetIds.contains (textOf (transition, "target"))) {
		out.emplace_back ("The requested target is missing (" + label + ").");
	    }

	    const int timing = flags & 0x1F;
	    const std::string marker = textOf (transition, "exitmarker");
	    const auto destination = played.find (textOf (transition, "destination"));
	    bool common = true;
	    bool named = timing != 8 || !marker.empty ();
	    bool inside = true;
	    std::set<std::string> attached;

	    for (const json& from : sources) {
		const std::string id = textOf (from);
		const auto source = played.find (id);

		if (!stateIds.contains (id)) {
		    out.emplace_back ("A source state is missing (" + label + ").");
		}

		if (!attached.insert (id).second) {
		    out.emplace_back ("A source state is attached more than once (" + label + ").");
		}

		if (source == played.end ()) {
		    continue;
		}

		const Playable& clip = *source->second;

		if (timing == 4 && destination != played.end ()) {
		    common = common && std::ranges::any_of (clip.markers, [&destination] (const std::string& entry) {
				 return destination->second->markers.contains (entry);
			     });
		} else if (timing == 8) {
		    named = named && clip.markers.contains (marker);
		} else if (timing == 16) {
		    const auto exit = numberField<double> (transition, "exitoffset", 0.0);
		    inside = inside && exit >= 0.0 && exit <= clip.duration;
		}
	    }

	    if (!common) {
		out.emplace_back (
		    "Each source animation must share at least one synchronization marker with the destination ("
		    + label + ")."
		);
	    }

	    if (!named) {
		out.emplace_back ("The selected marker must exist in every source animation (" + label + ").");
	    }

	    if (!inside) {
		out.emplace_back (
		    "Source time must be between 0 and the end of every source animation (" + label + ")."
		);
	    }

	    const auto offset = numberField<double> (transition, "destinationoffset", 0.0);

	    if ((flags & 0xF00) == 0x200 && (offset < 0.0 || offset > 1.0)) {
		out.emplace_back (
		    "Enter a start time of 0 or more, or a normalized offset between 0 and 1 (" + label + ")."
		);
	    }
	}
    }

    return out;
}
}
