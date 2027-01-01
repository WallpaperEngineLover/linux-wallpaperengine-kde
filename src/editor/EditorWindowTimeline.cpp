#include "EditorWindow.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <utility>

#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>
#include <QTabWidget>
#include <QVBoxLayout>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "PropertyEditors.h"
#include "PropertyForm.h"
#include "TimelineDialog.h"
#include "TimelineView.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/PathEdit.h"

using nlohmann::json;
using WallpaperEngine::Editor::listField;
using WallpaperEngine::Editor::UndoStep;
namespace Edit = WallpaperEngine::Editor::TimelineEdit;
using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace Binding = WallpaperEngine::Editor::PropertyBinding;

namespace {
    std::vector<double> numbersOf (const json& value) {
	if (value.is_number ()) {
	    return { value.get<double> () };
	}

	const auto parsed
	    = value.is_string () ? PropertyEditors::parseVector (value.get<std::string> ()) : std::nullopt;

	return parsed ? std::vector<double> (parsed->begin (), parsed->end ()) : std::vector<double> {};
    }

    const std::pair<const char*, const char*> SCENE_VALUES[]
	= { { "clearcolor", "Background color" },
	    { "ambientcolor", "Ambient color" },
	    { "skylightcolor", "Skylight color" },
	    { "bloomstrength", "Bloom strength" },
	    { "bloomthreshold", "Bloom threshold" },
	    { "bloomtint", "Bloom tint" },
	    { "fov", "FOV" },
	    { "perspectiveoverridefov", "Perspective FOV" },
	    { "zoom", "Camera zoom" },
	    { "camerashakeamplitude", "Camera shake amplitude" },
	    { "camerashakeroughness", "Camera shake roughness" },
	    { "camerashakespeed", "Camera shake speed" },
	    { "cameraparallaxamount", "Camera parallax amount" },
	    { "cameraparallaxdelay", "Camera parallax delay" },
	    { "cameraparallaxmouseinfluence", "Camera parallax mouse influence" },
	    { "gravitydirection", "Gravity direction" },
	    { "gravitystrength", "Gravity strength" },
	    { "winddirection", "Wind direction" },
	    { "windstrength", "Wind strength" } };

    bool canAnimate (const std::string& key) {
	static const std::set<std::string> fixed { "id",   "parent",  "size",      "colorBlendMode", "blend",
						   "skin", "version", "sortorder", "model",          "path" };

	return !fixed.contains (key);
    }

    bool free (const json& value) {
	return !Binding::has (value, "script") && !Binding::has (value, "user")
	    && TimelineDialog::componentsOf (Binding::plain (value)) > 0;
    }
}

void EditorWindow::buildGlobalTimelinePane () {
    m_globalTimelinePane = new QWidget;

    auto* layout = new QVBoxLayout (m_globalTimelinePane);
    auto* row = new QHBoxLayout;
    auto* options = new QPushButton (Icons::icon ("gear", Colours::text, 12), " Animation settings");
    auto* add = new QPushButton (Icons::icon ("plus", Colours::text, 12), " Animate property");
    auto* menu = new QMenu (add);

    m_globalTimelineState = new QLabel;
    m_globalTimeline = new TimelineView;
    m_globalTimeline->setKeysOptional (true);
    layout->setContentsMargins (6, 6, 6, 6);
    add->setMenu (menu);
    add->setToolTip ("Puts a property of the selected layer on the global timeline");
    row->addWidget (options);
    row->addWidget (add);
    row->addWidget (m_globalTimelineState, 1);
    layout->addLayout (row);
    layout->addWidget (m_globalTimeline, 1);
    m_bottomTabs->addTab (m_globalTimelinePane, "Global Timeline");

    connect (m_bottomTabs, &QTabWidget::currentChanged, this, [this] {
	forgetAutoKeys ();
	refreshGlobalTimeline ();

	if (m_bottomTabs->currentWidget () != m_globalTimelinePane) {
	    releaseTimeline ();
	}
    });
    connect (m_globalTimeline, &TimelineView::frameChanged, this, [this] (int frame) {
	previewTimeline (frame, false);
    });
    connect (m_globalTimeline, &TimelineView::playingChanged, this, [this] (bool on) {
	previewTimeline (m_globalTimeline->frame (), on);
    });
    // an engine that starts while the timeline plays (each edit makes a new one) does not know how far it is
    connect (m_preview, &PreviewRenderer::started, this, [this] {
	if (m_project != nullptr && m_globalTimeline->playing ()) {
	    m_preview->setTimeline (timelineAt (m_globalTimeline->frame (), true));
	}
    });
    connect (options, &QPushButton::clicked, this, [this] {
	const json* global = m_project != nullptr ? Edit::globalTimeline (m_project->scene ().root ()) : nullptr;

	if (m_project == nullptr) {
	    return;
	}

	const json before
	    = global != nullptr ? global->value ("options", json::object ()) : Edit::newGlobalTimeline (0)["options"];

	if (const auto chosen = TimelineDialog::askOptions (this, before); chosen && *chosen != before) {
	    setGlobalTimelineOptions (*chosen);
	}
    });
    connect (menu, &QMenu::aboutToShow, this, [this, menu] {
	menu->clear ();
	fillAnimateMenu (menu);
    });
    connect (m_globalTimeline, &TimelineView::edited, this, &EditorWindow::globalTracksEdited);
    connect (m_globalTimeline, &TimelineView::trackMenuRequested, this, &EditorWindow::globalTrackMenu);
}

