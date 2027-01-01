#include "CameraPathDialog.h"

#include "AnimationEventsDialog.h"
#include "EditorHelpers.h"
#include "WallpaperEngine/Editor/AssetJson.h"

#include <algorithm>
#include <set>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

using WallpaperEngine::Editor::boolField;
using WallpaperEngine::Editor::hasBoolean;
using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::numberField;
using WallpaperEngine::Editor::stringField;

namespace Editor {
using nlohmann::json;

namespace {
    constexpr int COLUMNS = 12;
    constexpr int VALUES = COLUMNS - 1;

    const char* const CURVE_NAMES[VALUES][2]
	= { { "eye", "c0" },    { "eye", "c1" },    { "eye", "c2" }, { "center", "c0" },
	    { "center", "c1" }, { "center", "c2" }, { "up", "c0" },  { "up", "c1" },
	    { "up", "c2" },     { "zoom", "" },     { "fov", "" } };

    const json* curveOf (const json& path, int value) {
	const char* group = CURVE_NAMES[value][0];
	const char* component = CURVE_NAMES[value][1];

	if (!path.contains (group)) {
	    return nullptr;
	}

	const json& holder = path[group];

	if (component[0] == 0) {
	    return holder.is_array () ? &holder : nullptr;
	}

	return holder.is_object () && holder.contains (component) && holder[component].is_array () ? &holder[component]
												   : nullptr;
    }

    double sample (const json& curve, int frame, double fallback) {
	const json* before = nullptr;
	const json* after = nullptr;

	for (const auto& key : curve) {
	    if (!hasNumber (key, "frame") || !key.contains ("value") || !key["value"].is_number ()) {
		continue;
	    }

	    const double at = key["frame"].get<double> ();

	    if (at <= frame && (before == nullptr || at >= (*before)["frame"].get<double> ())) {
		before = &key;
	    }

	    if (at >= frame && (after == nullptr || at <= (*after)["frame"].get<double> ())) {
		after = &key;
	    }
	}

	if (before == nullptr) {
	    return after == nullptr ? fallback : (*after)["value"].get<double> ();
	}

	if (after == nullptr || before == after) {
	    return (*before)["value"].get<double> ();
	}

	const double a = (*before)["frame"].get<double> ();
	const double b = (*after)["frame"].get<double> ();

	return b > a ? (*before)["value"].get<double> ()
		+ ((*after)["value"].get<double> () - (*before)["value"].get<double> ()) * (frame - a) / (b - a)
		     : (*before)["value"].get<double> ();
    }

    std::set<int> framesOf (const json& path) {
	std::set<int> frames;

	for (int value = 0; value < VALUES; value++) {
	    if (const json* curve = curveOf (path, value)) {
		for (const auto& key : *curve) {
		    if (hasNumber (key, "frame")) {
			frames.insert (static_cast<int> (key["frame"].get<double> ()));
		    }
		}
	    }
	}

	return frames;
    }

    const double DEFAULTS[VALUES] = { 960, 540, 500, 960, 540, 0, 0, 1, 0, 1, 50 };

    // the text a cell had when the path was shown, and the frame its row's keys have in the file
    constexpr int SHOWN = Qt::UserRole;
    constexpr int KEY_FRAME = Qt::UserRole + 1;

    const json* keyAt (const json& curve, int frame) {
	for (const json& key : curve) {
	    if (hasNumber (key, "frame") && static_cast<int> (key["frame"].get<double> ()) == frame) {
		return &key;
	    }
	}

	return nullptr;
    }

    json optionsOf (const json& path) {
	return path.contains ("options") && path["options"].is_object () ? path["options"] : json::object ();
    }

