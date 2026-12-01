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
	    values[static_cast<size_t> (i)] = m_keys->item (rows - 1, 1 + i)->text ().toDouble ();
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
    const json options = path.contains ("options") && path["options"].is_object () ? path["options"] : json::object ();

    m_name->setText (QString::fromStdString (stringField (path, "name")));
    m_visible->setChecked (!(hasBoolean (path, "visible") && !path["visible"].get<bool> ()));
    m_fps->setValue (numberField<double> (options, "fps", 30.0));
    m_length->setValue (numberField<int> (options, "length", 300));
    m_wrap->setChecked (boolField (options, "wraploop"));
    m_paused->setChecked (boolField (options, "startpaused"));
    m_events = options.contains ("events") && options["events"].is_array () ? options["events"] : json::array ();
    m_eventsButton->setText (QString ("Events... (%1)").arg (m_events.size ()));

    const std::string mode = stringField (options, "mode", std::string ("loop"));

    for (int i = 0; i < m_mode->count (); i++) {
	if (m_mode->itemData (i).toString ().toStdString () == mode) {
	    m_mode->setCurrentIndex (i);
	}
    }

    std::set<int> frames = framesOf (path);

    if (frames.empty ()) {
	frames.insert (0);
    }

    for (const int frame : frames) {
	std::vector<double> values;

	for (int value = 0; value < VALUES; value++) {
	    const json* curve = curveOf (path, value);

	    values.push_back (curve != nullptr ? sample (*curve, frame, DEFAULTS[value]) : DEFAULTS[value]);
	}

	addKey (frame, values);
    }

    m_current = index;
}

void CameraPathDialog::commit () {
    if (m_current < 0 || m_current >= static_cast<int> (m_file["paths"].size ())) {
	return;
    }

    json& path = m_file["paths"][static_cast<size_t> (m_current)];

    path["name"] = m_name->text ().toStdString ();
    path["visible"] = m_visible->isChecked ();

    json options = path.contains ("options") && path["options"].is_object () ? path["options"] : json::object ();

    options["fps"] = m_fps->value ();
    options["length"] = m_length->value ();
    options["mode"] = m_mode->currentData ().toString ().toStdString ();
    options["wraploop"] = m_wrap->isChecked ();
    options["startpaused"] = m_paused->isChecked ();

    if (m_events.empty ()) {
	options.erase ("events");
    } else {
	options["events"] = m_events;
    }

    path["options"] = options;

    for (int value = 0; value < VALUES; value++) {
	json keys = json::array ();
	int last = -1;

	for (int row = 0; row < m_keys->rowCount (); row++) {
	    const int frame = m_keys->item (row, 0)->text ().toInt ();

	    if (frame <= last) {
		continue;
	    }

	    last = frame;
	    keys.push_back (
		{ { "frame", frame },
		  { "value", m_keys->item (row, 1 + value)->text ().trimmed ().replace (',', '.').toDouble () } }
	    );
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

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.file ();
}
}