void EditorWindow::fillAnimateMenu (QMenu* menu) {
    const json* object = m_project != nullptr ? m_project->scene ().object (m_selected) : nullptr;
    const auto open = [] (const json& value) {
	return free (value) && !(Binding::has (value, "animation") && Edit::isGlobal (value["animation"]));
    };
    const auto add = [this] (QMenu* to, const QString& label, const Binding::Target& target) {
	to->addAction (label, this, [this, target] { animateGlobally (target); });
    };

    if (object == nullptr) {
	menu->addAction ("Select a layer first")->setEnabled (false);
    } else {
	for (const auto& [key, value] : object->items ()) {
	    if (canAnimate (key) && open (value)) {
		add (menu, PropertyForm::labelFor (key, *object), { key });
	    }
	}

	auto* effects = new QMenu ("Effects", menu);

	for (const json& effect : object->value ("effects", json::array ())) {
	    const int id = WallpaperEngine::Editor::intField (effect, "id", -1);
	    const std::string file = stringField (effect, "file");
	    auto* settings = new QMenu (effectTitle (effect), effects);

	    for (const auto& constant : settingsOf (file)) {
		const Binding::Target target { constant.key, id, static_cast<int> (constant.pass) };

		if (id >= 0 && open (bindableValue (target))) {
		    add (settings, settingLabel (constant.label.empty () ? constant.key : constant.label), target);
		}
	    }

	    if (!settings->isEmpty ()) {
		effects->addMenu (settings);
	    } else {
		delete settings;
	    }
	}

	if (!effects->isEmpty ()) {
	    menu->addMenu (effects);
	} else {
	    delete effects;
	}
    }

    const json general
	= m_project != nullptr ? m_project->scene ().root ().value ("general", json::object ()) : json::object ();
    auto* scene = new QMenu ("Scene", menu);

    for (const auto& [key, label] : SCENE_VALUES) {
	if (general.contains (key) && open (general[key])) {
	    add (scene, label, { .key = key, .section = "general" });
	}
    }

    if (!scene->isEmpty ()) {
	menu->addMenu (scene);
    } else {
	delete scene;
    }
}

QString EditorWindow::effectTitle (const json& effect) const {
    const std::string file = stringField (effect, "file");
    const std::string folder = std::filesystem::path (file).parent_path ().filename ().string ();

    if (const std::string name = stringField (effect, "name"); !name.empty () && name != folder) {
	return QString::fromStdString (name);
    }

    const auto text = effectReader (file) (file);
    const json definition = text ? json::parse (*text, nullptr, false, true) : json ();
    const std::string title = definition.is_object () ? stringField (definition, "name") : std::string ();

    return title.empty () ? QString::fromStdString (folder) : settingLabel (title);
}

void EditorWindow::nameEffectTrack (Edit::Track& track) const {
    const json* object = m_project->scene ().object (track.object);
    const json& effect = object->at ("effects").at (static_cast<size_t> (track.effect));
    const std::string file = stringField (effect, "file");
    const json::json_pointer value = json::json_pointer (track.pointer).parent_pointer ();
    std::string label = track.label;

    for (const auto& constant : settingsOf (file)) {
	if (constant.key == value.back () && value.parent_pointer ().back () == "constantshadervalues"
	    && value.parent_pointer ().parent_pointer ().back () == std::to_string (constant.pass)) {
	    label = constant.label.empty () ? constant.key : constant.label;
	}
    }

    track.label = effectTitle (effect).toStdString () + ": " + settingLabel (label).toStdString ();
}

