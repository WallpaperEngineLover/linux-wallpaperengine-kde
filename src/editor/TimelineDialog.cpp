#include "TimelineDialog.h"

#include "AnimationEventsDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/AssetJson.h"

using WallpaperEngine::Editor::hasNumber;

namespace Editor {
using nlohmann::json;

int TimelineDialog::componentsOf (const json& value) {
    if (value.is_number ()) {
	return 1;
    }

    if (value.is_string ()) {
	const auto parsed = PropertyEditors::parseVector (value.get<std::string> ());

	return parsed && parsed->size () >= 2 && parsed->size () <= 3 ? static_cast<int> (parsed->size ()) : 0;
    }

    return 0;
}

TimelineDialog::TimelineDialog (const QString& label, const json& value, const json& animation, QWidget* parent) :
    QDialog (parent), m_components (std::max (1, componentsOf (value))) {
    setWindowTitle ("Timeline Animation - " + label);
    setMinimumSize (560, 420);

    auto* layout = new QVBoxLayout (this);

    layout->addLayout (buildSettingsForm (animation));
    buildKeyTable (layout);
    loadKeys (animation, value);
    buildButtons (layout);
}

QFormLayout* TimelineDialog::buildSettingsForm (const json& animation) {
    auto* form = new QFormLayout;
    const json options = animation.is_object () && animation.contains ("options") && animation["options"].is_object ()
	? animation["options"]
	: json::object ();

    m_name = new QLineEdit (QString::fromStdString (options.value ("name", std::string ("animation"))));
    m_fps = doubleSpin (1.0, 240.0, 2, options.value ("fps", 30.0));
    m_length = intSpin (1, 100000, static_cast<int> (options.value ("length", 60.0)));
    m_mode = new QComboBox;
    m_mode->addItem ("Loop", "loop");
    m_mode->addItem ("Mirror", "mirror");
    m_mode->addItem ("Single", "single");

    for (int i = 0; i < m_mode->count (); i++) {
	if (m_mode->itemData (i).toString ().toStdString () == options.value ("mode", std::string ("loop"))) {
	    m_mode->setCurrentIndex (i);
	}
    }

    m_wrap = new QCheckBox ("Create smooth animation loop");
    m_wrap->setChecked (options.value ("wraploop", true));
    form->addRow ("Name", m_name);
    form->addRow ("Frames per second", m_fps);
    form->addRow ("Length (frames)", m_length);
    form->addRow ("Mode", m_mode);
    form->addRow (QString (), m_wrap);
    m_paused = new QCheckBox ("Start paused");
    m_paused->setChecked (options.value ("startpaused", false));
    form->addRow (QString (), m_paused);

    if (options.contains ("events") && options["events"].is_array ()) {
	m_events = options["events"];
    }

    auto* events = new QPushButton (QString ("Events... (%1)").arg (m_events.size ()));

    connect (events, &QPushButton::clicked, this, [this, events] {
	if (const auto edited = AnimationEventsDialog::ask (this, m_events)) {
	    m_events = *edited;
	    events->setText (QString ("Events... (%1)").arg (m_events.size ()));
	}
    });
    form->addRow (QString (), events);
    return form;
}

void TimelineDialog::buildKeyTable (QVBoxLayout* layout) {
    QStringList headers { "Frame" };
    const char* const axes[] = { "Value", "Y", "Z" };

    for (int i = 0; i < m_components; i++) {
	headers << (m_components == 1 ? "Value" : QString (i == 0 ? "X" : axes[i]));
    }

    m_table = new QTableWidget (0, 1 + m_components);
    m_table->setHorizontalHeaderLabels (headers);
    m_table->horizontalHeader ()->setSectionResizeMode (QHeaderView::Stretch);
    layout->addWidget (m_table, 1);
}

void TimelineDialog::loadKeys (const json& animation, const json& value) {
    bool any = false;

    if (animation.is_object ()) {
	std::map<int, std::vector<double>> keys;

	for (int component = 0; component < m_components; component++) {
	    const std::string name = "c" + std::to_string (component);

	    if (!animation.contains (name) || !animation[name].is_array ()) {
		continue;
	    }

	    for (const auto& key : animation[name]) {
		if (hasNumber (key, "frame") && key.contains ("value") && key["value"].is_number ()) {
		    const int at = static_cast<int> (key["frame"].get<double> ());
		    auto& row = keys[at];

		    json extras = key;

		    extras.erase ("frame");
		    extras.erase ("value");

		    if (!extras.empty ()) {
			m_keyExtras[{ component, at }] = extras;
		    }

		    row.resize (static_cast<size_t> (m_components), 0.0);
		    row[static_cast<size_t> (component)] = key["value"].get<double> ();
		}
	    }
	}

	for (const auto& [frame, values] : keys) {
	    addKey (frame, values);
	    any = true;
	}
    }

    if (!any) {
	std::vector<double> start (static_cast<size_t> (m_components), 0.0);

	if (value.is_number ()) {
	    start[0] = value.get<double> ();
	} else if (
	    const auto parsed
	    = value.is_string () ? PropertyEditors::parseVector (value.get<std::string> ()) : std::nullopt
	) {
	    for (size_t i = 0; i < start.size () && i < parsed->size (); i++) {
		start[i] = (*parsed)[i];
	    }
	}

	addKey (0, start);
	addKey (m_length->value (), start);
    }
}

void TimelineDialog::buildButtons (QVBoxLayout* layout) {
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton ("Add Key");
    auto* remove = new QPushButton ("Remove Key");

    row->addWidget (add);
    row->addWidget (remove);
    row->addStretch (1);
    layout->addLayout (row);
    connect (add, &QPushButton::clicked, this, [this] {
	const int last = m_table->rowCount () > 0 && m_table->item (m_table->rowCount () - 1, 0) != nullptr
	    ? m_table->item (m_table->rowCount () - 1, 0)->text ().toInt ()
	    : 0;
	std::vector<double> values (static_cast<size_t> (m_components), 0.0);

	for (int i = 0; i < m_components && m_table->rowCount () > 0; i++) {
	    values[static_cast<size_t> (i)] = m_table->item (m_table->rowCount () - 1, 1 + i)->text ().toDouble ();
	}

	addKey (last + std::max (1, m_length->value () / 4), values);
    });
    connect (remove, &QPushButton::clicked, this, [this] {
	if (m_table->currentRow () >= 0) {
	    m_table->removeRow (m_table->currentRow ());
	}
    });

    auto* buttons = okCancelBox (this);

    layout->addWidget (new QLabel (
	"Frames must grow from row to row; a row out of order is left out. Remove every key to take the animation off."
    ));
    layout->addWidget (buttons);
}

void TimelineDialog::addKey (int frame, const std::vector<double>& values) {
    const int row = m_table->rowCount ();

    m_table->insertRow (row);
    m_table->setItem (row, 0, new QTableWidgetItem (QString::number (frame)));

    for (int i = 0; i < m_components; i++) {
	m_table->setItem (
	    row, 1 + i,
	    new QTableWidgetItem (
		QString::number (i < static_cast<int> (values.size ()) ? values[static_cast<size_t> (i)] : 0.0, 'g', 8)
	    )
	);
    }
}

json TimelineDialog::animation () const {
    if (m_table->rowCount () == 0) {
	return json ();
    }

    json out = json::object ();
    int last = -1;

    for (int component = 0; component < m_components; component++) {
	json keys = json::array ();

	last = -1;

	for (int row = 0; row < m_table->rowCount (); row++) {
	    const int frame = m_table->item (row, 0) != nullptr ? m_table->item (row, 0)->text ().toInt () : -1;

	    if (frame <= last) {
		continue;
	    }

	    last = frame;

	    // a key from the file keeps its handles, a new one gets the editor's default (sub_1402C7F00)
	    json key = { { "back", { { "enabled", true }, { "x", -1 }, { "y", 0 } } },
			 { "front", { { "enabled", true }, { "x", 1 }, { "y", 0 } } },
			 { "lockangle", true },
			 { "locklength", true } };

	    if (const auto kept = m_keyExtras.find ({ component, frame }); kept != m_keyExtras.end ()) {
		key = kept->second;
	    }

	    key["frame"] = frame;
	    key["value"] = m_table->item (row, 1 + component) != nullptr
		? m_table->item (row, 1 + component)->text ().toDouble ()
		: 0.0;
	    keys.push_back (key);
	}

	out["c" + std::to_string (component)] = keys;
    }

    out["options"] = { { "fps", m_fps->value () },
		       { "length", m_length->value () },
		       { "mode", m_mode->currentData ().toString ().toStdString () },
		       { "name", m_name->text ().toStdString () },
		       { "wraploop", m_wrap->isChecked () },
		       { "startpaused", m_paused->isChecked () } };

    if (!m_events.empty ()) {
	out["options"]["events"] = m_events;
    }

    return out;
}

std::optional<json>
TimelineDialog::ask (QWidget* parent, const QString& label, const json& value, const json& animation) {
    TimelineDialog dialog (label, value, animation, parent);

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.animation ();
}
}