    bool visibleOf (const json& path) { return !hasBoolean (path, "visible") || path["visible"].get<bool> (); }
}

size_t CameraPathDialog::keyCount (const json& path) { return framesOf (path).size (); }

json CameraPathDialog::newPath (
    const std::string& name, const std::vector<double>& eye, const std::vector<double>& centre, double seconds
) {
    const int last = static_cast<int> (seconds * 30.0);
    const double values[VALUES] = { eye[0], eye[1], eye[2], centre[0], centre[1], centre[2], 0, 1, 0, 1, 50 };
    json path = { { "name", name },
		  { "options", { { "fps", 30.0 }, { "length", last }, { "mode", "loop" }, { "wraploop", true } } },
		  { "visible", true } };

    for (int value = 0; value < VALUES; value++) {
	const json keys = json::array (
	    { { { "frame", 0 }, { "value", values[value] } }, { { "frame", last }, { "value", values[value] } } }
	);
	const std::string group = CURVE_NAMES[value][0];
	const std::string component = CURVE_NAMES[value][1];

	if (component.empty ()) {
	    path[group] = keys;
	} else {
	    path[group][component] = keys;
	}
    }

    return path;
}

void CameraPathDialog::relabelPaths () {
    m_paths->clear ();

    for (const auto& path : m_file["paths"]) {
	const std::string name = stringField (path, "name");

	m_paths->addItem (
	    name.empty () ? QString ("Path %1").arg (m_paths->count () + 1) : QString::fromStdString (name)
	);
    }
}

void CameraPathDialog::addPath () {
    commit ();

    std::vector<double> eye { DEFAULTS[0], DEFAULTS[1], DEFAULTS[2] };
    std::vector<double> centre { DEFAULTS[3], DEFAULTS[4], DEFAULTS[5] };

    if (!m_file["paths"].empty () && m_file["paths"].back ().is_object ()) {
	const json& last = m_file["paths"].back ();
	const std::set<int> frames = framesOf (last);

	if (!frames.empty ()) {
	    for (int i = 0; i < 3; i++) {
		if (const json* curve = curveOf (last, i)) {
		    eye[static_cast<size_t> (i)] = sample (*curve, *frames.rbegin (), eye[static_cast<size_t> (i)]);
		}

		if (const json* curve = curveOf (last, 3 + i)) {
		    centre[static_cast<size_t> (i)]
			= sample (*curve, *frames.rbegin (), centre[static_cast<size_t> (i)]);
		}
	    }
	}
    }

    m_file["paths"].push_back (
	newPath (std::string ("Path ") + std::to_string (m_file["paths"].size () + 1), eye, centre)
    );
    m_current = -1;
    relabelPaths ();
    m_paths->setCurrentRow (m_paths->count () - 1);
}

void CameraPathDialog::duplicatePath () {
    const int row = m_paths->currentRow ();

    if (row < 0) {
	return;
    }

    commit ();

    json copy = m_file["paths"][static_cast<size_t> (row)];

    copy["name"] = stringField (copy, "name", "Path") + " copy";
    m_current = -1;
    m_file["paths"].insert (m_file["paths"].begin () + row + 1, copy);
    relabelPaths ();
    m_paths->setCurrentRow (row + 1);
}

void CameraPathDialog::removePath () {
    const int row = m_paths->currentRow ();

    if (row < 0) {
	return;
    }

    m_current = -1;
    m_file["paths"].erase (static_cast<size_t> (row));
    relabelPaths ();
    m_paths->setCurrentRow (m_paths->count () > 0 ? std::min (row, m_paths->count () - 1) : -1);
}

void CameraPathDialog::addKeyAfterLast () {
    std::vector<double> values (DEFAULTS, DEFAULTS + VALUES);
    int frame = 0;

    if (const int rows = m_keys->rowCount (); rows > 0) {
	frame = m_keys->item (rows - 1, 0)->text ().toInt () + 30;

	for (int i = 0; i < VALUES; i++) {
	    values[static_cast<size_t> (i)]
		= m_keys->item (rows - 1, 1 + i)->text ().trimmed ().replace (',', '.').toDouble ();
	}
    }

    addKey (frame, values);
}

void CameraPathDialog::removeCurrentKey () {
    if (m_keys->rowCount () > 1 && m_keys->currentRow () >= 0) {
	m_keys->removeRow (m_keys->currentRow ());
    }
}

CameraPathDialog::CameraPathDialog (const json& file, QWidget* parent) :
    QDialog (parent), m_file (file.is_object () ? file : json::object ()) {
    setWindowTitle ("Camera Paths");
    stayOnReturn (this);
    setMinimumSize (980, 500);

    if (!m_file.contains ("paths") || !m_file["paths"].is_array ()) {
	m_file["paths"] = json::array ();
    }

    auto* layout = new QVBoxLayout (this);
    auto* body = new QHBoxLayout;
    auto* left = new QVBoxLayout;

    m_paths = new QListWidget;
    m_paths->setMaximumWidth (190);
    left->addWidget (m_paths, 1);

    auto* add = new QPushButton ("Add path");
    auto* duplicate = new QPushButton ("Duplicate path");
    auto* remove = new QPushButton ("Remove path");

    left->addWidget (add);
    left->addWidget (duplicate);
    left->addWidget (remove);
    body->addLayout (left);

    auto* right = new QVBoxLayout;
    auto* form = new QFormLayout;

    m_name = new QLineEdit;
    m_visible = new QCheckBox ("Visible");
    m_fps = doubleSpin (1.0, 240.0);
    m_length = intSpin (1, 1000000);
    m_mode = new QComboBox;
    m_mode->addItem ("Loop", "loop");
    m_mode->addItem ("Mirror", "mirror");
    m_mode->addItem ("Single", "single");
    m_wrap = new QCheckBox ("Create smooth animation loop");
    form->addRow ("Name", m_name);
    form->addRow (QString (), m_visible);
    form->addRow ("Frames per second", m_fps);
    form->addRow ("Length (frames)", m_length);
    form->addRow ("Mode", m_mode);
    form->addRow (QString (), m_wrap);
    m_paused = new QCheckBox ("Start paused");
    form->addRow (QString (), m_paused);

    m_eventsButton = new QPushButton ("Events...");
    form->addRow (QString (), m_eventsButton);
    connect (m_eventsButton, &QPushButton::clicked, this, [this] {
	if (const auto edited = AnimationEventsDialog::ask (this, m_events)) {
	    m_events = *edited;
	    m_eventsButton->setText (QString ("Events... (%1)").arg (m_events.size ()));
	}
    });
    right->addLayout (form);

    m_keys = new QTableWidget (0, COLUMNS);
    m_keys->setHorizontalHeaderLabels (
	{ "Frame", "Eye X", "Eye Y", "Eye Z", "Center X", "Center Y", "Center Z", "Up X", "Up Y", "Up Z", "Zoom",
	  "FOV" }
    );
    m_keys->horizontalHeader ()->setSectionResizeMode (QHeaderView::Stretch);
    right->addWidget (m_keys, 1);

    auto* keyButtons = new QHBoxLayout;
    auto* addKeyButton = new QPushButton ("Add key");
    auto* removeKey = new QPushButton ("Remove key");

    keyButtons->addWidget (addKeyButton);
    keyButtons->addWidget (removeKey);
    keyButtons->addStretch (1);
    right->addLayout (keyButtons);
    body->addLayout (right, 1);
    layout->addLayout (body, 1);

    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    layout->addWidget (buttons);
    connect (buttons, &QDialogButtonBox::accepted, this, [this] {
	commit ();
	accept ();
    });
    connect (buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    this->relabelPaths ();
    connect (m_paths, &QListWidget::currentRowChanged, this, [this] (int row) { showPath (row); });
    connect (add, &QPushButton::clicked, this, [this] { addPath (); });
    connect (duplicate, &QPushButton::clicked, this, [this] { duplicatePath (); });
    connect (remove, &QPushButton::clicked, this, [this] { removePath (); });
    connect (addKeyButton, &QPushButton::clicked, this, [this] { addKeyAfterLast (); });
    connect (removeKey, &QPushButton::clicked, this, [this] { removeCurrentKey (); });

    if (m_paths->count () > 0) {
	m_paths->setCurrentRow (0);
    }
}

void CameraPathDialog::addKey (int frame, const std::vector<double>& values) {
    const int row = m_keys->rowCount ();

    m_keys->insertRow (row);
    m_keys->setItem (row, 0, new QTableWidgetItem (QString::number (frame)));

    for (int i = 0; i < VALUES; i++) {
	m_keys->setItem (row, 1 + i, new QTableWidgetItem (QString::number (values[static_cast<size_t> (i)], 'g', 8)));
    }
}

void CameraPathDialog::showPath (int index) {
    commit ();
    m_current = -1;
    m_keys->setRowCount (0);

    if (index < 0 || index >= static_cast<int> (m_file["paths"].size ())
	|| !m_file["paths"][static_cast<size_t> (index)].is_object ()) {
	return;
    }

    const json& path = m_file["paths"][static_cast<size_t> (index)];
    const json options = optionsOf (path);

    m_name->setText (QString::fromStdString (stringField (path, "name")));
    m_visible->setChecked (visibleOf (path));
    m_fps->setValue (numberField<double> (options, "fps", 30.0));
    m_length->setValue (numberField<int> (options, "length", 300));
    m_wrap->setChecked (boolField (options, "wraploop"));
    m_paused->setChecked (boolField (options, "startpaused"));
    m_events = options.contains ("events") && options["events"].is_array () ? options["events"] : json::array ();
    m_eventsButton->setText (QString ("Events... (%1)").arg (m_events.size ()));

    m_mode->setCurrentIndex (m_mode->findData (QString::fromStdString (stringField (options, "mode", "loop"))));

    std::set<int> frames = framesOf (path);
    const bool keyed = !frames.empty ();

    if (!keyed) {
	frames.insert (0);
    }

    for (const int frame : frames) {
	std::vector<double> values;

	for (int value = 0; value < VALUES; value++) {
	    const json* curve = curveOf (path, value);

	    values.push_back (curve != nullptr ? sample (*curve, frame, DEFAULTS[value]) : DEFAULTS[value]);
	}

	addKey (frame, values);

	for (int column = 0; column < COLUMNS; column++) {
	    QTableWidgetItem* cell = m_keys->item (m_keys->rowCount () - 1, column);

	    cell->setData (SHOWN, cell->text ());
	}

	if (keyed) {
	    m_keys->item (m_keys->rowCount () - 1, 0)->setData (KEY_FRAME, frame);
	}
    }

    m_shownKeys = m_keys->rowCount ();
    m_current = index;
}

bool CameraPathDialog::keysEdited () const {
    bool edited = m_keys->rowCount () != m_shownKeys;

    for (int row = 0; row < m_keys->rowCount () && !edited; row++) {
	for (int column = 0; column < COLUMNS && !edited; column++) {
	    edited = m_keys->item (row, column)->text () != m_keys->item (row, column)->data (SHOWN).toString ();
	}
    }

    return edited;
}

// by frame, wherever a row was typed; of two at one frame the first counts
std::vector<CameraPathDialog::Row> CameraPathDialog::rows () const {
    std::vector<Row> out;

    for (int row = 0; row < m_keys->rowCount (); row++) {
	const QVariant from = m_keys->item (row, 0)->data (KEY_FRAME);
	bool ok = false;
	const int typed = m_keys->item (row, 0)->text ().trimmed ().toInt (&ok);

	if (ok && typed >= 0) {
	    out.push_back ({ row, typed, from.isValid () ? from.toInt () : -1 });
	} else if (from.isValid ()) {
	    out.push_back ({ row, from.toInt (), from.toInt () });
	}
    }

    std::ranges::stable_sort (out, {}, &Row::frame);
    out.erase (std::ranges::unique (out, {}, &Row::frame).begin (), out.end ());

    return out;
}

// a curve keeps its own keys with their handles: the rows are the frames of all curves together, and only what was
// typed changes a key or makes one
json CameraPathDialog::typedCurve (const json* curve, int value, const std::vector<Row>& rows) const {
    json keys = json::array ();
    const auto numberIn = [this, value] (const Row& row, bool& ok) {
	return m_keys->item (row.at, 1 + value)->text ().trimmed ().replace (',', '.').toDouble (&ok);
    };
    const bool made = curve == nullptr && std::ranges::any_of (rows, [&] (const Row& row) {
			  bool ok = false;
			  const double number = numberIn (row, ok);

			  return ok && number != DEFAULTS[value];
		      });

    for (const Row& row : rows) {
	const QTableWidgetItem* cell = m_keys->item (row.at, 1 + value);
	const json* stored = curve != nullptr && row.from >= 0 ? keyAt (*curve, row.from) : nullptr;
	bool ok = false;
	const double number = numberIn (row, ok);
	const bool typed = ok && (made || (curve != nullptr && cell->text () != cell->data (SHOWN).toString ()));

	if (stored == nullptr && !typed) {
	    continue;
	}

	json key = stored != nullptr ? *stored : json::object ();

	if (typed) {
	    key["value"] = number;
	}

	if (stored == nullptr || row.frame != row.from) {
	    key["frame"] = row.frame;
	}

	keys.push_back (std::move (key));
    }

    // all of its keys are gone with their rows: it stays where the first row left shows it
    if (bool ok = false; keys.empty () && curve != nullptr && !curve->empty () && !rows.empty ()) {
	if (const double number = numberIn (rows.front (), ok); ok) {
	    keys.push_back ({ { "frame", rows.front ().frame }, { "value", number } });
	}
    }

    return keys;
}

void CameraPathDialog::commit () {
    if (m_current < 0 || m_current >= static_cast<int> (m_file["paths"].size ())) {
	return;
    }

    json& path = m_file["paths"][static_cast<size_t> (m_current)];

    // only what is not what the path says already, a value of another kind (bound to a user property) stays
    const auto put = [] (json& into, const char* key, const json& now, const json& before) {
	if (now != before) {
	    into[key] = now;
	}
    };

    put (path, "name", m_name->text ().toStdString (), stringField (path, "name"));
    put (path, "visible", m_visible->isChecked (), visibleOf (path));

    const json before = optionsOf (path);
    json options = before;
    const auto fps = numberField<double> (before, "fps", 30.0);

    put (options, "fps", enteredNumber (m_fps, fps), fps);

    if (m_length->value () != std::clamp (numberField<int> (before, "length", 300), 1, m_length->maximum ())) {
	options["length"] = m_length->value ();
    }

    if (m_mode->currentIndex () >= 0) {
	put (options, "mode", m_mode->currentData ().toString ().toStdString (), stringField (before, "mode", "loop"));
    }

    put (options, "wraploop", m_wrap->isChecked (), boolField (before, "wraploop"));
    put (options, "startpaused", m_paused->isChecked (), boolField (before, "startpaused"));

    if (!m_events.empty ()) {
	options["events"] = m_events;
    } else if (!WallpaperEngine::Editor::listField (before, "events").empty ()) {
	options.erase ("events");
    }

    if (options != before) {
	path["options"] = options;
    }

    if (!keysEdited ()) {
	return;
    }

    const std::vector<Row> rows = this->rows ();

    for (int value = 0; value < VALUES; value++) {
	const json* curve = curveOf (path, value);
	const json keys = typedCurve (curve, value, rows);

	if (keys.empty () && curve == nullptr) {
	    continue;
	}

	const std::string group = CURVE_NAMES[value][0];
	const std::string component = CURVE_NAMES[value][1];

	if (component.empty ()) {
	    path[group] = keys;
	} else {
	    if (!path.contains (group) || !path[group].is_object ()) {
		path[group] = json::object ();
	    }

	    path[group][component] = keys;
	}
    }
}

json CameraPathDialog::file () const { return m_file; }

std::optional<json> CameraPathDialog::ask (QWidget* parent, const json& file) {
    CameraPathDialog dialog (file, parent);

    // what is typed goes into the file once, the key table names the keys as they were before
    askBeforeLosing (&dialog, [&dialog] {
	const json before = dialog.m_file;

	dialog.commit ();

	return std::exchange (dialog.m_file, before);
    });

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.file ();
}
}