// an effect's settings are read from its shaders, again only when one of the files they came from has another text
const EditorWindow::EffectFacts& EditorWindow::effectFacts (const std::string& file) const {
    namespace Packager = WallpaperEngine::Editor::EffectPackager;

    const auto reader = effectReader (file);
    EffectFacts& facts = m_effectFacts[file];

    if (facts.read.empty () || !std::ranges::all_of (facts.read, [&reader] (const auto& one) {
	    return reader (one.first) == one.second;
	})) {
	std::map<std::string, std::optional<std::string>> read;
	const Packager::Reader noting = [&reader, &read] (const std::string& path) {
	    const auto known = read.find (path);

	    return known != read.end () ? known->second : read.emplace (path, reader (path)).first->second;
	};

	facts.constants = Packager::constants (noting, file);
	facts.combos = Packager::combos (noting, file);
	facts.pictures = Packager::textureSlots (noting, file);
	facts.read = std::move (read);

	for (const auto& [path, text] : facts.read) {
	    if (!text || !path.ends_with (".json")) {
		continue;
	    }

	    try {
		WallpaperEngine::Editor::parseAssetJson (*text);
	    } catch (const json::exception& failure) {
		reportFailure (QString::fromStdString (path + ": " + failure.what ()));
	    }
	}
    }

    return facts;
}

const std::vector<WallpaperEngine::Editor::EffectPackager::Constant>&
EditorWindow::settingsOf (const std::string& file) const {
    return effectFacts (file).constants;
}

