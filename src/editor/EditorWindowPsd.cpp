#include "EditorWindow.h"

#include <iostream>

#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>

#include "EditorHelpers.h"
#include "PsdImport.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PsdPuppet.h"

using nlohmann::json;

namespace PsdPuppet = WallpaperEngine::Editor::PsdPuppet;

namespace Editor {
namespace {
    struct Opened {
	PsdPuppet::Rig rig;
	PsdPuppet::Puppet puppet;
    };

    Opened openPsd (const QString& path, const json& known) {
	auto bytes = WallpaperEngine::Editor::tryReadBytes (path.toStdString ()).value_or (std::vector<uint8_t> {});

	if (bytes.empty ()) {
	    throw std::runtime_error ("The PSD could not be opened or read.");
	}

	Opened opened { PsdPuppet::read (WallpaperEngine::Editor::PsdDocument::read (std::move (bytes))), {} };

	opened.puppet = PsdPuppet::build (opened.rig, known);

	return opened;
    }

    QString summary (const PsdPuppet::Rig& rig) {
	size_t groups = 0, drawings = 0;

	for (const auto& limb : rig.limbs) {
	    groups += limb.appearances ? 1 : 0;
	    drawings += limb.appearances ? limb.components.size () : 0;
	}

	QString text = QString ("%1 limbs, %2 bones, %3 appearance groups, %4 appearances")
			   .arg (rig.limbs.size ())
			   .arg (rig.joints.size ())
			   .arg (groups)
			   .arg (drawings);

	for (const auto& warning : rig.warnings) {
	    text += "\n\n" + QString::fromStdString (warning);
	}

	return text;
    }
}

int EditorWindow::importPsdPuppet (const QString& path, QString* error, const PsdQuestion& ask) {
    try {
	if (m_project == nullptr) {
	    throw std::runtime_error ("no project");
	}

	const Opened opened = openPsd (path, json::object ());

	if (ask && !ask (summary (opened.rig))) {
	    return -1;
	}

	const auto settings = PsdImport::settingsOf (opened.puppet, QFileInfo (path).fileName ().toStdString ());
	const std::string title = QFileInfo (path).completeBaseName ().toStdString ();
	const std::string wanted = title.empty () ? "puppet" : WallpaperEngine::Editor::windowsFileName (title);
	const std::string name = freeTextureName (wanted);
	const int id = addedOrNothing (error, [&] {
	    const auto known = m_project->filePaths ();
	    const int added = m_project->addImage (name, opened.puppet.sheet);
	    QString failure;

	    joinNewFiles (known);
	    m_project->scene ().setProperty (added, "name", title);

	    if (!applyPuppetWarp (added, settings, &failure)) {
		throw std::runtime_error (failure.toStdString ());
	    }

	    m_selected = added;
	    rebuildObjects ();

	    return added;
	});

	if (id < 0) {
	    return -1;
	}

	editorSettings ().setValue ("psd/" + QFileInfo (path).fileName (), path);

	return id;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

bool EditorWindow::isPsdPuppet (int id) const {
    const auto settings = puppetWarpSettings (id);

    return settings && settings->psd.is_object () && settings->psd.contains ("file");
}

bool EditorWindow::reimportPsdPuppet (int id, const QString& path, QString* error, const PsdQuestion& ask) {
    try {
	const auto before = puppetWarpSettings (id);

	if (!before || !isPsdPuppet (id)) {
	    throw std::runtime_error ("Select an imported PSD puppet image layer.");
	}

	const Opened opened = openPsd (path, before->psd);

	if (ask) {
	    QString text = summary (opened.rig) + "\n\nChanges since the last import:";
	    const auto lines = PsdImport::changes (opened.rig, opened.puppet, *before);

	    for (const auto& line : lines) {
		text += "\n" + QString::fromStdString (line);
	    }

	    if (lines.empty ()) {
		text += "\nOnly artwork, if anything.";
	    }

	    if (!PsdImport::keepsMesh (opened.puppet, *before) && (!before->clipMasks.empty () || before->extrusion)) {
		text += "\n\nClipping masks and the painted depth belong to the old mesh and are removed.";
	    }

	    if (!ask (text)) {
		return false;
	    }
	}

	const auto settings
	    = PsdImport::settingsOf (opened.puppet, QFileInfo (path).fileName ().toStdString (), &*before);
	const WallpaperEngine::Editor::UndoStep step (m_project->scene ());

	editTexture (
	    layerTextureName (id).toStdString (), opened.puppet.sheet, WallpaperEngine::Editor::importedImageOptions ()
	);

	if (const json* object = m_project->scene ().object (id); object != nullptr && object->contains ("size")) {
	    m_project->scene ().setProperty (
		id, "size",
		WallpaperEngine::Editor::ObjectTemplates::vector2 (
		    static_cast<float> (opened.puppet.sheet.width), static_cast<float> (opened.puppet.sheet.height)
		)
	    );
	}

	QString failure;

	if (!applyPuppetWarp (id, settings, &failure)) {
	    rollBackTo (step.depth ());
	    throw std::runtime_error (failure.toStdString ());
	}

	editorSettings ().setValue ("psd/" + QFileInfo (path).fileName (), path);

	return true;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }
}

void EditorWindow::choosePsdPuppet (bool again) {
    const QString title = again ? "Reimport Puppet" : "Import Puppet";
    const int id = m_selected;
    QString start;

    if (again) {
	if (!isPsdPuppet (id)) {
	    QMessageBox::information (this, title, "Select an imported PSD puppet image layer.");

	    return;
	}

	start = editorSettings ()
		    .value ("psd/" + QString::fromStdString (puppetWarpSettings (id)->psd["file"].get<std::string> ()))
		    .toString ();
    }

    const QString path = QFileDialog::getOpenFileName (this, title, start, "Photoshop files (*.psd)");

    if (path.isEmpty ()) {
	return;
    }

    const auto ask = [this, &title] (const QString& text) {
	return QMessageBox::question (this, title, text, QMessageBox::Ok | QMessageBox::Cancel) == QMessageBox::Ok;
    };
    QString error;
    const bool made = again ? reimportPsdPuppet (id, path, &error, ask) : importPsdPuppet (path, &error, ask) >= 0;

    if (!made && !error.isEmpty ()) {
	QMessageBox::warning (this, title, "The puppet cannot be imported.\n\n" + error);
    }
}

// a project whose PSD puppet the original's editor imported, with the document to import again as `again.psd`; the
// result goes to `ours`
bool runPsdCase (EditorWindow& window, const std::filesystem::path& folder) {
    QString error;

    if (!window.openFolder (folder, &error)) {
	std::cerr << "psd case: " << error.toStdString () << std::endl;

	return false;
    }

    if (const std::filesystem::path first = folder / "first.psd"; std::filesystem::exists (first)) {
	const int id = window.importPsdPuppet (QString::fromStdString (first.string ()), &error);

	if (id < 0) {
	    std::cerr << "psd case: " << error.toStdString () << std::endl;
	}

	return id >= 0 && window.saveAs (folder / "ours", &error);
    }

    const json objects = window.project ()->scene ().root ().value ("objects", json::array ());

    for (const json& object : objects) {
	const int id = object.value ("id", -1);

	if (!window.isPsdPuppet (id)) {
	    continue;
	}

	const auto print = [] (const PuppetWarpDialog::Settings& settings) {
	    for (size_t i = 0; i < settings.joints.size (); i++) {
		std::cout << "  " << settings.names[i] << " parent " << settings.parents[i] << " layer "
			  << settings.placed[i].source << " at " << settings.joints[i].first << " "
			  << settings.joints[i].second << std::endl;
	    }

	    std::cout << "  " << settings.psd.dump () << ", " << settings.weights.size () << " samples, "
		      << settings.mesh.points.size () << " locked points" << std::endl;
	};

	print (*window.puppetWarpSettings (id));

	const bool made = window.reimportPsdPuppet (
	    id, QString::fromStdString ((folder / "again.psd").string ()), &error, [] (const QString& text) {
		std::cout << text.toStdString () << std::endl;

		return true;
	    }
	);

	if (!made) {
	    std::cerr << "psd case: " << error.toStdString () << std::endl;

	    return false;
	}

	print (*window.puppetWarpSettings (id));

	return window.saveAs (folder / "ours", &error);
    }

    std::cerr << "psd case: no puppet from a PSD" << std::endl;

    return false;
}
}
