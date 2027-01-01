#include "EditorWindow.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>

#include "EditorHelpers.h"
#include "EditorTheme.h"
#include "PropertyEditors.h"
#include "TexturePickerDialog.h"
#include "TimelineDialog.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PuppetAttachments.h"
#include "WallpaperEngine/Editor/ScriptNumber.h"
#include "WallpaperEngine/Editor/TimelineEdit.h"

using nlohmann::json;
namespace Binding = WallpaperEngine::Editor::PropertyBinding;
namespace Packager = WallpaperEngine::Editor::EffectPackager;
using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::stringField;

namespace Editor {
namespace {
    constexpr const char* ALBUM_COVERS[][2]
	= { { "Current Album Cover", "$mediaThumbnail" }, { "Previous Album Cover", "$mediaPreviousThumbnail" } };
}

const json* EditorWindow::boundValue (const Binding::Target& target) const {
    if (target.section == "general") {
	return m_project != nullptr ? Binding::find (m_project->scene ().root (), target) : nullptr;
    }

    const json* object = selectedLayer ();

    return object != nullptr ? Binding::find (*object, target) : nullptr;
}

bool EditorWindow::storeBound (const Binding::Target& target, json value) {
    if (target.section == "general") {
	return !value.is_null () && setSceneValue ("general", QString::fromStdString (target.key), std::move (value));
    }

    const json* object = selectedLayer ();

    if (object == nullptr) {
	return false;
    }

    json changed = *object;

    if (!Binding::store (changed, target, std::move (value))) {
	return false;
    }

    const std::string key = target.effect >= 0 ? "effects"
	: target.clip >= 0                     ? "animationlayers"
	: !target.section.empty ()             ? target.section
					       : target.key;

    if (changed.contains (key)) {
	m_project->scene ().setProperty (m_selected, key, changed[key]);
    } else {
	m_project->scene ().eraseProperty (m_selected, key);
    }

    rebuildObjects ();

    return true;
}

std::optional<Packager::Constant> EditorWindow::effectConstant (const Binding::Target& target) const {
    const json* object = selectedLayer ();

    if (object == nullptr || target.pass < 0) {
	return std::nullopt;
    }

    for (const json& effect : object->value ("effects", json::array ())) {
	if (intField (effect, "id", -1) != target.effect) {
	    continue;
	}

	const std::string file = stringField (effect, "file", "");

	for (const auto& constant : settingsOf (file)) {
	    if (constant.key == target.key && constant.pass == static_cast<size_t> (target.pass)) {
		return constant;
	    }
	}
    }

    return std::nullopt;
}

json EditorWindow::bindableValue (const Binding::Target& target) const {
    if (const json* value = boundValue (target)) {
	return *value;
    }

    if (const auto constant = effectConstant (target)) {
	return constant->defaultValue;
    }

    return target.effect >= 0 && target.key == "visible" ? json (true) : target.fallback;
}

std::optional<json> EditorWindow::askUserLink (const std::vector<std::string>& types, const json& current) {
    QDialog dialog (this);
    auto* form = new QFormLayout (&dialog);
    auto* property = new QComboBox;
    auto* condition = new QComboBox;
    auto* create = new QPushButton ("Add Property");
    const std::string named = current.is_object () ? stringField (current, "name", "")
	: current.is_string ()                     ? current.get<std::string> ()
						   : "";
    const auto fill = [&] (const std::string& chosen) {
	const json known = userProperties ();

	property->clear ();

	for (const auto& [name, definition] : known.items ()) {
	    if (std::find (types.begin (), types.end (), stringField (definition, "type", "")) != types.end ()) {
		property->addItem (QString::fromStdString (name));
	    }
	}

	property->setCurrentIndex (std::max (0, property->findText (QString::fromStdString (chosen))));
    };
    auto* buttons = okCancelBox (&dialog);
    const auto showCondition = [&] {
	const json definition = userProperties ().value (property->currentText ().toStdString (), json::object ());
	const bool combo = stringField (definition, "type", "") == "combo";

	condition->clear ();

	for (const json& option : combo ? definition.value ("options", json::array ()) : json::array ()) {
	    // the engine compares texts, an option can have a number (1.0 is its "1")
	    const std::string chosen = hasNumber (option, "value")
		? WallpaperEngine::Editor::scriptNumber (option["value"].get<double> ())
		: stringField (option, "value");

	    condition->addItem (
		QString::fromStdString (stringField (option, "label", "")), QString::fromStdString (chosen)
	    );
	}

	form->setRowVisible (condition, combo);
	buttons->button (QDialogButtonBox::Ok)->setEnabled (property->currentIndex () >= 0);
    };

    dialog.setWindowTitle ("Bind User Property");
    dialog.setMinimumWidth (420);
    form->addRow ("User property", property);
    form->addRow ("Selected combo value for this link", condition);
    form->addRow (create);
    form->addRow (buttons);
    fill (named);
    showCondition ();

    if (current.is_object ()) {
	condition->setCurrentIndex (
	    std::max (0, condition->findData (QString::fromStdString (stringField (current, "condition", ""))))
	);
    }

    connect (property, &QComboBox::currentIndexChanged, &dialog, showCondition);
    connect (create, &QPushButton::clicked, &dialog, [&] {
	const json before = userProperties ();

	addUserProperty ();

	const json after = userProperties ();

	for (const auto& [name, definition] : after.items ()) {
	    if (!before.contains (name)) {
		fill (name);
	    }
	}

	showCondition ();
    });

    if (dialog.exec () != QDialog::Accepted || property->currentIndex () < 0) {
	return std::nullopt;
    }

    const std::string name = property->currentText ().toStdString ();

    return Binding::link (
	name, userProperties ().value (name, json::object ()), condition->currentData ().toString ().toStdString ()
    );
}

std::vector<std::string> EditorWindow::bindableTypes (const Binding::Target& target) const {
    const json plain = Binding::plain (bindableValue (target));
    const auto constant = effectConstant (target);

    return Binding::typesFor (
	plain,
	constant ? constant->color
		 : target.effect < 0 && PropertyEditors::kindOf (target.key, plain) == PropertyEditors::Kind::Color
    );
}

void EditorWindow::bindUserProperty (const Binding::Target& target) {
    const json value = bindableValue (target);
    const auto link = askUserLink (bindableTypes (target), Binding::has (value, "user") ? value["user"] : json ());

    if (link) {
	storeBound (target, Binding::withPart (value, "user", *link));
    }
}

bool EditorWindow::unbind (const Binding::Target& target, const std::string& part) {
    const json* value = boundValue (target);

    return value != nullptr && Binding::has (*value, part.c_str ())
	&& storeBound (target, Binding::withPart (*value, part, nullptr));
}

std::vector<EditorWindow::Attachment> EditorWindow::sceneAttachments () const {
    std::vector<Attachment> out;

    if (m_project == nullptr) {
	return out;
    }

    for (const json& object : m_project->scene ().root ().value ("objects", json::array ())) {
	const int id = intField (object, "id", -1);

	for (const std::string& name : WallpaperEngine::Editor::attachmentNames (puppetOf (id))) {
	    out.push_back ({ id, name, stringField (object, "name", "") + " - " + name });
	}
    }

    return out;
}

QString EditorWindow::attachmentScript (const Attachment& attachment, const std::string& angle) const {
    QString script = snippetFile (QDir (m_assets).filePath (
	QString ("../ui/dist/monaco/snippets/script_project_attachment%1.js").arg (angle.empty () ? "" : "_angle")
    ));

    const auto quoted = [] (const std::string& text) {
	return QString::fromStdString (text).replace ('\\', "\\\\").replace ('\'', "\\'");
    };

    return script.replace ("{{ID}}", QString::number (attachment.layer))
	.replace ("{{NAME}}", quoted (attachment.name))
	.replace ("{{ANGLE}}", quoted (angle));
}

void EditorWindow::bindAttachment (const Binding::Target& target, const std::string& angle) {
    const auto attachments = sceneAttachments ();

    if (attachments.empty ()) {
	QMessageBox::information (
	    this, "No Attachments",
	    "There are no attachments in the scene. Create an attachment on a puppet warp or 3D model first."
	);

	return;
    }

    QStringList names;
    bool ok = false;

    for (const auto& attachment : attachments) {
	names << QString::number (names.size () + 1) + ": " + QString::fromStdString (attachment.label);
    }

    const QString chosen = QInputDialog::getItem (
	this, "Select Attachment",
	"Choose an attachment to follow. This will replace the current script on the property.", names, 0, false, &ok
    );

    if (!ok) {
	return;
    }

    const QString script = attachmentScript (attachments[static_cast<size_t> (names.indexOf (chosen))], angle);

    if (script.isEmpty ()) {
	QMessageBox::warning (this, "Bind to Attachment", "Wallpaper Engine's script for this was not found.");
    } else {
	storeBound (target, Binding::withPart (bindableValue (target), "script", script.toStdString ()));
    }
}

void EditorWindow::fillRowMenu (const QString& row, QMenu* menu, const json& shown) {
    auto target = Binding::targetOf (row.toStdString ());

    target.fallback = shown;
    fillBindingMenu (menu, target);
}

void EditorWindow::fillBindingMenu (QMenu* menu, const Binding::Target& target) {
    const json value = bindableValue (target);
    const bool user = Binding::has (value, "user");
    const bool animation = Binding::has (value, "animation");
    const bool script = Binding::has (value, "script");
    const auto types = bindableTypes (target);
    const auto icon = [] (const char* name) { return Icons::icon (name, Colours::text, 14); };

    if (types.empty ()) {
	return;
    }

    if (user || !animation) {
	menu->addAction (
	    icon (user ? "edit" : "user"), user ? "Edit User Property" : "Bind User Property", this,
	    [this, target] { bindUserProperty (target); }
	);
    }

    if ((animation || !user) && TimelineDialog::componentsOf (Binding::plain (value)) > 0) {
	menu->addAction (
	    icon (animation ? "edit" : "film"), animation ? "Edit Timeline Animation" : "Bind Timeline Animation", this,
	    [this, target] { bindAnimation (target); }
	);

	if (animation && target.effect < 0 && target.clip < 0
	    && WallpaperEngine::Editor::TimelineEdit::isGlobal (value["animation"])) {
	    menu->addAction (icon ("film"), "Reveal in Global Timeline", this, [this] { showGlobalTimeline (); });
	}
    }

    menu->addAction (icon (script ? "edit" : "code"), script ? "Edit Script" : "Bind Script", this, [this, target] {
	bindScript (target);
    });

    if (const auto constant = effectConstant (target); constant && constant->attachable) {
	menu->addAction (icon ("link"), "Bind to Attachment", this, [this, target, angle = constant->attachmentAngle] {
	    bindAttachment (target, angle);
	});
    }

    if (user || animation || script) {
	menu->addSeparator ();
    }

    for (const auto& [there, part, label] : { std::tuple { user, "user", "Unbind User Property" },
					      std::tuple { animation, "animation", "Unbind Timeline Animation" },
					      std::tuple { script, "script", "Unbind Script" } }) {
	if (there) {
	    menu->addAction (icon ("times"), label, this, [this, target, part = std::string (part)] {
		unbind (target, part);
	    });
	}
    }
}

bool EditorWindow::changeEffectPass (
    int effectId, int pass, const std::function<void (const json& effect, json& pass)>& change
) {
    const json* object = selectedLayer ();
    json effects = object != nullptr ? object->value ("effects", json::array ()) : json::array ();

    for (json& effect : effects) {
	if (intField (effect, "id", -1) != effectId || !effect.contains ("passes") || pass < 0
	    || static_cast<size_t> (pass) >= effect["passes"].size ()) {
	    continue;
	}

	change (effect, effect["passes"][static_cast<size_t> (pass)]);
	m_project->scene ().setProperty (m_selected, "effects", std::move (effects));
	rebuildObjects ();

	return true;
    }

    return false;
}

bool EditorWindow::setEffectCombo (int effectId, int pass, const std::string& key, std::optional<int> value) {
    return changeEffectPass (effectId, pass, [&] (const json&, json& changed) {
	if (value) {
	    changed["combos"][key] = *value;
	} else if (changed.contains ("combos")) {
	    changed["combos"].erase (key);

	    if (changed["combos"].empty ()) {
		changed.erase ("combos");
	    }
	}
    });
}

bool EditorWindow::setEffectUserTexture (int effectId, int pass, size_t slot, const QString& name) {
    return changeEffectPass (effectId, pass, [&] (const json&, json& changed) {
	Binding::setUserTexture (changed, slot, name.toStdString ());
    });
}

bool EditorWindow::setEffectShown (int effectId, bool shown) {
    const Binding::Target target { "visible", effectId };
    const json* value = boundValue (target);

    return storeBound (target, value != nullptr ? Binding::withValue (*value, shown) : json (shown));
}

bool EditorWindow::addClip (int animation, const std::string& name) {
    const json* object = selectedLayer ();

    if (object == nullptr) {
	return false;
    }

    json layers = object->value ("animationlayers", json::array ());

    layers.push_back (
	WallpaperEngine::Editor::ObjectTemplates::animationLayer (m_project->scene ().nextId (), animation, name)
    );
    m_project->scene ().setProperty (m_selected, "animationlayers", std::move (layers));
    rebuildObjects ();

    return true;
}

bool EditorWindow::changeClip (int clip, PropertyForm::ClipAction action) {
    const json* object = selectedLayer ();
    json layers = object != nullptr ? object->value ("animationlayers", json::array ()) : json::array ();
    const auto at = std::find_if (layers.begin (), layers.end (), [clip] (const json& layer) {
	return intField (layer, "id", -1) == clip;
    });

    if (at == layers.end ()) {
	return false;
    }

    if (action == PropertyForm::ClipAction::Remove) {
	layers.erase (at);
    } else {
	json copy = *at;

	copy["id"] = m_project->scene ().nextId ();
	layers.insert (at + 1, std::move (copy));
    }

    if (layers.empty ()) {
	m_project->scene ().eraseProperty (m_selected, "animationlayers");
    } else {
	m_project->scene ().setProperty (m_selected, "animationlayers", std::move (layers));
    }

    rebuildObjects ();

    return true;
}

void EditorWindow::chooseEffectTexture (int effectId, int pass, size_t slot) {
    TexturePickerDialog dialog (textureChoices (), [this] (const QString& name) { return texturePixmap (name); }, this);

    if (dialog.exec () == QDialog::Accepted && dialog.picked ()) {
	setEffectTexture (effectId, pass, slot, *dialog.picked ());

	return;
    }

    if (!dialog.fileRequested ()) {
	return;
    }

    const QString picture = QFileDialog::getOpenFileName (this, "Choose a texture", {}, PICTURES_FILTER);
    QString error;

    if (picture.isEmpty ()) {
	return;
    }

    if (const QString name = importTexture (picture, &error); !name.isEmpty ()) {
	setEffectTexture (effectId, pass, slot, name);
    } else {
	QMessageBox::warning (this, "Texture", error);
    }
}

void EditorWindow::fillTextureMenu (QMenu* menu, const json& current, const std::function<void (const QString&)>& set) {
    const std::string name = current.is_object () ? stringField (current, "name", "")
	: current.is_string ()                    ? current.get<std::string> ()
						  : "";
    const bool cover = name.starts_with ('$');

    if (!cover) {
	menu->addAction (name.empty () ? "Bind User Property" : "Edit User Property", this, [this, current, set] {
	    if (const auto link = askUserLink ({ "scenetexture" }, current); link && link->is_string ()) {
		set (QString::fromStdString (link->get<std::string> ()));
	    }
	});
    }

    if (cover || name.empty ()) {
	QMenu* covers = menu->addMenu (cover ? "Edit Album Cover" : "Bind Album Cover");

	for (const auto& [label, id] : ALBUM_COVERS) {
	    auto* action = covers->addAction (label, this, [set, id = QString (id)] { set (id); });

	    action->setCheckable (true);
	    action->setChecked (name == id);
	}
    }

    if (!name.empty ()) {
	menu->addAction (cover ? "Unbind Album Cover" : "Unbind User Property", this, [set] { set ({}); });
    }
}

void EditorWindow::showGlobalTimeline () {
    if (const int tab = m_bottomTabs->indexOf (m_globalTimelinePane); tab >= 0) {
	m_bottomTabs->setTabVisible (tab, true);
	m_bottomTabs->setCurrentIndex (tab);
    }
}
}