std::vector<EditorWindow::TimelineRow> EditorWindow::timelineRows () const {
    using Folder = TimelineView::Track::Folder;

    std::vector<TimelineRow> rows;

    if (m_project == nullptr) {
	return rows;
    }

    const auto& scene = m_project->scene ();
    std::map<std::pair<int, std::string>, Edit::Track> animated;
    std::vector<std::pair<int, std::string>> order;

    for (Edit::Track& track : allTracks ()) {
	const std::pair key { track.object, track.file + track.pointer };

	order.push_back (key);
	animated.emplace (key, std::move (track));
    }

    const auto add = [&] (
			 int object, const std::string& layer, const std::string& pointer, const QString& label,
			 const json& value, bool stored, const std::vector<Folder>& folders
		     ) {
	if (!free (value)) {
	    return;
	}

	Edit::Track track { .object = object, .layer = layer, .pointer = pointer + "/animation" };

	if (const auto found = animated.find ({ object, track.pointer }); found != animated.end ()) {
	    track = std::move (found->second);
	    animated.erase (found);
	} else {
	    track.animation = json::object ();
	    track.values = numbersOf (Binding::plain (value));
	    track.fallback = stored ? json () : value;
	}

	track.label = label.toStdString ();
	rows.push_back ({ std::move (track), folders });
    };
    // what is animated and has no place in the lists: points of paths, a camera's paths
    const auto addRest = [&] (int object, const std::vector<Folder>& folders) {
	for (const auto& key : order) {
	    if (const auto found = animated.find (key); key.first == object && found != animated.end ()) {
		rows.push_back ({ std::move (found->second), folders });
		animated.erase (found);
	    }
	}
    };
    const json& root = scene.root ();
    const json general = root.value ("general", json::object ());
    const std::vector<Folder> sceneFolder { { "scene", "Scene" } };

    for (const auto& [key, label] : SCENE_VALUES) {
	if (general.contains (key)) {
	    add (Edit::SCENE, "Scene", std::string ("/") + key, label, general[key], true, sceneFolder);
	}
    }

    addRest (Edit::SCENE, sceneFolder);

    std::map<int, std::vector<int>> children;
    std::set<int> known;

    for (const json& object : listField (root, "objects")) {
	known.insert (WallpaperEngine::Editor::intField (object, "id", -1));
    }

    for (const json& object : listField (root, "objects")) {
	const int parent = WallpaperEngine::Editor::intField (object, "parent", -1);

	children[known.contains (parent) ? parent : -1].push_back (
	    WallpaperEngine::Editor::intField (object, "id", -1)
	);
    }

    std::set<int> done;
    const std::function<void (int, std::vector<Folder>)> addLayer = [&] (int id, std::vector<Folder> folders) {
	const json* object = scene.object (id);

	if (object == nullptr || !done.insert (id).second) {
	    return;
	}

	const std::string name = stringField (*object, "name");
	const QString number = QString::number (id);

	folders.push_back ({ "layer" + number, name.empty () ? "#" + number : QString::fromStdString (name) });

	const auto below
	    = [&folders] (const QString& group, const QString& label, const QString& member, const QString& title) {
		  auto all = folders;

		  all.push_back ({ group, label });
		  all.push_back ({ group + member, title });

		  return all;
	      };
	const json effects = object->value ("effects", json::array ());

	for (size_t i = 0; effects.is_array () && i < effects.size (); i++) {
	    const json passes = effects[i].is_object () ? effects[i].value ("passes", json::array ()) : json::array ();
	    const auto place = below ("effects", "Effects", QString::number (i), effectTitle (effects[i]));

	    for (const auto& constant : settingsOf (stringField (effects[i], "file"))) {
		if (constant.pass >= passes.size ()) {
		    continue;
		}

		const json values = passes[constant.pass].value ("constantshadervalues", json::object ());
		const bool stored = values.contains (constant.key);
		const json::json_pointer at = json::json_pointer () / "effects" / i / "passes" / constant.pass
		    / "constantshadervalues" / constant.key;

		add (
		    id, name, at.to_string (), settingLabel (constant.label.empty () ? constant.key : constant.label),
		    stored ? values[constant.key] : constant.defaultValue, stored, place
		);
	    }
	}

	const json clips = object->value ("animationlayers", json::array ());

	for (size_t i = 0; clips.is_array () && i < clips.size (); i++) {
	    const auto place = below (
		"animations", "Animations", QString::number (i), QString::fromStdString (stringField (clips[i], "name"))
	    );

	    for (const auto& [key, label] : { std::pair { "rate", "Rate" }, std::pair { "blend", "Blend" } }) {
		add (
		    id, name, "/animationlayers/" + std::to_string (i) + "/" + key, label,
		    clips[i].value (key, json (1.0)), clips[i].contains (key), place
		);
	    }
	}

	std::vector<std::pair<std::string, json>> values;
	const auto offer = [&values, object] (const char* key, const json& standard) {
	    values.emplace_back (key, object->contains (key) ? json () : standard);
	};

	if (object->contains ("origin")) {
	    offer ("origin", "0.0 0.0 0.0");
	    offer ("angles", "0.0 0.0 0.0");
	    offer ("scale", "1.0 1.0 1.0");
	}

	if (object->contains ("image")) {
	    offer ("color", "1.0 1.0 1.0");
	    offer ("alpha", 1.0);
	}

	if (object->contains ("image") || object->contains ("text") || object->contains ("particle")) {
	    offer ("parallaxDepth", "1.0 1.0");
	}

	for (const auto& [key, value] : object->items ()) {
	    if (canAnimate (key)
		&& std::ranges::find (values, key, &std::pair<std::string, json>::first) == values.end ()) {
		values.emplace_back (key, json ());
	    }
	}

	for (const auto& [key, standard] : values) {
	    add (
		id, name, "/" + key, PropertyForm::labelFor (key, *object),
		standard.is_null () ? (*object)[key] : standard, standard.is_null (), folders
	    );
	}

	if (object->contains ("particle")) {
	    const json changes = object->value ("instanceoverride", json::object ());

	    for (const auto& [key, label] :
		 { std::pair { "alpha", "Particle opacity" }, std::pair { "rate", "Particle rate" },
		   std::pair { "speed", "Particle speed" }, std::pair { "size", "Particle size" },
		   std::pair { "count", "Particle count" }, std::pair { "lifetime", "Particle lifetime" } }) {
		const bool stored = changes.is_object () && changes.contains (key);

		add (
		    id, name, std::string ("/instanceoverride/") + key, label, stored ? changes[key] : json (1.0),
		    stored, folders
		);
	    }
	}

	addRest (id, folders);

	for (const int child : children[id]) {
	    addLayer (child, folders);
	}
    };

    for (const int id : children[-1]) {
	addLayer (id, {});
    }

    // layers whose parents run in a circle
    for (const int id : known) {
	addLayer (id, {});
    }

    return rows;
}

