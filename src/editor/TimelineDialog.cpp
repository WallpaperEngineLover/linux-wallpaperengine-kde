#include "TimelineDialog.h"

#include "AnimationEventsDialog.h"
#include "TimelineView.h"

#include <algorithm>
#include <cmath>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <utility>

#include "EditorHelpers.h"
#include "PropertyEditors.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/PathEdit.h"

namespace Edit = WallpaperEngine::Editor::TimelineEdit;

namespace Editor {
using nlohmann::json;
using WallpaperEngine::Editor::boolField;
using WallpaperEngine::Editor::numberField;
using WallpaperEngine::Editor::stringField;

namespace {
    QDoubleSpinBox* rateSpin (double rate) { return doubleSpin (0.001, 1000.0, 3, rate); }

    // a rate with more digits than the box shows stays what it is until the box is changed
    double rateOf (const QDoubleSpinBox* box, double given) {
	return std::abs (box->value () - given) <= 0.0005 ? given : box->value ();
    }
}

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

TimelineDialog::TimelineDialog (
    const QString& label, const json& value, const json& animation, json global, QWidget* parent
) :
    QDialog (parent), m_components (std::max (1, componentsOf (value))),
    m_animation (animation.is_object () ? animation : json::object ()), m_global (std::move (global)) {
    setWindowTitle ("Timeline Animation - " + label);
    stayOnReturn (this);
    setMinimumSize (820, 560);

    auto* layout = new QVBoxLayout (this);

    m_timeline = new TimelineView;
    layout->addLayout (buildSettingsForm (m_animation));
    layout->addWidget (m_timeline, 1);
    loadKeys (value);
    buildButtons (layout);
    applyClock ();
}

QFormLayout* TimelineDialog::buildSettingsForm (const json& animation) {
    auto* form = new QFormLayout;
    const json options = animation.is_object () && animation.contains ("options") && animation["options"].is_object ()
	? animation["options"]
	: json::object ();

    m_name = new QLineEdit (QString::fromStdString (stringField (options, "name", "animation")));
    m_fps = rateSpin (numberField<double> (options, "fps", 30.0));
    m_length = intSpin (1, 1000000, static_cast<int> (numberField<double> (options, "length", 60.0)));
    m_mode = new QComboBox;
    m_mode->addItem ("Loop", "loop");
    m_mode->addItem ("Mirror", "mirror");
    m_mode->addItem ("Single", "single");
    m_mode->addItem ("Time of day", "timeofday");

    m_mode->setCurrentIndex (m_mode->findData (QString::fromStdString (stringField (options, "mode", "loop"))));

    m_wrap = new QCheckBox ("Create smooth animation loop");
    // a file that does not say so has none: most of them hold null there
    m_wrap->setChecked (animation.empty () || boolField (options, "wraploop"));
    m_scope = new QComboBox;
    m_scope->addItems ({ "Local", "Global" });
    m_scope->setToolTip ("A global animation plays on the scene's global timeline together with the others on it");
    m_scope->setCurrentIndex (Edit::isGlobal (animation) ? 1 : 0);
    form->addRow ("Animation scope", m_scope);
    form->addRow ("Name", m_name);
    form->addRow ("Frames per second", m_fps);
    form->addRow ("Length (frames)", m_length);
    form->addRow ("Mode", m_mode);
    form->addRow (QString (), m_wrap);
    m_paused = new QCheckBox ("Start paused");
    m_paused->setChecked (boolField (options, "startpaused"));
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

    for (auto* box : { m_scope, m_mode }) {
	connect (box, &QComboBox::activated, this, [this] { applyClock (); });
    }

    connect (m_fps, &QDoubleSpinBox::valueChanged, this, [this] { applyClock (); });
    connect (m_length, &QSpinBox::editingFinished, this, [this] { applyClock (); });
    connect (m_wrap, &QCheckBox::toggled, this, [this] { applyClock (); });

    return form;
}

void TimelineDialog::setGlobal (bool on) {
    m_scope->setCurrentIndex (on ? 1 : 0);
    applyClock ();
}

// the keys stand on the global timeline's frames while the scope is global
void TimelineDialog::applyClock () {
    const bool global = m_scope->currentIndex () == 1;

    for (QWidget* widget : std::initializer_list<QWidget*> { m_fps, m_length, m_mode, m_wrap, m_paused }) {
	widget->setEnabled (!global);
    }

    m_timeline->setClock (
	Edit::clockOf (
	    !global                     ? options ()
		: m_global.is_object () ? m_global.value ("options", json::object ())
					: Edit::newGlobalTimeline (0)["options"]
	)
    );
}

void TimelineDialog::loadKeys (const json& value) {
    TimelineView::Track track;

    track.label = windowTitle ().section (" - ", 1);
    track.animation = m_animation;

    if (value.is_number ()) {
	track.values = { value.get<double> () };
    } else if (
	const auto parsed = value.is_string () ? PropertyEditors::parseVector (value.get<std::string> ()) : std::nullopt
    ) {
	track.values.assign (parsed->begin (), parsed->end ());
    }

    track.values.resize (static_cast<size_t> (m_components), 0.0);

    // the keys of a relative animation are added to the value
    if (m_animation.contains ("relative")) {
	std::ranges::fill (track.values, 0.0);
    }

    for (int component = 0; component < m_components; component++) {
	const std::string name = "c" + std::to_string (component);

	if (!track.animation.contains (name) || !track.animation[name].is_array () || track.animation[name].empty ()) {
	    track.animation[name] = json::array ({ Edit::makeKey (0, track.values[static_cast<size_t> (component)]) });
	}
    }

    m_timeline->setTracks ({ std::move (track) });
}

void TimelineDialog::buildButtons (QVBoxLayout* layout) {
    auto* row = new QHBoxLayout;
    auto* off = new QPushButton ("Remove Animation");

    off->setEnabled (!m_animation.empty ());
    row->addWidget (off);
    row->addStretch (1);
    row->addWidget (okCancelBox (this));
    connect (off, &QPushButton::clicked, this, [this] {
	m_removed = true;
	accept ();
    });
    layout->addWidget (new QLabel (
	"Double click: new key. Drag: move keys. K: key at the playhead, Del: remove, Ctrl + C / V: copy and paste, "
	"wheel: zoom, right drag: pan."
    ));
    layout->addLayout (row);
}

json TimelineDialog::options () const {
    json made = m_animation.contains ("options") && m_animation["options"].is_object () ? m_animation["options"]
											: json::object ();

    made["fps"] = rateOf (m_fps, numberField<double> (made, "fps", 30.0));
    made["length"] = m_length->value ();

    if (m_mode->currentIndex () >= 0) {
	made["mode"] = m_mode->currentData ().toString ().toStdString ();
    }

    made["name"] = m_name->text ().toStdString ();
    made["wraploop"] = m_wrap->isChecked ();
    made["startpaused"] = m_paused->isChecked ();

    if (m_events.empty ()) {
	made.erase ("events");
    } else {
	made["events"] = m_events;
    }

    return made;
}

json TimelineDialog::animation () const {
    if (m_removed) {
	return json ();
    }

    json out = m_timeline->tracks ().front ().animation;

    out["options"] = options ();

    return m_scope->currentIndex () == 1
	? Edit::toGlobal (std::move (out), m_global.is_object () ? m_global.value ("id", -1) : -1)
	: Edit::toLocal (std::move (out), json ());
}

std::optional<json> TimelineDialog::ask (
    QWidget* parent, const QString& label, const json& value, const json& animation, const json& global
) {
    TimelineDialog dialog (label, value, animation, global, parent);

    askBeforeLosing (&dialog, [&dialog] { return dialog.animation (); });

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    return dialog.animation ();
}

std::optional<json> TimelineDialog::askPath (QWidget* parent, const json& path) {
    namespace PathEdit = WallpaperEngine::Editor::PathEdit;

    auto animated = PathEdit::animationOf (path);

    if (animated.empty ()) {
	return std::nullopt;
    }

    TimelineDialog dialog ("Path", "0 0 0", animated.front ().animation, json (), parent);
    std::vector<TimelineView::Track> tracks;

    tracks.reserve (animated.size ());
    for (const PathEdit::PathTrack& track : animated) {
	tracks.push_back (
	    { .group = "Path",
	      .label = QString::fromStdString (PathEdit::labelOf (path, track.key)),
	      .animation = track.animation,
	      .values = { 0.0, 0.0, 0.0 } }
	);
    }

    dialog.m_scope->setEnabled (false);
    dialog.m_timeline->setTracks (std::move (tracks));
    askBeforeLosing (&dialog, [&dialog] {
	json all { dialog.options (), dialog.m_removed };

	for (const TimelineView::Track& track : dialog.m_timeline->tracks ()) {
	    all.push_back (track.animation);
	}

	return all;
    });

    if (dialog.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    json changed = path;

    if (dialog.m_removed) {
	PathEdit::removeAnimation (changed);

	return changed;
    }

    for (size_t i = 0; i < animated.size (); i++) {
	animated[i].animation = dialog.m_timeline->tracks ()[i].animation;
    }

    animated.front ().animation["options"] = dialog.options ();
    PathEdit::setAnimation (changed, animated);

    return changed;
}

std::optional<json> TimelineDialog::askOptions (QWidget* parent, const json& options) {
    QDialog window (parent);
    auto* form = new QFormLayout (&window);
    const Edit::Clock clock = Edit::clockOf (options);
    auto* fps = rateSpin (clock.fps);
    auto* length = intSpin (1, 1000000, clock.length);
    auto* seconds = doubleSpin (0.001, 1000000.0, 3, clock.length / clock.fps);
    auto* mode = new QComboBox;
    auto* wrap = new QCheckBox ("Create smooth animation loop");
    bool filling = false;

    window.setWindowTitle ("Animation Options");

    for (const auto& [name, value] : { std::pair { "Loop", "loop" }, std::pair { "Mirror", "mirror" },
				       std::pair { "Single", "single" }, std::pair { "Time of day", "timeofday" } }) {
	mode->addItem (name, value);
    }

    mode->setCurrentIndex (mode->findData (QString::fromStdString (stringField (options, "mode", "loop"))));
    wrap->setChecked (boolField (options, "wraploop"));
    form->addRow ("Frames", length);
    form->addRow ("Seconds", seconds);
    form->addRow ("FPS", fps);
    form->addRow ("Mode", mode);
    form->addRow (QString (), wrap);
    form->addRow (okCancelBox (&window));

    const auto show = [&] (QDoubleSpinBox* box, double value) {
	filling = true;
	box->setValue (value);
	filling = false;
    };

    connect (length, &QSpinBox::valueChanged, &window, [&] (int frames) { show (seconds, frames / fps->value ()); });
    connect (fps, &QDoubleSpinBox::valueChanged, &window, [&] (double rate) {
	if (!filling) {
	    show (seconds, length->value () / rate);
	}
    });
    connect (seconds, &QDoubleSpinBox::valueChanged, &window, [&] (double time) {
	if (!filling) {
	    show (fps, length->value () / time);
	}
    });

    if (window.exec () != QDialog::Accepted) {
	return std::nullopt;
    }

    json made = options;

    made["fps"] = rateOf (fps, clock.fps);
    made["length"] = length->value ();

    if (mode->currentIndex () >= 0) {
	made["mode"] = mode->currentData ().toString ().toStdString ();
    }

    made["wraploop"] = wrap->isChecked ();

    return made;
}
}