int EditorWindow::ensureGlobalTimeline () {
    if (const json* global = Edit::globalTimeline (m_project->scene ().root ())) {
	return (*global)["id"].get<int> ();
    }

    const int id = m_project->scene ().nextId ();

    m_project->scene ().setRoot ("globalanimations", json::array ({ Edit::newGlobalTimeline (id) }));

    return id;
}

bool EditorWindow::setGlobalTimelineOptions (const json& options) {
    if (m_project == nullptr) {
	return false;
    }

    const UndoStep step (m_project->scene ());

    ensureGlobalTimeline ();

    json list = m_project->scene ().root ()["globalanimations"];

    list[0]["options"] = options;
    m_project->scene ().setRoot ("globalanimations", std::move (list));
    updateActions ();
    schedulePreview ();

    return true;
}

// without the panel nothing shows that the scene is held at the playhead
void EditorWindow::releaseTimeline () {
    m_globalTimeline->setPlaying (false);
    previewTimeline (std::nullopt, false);
}

void EditorWindow::previewTimeline (std::optional<int> frame, bool playing) {
    if (m_preview == nullptr) {
	return;
    }

    // only the live preview moves
    if (playing && !livePreview () && m_runAction != nullptr) {
	m_runAction->setChecked (true);
    }

    if (!m_preview->setTimeline (frame ? timelineAt (*frame, playing) : QString ())) {
	schedulePreview ();
    }
}

QString EditorWindow::timelineAt (int frame, bool playing) const {
    return (playing ? "play:" : "") + QString::number (frame / m_globalTimeline->clock ().fps, 'f', 5);
}

// Auto Key: a value that was changed since the last look becomes a key at the playhead, in the same Undo step
void EditorWindow::addAutoKeys () {
    auto now = allTracks ();
    const auto before = std::exchange (m_autoKeysFrom, now);

    if (!before || !m_globalTimeline->autoKey () || m_globalTimeline->playing ()) {
	return;
    }

    const Edit::Clock& clock = m_globalTimeline->clock ();
    bool added = false;

    for (Edit::Track& track : now) {
	const auto old = std::ranges::find_if (*before, [&track] (const Edit::Track& one) {
	    return one.object == track.object && one.pointer == track.pointer && one.file == track.file;
	});

	if (old == before->end () || !track.file.empty () || !Edit::isGlobal (track.animation)
	    || old->values.size () != track.values.size ()) {
	    continue;
	}

	bool changed = false;

	for (size_t channel = 0; channel < track.values.size (); channel++) {
	    if (std::abs (old->values[channel] - track.values[channel]) > 2e-4) {
		changed |= Edit::setKey (
		    track.animation, { channel, m_globalTimeline->frame () }, track.values[channel], clock
		);
	    }
	}

	if (changed) {
	    m_globalEditing = true;

	    const bool recorded = setTrackAnimation (track.object, track.pointer, track.animation);

	    m_globalEditing = false;

	    if (recorded) {
		m_project->scene ().joinLast ();
	    }

	    added = true;
	}
    }

    if (added) {
	m_autoKeysFrom = allTracks ();
    }
}

std::vector<Edit::Track> EditorWindow::allTracks () const {
    const json& scene = sceneRoot ();
    std::vector<Edit::Track> tracks = Edit::tracksOf (scene);

    for (Edit::Track& track : tracks) {
	const json& holder
	    = track.object == Edit::SCENE ? scene.at ("general") : *m_project->scene ().object (track.object);

	track.values = numbersOf (Binding::plain (holder.at (json::json_pointer (track.pointer).parent_pointer ())));

	if (track.effect >= 0) {
	    nameEffectTrack (track);
	}
    }

    for (const auto& object : listField (scene, "objects")) {
	if (object.contains ("camera") && hasString (object, "path") && hasInteger (object, "id")) {
	    const Edit::Track camera { .object = object["id"].get<int> (),
				       .layer = stringField (object, "name"),
				       .file = object["path"].get<std::string> () };

	    for (auto& track : Edit::cameraTracksOf (projectJson (camera.file), camera)) {
		tracks.push_back (std::move (track));
	    }
	}
    }

    return tracks;
}

bool EditorWindow::animatePath (int id) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !object->contains ("path") || !(*object)["path"].is_object ()) {
	return false;
    }

    json path = (*object)["path"];

    if (WallpaperEngine::Editor::PathEdit::animate (path).empty ()) {
	return false;
    }

    if (path != (*object)["path"]) {
	m_project->scene ().setProperty (id, "path", std::move (path));
	rebuildObjects ();
    }

    return true;
}

bool EditorWindow::setCameraTrack (const Edit::Track& track) {
    json file = projectJson (track.file);

    if (!file.is_object ()) {
	return false;
    }

    Edit::writeCameraTrack (file, track);

    editProjectJson (track.file, file);

    return true;
}

// a camera's path is linked as a whole
void EditorWindow::setCameraPathScope (const Edit::Track& track, bool global) {
    json file = projectJson (track.file);
    const json::json_pointer at = json::json_pointer (track.pointer).parent_pointer ();

    if (!file.is_object () || !file.contains (at)) {
	return;
    }

    const UndoStep step (m_project->scene ());
    const json* timeline = Edit::globalTimeline (m_project->scene ().root ());

    file[at] = global ? Edit::toGlobal (file[at], ensureGlobalTimeline ())
		      : Edit::toLocal (file[at], timeline != nullptr ? timeline->value ("options", json ()) : json ());

    editProjectJson (track.file, file);
    updateActions ();
    schedulePreview ();
}

bool EditorWindow::setTrackAnimation (int id, const std::string& pointer, const json& animation, const json& fallback) {
    const json& scene = sceneRoot ();
    const json* object = m_project == nullptr ? nullptr
	: id == Edit::SCENE                   ? (scene.contains ("general") ? &scene["general"] : nullptr)
					      : m_project->scene ().object (id);
    const json::json_pointer at (pointer);

    const std::string key = json::json_pointer (pointer.substr (0, pointer.find ('/', 1))).back ();
    json changed = object != nullptr ? *object : json ();

    // the first keys of a value, which may not be stored yet either
    if (object != nullptr && !object->contains (at) && !animation.is_null ()) {
	json& value = changed[at.parent_pointer ()];

	value = { { "value", value.is_null () ? fallback : Binding::plain (value) } };
    } else if (object == nullptr || !object->contains (at)) {
	return false;
    }

    if (!animation.is_null ()) {
	changed[at] = animation;
    } else if (json& holder = changed[at.parent_pointer ()]; holder.size () == 2 && holder.contains ("value")) {
	holder = json (holder["value"]);
    } else {
	holder.erase ("animation");
    }

    if (id == Edit::SCENE) {
	m_project->scene ().setGeneral (key, changed[key]);
    } else {
	m_project->scene ().setProperty (id, key, changed[key]);
    }

    return true;
}

bool EditorWindow::animateGlobally (const Binding::Target& target) {
    const json value = m_project != nullptr ? bindableValue (target) : json ();
    json animation = Binding::has (value, "animation") ? value["animation"] : json::object ();
    const std::vector<double> start = numbersOf (Binding::plain (value));

    if (start.empty ()) {
	return false;
    }

    for (size_t channel = 0; animation.empty () || channel < start.size (); channel++) {
	const std::string curve = "c" + std::to_string (channel);

	if (!animation.contains (curve)) {
	    animation[curve] = json::array ({ Edit::makeKey (0, start[channel]) });
	}
    }

    return setBoundAnimation (target, Edit::toGlobal (std::move (animation), -1));
}

void EditorWindow::refreshGlobalTimeline () {
    try {
	refreshGlobalTimelineNow ();
    } catch (const std::exception& failure) {
	reportFailure (failure.what ());
    }
}

void EditorWindow::refreshGlobalTimelineNow () {
    if (m_globalTimelinePane == nullptr || m_globalEditing || m_globalTimeline->dragging ()
	|| m_bottomTabs->currentWidget () != m_globalTimelinePane) {
	return;
    }

    addAutoKeys ();

    const json& scene = sceneRoot ();
    const json* global = Edit::globalTimeline (scene);
    const json options
	= global != nullptr ? global->value ("options", json::object ()) : Edit::newGlobalTimeline (0)["options"];
    const Edit::Clock clock = Edit::clockOf (options);
    std::vector<TimelineView::Track> tracks;
    size_t playing = 0;

    m_globalTimeline->setPlayable (stringField (options, "mode", "loop"));
    m_globalTracks.clear ();

    for (TimelineRow& row : timelineRows ()) {
	const Edit::Track& track = row.track;
	const bool keyed = Edit::channelsOf (track.animation) > 0;
	const bool local = keyed && !Edit::isGlobal (track.animation);

	playing += keyed && !local ? 1 : 0;
	tracks.push_back (
	    { .label = QString::fromStdString (track.label) + (local ? " (Local)" : ""),
	      .animation = track.animation,
	      .values = track.values,
	      .readOnly = local,
	      .folders = std::move (row.folders),
	      .id = QString::number (track.object) + " " + QString::fromStdString (track.file + track.pointer) }
	);
	m_globalTracks.push_back (std::move (row.track));
    }

    std::set<QString> open;

    for (int id : selectedLayerIds ()) {
	const json* object = m_project->scene ().object (id);

	while (object != nullptr && open.insert ("layer" + QString::number (id)).second) {
	    id = WallpaperEngine::Editor::intField (*object, "parent", -1);
	    object = m_project->scene ().object (id);
	}
    }

    m_globalTimeline->setOpenFolders (std::move (open));

    if (clock.length != m_globalTimeline->clock ().length || clock.fps != m_globalTimeline->clock ().fps
	|| clock.wraps != m_globalTimeline->clock ().wraps) {
	m_globalTimeline->setClock (clock);
    }

    m_globalTimeline->setTracks (std::move (tracks));
    m_globalTimelineState->setText (
	QString ("%1 frames, %2 FPS, %3 properties").arg (clock.length).arg (clock.fps).arg (playing)
    );
}

void EditorWindow::globalTracksEdited (const std::vector<int>& tracks) {
    if (m_project == nullptr) {
	return;
    }

    const UndoStep step (m_project->scene ());
    const auto done = qScopeGuard ([this] { m_globalEditing = false; });

    m_globalEditing = true;

    for (const int index : tracks) {
	Edit::Track& track = m_globalTracks[static_cast<size_t> (index)];

	track.animation = m_globalTimeline->tracks ()[static_cast<size_t> (index)].animation;

	if (track.file.empty ()) {
	    json animation = track.animation;
	    bool keyed = false;

	    for (size_t c = 0; c < Edit::channelsOf (animation); c++) {
		keyed |= !animation["c" + std::to_string (c)].empty ();
	    }

	    // the first key puts a value on this timeline, without the last one it is an ordinary value again
	    if (keyed && !Edit::isGlobal (animation)) {
		animation = Edit::toGlobal (std::move (animation), ensureGlobalTimeline ());
	    }

	    setTrackAnimation (track.object, track.pointer, keyed ? animation : json (), track.fallback);
	} else {
	    setCameraTrack (track);
	}
    }

    updateActions ();
    m_globalEditing = false;
    forgetAutoKeys ();
    refreshGlobalTimeline ();
    schedulePreview ();
}

void EditorWindow::globalTrackMenu (int index, QPoint at) {
    const Edit::Track track = m_globalTracks[static_cast<size_t> (index)];
    const bool global = Edit::isGlobal (track.animation);
    QMenu menu;
    const auto change = [this, track] (const json& animation) {
	setTrackAnimation (track.object, track.pointer, animation);
	rebuildObjects ();
    };

    if (track.object != Edit::SCENE) {
	menu.addAction ("Reveal in Layers", this, [this, track] { selectObject (track.object); });
    }

    if (Edit::channelsOf (track.animation) == 0) {
	menu.addAction ("Add Keyframe", this, [this, index] {
	    m_globalTimeline->insertKeys (static_cast<size_t> (index));
	});
	menu.exec (at);

	return;
    }

    if (!track.file.empty ()) {
	menu.addAction (global ? "Animation scope: Local" : "Animation scope: Global", this, [this, track, global] {
	    setCameraPathScope (track, !global);
	});
	menu.exec (at);

	return;
    }

    menu.addAction (global ? "Animation scope: Local" : "Animation scope: Global", this, [this, track, global, change] {
	if (global) {
	    const json* timeline = Edit::globalTimeline (m_project->scene ().root ());

	    change (
		Edit::toLocal (track.animation, timeline != nullptr ? timeline->value ("options", json ()) : json ())
	    );
	} else {
	    const UndoStep step (m_project->scene ());
	    const int id = ensureGlobalTimeline ();

	    change (Edit::toGlobal (track.animation, id));
	}
    });
    menu.addAction ("Remove Animation", this, [change] { change (json ()); });
    menu.exec (at);
}
}
