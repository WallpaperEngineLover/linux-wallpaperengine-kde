#include "EditorWindow.h"

#include "AddAssetDialog.h"
#include "CameraPathDialog.h"
#include "EditorTheme.h"
#include "ForegroundSeparationDialog.h"
#include "ImportImageDialog.h"
#include "ImportModelDialog.h"
#include "MaskPaintDialog.h"
#include "MaterialPanel.h"
#include "ModelEditorDialog.h"
#include "NewWallpaperDialog.h"
#include "OpenProjectDialog.h"
#include "ParticleEditorDialog.h"
#include "PropertyForm.h"
#include "PuppetSheetDialog.h"
#include "PuppetWarpDialog.h"
#include "TexturePanel.h"
#include "TimelineDialog.h"
#include "UiTranslation.h"
#include "UserPropertyDialog.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/TextureChannels.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"
#include "WallpaperEngine/Testing/Cases/SkeletalFixtures.h"
#include "WelcomeDialog.h"

#include "PresetThumbnails.h"
#include "PreviewRenderer.h"
#include "PropertyEditors.h"
#include "Steam/FileSystem/FileSystem.h"
#include "VideoOptimizeDialog.h"
#include "VideoOptimizer.h"
#include "VideoPanel.h"
#include "ViewportWidget.h"
#include "WallpaperPicker.h"

#include "EditorHelpers.h"
#include "PreviewGlWidget.h"
#include "WallpaperEngine/Data/Assets/Package.h"
#include "WallpaperEngine/Data/Parsers/PackageParser.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/FbxReader.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/PublishFolder.h"
#include "WallpaperEngine/Editor/PuppetAttachments.h"
#include "WallpaperEngine/Editor/PuppetDepth.h"
#include "WallpaperEngine/Editor/StyledJsonWriter.h"
#include "WallpaperEngine/Editor/TexturePreview.h"
#include "WallpaperEngine/Editor/WebWallpaper.h"

#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <set>
#include <sstream>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedLayout>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTime>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <functional>

using nlohmann::json;
using WallpaperEngine::Editor::boolField;
using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::numberField;
using WallpaperEngine::Editor::ProjectBuilder;
using WallpaperEngine::Editor::readText;
using WallpaperEngine::Editor::stringField;
using WallpaperEngine::Editor::tryReadBytes;

namespace Editor {
namespace {
    std::vector<int> sceneObjectIds (const WallpaperEngine::Editor::SceneDocument& scene) {
	std::vector<int> ids;

	for (const auto& object : scene.root ()["objects"]) {
	    ids.push_back (intField (object, "id", -1));
	}

	return ids;
    }

    std::map<std::string, std::vector<uint8_t>> projectFiles (EditorWindow& window) {
	std::map<std::string, std::vector<uint8_t>> files = window.project ()->files ();

	files.erase ("scene.json");
	files.erase ("project.json");

	// a file the project holds in memory with the bytes it has on disk is the same as one it does not hold (undoing
	// the add of a file the folder already has puts the disk's bytes back into memory)
	if (window.folder ()) {
	    for (auto it = files.begin (); it != files.end ();) {
		const auto onDisk = tryReadBytes (*window.folder () / it->first);

		it = onDisk && *onDisk == it->second ? files.erase (it) : std::next (it);
	    }
	}

	return files;
    }

    void randomEdit (EditorWindow& window, std::mt19937& random, int step, const std::vector<int>& ids, int some) {
	const auto pick = [&random] (int below) {
	    return static_cast<int> (random () % static_cast<unsigned> (std::max (1, below)));
	};

	if (some >= 0 && pick (3) == 0) {
	    window.selectObject (some);
	}

	switch (pick (19)) {
	    case 0:
		window.addSolid ("solid " + QString::number (step), 20 + pick (200), 20 + pick (200));
		break;
	    case 1:
		window.addLight (pick (2) == 0 ? "lpoint" : "lspot");
		break;
	    case 2:
		window.addText ("text " + QString::number (step));
		break;
	    case 3:
		window.addParticles ("p" + QString::number (step));
		break;
	    case 4:
		window.addComposition (pick (2) == 0 ? "composelayer" : "projectlayer");
		break;
	    case 5:
		window.addCamera ();
		break;
	    case 6:
		window.setPropertyValue (
		    "origin",
		    PropertyEditors::formatVector (
			{ static_cast<double> (pick (1900)), static_cast<double> (pick (1000)), 0.0 }
		    )
		);
		break;
	    case 7:
		window.moveSelected (pick (2) == 0 ? 1 : -1);
		break;
	    case 8:
		window.duplicateSelected ();
		break;
	    case 9:
		if (ids.size () > 1) {
		    window.removeSelected ();
		}

		break;
	    case 10:
		window.renameSelected ("name " + QString::number (step));
		break;
	    case 11:
		if (ids.size () > 1) {
		    window.attachToParent (some, ids[static_cast<size_t> (pick (static_cast<int> (ids.size ())))]);
		}

		break;
	    case 12:
		window.detachFromParent (some);
		break;
	    case 13:
		window.setSelectedLocked (pick (2) == 0);
		break;
	    case 14:
		window.nudgeSelected (pick (21) - 10.0, pick (21) - 10.0);
		break;
	    case 15:
		window.undo ();
		break;
	    case 16:
		window.redo ();
		break;
	    case 17:
		{
		    QString ignored;

		    if (!window.assetsFolder ().isEmpty ()) {
			window.addEffect (pick (2) == 0 ? "tint" : "shake", &ignored);
		    }

		    break;
		}
	    default:
		window.setPropertyValue ("alpha", 0.1 * pick (11));
		break;
	}
    }

    // ids: every object has a positive one, no two objects share one (none of the 838 published scenes of the library
    // does), and every `parent` names an object that is there. Nested ids (effects, animation layers) may repeat when
    // an object is duplicated: 52 published scenes do, the original reads them fine
    bool checkIds (const std::string& text, unsigned seed) {
	const nlohmann::json root = nlohmann::json::parse (text);
	std::set<int> objectIds;

	for (const auto& object : root.value ("objects", nlohmann::json::array ())) {
	    if (!hasInteger (object, "id") || object["id"].get<int> () <= 0
		|| !objectIds.insert (object["id"].get<int> ()).second) {
		std::cerr << "stress: seed " << seed
			  << ": an object without a positive id of its own: " << object.value ("name", std::string ())
			  << std::endl;

		return false;
	    }
	}

	for (const auto& object : root.value ("objects", nlohmann::json::array ())) {
	    if (hasInteger (object, "parent") && !objectIds.count (object["parent"].get<int> ())) {
		std::cerr << "stress: seed " << seed << ": a parent that is not an object (" << object["parent"] << ")"
			  << std::endl;

		return false;
	    }
	}

	return true;
    }

    using ProjectFiles = std::map<std::string, std::vector<uint8_t>>;

    bool checkUndoRedo (
	EditorWindow& window, unsigned seed, const std::string& first, const ProjectFiles& firstFiles,
	const std::string& last, const ProjectFiles& lastFiles, int& undone
    ) {
	const auto& scene = window.project ()->scene ();

	undone = 0;

	while (scene.canUndo () && undone < 100000) {
	    window.undo ();
	    undone++;
	}

	if (scene.text () != first || projectFiles (window) != firstFiles) {
	    std::cerr << "stress: seed " << seed << ": undoing " << undone
		      << " edits did not give the first project back (scene " << (scene.text () == first) << ", files "
		      << (projectFiles (window) == firstFiles) << ")" << std::endl;

	    return false;
	}

	int redone = 0;

	while (scene.canRedo () && redone < 100000) {
	    window.redo ();
	    redone++;
	}

	if (scene.text () != last || projectFiles (window) != lastFiles || redone != undone) {
	    std::cerr << "stress: seed " << seed << ": redoing " << redone
		      << " edits did not give the last project back" << std::endl;

	    return false;
	}

	return true;
    }

    bool checkSaveAndOpen (EditorWindow& window, unsigned seed) {
	if (!window.folder ()) {
	    return true;
	}

	QString error;
	const std::string beforeSave = window.project ()->scene ().text ();
	const auto filesBeforeSave = projectFiles (window);
	const auto folder = *window.folder ();

	if (!window.save (&error) || !window.openFolder (folder, &error)) {
	    std::cerr << "stress: seed " << seed << ": saving and opening again failed: " << error.toStdString ()
		      << std::endl;

	    return false;
	}

	ProjectFiles onDisk;

	for (const auto& [path, bytes] : filesBeforeSave) {
	    onDisk[path] = tryReadBytes (folder / path).value_or (std::vector<uint8_t> ());
	}

	if (window.project ()->scene ().text () != beforeSave || onDisk != filesBeforeSave) {
	    std::cerr << "stress: seed " << seed << ": the project changed through a save and open (scene "
		      << (window.project ()->scene ().text () == beforeSave) << ", files "
		      << (onDisk == filesBeforeSave) << ")" << std::endl;

	    return false;
	}

	return true;
    }
}

bool runStressCheck (EditorWindow& window, unsigned seed, int steps) {
    if (window.project () == nullptr) {
	std::cerr << "stress: no project" << std::endl;

	return false;
    }

    std::mt19937 random (seed);
    const auto& scene = window.project ()->scene ();
    const std::string first = scene.text ();
    const auto firstFiles = projectFiles (window);

    for (int step = 0; step < steps; step++) {
	const auto ids = sceneObjectIds (scene);
	const int some = ids.empty ()
	    ? -1
	    : ids[static_cast<size_t> (
		  static_cast<int> (random () % static_cast<unsigned> (std::max (1, static_cast<int> (ids.size ()))))
	      )];

	randomEdit (window, random, step, ids, some);
    }

    while (scene.canRedo ()) {
	window.redo ();
    }

    const std::string last = scene.text ();
    const auto lastFiles = projectFiles (window);

    if (!nlohmann::json::accept (last)) {
	std::cerr << "stress: seed " << seed << ": the scene is no JSON after the edits" << std::endl;

	return false;
    }

    int undone = 0;

    if (!checkIds (last, seed) || !checkUndoRedo (window, seed, first, firstFiles, last, lastFiles, undone)) {
	return false;
    }

    const size_t layers = sceneObjectIds (scene).size ();

    if (!checkSaveAndOpen (window, seed)) {
	return false;
    }

    std::cout << "stress: seed " << seed << ", " << steps << " steps, " << undone << " undo steps, " << layers
	      << " layers: PASS" << std::endl;

    return true;
}

static bool checkSceneObjects (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	const size_t base = scene.objectCount ();
	const int solid = window.addSolid ("block", 256, 128);
	const int light = window.addLight ("lpoint");
	const int text = window.addText ("hello");
	const int particles = window.addParticles ("sparks");
	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke.png";
	QImage drawn (40, 20, QImage::Format_RGBA8888);
	QString error;

	drawn.fill (QColor (30, 160, 60));
	drawn.save (picturePath);

	const int picture = window.addImageFile (picturePath, &error);

	QFile::remove (picturePath);

	if (solid < 0 || light < 0 || text < 0 || particles < 0 || picture < 0 || scene.objectCount () != base + 5) {
	    std::cerr << "smoke: adding objects failed " << error.toStdString () << std::endl;

	    return false;
	}

	window.selectObject (solid);
	window.removeSelected ();

	if (scene.object (solid) != nullptr || scene.objectCount () != base + 4) {
	    std::cerr << "smoke: delete did not remove the layer" << std::endl;

	    return false;
	}

	window.undo ();

	if (scene.object (solid) == nullptr) {
	    std::cerr << "smoke: undo did not bring the layer back" << std::endl;

	    return false;
	}
    }

    {
	const QSize size = window.sceneSize ();
	const double cx = size.width () / 2.0;
	const double cy = size.height () / 2.0;
	const int top = window.pickObject (cx, cy);

	if (top < 0 || window.pickObject (-500.0, -500.0) != -1) {
	    std::cerr << "smoke: picking found " << top << " at the middle or something far outside" << std::endl;

	    return false;
	}

	const json before = *scene.object (top);

	if (!window.translateObject (top, 30.0, -10.0)) {
	    std::cerr << "smoke: the object could not be moved" << std::endl;

	    return false;
	}

	const auto origin = PropertyEditors::parseVector (scene.object (top)->value ("origin", std::string ()));
	const auto old = PropertyEditors::parseVector (before.value ("origin", std::string ()));

	if (!origin || !old || std::abs ((*origin)[0] - (*old)[0] - 30.0) > 1e-6
	    || std::abs ((*origin)[1] - (*old)[1] + 10.0) > 1e-6) {
	    std::cerr << "smoke: the moved origin is wrong" << std::endl;

	    return false;
	}

	window.undo ();

	if (*scene.object (top) != before) {
	    std::cerr << "smoke: undo did not put the object back" << std::endl;

	    return false;
	}
    }

    {
	const QSize size = window.sceneSize ();
	const int top = window.pickObject (size.width () / 2.0, size.height () / 2.0);
	const json untouched = *scene.object (top);

	window.selectObject (top);
	window.translateObject (top, 40.0, 25.0);

	if (!window.centerSelected () || !window.copyTransforms ()) {
	    std::cerr << "smoke: centring or copying the transforms failed" << std::endl;

	    return false;
	}

	const json copied = *scene.object (top);
	const auto centred = PropertyEditors::parseVector (copied.value ("origin", std::string ()));

	if (!centred || std::abs ((*centred)[0] - size.width () / 2.0) > 1e-6
	    || std::abs ((*centred)[1] - size.height () / 2.0) > 1e-6) {
	    std::cerr << "smoke: the centred origin is wrong" << std::endl;

	    return false;
	}

	window.rotateObject (top, 1.0);
	window.translateObject (top, 5.0, 5.0);

	const auto vectorOf = [&scene, top] (const char* key) {
	    return PropertyEditors::parseVector (scene.object (top)->value (key, std::string ()));
	};

	if (!window.pasteTransforms ()
	    || vectorOf ("origin") != PropertyEditors::parseVector (copied.value ("origin", std::string ()))
	    || vectorOf ("angles") != std::optional<std::vector<double>> (std::vector<double> { 0.0, 0.0, 0.0 })
	    || vectorOf ("scale") != std::optional<std::vector<double>> (std::vector<double> { 1.0, 1.0, 1.0 })) {
	    std::cerr << "smoke: pasting the transforms did not bring the copied ones back" << std::endl;

	    return false;
	}

	for (int i = 0; i < 5; i++) {
	    window.undo ();
	}

	if (*scene.object (top) != untouched) {
	    std::cerr << "smoke: undoing the layer menu's edits did not restore the object" << std::endl;

	    return false;
	}
    }

    {
	const QSize size = window.sceneSize ();
	const int top = window.pickObject (size.width () / 2.0, size.height () / 2.0);
	const json untouched = *scene.object (top);
	const QString source = EditorWindow::scriptTemplate ("origin", untouched["origin"]);

	if (!source.contains ("@param {Vec3} value - for property 'origin'")
	    || !window.setPropertyScript (top, "origin", source)) {
	    std::cerr << "smoke: binding a script failed" << std::endl;

	    return false;
	}

	const json& bound = (*scene.object (top))["origin"];

	if (!bound.is_object () || bound.value ("script", std::string ()) != source.toStdString ()
	    || bound["value"] != untouched["origin"] || !bound.contains ("scriptproperties")) {
	    std::cerr << "smoke: the bound origin has the wrong shape" << std::endl;

	    return false;
	}

	if (!window.setPropertyScript (top, "origin", QString ()) || *scene.object (top) != untouched) {
	    std::cerr << "smoke: taking the script off did not give the plain value back" << std::endl;

	    return false;
	}

	window.undo ();
	window.undo ();

	if (*scene.object (top) != untouched) {
	    std::cerr << "smoke: undoing the script edits did not restore the object" << std::endl;

	    return false;
	}
    }

    {
	const QSize size = window.sceneSize ();
	const int top = window.pickObject (size.width () / 2.0, size.height () / 2.0);
	const json untouched = *scene.object (top);
	const json animation = {
	    { "c0", { { { "frame", 0 }, { "value", 100.0 } }, { { "frame", 30 }, { "value", 200.0 } } } },
	    { "c1", { { { "frame", 0 }, { "value", 50.0 } }, { { "frame", 30 }, { "value", 50.0 } } } },
	    { "c2", { { { "frame", 0 }, { "value", 0.0 } }, { { "frame", 30 }, { "value", 0.0 } } } },
	    { "options",
	      { { "fps", 30.0 }, { "length", 30 }, { "mode", "loop" }, { "name", "move" }, { "wraploop", true } } }
	};

	if (TimelineDialog::componentsOf (untouched["origin"]) != 3 || TimelineDialog::componentsOf (json (1.5)) != 1
	    || TimelineDialog::componentsOf (json (true)) != 0
	    || !window.setPropertyAnimation (top, "origin", animation)) {
	    std::cerr << "smoke: binding an animation failed" << std::endl;

	    return false;
	}

	const json& bound = (*scene.object (top))["origin"];

	if (!bound.is_object () || bound["animation"] != animation || bound["value"] != untouched["origin"]) {
	    std::cerr << "smoke: the animated origin has the wrong shape" << std::endl;

	    return false;
	}

	if (!window.setPropertyAnimation (top, "origin", json ()) || *scene.object (top) != untouched) {
	    std::cerr << "smoke: taking the animation off did not give the plain value back" << std::endl;

	    return false;
	}

	window.undo ();
	window.undo ();

	if (*scene.object (top) != untouched) {
	    std::cerr << "smoke: undoing the animation edits did not restore the object" << std::endl;

	    return false;
	}
    }

    {
	const json slider = { { "type", "slider" }, { "text", "Speed" }, { "value", 2.5 },
			      { "min", 0.0 },       { "max", 10.0 },     { "step", 0.5 } };

	if (!window.setUserProperty ("speed", slider)
	    || !window.setUserProperty ("tint", { { "type", "color" }, { "text", "Tint" }, { "value", "1 0 0" } })) {
	    std::cerr << "smoke: adding user properties failed" << std::endl;

	    return false;
	}

	json properties = window.userProperties ();

	if (properties.size () != 2 || properties["speed"]["order"] != 0 || properties["tint"]["order"] != 1
	    || properties["speed"]["value"] != 2.5) {
	    std::cerr << "smoke: the user properties are wrong: " << properties.dump () << std::endl;

	    return false;
	}

	window.setPreviewValue ("speed", "3");

	if (window.previewValues ().value ("speed") != "3") {
	    std::cerr << "smoke: the previewed user property value was not kept" << std::endl;

	    return false;
	}

	window.setUserProperty (
	    "speed",
	    { { "type", "slider" },
	      { "text", "Speed 2" },
	      { "value", 3.0 },
	      { "min", 0.0 },
	      { "max", 10.0 },
	      { "step", 0.5 } }
	);
	properties = window.userProperties ();

	if (properties["speed"]["order"] != 0 || properties["speed"]["text"] != "Speed 2"
	    || !window.removeUserProperty ("tint") || window.removeUserProperty ("tint")
	    || window.userProperties ().size () != 1) {
	    std::cerr << "smoke: replacing or removing a user property went wrong" << std::endl;

	    return false;
	}

	window.removeUserProperty ("speed");

	if (!window.setSchemeColor (QColor::fromRgbF (0.25, 0.5, 0.75))
	    || std::abs (window.schemeColor ().redF () - 0.25) > 0.01
	    || std::abs (window.schemeColor ().blueF () - 0.75) > 0.01) {
	    std::cerr << "smoke: the scheme colour did not round trip" << std::endl;

	    return false;
	}

	window.removeUserProperty ("schemecolor");
    }

    {
	const json example
	    = json::parse (R"({"material": "materials/particle/halo.json", "maxcount": 500, "starttime": 0,
	    "emitter": [{"name": "sphererandom", "rate": 20, "origin": "0 0 0", "distancemax": 512}],
	    "initializer": [{"name": "lifetimerandom", "min": 3, "max": 5}, {"name": "colorrandom", "min": "255 255 255", "max": "255 255 255"}],
	    "operator": [{"name": "movement", "gravity": "0 0 0"}, {"name": "alphafade", "fadeintime": 0.5}]})");
	ParticleEditorDialog form (example, "example");

	form.show ();
	QApplication::processEvents ();

	if (form.particle () != example || ParticleEditorDialog::valueOf ("1 1 0") != json ("1 1 0")
	    || ParticleEditorDialog::valueOf ("2.5") != json (2.5)
	    || ParticleEditorDialog::valueOf ("true") != json (true)
	    || ParticleEditorDialog::textOf (json ("5")) != "\"5\""
	    || ParticleEditorDialog::textOf (json ("1 1 0")) != "1 1 0") {
	    std::cerr << "smoke: the particle form changed a particle or read a value wrong" << std::endl;

	    return false;
	}

	for (const char* section : { "emitter", "initializer", "operator", "renderer" }) {
	    for (const std::string& name : ParticleEditorDialog::namesOf (section)) {
		const json element = ParticleEditorDialog::templateOf (section, name);

		if (!element.is_object () || element.value ("name", std::string ()) != name) {
		    std::cerr << "smoke: the particle template " << section << " " << name << " is wrong" << std::endl;

		    return false;
		}
	    }
	}

	// new elements are numbered like the library's files do: one counter over renderers, initializers, emitters,
	// operators and children
	{
	    ParticleEditorDialog numbered (example, "numbered");

	    numbered.addElement ("operator", "alphafade");
	    numbered.addElement ("initializer", "sizerandom");
	    numbered.addElement ("operator", "movement");

	    std::set<int> ids;
	    const json result = numbered.particle ();

	    for (const char* section : { "initializer", "operator" }) {
		for (const auto& element : result[section]) {
		    if (element.contains ("id")) {
			ids.insert (element["id"].get<int> ());
		    }
		}
	    }

	    if (ids.size () != 3 || *ids.begin () != 1) {
		std::cerr << "smoke: new particle elements are not numbered one after the other: " << ids.size ()
			  << std::endl;

		return false;
	    }

	    {
		const json full = numbered.particle ();

		numbered.undo ();

		const json minusOne = numbered.particle ();

		numbered.undo ();
		numbered.undo ();

		const json untouched = numbered.particle ();

		numbered.redo ();
		numbered.redo ();
		numbered.redo ();

		if (!numbered.canUndo () || numbered.canRedo () || minusOne == full || untouched != example
		    || numbered.particle () != full) {
		    std::cerr << "smoke: the particle window's undo and redo" << std::endl;

		    return false;
		}
	    }
	}

	if (!window.assetsFolder ().isEmpty ()) {
	    const auto emitters
		= ParticleEditorDialog::catalogue ("emitter", window.assetsFolder () + "/../locale/ui_en-us.json");
	    const auto operators
		= ParticleEditorDialog::catalogue ("operator", window.assetsFolder () + "/../locale/ui_en-us.json");

	    if (QFileInfo::exists (window.assetsFolder () + "/../locale/ui_en-us.json")
		&& (emitters.size () != 3 || emitters[0].title != "Box random" || emitters[0].description.isEmpty ()
		    || operators.size () < 20)) {
		std::cerr << "smoke: the particle Add window lists " << emitters.size () << " emitters and "
			  << operators.size () << " operators" << std::endl;

		return false;
	    }
	}
    }

    {
	std::map<QString, json> store = { { "particles/a.json", json { { "maxcount", 10 } } },
					  { "particles/b.json", json { { "maxcount", 20 } } } };
	ParticleEditorDialog::Host host;

	host.files = { "particles/a.json", "particles/b.json" };
	host.current = "particles/a.json";
	host.load = [&store] (const QString& name) { return store[name]; };
	host.save = [&store] (const QString& name, const json& particle) { store[name] = particle; };

	ParticleEditorDialog form (store["particles/a.json"], "a");

	form.setHost (host);
	form.switchTo ("particles/b.json");

	if (form.currentFile () != "particles/b.json" || form.particle ().value ("maxcount", 0) != 20
	    || store["particles/a.json"].value ("maxcount", 0) != 10) {
	    std::cerr << "smoke: the particle window did not switch files" << std::endl;

	    return false;
	}
    }

    if (ParticleEditorDialog::sliderRange ("audioprocessingfrequencystart") != std::make_optional (std::pair { 0, 15 })
	|| ParticleEditorDialog::sliderRange ("audioprocessingfrequencyend") != std::make_optional (std::pair { 0, 15 })
	|| ParticleEditorDialog::sliderRange ("exponent") || ParticleEditorDialog::sliderRange ("rate")
	|| ParticleEditorDialog::statsRows (76, 500, 41943, 0.0321) != QStringList { "76 / 500", "0.04", "0.032" }) {
	std::cerr << "smoke: the particle window's value editors are not the original's" << std::endl;

	return false;
    }

    // the particle window draws its particle live through the engine
    if (window.previewProblem ().isEmpty () && !window.assetsFolder ().isEmpty ()) {
	QFile example (window.assetsFolder () + "/particles/example.json");
	const json particle = example.open (QIODevice::ReadOnly)
	    ? json::parse (example.readAll ().toStdString (), nullptr, false, true)
	    : json ();

	if (particle.is_object ()) {
	    ParticleEditorDialog live (particle, "example");

	    live.setPreview (window.previewEngine (), window.assetsFolder ());

	    QElapsedTimer waited;

	    waited.start ();

	    while (!live.hasPicture () && waited.elapsed () < 60000) {
		QCoreApplication::processEvents (QEventLoop::AllEvents, 100);
	    }

	    if (!live.hasPicture ()) {
		std::cerr << "smoke: the particle window got no live picture" << std::endl;

		return false;
	    }

	    // the stats overlay of the original's particle window comes with the picture: count / pool, memory and
	    // simulation time
	    while (live.statsText ().isEmpty () && waited.elapsed () < 60000) {
		QCoreApplication::processEvents (QEventLoop::AllEvents, 100);
	    }

	    if (!live.statsText ().contains ("Particle count:")
		|| !live.statsText ().contains ("Particle simulation time (ms):")) {
		std::cerr << "smoke: the particle window has no stats overlay" << std::endl;

		return false;
	    }
	}
    }

    return true;
}

static bool checkResolutionAndImports (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	const QSize before = window.sceneSizeNow ();

	if (!window.setSceneResolution (before.width () + 10, before.height () + 4)
	    || window.sceneSizeNow () != QSize (before.width () + 10, before.height () + 4)) {
	    std::cerr << "smoke: the scene resolution did not change" << std::endl;

	    return false;
	}

	window.undo ();

	if (window.sceneSizeNow () != before) {
	    std::cerr << "smoke: undoing the scene resolution" << std::endl;

	    return false;
	}

	if (window.folder ()) {
	    QImage picture (100, 60, QImage::Format_RGB32);

	    picture.fill (QColor (10, 120, 200));

	    if (!window.setPreviewImage (picture) || !std::filesystem::exists (*window.folder () / "preview.jpg")) {
		std::cerr << "smoke: the preview picture was not written" << std::endl;

		return false;
	    }
	}

	window.setStatsMode (2);

	const auto& statRows = window.viewport ()->statsRows ();

	if (std::none_of (statRows.begin (), statRows.end (), [] (const auto& row) {
		return row.first == "Active texture memory (MB):";
	    })) {
	    std::cerr << "smoke: the stats overlay has no rows" << std::endl;

	    return false;
	}

	window.setStatsMode (0);

	const int layer = window.addSolid ("attached", 20, 20);

	if (!window.setAttachment (layer, "hand") || stringField (*scene.object (layer), "attachment", "") != "hand"
	    || !window.setAttachment (layer, QString ()) || scene.object (layer)->contains ("attachment")
	    || !WallpaperEngine::Editor::attachmentNames ({ 1, 2, 3 }).empty ()) {
	    std::cerr << "smoke: the layer attachment" << std::endl;

	    return false;
	}

	window.removeSelected ();
    }

    {
	const int locked = window.addSolid ("lockable", 20, 20);

	window.setSelectedLocked (true);

	const bool on = scene.object (locked)->value ("locktransforms", false);

	window.setSelectedLocked (false);

	if (!on || scene.object (locked)->contains ("locktransforms")) {
	    std::cerr << "smoke: the layer lock was not saved or not taken out again" << std::endl;

	    return false;
	}

	window.removeSelected ();
    }

    if (!window.assetsFolder ().isEmpty ()
	&& QFileInfo::exists (window.assetsFolder () + "/fonts/RobotoMono-Regular.ttf")) {
	const int text = window.addText ("font test");
	QString error;

	if (!window.importFont (window.assetsFolder () + "/fonts/RobotoMono-Regular.ttf", &error)
	    || stringField (*scene.object (text), "font", "") != "fonts/RobotoMono-Regular.ttf"
	    || !window.project ()->file ("fonts/RobotoMono-Regular.ttf")) {
	    std::cerr << "smoke: importing a font: " << error.toStdString () << std::endl;

	    return false;
	}

	window.removeSelected ();
    }

    {
	const QString folder = QDir::tempPath () + "/lwe-editor-smoke-replace";
	QString error;

	QDir ().mkpath (folder);

	QImage first (16, 16, QImage::Format_RGBA8888);
	QImage second (16, 16, QImage::Format_RGBA8888);

	first.fill (QColor (200, 30, 30, 255));
	second.fill (QColor (30, 30, 200, 255));

	if (!first.save (folder + "/replaced.png")
	    || window.importTexture (folder + "/replaced.png", &error).isEmpty ()) {
	    std::cerr << "smoke: replacing import: " << error.toStdString () << std::endl;

	    return false;
	}

	const std::string before = window.projectFileText ("materials/replaced.tex");

	if (!second.save (folder + "/replaced.png")
	    || window.importTexture (folder + "/replaced.png", &error).isEmpty ()
	    || window.projectFileText ("materials/replaced.tex") == before) {
	    std::cerr << "smoke: replacing import changed nothing" << std::endl;

	    return false;
	}

	window.undo ();

	const bool restored = window.projectFileText ("materials/replaced.tex") == before;

	window.undo ();

	if (!restored || !window.projectFileText ("materials/replaced.tex").empty ()) {
	    std::cerr << "smoke: undo of a replacing import: restored " << restored << std::endl;

	    return false;
	}

	QDir (folder).removeRecursively ();
	std::cout << "replacing import: one undo each" << std::endl;
    }

    // the Effects list's menu: copy, paste, duplicate (right after the original), paste settings
    if (!window.assetsFolder ().isEmpty ()) {
	const int layer = window.addSolid ("effect carrier", 50, 50);
	QString error;
	const auto count = [&scene, layer] { return scene.object (layer)->value ("effects", json::array ()).size (); };

	if (window.addEffect ("tint", &error) < 0 || !window.copyEffectAt (0) || !window.pasteEffect () || count () != 2
	    || !window.duplicateEffectAt (0) || count () != 3 || !window.pasteEffectSettings (1)) {
	    std::cerr << "smoke: the effects menu: " << error.toStdString () << " effects " << count () << std::endl;

	    return false;
	}

	const json effects = (*scene.object (layer))["effects"];

	if (effects[0]["id"] == effects[1]["id"] || effects[1]["id"] == effects[2]["id"]) {
	    std::cerr << "smoke: duplicated effects share an id" << std::endl;

	    return false;
	}

	window.undo ();
	window.undo ();

	if (count () != 2) {
	    std::cerr << "smoke: undoing the pasted effects left " << count () << std::endl;

	    return false;
	}

	window.selectObject (layer);
	window.removeSelected ();
    }

    return true;
}

static bool checkAttachmentsAndImages (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	const int parent = window.addSolid ("family parent", 40, 40);
	const int child = window.addSolid ("family child", 10, 10);
	const size_t before = scene.objectCount ();

	window.attachToParent (child, parent);
	window.selectObject (parent);

	const int copy = window.duplicateSelected ();
	int copiedChild = -1;

	for (const auto& object : scene.root ()["objects"]) {
	    if (intField (object, "parent", -1) == copy) {
		copiedChild = intField (object, "id", -1);
	    }
	}

	if (copy < 0 || copy == parent || copiedChild < 0 || copiedChild == child
	    || scene.objectCount () != before + 2) {
	    std::cerr << "smoke: duplicating a layer with a child: " << scene.objectCount () - before << " new layers"
		      << std::endl;

	    return false;
	}

	window.undo ();

	if (scene.objectCount () != before) {
	    std::cerr << "smoke: one Undo did not take the copy and its child away" << std::endl;

	    return false;
	}

	for (const int layer : { child, parent }) {
	    window.selectObject (layer);
	    window.removeSelected ();
	}
    }

    {
	const QString runTag = QString::number (QCoreApplication::applicationPid ());
	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-border.png";
	QImage framed (100, 60, QImage::Format_RGBA8888);

	framed.fill (Qt::transparent);

	for (int y = 10; y < 20; y++) {
	    for (int x = 60; x < 80; x++) {
		framed.setPixelColor (x, y, QColor (220, 30, 30));
	    }
	}

	framed.save (picturePath);

	WallpaperEngine::Editor::TextureOptions asked;
	QString error;

	asked.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
	asked.pointFilter = true;

	const int cropped = window.importImage (picturePath, "smoke_border_" + runTag, asked, true, &error);

	QFile::remove (picturePath);

	const QSize size = window.sceneSizeNow ();
	const auto info
	    = cropped >= 0 && window.project ()->file (("materials/smoke_border_" + runTag + ".tex").toStdString ())
	    ? WallpaperEngine::Editor::describeTexture (
		  *window.project ()->file (("materials/smoke_border_" + runTag + ".tex").toStdString ())
	      )
	    : std::nullopt;
	const auto at = cropped >= 0
	    ? PropertyEditors::parseVector (stringField (*scene.object (cropped), "origin", ""))
	    : std::nullopt;

	if (!info || info->width != 20 || info->height != 10 || !info->pointFilter
	    || info->encoding != WallpaperEngine::Editor::TextureEncoding::Rgba8888 || !at
	    || std::abs ((*at)[0] - (size.width () / 2.0 + 20.0)) > 1e-3
	    || std::abs ((*at)[1] - (size.height () / 2.0 + 15.0)) > 1e-3) {
	    std::cerr << "smoke: importing a framed image: " << error.toStdString () << std::endl;

	    return false;
	}

	{
	    const std::string material = "smoke_border_" + runTag.toStdString ();
	    const auto offset = window.cropOffsetOf (cropped);
	    const auto stored = window.previousImport (QString::fromStdString (material));

	    window.selectObject (cropped);
	    window.translateObject (cropped, 90.0, 70.0);

	    const bool aligned = window.alignWithBackground (cropped);
	    const auto back = PropertyEditors::parseVector (stringField (*scene.object (cropped), "origin", ""));

	    QImage wider (100, 60, QImage::Format_RGBA8888);

	    wider.fill (Qt::transparent);

	    for (int y = 10; y < 20; y++) {
		for (int x = 50; x < 80; x++) {
		    wider.setPixelColor (x, y, QColor (30, 30, 220));
		}
	    }

	    const QString widerPath = QDir::tempPath () + "/lwe-editor-smoke-wider.png";

	    wider.save (widerPath);

	    const bool warned = ImportImageDialog::cropChanged (stored, ImportImageDialog::opaqueBounds (wider), 0)
		&& !ImportImageDialog::cropChanged (stored, QRect (60, 10, 20, 10), 0)
		&& ImportImageDialog::cropChanged (stored, QRect (60, 10, 20, 10), 4);
	    const size_t layers = scene.objectCount ();
	    const auto oldTexture = window.project ()->file ("materials/" + material + ".tex");
	    const int again = window.importImage (widerPath, QString::fromStdString (material), asked, true, &error);
	    const auto newTexture = window.project ()->file ("materials/" + material + ".tex");
	    const auto newInfo = newTexture ? WallpaperEngine::Editor::describeTexture (*newTexture) : std::nullopt;
	    const bool kept = again == cropped && scene.objectCount () == layers && newInfo && newInfo->width == 20
		&& newInfo->height == 10 && newTexture != oldTexture;

	    window.undo ();

	    const bool undone = window.project ()->file ("materials/" + material + ".tex") == oldTexture;

	    QFile::remove (widerPath);

	    QImage framedAgain (100, 60, QImage::Format_RGBA8888);

	    framedAgain.fill (Qt::transparent);

	    for (int y = 10; y < 20; y++) {
		for (int x = 60; x < 80; x++) {
		    framedAgain.setPixelColor (x, y, QColor (220, 30, 30));
		}
	    }

	    const QString paddedPath = QDir::tempPath () + "/lwe-editor-smoke-padded.png";

	    framedAgain.save (paddedPath);

	    const int padded = window.importImage (paddedPath, "smoke_pad_" + runTag, asked, true, &error, {}, 5);
	    const auto paddedInfo
		= padded >= 0 && window.project ()->file (("materials/smoke_pad_" + runTag + ".tex").toStdString ())
		? WallpaperEngine::Editor::describeTexture (
		      *window.project ()->file (("materials/smoke_pad_" + runTag + ".tex").toStdString ())
		  )
		: std::nullopt;

	    QFile::remove (paddedPath);

	    if (!offset || std::abs (offset->first - 20.0) > 1e-6 || std::abs (offset->second - 15.0) > 1e-6 || !stored
		|| stored->bounds != QRect (60, 10, 20, 10) || !aligned || !back
		|| std::abs ((*back)[0] - (size.width () / 2.0 + 20.0)) > 1e-3
		|| std::abs ((*back)[1] - (size.height () / 2.0 + 15.0)) > 1e-3 || !warned || !kept || !undone
		|| !paddedInfo || paddedInfo->width != 30 || paddedInfo->height != 20) {
		std::cerr << "smoke: cropped import: offset " << offset.has_value () << " stored "
			  << stored.has_value () << " aligned " << aligned << " warned " << warned << " kept " << kept
			  << " undone " << undone << " padded " << paddedInfo.has_value () << " "
			  << error.toStdString () << std::endl;

		return false;
	    }

	    window.selectObject (padded);
	    window.removeSelected ();
	    std::cout << "cropped import: cropoffset, Align with Background, re-import keeps the crop, padding"
		      << std::endl;
	}

	window.selectObject (cropped);
	window.removeSelected ();

	const QString mapPath = QDir::tempPath () + "/lwe-editor-smoke-normal.png";
	QImage normal (16, 16, QImage::Format_RGBA8888);

	normal.fill (QColor (128, 128, 255));
	normal.save (mapPath);

	const QString plainPath = QDir::tempPath () + "/lwe-editor-smoke-lit.png";

	normal.save (plainPath);

	const int lit = window.importImage (
	    plainPath, "smoke_lit_" + runTag, WallpaperEngine::Editor::TextureOptions (), false, &error, mapPath
	);

	QFile::remove (mapPath);
	QFile::remove (plainPath);

	const auto materialBytes = window.project ()->file (("materials/smoke_lit_" + runTag + ".json").toStdString ());
	const json material = lit >= 0 && materialBytes
	    ? json::parse (std::string (materialBytes->begin (), materialBytes->end ()), nullptr, false)
	    : json ();
	const auto mapInfo = window.project ()->file (("materials/smoke_lit_" + runTag + "_normal.tex").toStdString ())
	    ? WallpaperEngine::Editor::describeTexture (
		  *window.project ()->file (("materials/smoke_lit_" + runTag + "_normal.tex").toStdString ())
	      )
	    : std::nullopt;

	if (lit < 0 || !material.is_object () || material["passes"][0]["combos"].value ("NORMALMAP", 0) != 1
	    || material["passes"][0].value ("shader", "") != "genericimage4"
	    || material["passes"][0]["textures"].size () != 2 || !mapInfo
	    || mapInfo->encoding != WallpaperEngine::Editor::TextureEncoding::Rg88) {
	    std::cerr << "smoke: importing an image with a normal map: " << error.toStdString () << std::endl;

	    return false;
	}

	window.selectObject (lit);
	window.removeSelected ();
    }

    return true;
}

static bool checkCompositionsAndPuppets (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	const int a = window.addComposition ("composelayer");
	const int b = window.addComposition ("composelayer");
	const int c = window.addComposition ("composelayer");
	const int d = window.addComposition ("composelayer");
	const bool nested
	    = window.attachToParent (d, c) && window.attachToParent (c, b) && window.hierarchyError ().isEmpty ();
	const bool refused = !window.attachToParent (b, a) && !window.hierarchyError ().isEmpty ();

	if (!nested || !refused || scene.object (b)->contains ("parent")) {
	    std::cerr << "smoke: the composition nesting limit: " << nested << " " << refused << std::endl;

	    return false;
	}

	for (const int layer : { d, c, b, a }) {
	    window.selectObject (layer);
	    window.removeSelected ();
	}
    }

    {
	const int parent = window.addSolid ("parent", 100, 100);
	const int child = window.addSolid ("child", 40, 40);

	window.setPropertyValue ("origin", "500.00000 300.00000 0.00000");
	window.selectObject (parent);
	window.setPropertyValue ("origin", "1000.00000 400.00000 0.00000");
	window.setPropertyValue ("angles", "0.00000 0.00000 1.00000");
	window.setPropertyValue ("scale", "2.00000 2.00000 1.00000");
	window.selectObject (child);

	const auto world = [&scene] (int id) {
	    return *PropertyEditors::parseVector (scene.object (id)->value ("origin", std::string ("0 0 0")));
	};
	const auto before = world (child);

	if (!window.attachToParent (child, parent) || intField (*scene.object (child), "parent", -1) != parent
	    || window.attachToParent (parent, child) || window.attachToParent (child, child)) {
	    std::cerr << "smoke: attaching to a parent failed or a loop was allowed" << std::endl;

	    return false;
	}

	const auto local = world (child);
	const double dx = before[0] - 1000.0;
	const double dy = before[1] - 400.0;
	const double expectX = (dx * std::cos (1.0) + dy * std::sin (1.0)) / 2.0;
	const double expectY = (-dx * std::sin (1.0) + dy * std::cos (1.0)) / 2.0;

	if (std::abs (local[0] - expectX) > 1e-3 || std::abs (local[1] - expectY) > 1e-3) {
	    std::cerr << "smoke: the attached origin is not local to the parent" << std::endl;

	    return false;
	}

	if (!window.detachFromParent (child) || scene.object (child) == nullptr
	    || scene.object (child)->contains ("parent") || std::abs (world (child)[0] - before[0]) > 1e-3
	    || std::abs (world (child)[1] - before[1]) > 1e-3) {
	    std::cerr << "smoke: detaching did not give the place back" << std::endl;

	    return false;
	}

	window.attachToParent (child, parent);
	window.selectObject (parent);
	window.removeSelected ();

	if (scene.object (child) == nullptr || scene.object (child)->contains ("parent")
	    || std::abs (world (child)[0] - before[0]) > 1e-3 || std::abs (world (child)[1] - before[1]) > 1e-3) {
	    std::cerr << "smoke: deleting a parent moved its child" << std::endl;

	    return false;
	}

	const int camera = window.addCamera ();

	if (camera < 0 || scene.object (camera)->value ("camera", std::string ()) != "default"
	    || scene.object (camera)->value ("path", std::string ())
		!= "scripts/camera_paths_" + std::to_string (camera) + ".json"
	    || !window.project ()->file ("scripts/camera_paths_" + std::to_string (camera) + ".json").has_value ()) {
	    std::cerr << "smoke: adding a camera failed" << std::endl;

	    return false;
	}
    }

    {
	const int source = window.addSolid ("source", 70, 80);
	const int other = window.addSolid ("other", 10, 10);

	window.selectObject (source);
	window.setPropertyValue ("origin", "123.00000 45.00000 0.00000");
	window.setPropertyValue ("perspective", true);
	window.setPropertyValue ("solid", false);

	const json copied = *scene.object (source);

	window.selectObject (other);

	if (window.pasteProperties ()) {
	    std::cerr << "smoke: pasted properties that were never copied" << std::endl;

	    return false;
	}

	window.selectObject (source);
	window.copyProperties ();
	window.selectObject (other);

	const int otherId = intField (*scene.object (other), "id", -1);

	if (!window.pasteProperties ()) {
	    std::cerr << "smoke: pasting the properties failed" << std::endl;

	    return false;
	}

	json now = *scene.object (other);

	now["id"] = copied["id"];

	if (now != copied || intField (*scene.object (other), "id", -1) != otherId) {
	    std::cerr << "smoke: the pasted properties differ from the copied ones" << std::endl;

	    return false;
	}

	window.addParticles ("kind");

	if (window.pasteProperties ()) {
	    std::cerr << "smoke: image properties went onto a particle layer" << std::endl;

	    return false;
	}
    }

    {
	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-disc.png";
	QImage disc (96, 96, QImage::Format_RGBA8888);
	QString error;

	disc.fill (Qt::transparent);

	for (int y = 0; y < 96; y++) {
	    for (int x = 0; x < 96; x++) {
		if ((x - 48) * (x - 48) + (y - 48) * (y - 48) < 40 * 40) {
		    disc.setPixelColor (x, y, QColor (240, 200, 40));
		}
	    }
	}

	disc.save (picturePath);

	const int puppet = window.addPuppetFile (picturePath, 1, 8.0, &error);

	QFile::remove (picturePath);

	const json* object = puppet >= 0 ? scene.object (puppet) : nullptr;
	const auto files = window.project ()->files ();

	if (object == nullptr || !object->contains ("animationlayers")
	    || files.find ("models/lwe-editor-smoke-disc_puppet.mdl") == files.end ()) {
	    std::cerr << "smoke: adding a puppet failed " << error.toStdString () << std::endl;

	    return false;
	}

	window.setShowCapsules (true);

	const size_t edges = window.viewport ()->collisionShapeCount ();

	window.setShowCapsules (false);

	if (edges == 0 || edges % 4 != 0 || window.viewport ()->collisionShapeCount () != 0) {
	    std::cerr << "smoke: the collision capsules drew " << edges << " edges" << std::endl;

	    return false;
	}

	window.setShowPuppetOutline (true);

	const size_t outlineShapes = window.viewport ()->collisionShapeCount ();

	window.setShowPuppetOutline (false);

	if (outlineShapes < 8 || window.viewport ()->collisionShapeCount () != 0) {
	    std::cerr << "smoke: the puppet outline drew " << outlineShapes << " shapes" << std::endl;

	    return false;
	}

	window.setShowLightCones (true);

	const size_t coneBase = window.viewport ()->collisionShapeCount ();
	const int spot = window.addLight ("lspot");
	const size_t coneShapes = window.viewport ()->collisionShapeCount () - coneBase;

	window.setShowLightCones (false);

	if (spot < 0 || coneShapes != 48 * 2 + 8 || window.viewport ()->collisionShapeCount () != 0) {
	    std::cerr << "smoke: the light cone drew " << coneShapes << " shapes" << std::endl;

	    return false;
	}
    }

    return true;
}

static bool checkLightsSoundsAndEffects (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	const int typed = window.addLight ("lpoint");

	window.selectObject (typed);

	const json before = *window.project ()->scene ().object (typed);
	const bool toSpot = window.setLightType ("lspot");
	const json spot = *window.project ()->scene ().object (typed);
	const bool toSun = window.setLightType ("ldirectional");
	const json sun = *window.project ()->scene ().object (typed);
	const bool noTube = !window.scenePerspective () && window.addLight ("ltube") < 0;

	window.undo ();
	window.undo ();

	if (typed < 0 || !toSpot || !toSun || spot["light"] != "lspot" || !spot.contains ("innercone")
	    || sun["light"] != "ldirectional" || sun.contains ("innercone") || !sun.contains ("cascadedistance0")
	    || !noTube || *window.project ()->scene ().object (typed) != before) {
	    std::cerr << "smoke: light type: spot " << toSpot << " sun " << toSun << " no tube " << noTube << std::endl;

	    return false;
	}

	window.selectObject (typed);
	window.setLightType ("lspot");
	window.formValue ("castvolumetrics", true);
	window.formValue ("usecookie", true);

	const json lit = *window.project ()->scene ().object (typed);

	// a picked cookie is written as the original does (no materials/ prefix, no extension), the default is not
	const bool picked = window.setLightCookie ("cookie/flashlight3")
	    && window.project ()->scene ().object (typed)->value ("cookie", "") == "cookie/flashlight3";
	const bool dropped = window.setLightCookie ("cookie/flashlight1")
	    && !window.project ()->scene ().object (typed)->contains ("cookie");

	window.formValue ("usecookie", false);
	window.formValue ("castvolumetrics", false);

	const json off = *window.project ()->scene ().object (typed);

	if (!picked || !dropped) {
	    std::cerr << "smoke: light cookie " << picked << " " << dropped << std::endl;

	    return false;
	}

	if (!lit.value ("castvolumetrics", false) || !lit.value ("usecookie", false)
	    || lit["innercone"] != lit["outercone"] || off.contains ("usecookie") || off.contains ("castvolumetrics")) {
	    std::cerr << "smoke: light boxes: " << lit.dump () << std::endl;

	    return false;
	}

	std::cout << "light type: kind keys swap, one undo each" << std::endl;
    }

    {
	const QString wavePath = QDir::tempPath () + "/lwe-editor-smoke.wav";
	QFile wave (wavePath);
	QString error;

	if (wave.open (QIODevice::WriteOnly)) {
	    const quint32 data = 1600;
	    const auto word = [&wave] (quint32 value, int bytes) {
		for (int i = 0; i < bytes; i++) {
		    wave.putChar (static_cast<char> ((value >> (8 * i)) & 0xff));
		}
	    };

	    wave.write ("RIFF");
	    word (36 + data, 4);
	    wave.write ("WAVEfmt ");
	    word (16, 4);
	    word (1, 2);
	    word (1, 2);
	    word (8000, 4);
	    word (16000, 4);
	    word (2, 2);
	    word (16, 2);
	    wave.write ("data");
	    word (data, 4);
	    wave.write (QByteArray (static_cast<qsizetype> (data), '\0'));
	    wave.close ();
	}

	const int sound = window.addSoundFile (wavePath, &error);

	{
	    const QString second = wavePath + "-second.wav";

	    QFile::copy (wavePath, second);
	    window.selectObject (sound);

	    const json before = *scene.object (sound);

	    if (!window.addFileToSelectedSound (second, &error) || (*scene.object (sound))["sound"].size () != 2
		|| !window.removeFileFromSelectedSound (1) || *scene.object (sound) != before
		|| window.removeFileFromSelectedSound (5)) {
		std::cerr << "smoke: adding and removing a sound file failed " << error.toStdString () << std::endl;
		QFile::remove (second);

		return false;
	    }

	    QFile::remove (second);
	}

	QFile::remove (wavePath);

	const json* object = sound >= 0 ? scene.object (sound) : nullptr;
	const auto files = window.project ()->files ();

	if (object == nullptr || !object->contains ("sound") || (*object)["sound"].empty ()
	    || files.find ((*object)["sound"][0].get<std::string> ()) == files.end ()) {
	    std::cerr << "smoke: adding a sound failed " << error.toStdString () << std::endl;

	    return false;
	}
    }

    if (const auto effects = window.availableEffects (); !effects.empty ()) {
	QString error;
	const int target = scene.object (window.selectedObject ()) != nullptr
	    ? window.selectedObject ()
	    : intField (scene.root ()["objects"][0], "id", -1);

	window.selectObject (target);

	const bool hasTint = std::find (effects.begin (), effects.end (), "tint") != effects.end ();
	const int effect = window.addEffect (hasTint ? "tint" : QString::fromStdString (effects.front ()), &error);
	const json* object = scene.object (target);

	if (effect < 0 || object == nullptr || !object->contains ("effects")
	    || intField ((*object)["effects"].back (), "id", -1) != effect
	    || !window.project ()->file ((*object)["effects"].back ().value ("file", std::string ()))) {
	    std::cerr << "smoke: adding an effect failed " << error.toStdString () << std::endl;

	    return false;
	}

	{
	    const auto list = WallpaperEngine::Editor::EffectPackager::constants (
		window.availableEffects ().empty () ? std::string ()
						    : qEnvironmentVariable ("LWE_ASSETS_DIR").toStdString (),
		hasTint ? "tint" : effects.front ()
	    );

	    if (!list.empty () && list.front ().hasRange) {
		const auto& constant = list.front ();

		window.setEffectConstant (
		    effect, static_cast<int> (constant.pass), QString::fromStdString (constant.key),
		    constant.maximum * 100.0 + 1.0
		);

		const json& stored = scene.object (target)->at ("effects").back ().at ("passes").at (constant.pass);

		if (!stored.contains ("constantshadervalues")
		    || stored["constantshadervalues"].value (constant.key, -1.0) != constant.maximum) {
		    std::cerr << "smoke: the effect constant was not stored inside its range" << std::endl;

		    return false;
		}

		window.setEffectConstant (
		    effect, static_cast<int> (constant.pass), QString::fromStdString (constant.key), json ()
		);

		if (scene.object (target)->at ("effects").back ().at ("passes")[constant.pass].contains (
			"constantshadervalues"
		    )) {
		    std::cerr << "smoke: the effect constant did not go back to its default" << std::endl;

		    return false;
		}
	    }
	}

	window.removeEffect (effect);

	if (!scene.object (target)->value ("effects", json::array ()).empty ()) {
	    std::cerr << "smoke: the effect was not removed" << std::endl;

	    return false;
	}

	window.undo ();
    } else {
	std::cout << "effects skipped: no assets folder" << std::endl;
    }

    {
	const int target = window.addSolid ("props", 10, 10);
	if (!window.setPropertyValue ("alpha", 0.5) || scene.object (target)->value ("alpha", 1.0) != 0.5
	    || !window.removeProperty ("alpha") || scene.object (target)->contains ("alpha") != false
	    || window.removeProperty ("id") || window.removeProperty ("nothing")) {
	    std::cerr << "smoke: adding or removing a property failed" << std::endl;

	    return false;
	}

	bool known = false;

	for (const auto& [key, value] : EditorWindow::commonProperties ()) {
	    known = known || (key == "alpha" && value == 1.0);
	}

	if (!known) {
	    std::cerr << "smoke: the common property table lost alpha" << std::endl;

	    return false;
	}
    }

    {
	const int target = window.addSolid ("grow", 100, 50);
	const json before = *scene.object (target);

	if (!window.resizeObject (target, 2.0)
	    || scene.object (target)->value ("size", std::string ()) != "200.00000 100.00000") {
	    std::cerr << "smoke: resizing did not double the size: "
		      << scene.object (target)->value ("size", std::string ()) << std::endl;

	    return false;
	}

	window.undo ();

	if (*scene.object (target) != before || window.resizeObject (target, -1.0) || window.resizeObject (9999, 2.0)) {
	    std::cerr << "smoke: undo of the resize or a bad factor was handled wrong" << std::endl;

	    return false;
	}
    }

    return true;
}

static bool checkViewportMouse (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	window.show ();
	QApplication::processEvents ();

	ViewportWidget* view = window.viewport ();
	const QSize size = window.sceneSize ();
	const int mouse = window.addSolid ("mouse", 300, 200);
	const auto mouseEvent = [view] (QEvent::Type type, QPointF at) {
	    QMouseEvent event (
		type, at, view->mapToGlobal (at), Qt::LeftButton,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier
	    );

	    QApplication::sendEvent (view, &event);
	};
	const auto originOf = [&scene, mouse] {
	    return *PropertyEditors::parseVector (scene.object (mouse)->value ("origin", std::string ()));
	};
	const double before = originOf ()[0];
	const QPointF centre = view->toWidget ({ size.width () / 2.0, size.height () / 2.0 });

	mouseEvent (QEvent::MouseButtonPress, centre);
	mouseEvent (QEvent::MouseMove, centre + QPointF (30, 0));
	mouseEvent (QEvent::MouseButtonRelease, centre + QPointF (30, 0));

	if (window.selectedObject () != mouse || !(originOf ()[0] > before + 1.0)) {
	    std::cerr << "smoke: dragging with the mouse did not move the object (selected " << window.selectedObject ()
		      << ")" << std::endl;

	    return false;
	}

	const auto sizeOf = [&scene, mouse] {
	    return (*PropertyEditors::parseVector (scene.object (mouse)->value ("size", std::string ())))[0];
	};
	const double wide = sizeOf ();
	const QPointF corner = view->toWidget ({ originOf ()[0] + 150.0, originOf ()[1] + 100.0 });

	mouseEvent (QEvent::MouseButtonPress, corner);
	mouseEvent (QEvent::MouseMove, corner + QPointF (60, -60));
	mouseEvent (QEvent::MouseButtonRelease, corner + QPointF (60, -60));

	if (!(sizeOf () > wide + 1.0)) {
	    std::cerr << "smoke: dragging a corner did not enlarge the object" << std::endl;

	    return false;
	}

	window.undo ();
	window.undo ();

	if (!(std::abs (originOf ()[0] - before) < 1e-6)) {
	    std::cerr << "smoke: the two mouse edits are not two undo steps" << std::endl;

	    return false;
	}

	{
	    const QPointF pointer = view->toWidget ({ size.width () * 0.25, size.height () * 0.75 });
	    const QPointF sceneBefore = view->toScene (pointer);
	    QWheelEvent wheel (
		pointer, view->mapToGlobal (pointer), {}, { 0, 240 }, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
		false
	    );

	    QApplication::sendEvent (view, &wheel);

	    const QPointF sceneAfter = view->toScene (pointer);

	    if (!(view->zoom () > 1.19) || std::abs (sceneAfter.x () - sceneBefore.x ()) > 1e-6
		|| std::abs (sceneAfter.y () - sceneBefore.y ()) > 1e-6) {
		std::cerr << "smoke: the wheel did not zoom about the pointer" << std::endl;

		return false;
	    }

	    const QPointF dragged = view->toWidget ({ size.width () / 2.0, size.height () / 2.0 });
	    const auto middle = [view] (QEvent::Type type, QPointF at) {
		QMouseEvent event (
		    type, at, view->mapToGlobal (at), Qt::MiddleButton,
		    type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MiddleButton, Qt::NoModifier
		);

		QApplication::sendEvent (view, &event);
	    };

	    middle (QEvent::MouseButtonPress, dragged);
	    middle (QEvent::MouseMove, dragged + QPointF (40, 25));
	    middle (QEvent::MouseButtonRelease, dragged + QPointF (40, 25));

	    const QPointF moved = view->toWidget ({ size.width () / 2.0, size.height () / 2.0 });

	    if (std::abs (moved.x () - dragged.x () - 40.0) > 1e-6
		|| std::abs (moved.y () - dragged.y () - 25.0) > 1e-6) {
		std::cerr << "smoke: the middle button did not drag the view" << std::endl;

		return false;
	    }

	    view->resetView ();

	    if (view->zoom () != 1.0
		|| std::abs (view->toWidget ({ size.width () / 2.0, size.height () / 2.0 }).x () - centre.x ())
		    > 1e-6) {
		std::cerr << "smoke: Reset Camera did not bring the view back" << std::endl;

		return false;
	    }

	    // W, A, S, D and the arrows pan the view while they are held: a step is 900 * speed *
	    // (picture height / 1080) / zoom pixels a second, 60 steps a second (measured on the real editor), Shift
	    // twice and Ctrl 0.3 of that
	    const auto key = [view] (QEvent::Type type, int code, Qt::KeyboardModifiers modifiers) {
		QKeyEvent event (type, code, modifiers);

		QApplication::sendEvent (view, &event);
	    };
	    const double unit = 15.0 * (view->sceneRect ().height () / view->zoom () / 1080.0) / view->zoom ();
	    const QPointF home = view->toWidget ({ size.width () / 2.0, size.height () / 2.0 });
	    const auto shift = [view, &size, home] {
		const QPointF now = view->toWidget ({ size.width () / 2.0, size.height () / 2.0 });

		return now - home;
	    };

	    key (QEvent::KeyPress, Qt::Key_W, Qt::NoModifier);
	    key (QEvent::KeyRelease, Qt::Key_W, Qt::NoModifier);

	    const QPointF up = shift ();

	    key (QEvent::KeyPress, Qt::Key_D, Qt::ShiftModifier);
	    key (QEvent::KeyRelease, Qt::Key_D, Qt::ShiftModifier);
	    key (QEvent::KeyPress, Qt::Key_S, Qt::ControlModifier);
	    key (QEvent::KeyRelease, Qt::Key_S, Qt::ControlModifier);

	    const QPointF all = shift ();

	    if (std::abs (up.y () - unit) > 1e-6 || std::abs (up.x ()) > 1e-6 || std::abs (all.x () + 2.0 * unit) > 1e-6
		|| std::abs (all.y () - (unit - 0.3 * unit)) > 1e-6) {
		std::cerr << "smoke: the movement keys did not pan the view (W " << up.x () << " " << up.y ()
			  << ", all " << all.x () << " " << all.y () << ", unit " << unit << ")" << std::endl;

		return false;
	    }

	    // the view keys also moved the eye the original puts new lights at: 15 units a step at the fit zoom of a
	    // 1080 unit scene
	    const QPointF eye = view->eye ();
	    const double eyeUnit
		= 15.0 * (static_cast<double> (size.height ()) / 1080.0) / (view->zoom () * view->zoom ());

	    if (std::abs (eye.x () - 2.0 * eyeUnit) > 1e-6 || std::abs (eye.y () - (eyeUnit - 0.3 * eyeUnit)) > 1e-6) {
		std::cerr << "smoke: the view keys moved the eye by " << eye.x () << " " << eye.y () << " (unit "
			  << eyeUnit << ")" << std::endl;

		return false;
	    }

	    {
		const std::set<int> flying { Qt::Key_W, Qt::Key_D, Qt::Key_E };
		const QVector3D direction = ViewportWidget::flyDirection (flying);

		if (direction != QVector3D (1.0f, -1.0f, 1.0f)
		    || ViewportWidget::flyDirection ({ Qt::Key_Q }) != QVector3D (0.0f, 1.0f, 0.0f)
		    || ViewportWidget::flyDirection ({ Qt::Key_S, Qt::Key_A }) != QVector3D (-1.0f, 0.0f, -1.0f)) {
		    std::cerr << "smoke: the 3D view key directions are wrong" << std::endl;

		    return false;
		}
	    }

	    view->resetView ();
	}

	{
	    const auto anglesOf = [&scene, mouse] {
		return *PropertyEditors::parseVector (scene.object (mouse)->value ("angles", std::string ("0 0 0")));
	    };
	    const auto handle = view->rotationHandle ();

	    if (!handle || window.selectedObject () != mouse) {
		std::cerr << "smoke: the selected object shows no rotation handle" << std::endl;

		return false;
	    }

	    {
		const auto moveTo = [view] (QPointF at) {
		    QMouseEvent event (
			QEvent::MouseMove, at, view->mapToGlobal (at), Qt::NoButton, Qt::NoButton, Qt::NoModifier
		    );

		    QApplication::sendEvent (view, &event);
		};

		moveTo (*handle);

		const int over = view->hoveredHandle ();

		moveTo (view->toWidget ({ 5.0, 5.0 }));

		if (over != 4 || view->hoveredHandle () != -1
		    || ViewportWidget::handleColour (ViewportWidget::HandleState::Hovered) != QColor (255, 255, 0)
		    || ViewportWidget::handleColour (ViewportWidget::HandleState::Resting).red () != 94) {
		    std::cerr << "smoke: the gizmo handle under the pointer is not the hovered one (" << over << ")"
			      << std::endl;

		    return false;
		}
	    }

	    const QPointF origin (originOf ()[0], originOf ()[1]);
	    const double quarter = M_PI / 4.0;
	    const QPointF target = view->toWidget (
		origin + QPointF (200.0 * std::cos (quarter + M_PI / 2.0), 200.0 * std::sin (quarter + M_PI / 2.0))
	    );

	    mouseEvent (QEvent::MouseButtonPress, *handle);
	    mouseEvent (QEvent::MouseMove, target);
	    mouseEvent (QEvent::MouseButtonRelease, target);

	    if (std::abs (anglesOf ()[2] - quarter) > 1e-3) {
		std::cerr << "smoke: dragging the rotation handle gave " << anglesOf ()[2] << " radians" << std::endl;

		return false;
	    }

	    const double c = std::cos (quarter);
	    const double s2 = std::sin (quarter);
	    const auto pointAt = [&] (double lx, double ly) {
		return QPointF (origin.x () + lx * c - ly * s2, origin.y () + lx * s2 + ly * c);
	    };
	    const QPointF inside = pointAt (145.0, 90.0);
	    const QPointF oldCorner = origin + QPointF (150.0, 100.0);

	    if (window.pickObject (inside.x (), inside.y ()) != mouse
		|| window.pickObject (oldCorner.x () + 5.0, oldCorner.y () + 5.0) == mouse) {
		std::cerr << "smoke: a turned object is not picked where it is drawn" << std::endl;

		return false;
	    }

	    const double narrow = sizeOf ();
	    const QPointF turnedCorner = view->toWidget (pointAt (150.0, 100.0));

	    mouseEvent (QEvent::MouseButtonPress, turnedCorner);
	    mouseEvent (QEvent::MouseMove, view->toWidget (pointAt (225.0, 150.0)));
	    mouseEvent (QEvent::MouseButtonRelease, view->toWidget (pointAt (225.0, 150.0)));

	    if (!(sizeOf () > narrow * 1.4 && sizeOf () < narrow * 1.6)) {
		std::cerr << "smoke: resizing along a turned side gave " << sizeOf () << " from " << narrow
			  << std::endl;

		return false;
	    }

	    window.undo ();
	    window.undo ();

	    if (std::abs (anglesOf ()[2]) > 1e-9 || window.rotateObject (9999, 1.0)
		|| !window.rotateObject (mouse, 7.0 * M_PI / 2.0 + 0.0)
		|| std::abs (anglesOf ()[2] + M_PI / 2.0) > 1e-4) {
		std::cerr << "smoke: undoing the turn, or a turn of more than a full circle, went wrong ("
			  << anglesOf ()[2] << ")" << std::endl;

		return false;
	    }

	    window.undo ();
	}

	{
	    const auto position = [&] { return QPointF (originOf ()[0], originOf ()[1]); };
	    const QPointF start = position ();

	    view->setGizmo (ViewportWidget::Gizmo::Translate);

	    const auto arrow = view->translateHandle (0);

	    if (!arrow) {
		std::cerr << "smoke: the move tool shows no arrow" << std::endl;

		return false;
	    }

	    mouseEvent (QEvent::MouseButtonPress, *arrow);
	    mouseEvent (QEvent::MouseMove, *arrow + QPointF (40, 30));
	    mouseEvent (QEvent::MouseButtonRelease, *arrow + QPointF (40, 30));

	    if (!(position ().x () > start.x () + 10.0) || std::abs (position ().y () - start.y ()) > 1e-3) {
		std::cerr << "smoke: the x arrow did not hold the drag to x (" << position ().x () - start.x () << ", "
			  << position ().y () - start.y () << ")" << std::endl;

		return false;
	    }

	    window.undo ();

	    for (const auto tool : { ViewportWidget::Gizmo::Rotate, ViewportWidget::Gizmo::Scale }) {
		view->setGizmo (tool);

		const QPointF middle = view->toWidget (start);

		mouseEvent (QEvent::MouseButtonPress, middle);
		mouseEvent (QEvent::MouseMove, middle + QPointF (30, 20));
		mouseEvent (QEvent::MouseButtonRelease, middle + QPointF (30, 20));

		if (std::abs (position ().x () - start.x ()) > 1e-6
		    || std::abs (position ().y () - start.y ()) > 1e-6) {
		    std::cerr << "smoke: a layer was dragged by its body with the rotate or scale tool" << std::endl;

		    return false;
		}
	    }

	    view->setGizmo (ViewportWidget::Gizmo::Multi);
	}

	window.hide ();
    }

    return true;
}

static bool checkMaterialsAndCameras (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	window.setPreviewFrame (60);

	if (window.previewFrame () != 60) {
	    std::cerr << "smoke: the preview frame was not kept" << std::endl;

	    return false;
	}

	window.setPreviewFrame (5);
    }

    {
	const QString name = "smoke_undo_" + QString::number (QDateTime::currentMSecsSinceEpoch ());
	const QString path = window.newMaterial (name);

	window.undo ();

	const bool gone = window.projectText (path.toStdString ()).empty ();

	window.redo ();

	if (path.isEmpty () || !gone || window.projectText (path.toStdString ()).empty ()) {
	    std::cerr << "smoke: undo of a new material: gone " << gone << std::endl;

	    return false;
	}

	window.enterAssets ("");
    }

    // an image layer's texture goes out as a picture and comes back changed (the outside program itself is never
    // started here)
    {
	const QString file = QDir::temp ().filePath ("lwe_smoke_layer.png");
	int layer = -1;

	for (const auto& object : scene.root ().value ("objects", json::array ())) {
	    if (object.contains ("image") && object.contains ("id")
		&& !window.layerTextureName (object["id"].get<int> ()).isEmpty ()) {
		layer = object["id"].get<int> ();
	    }
	}

	if (layer < 0) {
	    std::cerr << "smoke: no image layer with a texture to send out" << std::endl;

	    return false;
	}

	{
	    QString error;
	    QImage picture (4, 4, QImage::Format_RGBA8888);

	    if (!window.exportLayerPicture (layer, file)) {
		std::cerr << "smoke: the layer's picture was not written" << std::endl;

		return false;
	    }

	    picture.fill (Qt::blue);
	    picture.save (file);

	    if (!window.importLayerPicture (layer, file, &error)) {
		std::cerr << "smoke: the layer's picture did not come back: " << error.toStdString () << std::endl;

		return false;
	    }

	    QFile::remove (file);
	}
    }

    {
	window.addCamera ();

	const json first = window.cameraPaths (false);
	const json added = window.cameraPaths (true);

	if (!first.contains ("paths") || !first["paths"].empty () || added["paths"].size () != 1
	    || CameraPathDialog::keyCount (added["paths"][0]) != 2 || !window.setCameraPaths (added)
	    || window.cameraPaths (false)["paths"].size () != 1) {
	    std::cerr << "smoke: camera paths: " << added.dump () << std::endl;

	    return false;
	}

	const int camera = window.selectedObject ();
	const auto originOf = [&scene, camera] {
	    return PropertyEditors::parseVector ((*scene.object (camera))["origin"].get<std::string> ());
	};
	const auto before = originOf ();
	const auto findPov = [&window] {
	    QPushButton* found = nullptr;

	    for (QPushButton* button : window.findChildren<QPushButton*> ()) {
		if (button->text ().endsWith ("Camera POV")) {
		    found = button;
		}
	    }

	    return found;
	};
	QPushButton* pov = findPov ();

	if (pov == nullptr || !before) {
	    std::cerr << "smoke: no Edit Camera POV button" << std::endl;

	    return false;
	}

	pov->click ();

	if (window.pointOfView () != camera || pov->text () != "Exit Camera POV" || !window.viewport ()->pointOfView ()
	    || !window.movePointOfView (100, 50)) {
	    std::cerr << "smoke: Edit Camera POV did not start" << std::endl;

	    return false;
	}

	const auto moved = originOf ();

	if (!moved || std::abs ((*moved)[0] - ((*before)[0] - 120.0)) > 1e-6
	    || std::abs ((*moved)[1] - ((*before)[1] + 60.0)) > 1e-6 || (*moved)[2] != (*before)[2]) {
	    std::cerr << "smoke: Edit Camera POV moved the origin to " << (*moved)[0] << " " << (*moved)[1]
		      << std::endl;

	    return false;
	}

	window.undo ();
	pov = findPov ();

	if (pov == nullptr) {
	    std::cerr << "smoke: the Camera POV button is gone after Undo" << std::endl;

	    return false;
	}

	pov->click ();
	pov = findPov ();

	if (pov == nullptr || originOf () != before || window.pointOfView () != -1 || pov->text () != "Edit Camera POV"
	    || window.viewport ()->pointOfView ()) {
	    std::cerr << "smoke: leaving Edit Camera POV" << std::endl;

	    return false;
	}
    }

    {
	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-texture.png";
	QImage drawn (64, 32, QImage::Format_RGBA8888);
	QString error;

	drawn.fill (QColor (200, 40, 40));
	drawn.save (picturePath);

	const QString name = window.importTexture (picturePath, &error);

	QFile::remove (picturePath);

	const QString texture = "materials/" + name + ".tex";
	WallpaperEngine::Editor::TextureOptions asked;

	asked.encoding = WallpaperEngine::Editor::TextureEncoding::Dxt1;
	asked.mipmaps = false;
	asked.clampUvs = true;

	const auto describe = [&window, &texture] () -> std::optional<WallpaperEngine::Editor::TextureInfo> {
	    const auto bytes = window.project ()->file (texture.toStdString ());

	    return bytes ? WallpaperEngine::Editor::describeTexture (*bytes) : std::nullopt;
	};

	if (name.isEmpty () || !window.showTexture (texture) || !window.retargetTexture (texture, asked)) {
	    std::cerr << "smoke: the texture properties: " << error.toStdString () << std::endl;

	    return false;
	}

	const auto info = describe ();

	if (!info || info->encoding != WallpaperEngine::Editor::TextureEncoding::Dxt1 || info->mipmaps != 1
	    || !info->clampUvs || info->width != 64 || info->height != 32) {
	    std::cerr << "smoke: the texture was not written again with the asked format" << std::endl;

	    return false;
	}

	window.undo ();

	if (!describe () || describe ()->encoding == WallpaperEngine::Editor::TextureEncoding::Dxt1) {
	    std::cerr << "smoke: undoing the texture format" << std::endl;

	    return false;
	}
    }

    {
	const QString name = "smoke_material_" + QString::number (QDateTime::currentMSecsSinceEpoch ());
	const QString path = window.newMaterial (name);

	if (path != "materials/" + name + ".json" || window.assetsDir () != "materials"
	    || !window.newMaterial (name).isEmpty () || !window.newMaterial ("a/b").isEmpty ()) {
	    std::cerr << "smoke: New Material: " << path.toStdString () << std::endl;

	    return false;
	}

	json edited = window.materialPanel ()->material ();

	edited["passes"][0]["combos"] = { { "REFLECTION", 1 } };
	edited["passes"][0]["constantshadervalues"] = { { "alpha", 0.5 } };
	emit window.materialPanel ()->changed (edited);

	const json stored = json::parse (window.projectText (path.toStdString ()), nullptr, false, true);

	if (!stored.is_object () || stored["passes"][0].value ("shader", "") != "generic4"
	    || stored["passes"][0]["combos"].value ("REFLECTION", 0) != 1
	    || stored["passes"][0]["constantshadervalues"].value ("alpha", 0.0) != 0.5
	    || stored["passes"][0].value ("blending", "") != "normal") {
	    std::cerr << "smoke: a material edit did not reach the file: " << stored.dump () << std::endl;

	    return false;
	}

	{
	    QImage picture (8, 8, QImage::Format_RGBA8888);

	    picture.fill (Qt::red);

	    const QString file = QDir::temp ().filePath ("lwe_smoke_texture.png");
	    QString error;

	    if (!picture.save (file) || !window.setMaterialTexture (1, "NORMALMAP", file, &error)) {
		std::cerr << "smoke: material texture: " << error.toStdString () << std::endl;

		return false;
	    }

	    QFile::remove (file);

	    const json withTexture = json::parse (window.projectText (path.toStdString ()), nullptr, false, true);

	    if (!withTexture.is_object () || withTexture["passes"][0]["textures"].size () != 2
		|| withTexture["passes"][0]["textures"][1] != "lwe_smoke_texture"
		|| withTexture["passes"][0]["combos"].value ("NORMALMAP", 0) != 1
		|| window.projectText ("materials/lwe_smoke_texture.tex").compare (0, 8, "TEXV0005") != 0) {
		std::cerr << "smoke: the material texture was not written: " << withTexture.dump () << std::endl;

		return false;
	    }
	}

	window.enterAssets ("");
    }

    return true;
}

static bool checkViewMenu (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    {
	window.setStatsMode (2);
	const bool always = window.viewport ()->showsStats ();

	window.setStatsMode (0);
	window.setShowHitboxes (true);

	if (!always || window.viewport ()->showsStats () || window.viewport ()->hitboxCount () == 0) {
	    std::cerr << "smoke: the stats modes or the hitbox overlay do not work" << std::endl;

	    return false;
	}

	window.setShowHitboxes (false);
	window.setShowControlPoints (true);
	window.setShowControlPoints (false);

	if (window.viewport ()->controlPointCount () != 0) {
	    std::cerr << "smoke: the control points stay after they are switched off" << std::endl;

	    return false;
	}

	if (window.viewport ()->hitboxCount () != 0) {
	    std::cerr << "smoke: the hitboxes stay after they are switched off" << std::endl;

	    return false;
	}

	const QString collideName = "collide_" + QString::number (QCoreApplication::applicationPid ());
	const int colliding = window.addParticles (collideName);
	const std::string collisionFile
	    = R"({"emitter": [], "operator": [{"name": "collisionsphere", "origin": "0 -100 0", "radius": 30}, {"name": "collisionplane", "plane": "0 1 0", "distance": -50}, {"name": "collisionbounds"}]})";

	window.project ()->addFile (
	    ("particles/" + collideName + ".json").toStdString (),
	    std::vector<uint8_t> (collisionFile.begin (), collisionFile.end ())
	);
	window.setShowParticleCollision (true);

	const size_t drawn = window.viewport ()->collisionShapeCount ();

	window.setShowParticleCollision (false);

	if (colliding < 0 || drawn != 6 || window.viewport ()->collisionShapeCount () != 0) {
	    std::cerr << "smoke: the particle collision overlay drew " << drawn << " shapes" << std::endl;

	    return false;
	}

	window.removeSelected ();
    }

    if (const auto presets = window.availablePresets (); !presets.empty ()) {
	QString error;
	const size_t objectsBefore = scene.objectCount ();
	const auto filesBefore = window.project ()->files ().size ();
	std::set<std::string> knownFiles;

	for (const auto& [path, bytes] : window.project ()->files ()) {
	    knownFiles.insert (path);
	}

	const auto ids = window.addPreset (presets.front ().first, presets.front ().second, &error);

	if (ids.empty () || scene.objectCount () != objectsBefore + ids.size ()
	    || window.project ()->files ().size () <= filesBefore) {
	    std::cerr << "smoke: adding a preset failed " << error.toStdString () << std::endl;

	    return false;
	}

	const auto filesAfter = window.project ()->files ().size ();
	size_t leftBehind = 0;

	window.undo ();

	for (const auto& [path, bytes] : window.project ()->files ()) {
	    if (!knownFiles.count (path) && !(window.folder () && std::filesystem::exists (*window.folder () / path))) {
		leftBehind++;
	    }
	}

	if (scene.objectCount () != objectsBefore || leftBehind != 0) {
	    std::cerr << "smoke: undoing a preset left " << scene.objectCount () - objectsBefore << " layers and "
		      << leftBehind << " files" << std::endl;

	    return false;
	}

	window.redo ();

	if (scene.objectCount () != objectsBefore + ids.size () || window.project ()->files ().size () != filesAfter) {
	    std::cerr << "smoke: redoing a preset did not bring everything back" << std::endl;

	    return false;
	}

	if (window.folder ()) {
	    window.setAutosave (false);

	    const bool off = window.autosaveNow ();

	    window.setAutosave (true);

	    if (off || !window.autosaveNow () || window.hasUnsavedChanges () || window.autosaveNow ()) {
		std::cerr << "smoke: autosaving: off " << off << std::endl;

		return false;
	    }
	}

	size_t tiles = 0;
	QString first;

	for (const auto& group : window.assetGroups ()) {
	    for (const auto& entry : group.entries) {
		if (entry.id.startsWith ("preset:")) {
		    tiles++;
		    first = first.isEmpty () ? entry.id : first;
		}
	    }
	}

	const size_t before = scene.objectCount ();

	window.addAssetById (first);

	if (tiles != presets.size () || scene.objectCount () <= before) {
	    std::cerr << "smoke: the preset tiles of the Add Asset window: " << tiles << " of " << presets.size ()
		      << std::endl;

	    return false;
	}

	for (const auto& object : scene.root ().value ("objects", json::array ())) {
	    if (!object.contains ("particle") || !object.contains ("id")) {
		continue;
	    }

	    const int id = object["id"].get<int> ();

	    window.selectObject (id);
	    window.setPropertyValue ("instanceoverride.alpha", 0.5);
	    window.setPropertyValue ("instanceoverride.count", 2.0);

	    const json* edited = scene.object (id);

	    if (edited == nullptr || !edited->contains ("instanceoverride")
		|| (*edited)["instanceoverride"].value ("alpha", 0.0) != 0.5
		|| (*edited)["instanceoverride"].value ("count", 0.0) != 2.0) {
		std::cerr << "smoke: the particle instance values were not written" << std::endl;

		return false;
	    }

	    window.setEmitterConnection (0, 7);
	    window.setEmitterMask (0, "masks/probe");
	    window.setEmitterConnection (0, 9);

	    const json* connected = scene.object (id);

	    if (connected == nullptr || !connected->contains ("dependencies")
		|| (*connected)["dependencies"].size () != 1 || (*connected)["dependencies"][0].value ("id", 0) != 9
		|| (*connected)["dependencies"][0].value ("type", "") != "emitterimage") {
		std::cerr << "smoke: the emitter connection was not written" << std::endl;

		return false;
	    }

	    window.setCollisionConnection (0, 11);

	    const json* collided = scene.object (id);
	    bool recorded = false;

	    for (const auto& record : collided->value ("dependencies", json::array ())) {
		recorded = recorded
		    || (record.value ("type", "") == "collisionmodel" && record.value ("id", 0) == 11
			&& record.value ("index", -1) == 0);
	    }

	    window.setCollisionConnection (0, -1);

	    if (!recorded || scene.object (id)->value ("dependencies", json::array ()).size () != 1) {
		std::cerr << "smoke: the collision model connection" << std::endl;

		return false;
	    }

	    {
		MaskPaintDialog paint (QImage (64, 64, QImage::Format_RGBA8888), QImage ());

		paint.setBrush (20, 100, 100);
		paint.beginStroke ();
		paint.dab ({ 32.0, 32.0 });

		const QImage painted = paint.mask ();
		const bool laid = painted.constScanLine (32)[32] == 255 && painted.constScanLine (0)[0] == 0
		    && painted.constScanLine (32)[45] == 0;

		paint.undo ();

		const bool undone = paint.mask ().constScanLine (32)[32] == 0;

		paint.repeat ();

		if (!laid || !undone || paint.mask () != painted || !window.saveEmitterMask (0, painted)
		    || scene.object (id)->value ("dependencies", json::array ()).empty ()
		    || (*scene.object (id))["dependencies"][0]
			    .value ("mask", std::string ())
			    .rfind ("masks/particlelayerdependency_mask_", 0)
			!= 0
		    || !window.project ()->file (
			"materials/" + (*scene.object (id))["dependencies"][0].value ("mask", std::string ()) + ".tex"
		    )) {
		    std::cerr << "smoke: painting the opacity mask: laid " << laid << " undone " << undone << std::endl;

		    return false;
		}
	    }

	    window.setEmitterConnection (0, -1);

	    if (scene.object (id)->contains ("dependencies")) {
		std::cerr << "smoke: the emitter connection was not taken away" << std::endl;

		return false;
	    }

	    window.removeProperty ("instanceoverride");

	    if (scene.object (id)->contains ("instanceoverride")) {
		std::cerr << "smoke: Reset left the instance override" << std::endl;

		return false;
	    }

	    break;
	}
    }

    return true;
}

static bool checkLivePreview (EditorWindow& window) {
    auto& scene = window.project ()->scene ();

    if (window.previewProblem ().isEmpty ()) {
	const int frames = window.collectLiveFrames (3, 60000);

	if (frames < 3 || window.livePreview ()) {
	    std::cerr << "smoke: the live preview delivered " << frames << " pictures" << std::endl;

	    return false;
	}

	std::cout << "live preview: " << frames << " pictures" << std::endl;

	const int many = window.collectLiveFrames (90, 60000);

	if (many < 90 || window.liveFramesPerSecond () < 30.0) {
	    std::cerr << "smoke: the live preview showed " << many << " pictures at " << window.liveFramesPerSecond ()
		      << " a second" << std::endl;

	    return false;
	}

	std::cout << "live preview speed: " << static_cast<int> (window.liveFramesPerSecond ()) << " pictures a second"
		  << std::endl;

	// a bigger picture is asked of the running engine, it does not start again
	if (!window.collectResizedFrame ({ 960, 540 }, 60000)) {
	    std::cerr << "smoke: the live engine did not resize its picture" << std::endl;

	    return false;
	}

	std::cout << "live preview resize: the same engine draws 960 x 540 now" << std::endl;

	if (EditorWindow::previewWidthFor (900) != 1280 || EditorWindow::previewWidthFor (1600) != 1920
	    || EditorWindow::previewWidthFor (2400) != 2560 || EditorWindow::previewWidthFor (1400) != 1280) {
	    std::cerr << "smoke: the preview width follows the shown size wrongly" << std::endl;

	    return false;
	}

	// on a Wayland or X11 session (LWE_EDITOR_SMOKE_GL, tools/check_editor_gl.sh): the pictures arrive as dma-buf
	// and the viewport draws them with the GPU; read back they are a real picture of the scene's size
	if (qEnvironmentVariableIsSet ("LWE_EDITOR_SMOKE_GL")) {
	    window.show ();
	    QApplication::processEvents ();

	    // LWE_EDITOR_SMOKE_GL_FRAMES keeps it running longer, to measure the export (LWE_FRAME_STATS in the engine)
	    const int gpuFrames = std::max (120, qEnvironmentVariableIntValue ("LWE_EDITOR_SMOKE_GL_FRAMES"));
	    const bool onGpu = window.collectGpuFrames (gpuFrames, std::max (60000, gpuFrames * 100));
	    const QImage picture = window.previewPicture ();
	    const QImage whole = window.grab ().toImage ();
	    quint64 sum = 0;

	    for (int y = 0; y < picture.height (); y += 8) {
		for (int x = 0; x < picture.width (); x += 8) {
		    sum += qGray (picture.pixel (x, y));
		}
	    }

	    std::cerr << "smoke: GPU preview: on the GPU " << onGpu << ", picture " << picture.width () << "x"
		      << picture.height () << ", window " << whole.width () << "x" << whole.height () << std::endl;

	    if (!onGpu || picture.width () < 320 || picture.height () < 180 || window.liveFramesPerSecond () < 0) {
		return false;
	    }

	    std::cout << "GPU preview: dma-buf pictures drawn by the GPU, " << picture.width () << " x "
		      << picture.height () << ", mean grey "
		      << (sum * 64 / std::max<qint64> (1, static_cast<qint64> (picture.width ()) * picture.height ()))
		      << std::endl;

	    if (const QString path = qEnvironmentVariable ("LWE_EDITOR_SMOKE_GL_PICTURE"); !path.isEmpty ()) {
		whole.save (path);
		picture.save (path + ".preview.png");
	    }

	    window.disableGpuPreview ();
	}
    }

    window.setLowFpsSimulation (true);

    if (window.previewFpsLimit () != 22) {
	std::cerr << "smoke: the low fps simulation did not limit the preview" << std::endl;

	return false;
    }

    window.setLowFpsSimulation (false);

    if (window.previewFpsLimit () != 0) {
	std::cerr << "smoke: the low fps simulation stays on" << std::endl;

	return false;
    }

    {
	const auto order = [&window] {
	    std::vector<int> ids;

	    for (const auto& object : window.project ()->scene ().root ()["objects"]) {
		ids.push_back (intField (object, "id", -1));
	    }

	    return ids;
	};
	const auto before = order ();
	const int target = before.front ();

	window.selectObject (target);
	window.moveSelected (1);

	const auto moved = order ();

	if (moved.size () != before.size () || moved[1] != target) {
	    std::cerr << "smoke: bring forward did not move the object" << std::endl;

	    return false;
	}

	window.undo ();

	if (order () != before) {
	    std::cerr << "smoke: undo did not restore the order" << std::endl;

	    return false;
	}

	if (before.size () >= 2) {
	    if (!window.reorderLayer (0, static_cast<int> (before.size ()) - 1) || order ().back () != target
		|| window.reorderLayer (2, 2)) {
		std::cerr << "smoke: dragging a layer to the end did not reorder the list" << std::endl;

		return false;
	    }

	    window.undo ();

	    if (order () != before) {
		std::cerr << "smoke: undo of the layer drag did not restore the order" << std::endl;

		return false;
	    }
	}

	window.selectObject (target);
	window.renameSelected ("renamed twice");
	window.setVisible (target, false);

	const int copy = window.duplicateSelected ();
	const json* object = scene.object (target);

	if (object == nullptr || stringField (*object, "name", std::string ()) != "renamed twice" || shownOf (*object)
	    || copy < 0 || copy == target || scene.object (copy) == nullptr
	    || stringField (*scene.object (copy), "name", "") != "renamed twice") {
	    std::cerr << "smoke: rename, visibility or duplicate failed" << std::endl;

	    return false;
	}

	{
	    const size_t count = scene.objectCount ();
	    std::vector<int> two;

	    for (const auto& object : scene.root ()["objects"]) {
		if (two.size () < 2) {
		    two.push_back (intField (object, "id", -1));
		}
	    }

	    window.selectLayers (two);

	    if (window.selectedLayerIds ().size () != 2) {
		std::cerr << "smoke: two rows were not picked" << std::endl;

		return false;
	    }

	    window.removeSelected ();

	    if (scene.objectCount () != count - 2) {
		std::cerr << "smoke: Delete did not remove both picked layers" << std::endl;

		return false;
	    }

	    window.undo ();
	    window.undo ();

	    if (scene.objectCount () != count) {
		std::cerr << "smoke: undo did not bring both layers back" << std::endl;

		return false;
	    }

	    window.selectObject (target);
	}

	{
	    std::vector<int> two;

	    for (const auto& object : scene.root ()["objects"]) {
		if (two.size () < 2) {
		    two.push_back (intField (object, "id", -1));
		}
	    }

	    const auto xOf = [&scene] (int id) {
		return (*PropertyEditors::parseVector (scene.object (id)->value ("origin", std::string ("0 0 0"))))[0];
	    };
	    const double first = xOf (two[0]);
	    const double second = xOf (two[1]);

	    window.selectLayers (two);
	    window.nudgeSelected (7.0, 0.0);

	    if (std::abs (xOf (two[0]) - first - 7.0) > 1e-6 || std::abs (xOf (two[1]) - second - 7.0) > 1e-6
		|| window.selectedLayerIds ().size () != 2) {
		std::cerr << "smoke: nudging did not move both picked layers" << std::endl;

		return false;
	    }

	    window.undo ();
	    window.undo ();
	    window.selectObject (target);
	}

	window.selectObject (target);

	const size_t objectsBefore = scene.objectCount ();

	if (!window.copyLayer ()) {
	    std::cerr << "smoke: copying a layer failed" << std::endl;

	    return false;
	}

	const int pasted = window.pasteLayer ();

	if (pasted < 0 || pasted == target || scene.objectCount () != objectsBefore + 1
	    || stringField (*scene.object (pasted), "name", "") != stringField (*scene.object (target), "name", "")) {
	    std::cerr << "smoke: pasting a layer failed" << std::endl;

	    return false;
	}
    }

    return true;
}

static bool checkExportsAndSave (EditorWindow& window, int id) {
    auto& scene = window.project ()->scene ();

    {
	const std::filesystem::path out = (QDir::tempPath () + "/lwe-editor-smoke.pkg").toStdString ();
	QString error;

	if (!window.exportPackage (out, &error)) {
	    std::cerr << "smoke: export failed: " << error.toStdString () << std::endl;

	    return false;
	}

	bool hasScene = false;
	bool hasImage = false;

	try {
	    const auto package = WallpaperEngine::Data::Parsers::PackageParser::parse (
		std::make_shared<std::ifstream> (out, std::ios::binary)
	    );

	    for (const auto& file : package->files) {
		hasScene = hasScene || file->filename == "scene.json";
		hasImage = hasImage || file->filename.ends_with (".tex");
	    }
	} catch (const std::exception& failure) {
	    std::cerr << "smoke: the exported package does not read back: " << failure.what () << std::endl;
	    std::filesystem::remove (out);

	    return false;
	}

	std::filesystem::remove (out);

	if (!hasScene || !hasImage) {
	    std::cerr << "smoke: the package lacks scene.json or the image texture" << std::endl;

	    return false;
	}
    }

    if (window.folder ()) {
	const auto folder = *window.folder ();
	const size_t count = scene.objectCount ();
	const std::string expectedName
	    = scene.object (id) != nullptr ? stringField (*scene.object (id), "name", "") : std::string ();
	QString error;

	if (!window.save (&error) || !window.openFolder (folder, &error)) {
	    std::cerr << "smoke: save and reopen failed: " << error.toStdString () << std::endl;

	    return false;
	}

	const json* again = window.project ()->scene ().object (id);

	if (window.project ()->scene ().objectCount () != count || again == nullptr
	    || stringField (*again, "name", std::string ()) != expectedName) {
	    std::cerr << "smoke: the reopened project differs from the saved one" << std::endl;

	    return false;
	}
    }

    if (const QString missing = window.previewProblem (); missing.isEmpty ()) {
	QImage picture;
	QString error;

	if (!window.renderPreviewNow (&picture, &error) || picture.isNull ()) {
	    std::cerr << "smoke: the preview failed: " << error.toStdString () << std::endl;

	    return false;
	}

	std::cout << "preview drawn: " << picture.width () << " x " << picture.height () << std::endl;

	if (const auto drawn = window.previewStats ();
	    !drawn.valid || drawn.draws == 0 || drawn.primitives < drawn.draws || drawn.programs == 0) {
	    std::cerr << "smoke: the engine's draw counts did not come back" << std::endl;

	    return false;
	}

	// an edit has to show: a red background instead of the default grey
	QImage changed;

	window.setSceneValue ("general", "clearcolor", "1.0 0.0 0.0");

	if (!window.renderPreviewNow (&changed, &error) || changed.isNull ()
	    || changed.pixel (2, 2) == picture.pixel (2, 2)) {
	    std::cerr << "smoke: the preview did not follow the clear colour edit " << error.toStdString ()
		      << std::endl;

	    return false;
	}

	window.undo ();
    } else {
	std::cout << "preview skipped: " << missing.toStdString () << std::endl;
    }

    return true;
}

static bool checkNewWallpaperWorkflow (EditorWindow& window) {
    {
	QTemporaryDir temp;
	QString error;

	if (!temp.isValid ()) {
	    std::cerr << "smoke: no temporary folder" << std::endl;

	    return false;
	}

	const std::filesystem::path root = temp.path ().toStdString ();

	window.setWorkspace (root / "workspace");

	if (!window.newWallpaper ("Flow Test", 800, 450, &error)
	    || !std::filesystem::exists (*window.folder () / "project.json")
	    || !std::filesystem::exists (*window.folder () / "scene.json")
	    || window.folder ()->filename () != "Flow-Test") {
	    std::cerr << "smoke: a new wallpaper was not made: " << error.toStdString () << std::endl;

	    return false;
	}

	{
	    NewWallpaperDialog blank (QString (), "x", false);
	    auto* templates = blank.findChild<QComboBox*> ();

	    if (templates == nullptr || templates->count () < 2 || templates->itemText (0) != "2D Scene"
		|| templates->itemText (1) != "3D Scene" || blank.result ().scene3d) {
		std::cerr << "smoke: the template list of the new wallpaper window" << std::endl;

		return false;
	    }

	    templates->setCurrentIndex (1);

	    if (!blank.result ().scene3d || !blank.result ().templateFolder.isEmpty ()) {
		std::cerr << "smoke: the 3D Scene template was not chosen" << std::endl;

		return false;
	    }
	}

	{
	    ImportModelDialog window3D ("tri.obj", { { "red", QString () }, { "", QString () } });
	    const auto defaults = window3D.options ();
	    const auto boxes = window3D.findChildren<QCheckBox*> ();

	    if (defaults.encoding != WallpaperEngine::Editor::TextureEncoding::Dxt5 || !defaults.mipmaps
		|| defaults.pointFilter || defaults.clampUvs || boxes.size () != 3) {
		std::cerr << "smoke: the Import Model window's defaults" << std::endl;

		return false;
	    }

	    boxes[0]->setChecked (true);
	    boxes[1]->setChecked (true);
	    boxes[2]->setChecked (true);

	    ImportModelDialog picking ("tri.obj", { { "red", "from_mtl.png" }, { "blue", QString () } });

	    picking.pickTexture (0, "from_mtl.png");
	    picking.pickTexture (1, "chosen.png");
	    picking.pickNormalMap (1, "nrm.png");

	    const auto picked = picking.result ().picks;

	    if (!picked.at ("red").first.isEmpty () || !picked.at ("red").second.isEmpty ()
		|| picked.at ("blue").first != "chosen.png" || picked.at ("blue").second != "nrm.png") {
		std::cerr << "smoke: the Import Model window's picks" << std::endl;

		return false;
	    }

	    const auto changed = window3D.options ();

	    if (!changed.pointFilter || changed.mipmaps || !changed.clampUvs) {
		std::cerr << "smoke: the Import Model window's boxes" << std::endl;

		return false;
	    }
	}

	if (!window.newWallpaper ("Flat Test 3D", 800, 450, &error, true)
	    || window.project ()->scene ().root ()["general"]["orthogonalprojection"] != nullptr
	    || !window.project ()->scene ().root ().contains ("camera")
	    || !std::filesystem::exists (*window.folder () / "scene.json")) {
	    std::cerr << "smoke: a new 3D wallpaper was not made: " << error.toStdString () << std::endl;

	    return false;
	}

	// a model in that 3D scene: the editor's own layout (the real compiler's mdl, generic4 material, a layer
	// without a transform)
	{
	    const QString objPath = QDir::tempPath () + "/lwe-editor-smoke-tri.obj";
	    QFile obj (objPath);

	    if (obj.open (QIODevice::WriteOnly)) {
		obj.write ("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n");
		obj.close ();
	    }

	    const int model = window.addModelFile (objPath, &error);

	    QFile::remove (objPath);

	    const json layer = model > 0 ? *window.project ()->scene ().object (model) : json ();
	    const auto mdl = window.project ()->file ("models/lwe-editor-smoke-tri/lwe-editor-smoke-tri.mdl");

	    if (model <= 0 || !mdl || mdl->size () < 8 || std::string (mdl->begin (), mdl->begin () + 8) != "MDLV0023"
		|| layer.contains ("origin")
		|| layer.value ("model", std::string ()) != "models/lwe-editor-smoke-tri/lwe-editor-smoke-tri.mdl"
		|| !window.project ()->file ("materials/models/lwe-editor-smoke-tri/DefaultMaterial.json")) {
		std::cerr << "smoke: a model in a new 3D wallpaper: " << error.toStdString () << std::endl;

		return false;
	    }
	}

	{
	    const QString fbxPath = QDir::tempPath () + "/lwe-editor-smoke-quad.fbx";
	    QFile fbx (fbxPath);

	    if (fbx.open (QIODevice::WriteOnly)) {
		fbx.write (
		    "Objects:  {\n\tGeometry: 1, \"Geometry::\", \"Mesh\" {\n\t\tVertices: *9 {\n\t\t\ta: "
		    "0,0,0,1,0,0,0,1,0\n\t\t}\n"
		    "\t\tPolygonVertexIndex: *3 {\n\t\t\ta: 0,1,-3\n\t\t}\n\t}\n\tModel: 2, \"Model::q\", \"Mesh\" "
		    "{\n\t}\n}\n"
		    "Connections:  {\n\tC: \"OO\", 1, 2\n}\n"
		);
		fbx.close ();
	    }

	    const int model = window.addModelFile (fbxPath, &error);

	    QFile::remove (fbxPath);

	    const auto mdl = window.project ()->file ("models/lwe-editor-smoke-quad/lwe-editor-smoke-quad.mdl");

	    if (model <= 0 || !mdl
		|| !window.project ()->file ("models/lwe-editor-smoke-quad/lwe-editor-smoke-quad.fbx")
		|| window.project ()->file ("models/lwe-editor-smoke-quad/lwe-editor-smoke-quad.obj")) {
		std::cerr << "smoke: an .fbx in a new 3D wallpaper: " << error.toStdString () << std::endl;

		return false;
	    }
	}

	{
	    const QString fbxPath = QDir::tempPath () + "/lwe-editor-smoke-rig.fbx";
	    QFile fbx (fbxPath);

	    if (fbx.open (QIODevice::WriteOnly)) {
		fbx.write (SkeletalFixtures::fbx_clip_mix);
		fbx.close ();
	    }

	    const int model = window.addModelFile (fbxPath, &error);

	    QFile::remove (fbxPath);

	    const std::string base = "models/lwe-editor-smoke-rig/lwe-editor-smoke-rig";
	    const auto before = window.project ()->file (base + ".mdl");

	    if (model <= 0 || !before || !window.project ()->file (base + ".fbx")) {
		std::cerr << "smoke: an animated .fbx in a new 3D wallpaper: " << error.toStdString () << std::endl;

		return false;
	    }

	    const json editor = json::parse (
		R"({"clips": [{"id": 9, "name": "cut", "animation": "walk", "start": 2, "end": 10, "matchloop": true}],
		"events": [{"name": "step", "frame": 3, "clip": 9}], "attachments": [{"name": "hand", "bone": "b1", "transform": "1 0 0 0 0 1 0 0 0 0 1 0 1 2 3 1"}]})"
	    );

	    if (!window.applyModelEditor (base + ".mdl", editor, &error)) {
		std::cerr << "smoke: the Model Editor answer was not applied: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto after = window.project ()->file (base + ".mdl");
	    const auto sidecar = window.project ()->file (base + ".json");
	    const json written
		= sidecar ? json::parse (std::string (sidecar->begin (), sidecar->end ()), nullptr, false) : json ();

	    if (!after || after->size () <= before->size () || !written.is_object () || !written.contains ("editor")
		|| written["editor"]["clips"].size () != 1 || written.value ("skinning", false) != true) {
		std::cerr << "smoke: the model was not compiled again with the Model Editor's clips" << std::endl;

		return false;
	    }

	    if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
		const auto compiled = WallpaperEngine::Editor::compileSkeletalFbx (
		    SkeletalFixtures::fbx_clip_mix, "", true, [] (const std::string&) { return std::string (); }
		);
		ModelEditorDialog::Input input = ModelEditorDialog::inputFrom (compiled);

		input.texture = [] (const std::string&) {
		    QImage board (64, 64, QImage::Format_ARGB32);

		    for (int y = 0; y < 64; y++) {
			for (int x = 0; x < 64; x++) {
			    board.setPixelColor (
				x, y, ((x / 8 + y / 8) % 2) != 0 ? QColor (230, 200, 90) : QColor (150, 70, 40)
			    );
			}
		    }

		    return board;
		};

		ModelEditorDialog rig (input);

		rig.show ();
		rig.setTab (ModelEditorDialog::AttachmentsTab);
		rig.addAttachment (input.bones.empty () ? std::string () : input.bones.front ());
		rig.clickView (rig.viewSize ().width () / 2.0, rig.viewSize ().height () / 2.0);

		if (rig.editor ()["attachments"][0]["lweorigin"] == "0 0 0") {
		    std::cerr << "smoke: a click on the model's surface did not place the attachment" << std::endl;

		    return false;
		}

		rig.grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".rig.png");
	    }

	    std::cout << "model editor: the answer is in the model's json and the model is compiled again" << std::endl;
	}

	if (!window.newWallpaper ("Flow Test", 800, 450, &error)
	    || window.project ()->scene ().root ()["general"]["orthogonalprojection"].is_null ()) {
	    std::cerr << "smoke: a new wallpaper after the 3D one: " << error.toStdString () << std::endl;

	    return false;
	}

	window.addSolid ("flow", 120, 80);
	window.setProjectTitle ("Flow Title");

	if (!window.hasUnsavedChanges () || !window.save (&error) || window.hasUnsavedChanges ()) {
	    std::cerr << "smoke: saving the new wallpaper failed: " << error.toStdString () << std::endl;

	    return false;
	}

	const auto exported = root / "library" / "777";

	if (!window.exportWallpaperFolder (exported, &error) || !std::filesystem::exists (exported / "scene.pkg")
	    || !std::filesystem::exists (exported / "project.json")) {
	    std::cerr << "smoke: the wallpaper folder was not exported: " << error.toStdString () << std::endl;

	    return false;
	}

	const auto items = WallpaperEngine::Editor::WallpaperSource::listWallpapers (root / "library");

	if (items.size () != 1 || items[0].title != "Flow Title" || !items[0].editable || items[0].id != "777") {
	    std::cerr << "smoke: the exported wallpaper is not listed as an editable library item" << std::endl;

	    return false;
	}

	window.addLibraryRoot (root / "library");

	const auto roots = window.libraryRoots ();

	if (std::find (roots.begin (), roots.end (), root / "library") == roots.end ()) {
	    std::cerr << "smoke: the library root was not offered" << std::endl;

	    return false;
	}

	const std::string originalPackage = readText (exported / "scene.pkg");

	if (!window.openItem (items[0], false, &error) || window.folder ()->filename () != "777"
	    || window.project ()->scene ().objectCount () != 1) {
	    std::cerr << "smoke: the working copy did not open with the exported scene: " << error.toStdString ()
		      << std::endl;

	    return false;
	}

	window.addText ("edited copy");
	window.save (&error);

	const std::string afterPackage = readText (exported / "scene.pkg");

	if (originalPackage != afterPackage || originalPackage.empty ()) {
	    std::cerr << "smoke: editing the working copy changed the original" << std::endl;

	    return false;
	}

	// opening it again continues the copy (two objects), starting over brings the original back (one)
	if (!window.openItem (items[0], false) || window.project ()->scene ().objectCount () != 2
	    || !window.openItem (items[0], true) || window.project ()->scene ().objectCount () != 1) {
	    std::cerr << "smoke: continuing or starting over a working copy went wrong" << std::endl;

	    return false;
	}

	if (!window.saveAs (root / "workspace" / "copy2", &error) || window.folder ()->filename () != "copy2"
	    || std::filesystem::exists (*window.folder () / ".lwe-origin")
	    || !std::filesystem::exists (root / "workspace" / "777")) {
	    std::cerr << "smoke: save as failed: " << error.toStdString () << std::endl;

	    return false;
	}

	if (!window.openPath (exported, &error) || window.folder ()->filename () != "777"
	    || !window.openPath (root / "workspace" / "copy2", &error) || window.folder ()->filename () != "copy2") {
	    std::cerr << "smoke: openPath failed: " << error.toStdString () << std::endl;

	    return false;
	}

	const auto recent = EditorWindow::recentProjects ();

	if (recent.empty () || recent.front ().filename () != "copy2" || recent.size () > 10) {
	    std::cerr << "smoke: the recent projects list is wrong (" << recent.size () << " entries)" << std::endl;

	    return false;
	}

	{
	    EditorWindow::Details details;

	    details.description = "A calm scene";
	    details.tags = { "Anime", "Nature" };
	    details.rating = "Questionable";

	    if (!window.setProjectDetails (details) || window.projectDetails ().tags.size () != 2
		|| window.projectDetails ().rating != "Questionable"
		|| window.projectDetails ().description != "A calm scene" || !window.save (&error)) {
		std::cerr << "smoke: the wallpaper details were not kept: " << error.toStdString () << std::endl;

		return false;
	    }

	    std::filesystem::path published;

	    if (!window.exportForPublishing (&published, &error)
		|| !std::filesystem::exists (published / "project.json")
		|| published.parent_path ().filename () != ".publish") {
		std::cerr << "smoke: the publish export failed: " << error.toStdString () << std::endl;

		return false;
	    }

	    {
		std::string text = readText (published / "project.json");
		const auto at = text.rfind ('}');

		if (at == std::string::npos) {
		    std::cerr << "smoke: the exported project.json is not an object" << std::endl;

		    return false;
		}

		text.insert (at, R"(,"workshopid": "4242")");
		std::ofstream (published / "project.json", std::ios::binary | std::ios::trunc) << text;
	    }

	    std::filesystem::path again;

	    if (!window.exportForPublishing (&again, &error) || again != published) {
		std::cerr << "smoke: the second publish export went elsewhere: " << error.toStdString () << std::endl;

		return false;
	    }

	    {
		const std::string text = readText (again / "project.json");

		if (text.find ("\"Nature\"") == std::string::npos || text.find ("\"Questionable\"") == std::string::npos
		    || text.find ("A calm scene") == std::string::npos) {
		    std::cerr << "smoke: the exported project.json lacks the wallpaper details" << std::endl;

		    return false;
		}
	    }

	    const auto kept = WallpaperEngine::Editor::PublishFolder::readItemId (again);

	    if (!kept || kept->id != "4242") {
		std::cerr << "smoke: the item id of the earlier upload was lost" << std::endl;

		return false;
	    }

	    if (window.workshopUrl () != "https://steamcommunity.com/sharedfiles/filedetails/?id=4242") {
		std::cerr << "smoke: the Workshop URL of the upload: " << window.workshopUrl ().toStdString ()
			  << std::endl;

		return false;
	    }

	    {
		std::filesystem::path fresh;

		if (window.uploadedItemId () != "4242" || !window.exportForPublishing (&fresh, &error, true)
		    || WallpaperEngine::Editor::PublishFolder::readItemId (fresh)) {
		    std::cerr << "smoke: the export as a new item still names item "
			      << window.uploadedItemId ().toStdString () << std::endl;

		    return false;
		}

		if (!window.uploadedItemId ().isEmpty ()) {
		    std::cerr << "smoke: the project still names an item after the export as a new item" << std::endl;

		    return false;
		}
	    }

	    if (!window.setUploadTarget ("9001", &error) || window.setUploadTarget ("12x", nullptr)
		|| window.uploadedItemId () != "9001") {
		std::cerr << "smoke: the upload target was not set, or a bad id was taken: "
			  << window.uploadedItemId ().toStdString () << std::endl;

		return false;
	    }

	    {
		std::filesystem::path chosen;

		if (!window.exportForPublishing (&chosen, &error)
		    || WallpaperEngine::Editor::PublishFolder::readItemId (chosen)->id != "9001") {
		    std::cerr << "smoke: the export does not update the chosen item: " << error.toStdString ()
			      << std::endl;

		    return false;
		}
	    }

	    const auto note = root / "handed.txt";
	    const auto standIn = root / "fake-we-manager.sh";

	    std::ofstream (standIn) << "#!/bin/sh\nprintf '%s\\n%s\\n' \"$1\" \"$2\" > '" << note.string () << "'\n";
	    std::filesystem::permissions (standIn, std::filesystem::perms::owner_all);
	    qputenv ("LWE_WE_MANAGER", QByteArray::fromStdString (standIn.string ()));

	    if (EditorWindow::weManagerProgram () != QString::fromStdString (standIn.string ())
		|| !QProcess::startDetached (
		    EditorWindow::weManagerProgram (), { "--publish", QString::fromStdString (again.string ()) }
		)) {
		std::cerr << "smoke: the stand-in for we_manager did not start" << std::endl;

		return false;
	    }

	    for (int wait = 0; wait < 50 && !std::filesystem::exists (note); wait++) {
		QThread::msleep (100);
	    }

	    std::ifstream received (note);
	    std::string flag, path;

	    std::getline (received, flag);
	    std::getline (received, path);
	    qunsetenv ("LWE_WE_MANAGER");

	    if (flag != "--publish" || path != again.string ()) {
		std::cerr << "smoke: we_manager was handed '" << flag << "' '" << path << "'" << std::endl;

		return false;
	    }
	}

	std::cout << "workflow: new, export, library, working copy, save as, publish export" << std::endl;

	if (!runWorkshopCheck (window, root / "workshop")) {
	    return false;
	}
    }

    return true;
}

static bool checkVideoWallpapers (EditorWindow& window) {
    if (!QStandardPaths::findExecutable ("ffmpeg").isEmpty ()) {
	namespace VW = WallpaperEngine::Editor::VideoWallpaper;

	QTemporaryDir temp;
	QString error;
	const QString video = temp.path () + "/smoke clip.mp4";
	QProcess make;

	make.start ("ffmpeg", { "-hide_banner", "-loglevel", "error",   "-y",
				"-f",           "lavfi",     "-i",      "testsrc2=s=1280x720:d=3:r=25",
				"-f",           "lavfi",     "-i",      "sine=frequency=330:duration=3",
				"-c:v",         "libx264",   "-preset", "ultrafast",
				"-pix_fmt",     "yuv420p",   "-c:a",    "aac",
				"-shortest",    video });
	make.waitForFinished (60000);

	if (!QFileInfo::exists (video)) {
	    std::cout << "video skipped: ffmpeg could not make a test video" << std::endl;
	} else {
	    window.setWorkspace (std::filesystem::path (temp.path ().toStdString ()) / "workspace");

	    if (!window.newVideoWallpaper (video, "Video Test", &error) || !window.isVideoProject ()
		|| window.folder ()->filename () != "Video-Test"
		|| !std::filesystem::exists (*window.folder () / "smoke clip.mp4")
		|| !std::filesystem::exists (*window.folder () / "preview.jpg") || window.videoInfo ().width != 1280
		|| window.projectTitle () != "Video Test") {
		std::cerr << "smoke: a new video wallpaper was not made: " << error.toStdString () << std::endl;

		return false;
	    }

	    auto settings = window.videoSettings ();

	    settings.tags = { "Abstract", "Test" };
	    settings.description = "made by the smoke check";

	    if (!window.setVideoSettings (settings) || !window.hasUnsavedChanges () || !window.save (&error)
		|| window.hasUnsavedChanges () || !window.setVideoPreviewFraction (0.5)) {
		std::cerr << "smoke: editing a video wallpaper failed: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto reread = VW::readSettings (*window.folder ());

	    if (!reread || reread->tags.size () != 2 || reread->preview != "preview.jpg"
		|| reread->file != "smoke clip.mp4") {
		std::cerr << "smoke: the video settings were not saved" << std::endl;

		return false;
	    }

	    // we_manager's optimization: smaller and H.265, the original video where it was
	    if (window.videoOptimizer ()->problem ().isEmpty ()) {
		VideoOptimizer& optimizer = *window.videoOptimizer ();
		QEventLoop loop;
		QTimer timeout;
		bool ok = false;
		QString failure;
		const QString clip = QString::fromStdString ((*window.folder () / "smoke clip.mp4").string ());

		{
		    VideoOptimizeDialog dialog (&optimizer, QString::fromStdString (window.folder ()->string ()), clip);
		    const QJsonObject standard = dialog.options ();

		    if (const QByteArray picture = qgetenv ("LWE_EDITOR_GRAB_OPTIMIZE"); !picture.isEmpty ()) {
			VideoOptimizeDialog shown (
			    &optimizer, QString::fromStdString (window.folder ()->string ()), clip
			);

			shown.setCutParts ({ { 0.0, 1.0 }, { 2.0, 3.0 } });
			shown.adjustSize ();
			shown.grab ().save (QString::fromLocal8Bit (picture));
		    }

		    if (standard.value ("encoder").toString () != "auto" || standard.value ("crf").toInt () != 26
			|| standard.contains ("scale") || standard.contains ("fps") || standard.contains ("cut")
			|| dialog.settings ().value ("backupOriginal").toBool (true) || !dialog.applyQuickPlan ()) {
			std::cerr << "smoke: the optimize dialog starts with the wrong options" << std::endl;

			return false;
		    }
		}

		{
		    VideoOptimizeDialog dialog (&optimizer, QString::fromStdString (window.folder ()->string ()), clip);

		    dialog.setCutParts ({ { 0.0, 1.0 }, { 2.0, 3.0 } });

		    const QJsonObject cut = dialog.options ().value ("cut").toObject ();

		    if (cut.value ("start").toDouble () != 0.0 || cut.value ("end").toDouble () != 1.0
			|| cut.value ("more").toArray ().size () != 1
			|| cut.value ("more").toArray ().at (0).toObject ().value ("start").toDouble () != 2.0) {
			std::cerr << "smoke: the optimize dialog did not send two parts" << std::endl;

			return false;
		    }

		    const QJsonObject verdict = optimizer.check (clip, dialog.options ());

		    if (verdict.value ("event") != "check") {
			std::cerr << "smoke: the tool refused two good parts: "
				  << verdict.value ("message").toString ().toStdString () << std::endl;

			return false;
		    }

		    dialog.setCutParts ({ { 0.0, 2.0 }, { 1.0, 3.0 } });

		    if (optimizer.check (clip, dialog.options ()).value ("event") == "check") {
			std::cerr << "smoke: the tool accepted overlapping parts" << std::endl;

			return false;
		    }
		}

		const auto info = optimizer.probe (clip);
		const auto kept = QObject::connect (
		    &optimizer, &VideoOptimizer::resultReady, &loop, [&] (qint64 before, qint64 after, const QString&) {
			ok = after > 0 && after < before;
			optimizer.answer (true);
		    }
		);
		const auto done
		    = QObject::connect (&optimizer, &VideoOptimizer::finished, &loop, [&] (bool) { loop.quit (); });
		const auto bad
		    = QObject::connect (&optimizer, &VideoOptimizer::failed, &loop, [&] (const QString& message) {
			  failure = message;
			  loop.quit ();
		      });

		timeout.setSingleShot (true);
		QObject::connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
		timeout.start (180000);
		optimizer.optimize (
		    QString::fromStdString (window.folder ()->string ()),
		    { { "encoder", "auto" },
		      { "crf", 30 },
		      { "scale", QJsonObject { { "width", 640 }, { "height", 360 }, { "mode", "fit" } } },
		      { "fps", 15 } },
		    {}
		);
		loop.exec ();
		QObject::disconnect (kept);
		QObject::disconnect (done);
		QObject::disconnect (bad);

		if (info.value ("codec").toString () != "h264" || !ok || !failure.isEmpty ()
		    || !window.reloadVideo (&error) || window.videoInfo ().codec != "hevc"
		    || window.videoInfo ().width != 640 || std::abs (window.videoInfo ().fps - 15.0) > 0.5) {
		    std::cerr << "smoke: the optimization failed: " << failure.toStdString () << " "
			      << error.toStdString () << " (codec " << window.videoInfo ().codec << ")" << std::endl;

		    return false;
		}

		std::cout << "video optimized: " << window.videoInfo ().codec << " " << window.videoInfo ().width << "x"
			  << window.videoInfo ().height << std::endl;
	    } else {
		std::cout << "video optimization skipped: "
			  << window.videoOptimizer ()->problem ().left (60).toStdString () << std::endl;
	    }

	    const auto library = std::filesystem::path (temp.path ().toStdString ()) / "library" / "888";

	    if (!window.exportWallpaperFolder (library, &error)
		|| !std::filesystem::exists (library / "project.json")) {
		std::cerr << "smoke: the video wallpaper was not exported: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto items = WallpaperEngine::Editor::WallpaperSource::listWallpapers (library.parent_path ());

	    if (items.size () != 1 || items[0].type != "video" || !items[0].editable
		|| items[0].title != "Video Test") {
		std::cerr << "smoke: the exported video wallpaper is not an editable item" << std::endl;

		return false;
	    }

	    window.setWorkspace (std::filesystem::path (temp.path ().toStdString ()) / "copies");

	    if (!window.openItem (items[0], false, &error) || !window.isVideoProject ()
		|| window.folder ()->filename () != "888" || window.videoSettings ().tags.size () != 2) {
		std::cerr << "smoke: the video working copy did not open: " << error.toStdString () << std::endl;

		return false;
	    }

	    if (!window.newWallpaper ("After Video", 640, 360, &error) || window.isVideoProject ()
		|| window.project () == nullptr) {
		std::cerr << "smoke: a scene could not follow a video project" << std::endl;

		return false;
	    }

	    if (qEnvironmentVariableIsSet ("LWE_EDITOR_SMOKE_WEB") && window.previewProblem ().isEmpty ()) {
		if (!window.newVideoWallpaper (video, "Video Live", &error)) {
		    std::cerr << "smoke: a video for the live preview could not be made: " << error.toStdString ()
			      << std::endl;

		    return false;
		}

		window.setLivePreview (true);

		const bool played = window.waitForPicture (
		    [] (const QImage& picture) {
			const QImage plain = picture.convertToFormat (QImage::Format_RGB32);
			const QRgb middle = plain.pixel (plain.width () / 2, plain.height () / 2);

			return plain.width () >= 640 && qRed (middle) + qGreen (middle) + qBlue (middle) > 60;
		    },
		    60000
		);

		window.setLivePreview (false);

		if (!played) {
		    std::cerr << "smoke: the engine did not play the video in the live preview" << std::endl;

		    return false;
		}

		std::cout << "video live preview: the engine plays it" << std::endl;
	    }

	    std::cout << "video wallpaper: new, edit, optimize, export, library item, working copy" << std::endl;
	}
    } else {
	std::cout << "video skipped: no ffmpeg" << std::endl;
    }

    return true;
}

static bool checkWebWallpapers (EditorWindow& window) {
    QTemporaryDir webTemp;
    QString error;

    if (!webTemp.isValid ()) {
	std::cerr << "smoke: no temporary folder for the web check" << std::endl;

	return false;
    }

    const std::filesystem::path root = webTemp.path ().toStdString ();

    std::filesystem::create_directories (root / "page" / "js");
    std::ofstream (root / "page" / "index.html") << "<html><body><script src=\"js/app.js\"></script></body></html>";
    std::ofstream (root / "page" / "js" / "app.js") << "window.wallpaperPropertyListener = {};";

    QImage picture (800, 450, QImage::Format_RGB32);

    picture.fill (Qt::darkCyan);
    picture.save (QString::fromStdString ((root / "cover.png").string ()));
    window.setWorkspace (root / "workspace");

    if (!window.newWebWallpaper (QString::fromStdString ((root / "page" / "index.html").string ()), "Web Test", &error)
	|| !window.isWebProject () || !window.isVideoProject () || window.folder ()->filename () != "Web-Test"
	|| !std::filesystem::exists (*window.folder () / "js" / "app.js")) {
	std::cerr << "smoke: a web wallpaper could not be made: " << error.toStdString () << std::endl;

	return false;
    }

    QString refused;

    if (window.useVideoFrameAsPreview () || window.replaceVideo ("/nonexistent.mp4", &refused)) {
	std::cerr << "smoke: a video action ran on a web wallpaper" << std::endl;

	return false;
    }

    auto settings = window.videoSettings ();

    settings.description = "A page";
    settings.tags = { "Abstract" };

    const json properties = json::parse (
	R"({"speed": {"type": "slider", "text": "Speed", "value": 5, "min": 0, "max": 10, "order": 1}})"
    );

    if (!window.setVideoSettings (settings)
	|| !window.useWebPreview (QString::fromStdString ((root / "cover.png").string ()), &error)
	|| !window.setWebProperties (properties, &error) || window.webProperties ()["speed"]["max"] != 10
	|| !window.save (&error)) {
	std::cerr << "smoke: editing a web wallpaper failed: " << error.toStdString () << std::endl;

	return false;
    }

    const auto reread = WallpaperEngine::Editor::VideoWallpaper::readSettings (*window.folder ());

    if (!reread || reread->type != WallpaperEngine::Editor::VideoWallpaper::ProjectType::Web
	|| reread->description != "A page" || reread->tags.size () != 1 || reread->preview != "preview.jpg"
	|| !std::filesystem::exists (*window.folder () / "preview.jpg")
	|| !WallpaperEngine::Editor::WebWallpaper::readProperties (*window.folder ()).contains ("speed")) {
	std::cerr << "smoke: the web wallpaper's project.json is wrong" << std::endl;

	return false;
    }

    if (!window.exportWallpaperFolder (root / "exported", &error)
	|| !std::filesystem::exists (root / "exported" / "js" / "app.js")
	|| !std::filesystem::exists (root / "exported" / "preview.jpg")) {
	std::cerr << "smoke: the web wallpaper was not exported: " << error.toStdString () << std::endl;

	return false;
    }

    const auto described = WallpaperEngine::Editor::WallpaperSource::describe (root / "exported");

    if (!described.editable || described.type != "web") {
	std::cerr << "smoke: the exported web wallpaper is not an editable library item" << std::endl;

	return false;
    }

    window.setWorkspace (root / "copies");

    if (!window.openItem (described, false, &error) || !window.isWebProject ()
	|| window.videoSettings ().description != "A page") {
	std::cerr << "smoke: the web working copy did not open: " << error.toStdString () << std::endl;

	return false;
    }

    if (qEnvironmentVariableIsSet ("LWE_EDITOR_SMOKE_WEB") && window.previewProblem ().isEmpty ()) {
	const auto near = [] (const QImage& image, QRgb want) {
	    const QRgb got
		= image.convertToFormat (QImage::Format_RGB32).pixel (image.width () / 2, image.height () / 2);

	    return std::abs (qRed (got) - qRed (want)) < 12 && std::abs (qGreen (got) - qGreen (want)) < 12
		&& std::abs (qBlue (got) - qBlue (want)) < 12;
	};
	const auto page = [] (const char* colour) {
	    return std::string (R"(<html><body style="margin:0"><div style="width:100vw;height:100vh;background:)")
		+ colour + "\"></div></body></html>";
	};

	window.setWorkspace (root / "live");
	std::filesystem::create_directories (root / "livepage");
	std::ofstream (root / "livepage" / "index.html") << page ("rgb(200,40,40)");

	if (!window.newWebWallpaper (
		QString::fromStdString ((root / "livepage" / "index.html").string ()), "Live Web", &error
	    )
	    || !window.waitForPicture ([&] (const QImage& image) { return near (image, qRgb (200, 40, 40)); }, 90000)) {
	    std::cerr << "smoke: the live preview of a page did not show its colour: " << error.toStdString ()
		      << std::endl;

	    return false;
	}

	std::ofstream (*window.folder () / "index.html", std::ios::trunc) << page ("rgb(30,60,210)");

	if (!window.waitForPicture ([&] (const QImage& image) { return near (image, qRgb (30, 60, 210)); }, 90000)) {
	    std::cerr << "smoke: the live preview did not follow a change of the page" << std::endl;

	    return false;
	}

	{
	    std::ofstream (*window.folder () / "index.html", std::ios::trunc)
		<< "<html><body "
		   "style=\"margin:0;background:rgb(0,0,0)\"><script>document.addEventListener('mousemove',"
		   "function(e){document.body.style.background="
		   "e.clientX<innerWidth/2?'rgb(200,40,40)':'rgb(30,60,210)'});</script></body></html>";

	    int wiggle = 0;

	    const bool left = window.waitForPicture (
		[&] (const QImage& image) {
		    window.setPreviewPointer ({ 0.1 + 0.02 * (wiggle++ % 2), 0.5 }, false);

		    return near (image, qRgb (200, 40, 40));
		},
		90000
	    );
	    const bool right = left
		&& window.waitForPicture (
		    [&] (const QImage& image) {
			window.setPreviewPointer ({ 0.9 - 0.02 * (wiggle++ % 2), 0.5 }, false);

			return near (image, qRgb (30, 60, 210));
		    },
		    30000
		);

	    if (!left || !right) {
		std::cerr << "smoke: the pointer of the preview did not reach the page (left " << left << ", right "
			  << right << ")" << std::endl;

		return false;
	    }
	}

	if (!window.useVideoFrameAsPreview () || !std::filesystem::exists (*window.folder () / "preview.jpg")) {
	    std::cerr << "smoke: the live picture did not become the preview picture" << std::endl;

	    return false;
	}

	std::cout << "web live preview: shows the page, follows its file and its pointer" << std::endl;
    }

    std::cout << "web wallpaper: new, edit, properties, preview, export, library item, working copy" << std::endl;

    return true;
}

static bool checkPictureWallpapers (EditorWindow& window) {
    QTemporaryDir temp;
    QString error;

    if (!temp.isValid ()) {
	std::cerr << "smoke: no temporary folder for the picture check" << std::endl;

	return false;
    }

    const std::filesystem::path root = temp.path ().toStdString ();
    const auto source = root / "library" / "777";

    std::filesystem::create_directories (source);

    QImage picture (400, 200, QImage::Format_RGB32);

    picture.fill (Qt::darkRed);

    // a jpeg named .jfif, the suffix Qt does not know
    if (!picture.save (QString::fromStdString ((source / "photo.jfif").string ()), "JPEG")) {
	std::cerr << "smoke: the test picture could not be written" << std::endl;

	return false;
    }

    std::ofstream (source / "project.json")
	<< R"({"file": "photo.jfif", "title": "Picture Test", "type": "scene", "general": {"properties": )"
	   R"({"schemecolor": {"order": 0, "type": "color", "value": "0.2 0.6 0.9"}}}})";

    const auto items = WallpaperEngine::Editor::WallpaperSource::listWallpapers (root / "library");

    if (items.size () != 1 || items[0].type != "image" || !items[0].editable) {
	std::cerr << "smoke: the picture wallpaper is not an editable library item" << std::endl;

	return false;
    }

    window.setWorkspace (root / "workspace");

    if (!window.openItem (items[0], false, &error) || !window.isPictureProject () || window.isWebProject ()
	|| window.videoSettings ().schemeColor != "0.2 0.6 0.9" || window.videoInfo ().width != 400) {
	std::cerr << "smoke: the picture wallpaper did not open: " << error.toStdString () << std::endl;

	return false;
    }

    QString refused;
    bool skipped = false;

    if (window.replaceVideo ("/nonexistent.mp4", &refused) || window.optimizeVideoQuick (&refused, &skipped)) {
	std::cerr << "smoke: a video action ran on a picture wallpaper" << std::endl;

	return false;
    }

    auto settings = window.videoSettings ();

    settings.title = "Picture Edited";
    settings.schemeColor = "1 0.5 0";

    if (!window.setVideoSettings (settings) || !window.useVideoFrameAsPreview () || !window.save (&error)) {
	std::cerr << "smoke: editing the picture wallpaper failed: " << error.toStdString () << std::endl;

	return false;
    }

    const auto saved = WallpaperEngine::Editor::VideoWallpaper::readSettings (*window.folder ());

    if (!saved || saved->type != WallpaperEngine::Editor::VideoWallpaper::ProjectType::Image
	|| saved->title != "Picture Edited" || saved->schemeColor != "1 0.5 0" || saved->preview != "preview.jpg"
	|| !std::filesystem::exists (*window.folder () / "preview.jpg")) {
	std::cerr << "smoke: the picture wallpaper's project.json is wrong" << std::endl;

	return false;
    }

    const auto exported = root / "out" / "778";

    if (!window.exportWallpaperFolder (exported, &error) || !std::filesystem::exists (exported / "photo.jfif")
	|| !std::filesystem::exists (exported / "preview.jpg")) {
	std::cerr << "smoke: the picture wallpaper was not exported: " << error.toStdString () << std::endl;

	return false;
    }

    if (!window.newWallpaper ("After Picture", 640, 360, &error) || window.isVideoProject ()) {
	std::cerr << "smoke: a scene could not follow a picture project" << std::endl;

	return false;
    }

    std::cout << "picture wallpaper: library item, open, edit, preview, export, video actions refused" << std::endl;

    return true;
}

static bool checkStartFromPicture (EditorWindow& window) {
    const auto fits = NewWallpaperDialog::recommendations (QSize (1920, 1080));

    if (fits.isEmpty () || fits.first () != QSize (1920, 1080)
	|| !NewWallpaperDialog::isUsualResolution (QSize (1920, 1080))
	|| NewWallpaperDialog::isUsualResolution (QSize (1000, 700))) {
	std::cerr << "smoke: the resolution recommendations are wrong" << std::endl;

	return false;
    }

    const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-unusual.png";
    QImage drawn (1000, 700, QImage::Format_RGBA8888);

    drawn.fill (QColor (30, 200, 60));
    drawn.save (picturePath);

    NewWallpaperDialog::Result chosen;
    QString error;

    chosen.name = "Smoke picture " + QString::number (QDateTime::currentMSecsSinceEpoch ());
    chosen.resolution = QSize (1024, 768);
    chosen.resizeImage = true;
    chosen.hasScheme = true;
    chosen.scheme = NewWallpaperDialog::dominantColour (drawn);

    const bool made = window.startFromPicture (picturePath, chosen, &error);

    QFile::remove (picturePath);

    if (!made || window.sceneSizeNow () != QSize (1024, 768) || window.project ()->scene ().objectCount () != 1
	|| window.schemeColor ().greenF () < 0.5) {
	std::cerr << "smoke: starting a scene from a picture: " << error.toStdString () << std::endl;

	return false;
    }

    return true;
}

static bool checkNewFromTemplates (EditorWindow& window) {
    if (!window.assetsFolder ().isEmpty ()) {
	const auto templates = NewWallpaperDialog::listTemplates (window.assetsFolder () + "/..");

	if (!templates.isEmpty ()) {
	    QString error;
	    const QString name = "Smoke template " + QString::number (QDateTime::currentMSecsSinceEpoch ());

	    if (!window.newFromTemplate (name, templates.first ().folder, QSize (1280, 720), &error)
		|| !window.folder () || !std::filesystem::exists (*window.folder () / "materials" / "cloth.tex")
		|| !window.project ()->project ().contains ("templateoptions")
		|| window.sceneSizeNow () != QSize (1280, 720)) {
		std::cerr << "smoke: a project from the template " << templates.first ().name.toStdString () << ": "
			  << error.toStdString () << " folder "
			  << (window.folder () ? window.folder ()->string () : std::string ("none")) << " tex "
			  << (window.folder ()
			      && std::filesystem::exists (*window.folder () / "materials" / "flag.tex"))
			  << " options " << window.project ()->project ().contains ("templateoptions") << " size "
			  << window.sceneSizeNow ().width () << "x" << window.sceneSizeNow ().height () << std::endl;

		return false;
	    }

	    const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-flag.png";
	    QImage flag (200, 100, QImage::Format_RGBA8888);

	    flag.fill (QColor (200, 20, 20));
	    flag.save (picturePath);

	    const bool replaced = window.replaceTemplateTexture ("materials/flag.png", picturePath, true, &error);

	    QFile::remove (picturePath);

	    bool centred = false;

	    for (const auto& object : window.project ()->scene ().root ()["objects"]) {
		const auto at = PropertyEditors::vectorField (object, "origin");

		centred = centred
		    || (object.contains ("image") && at && at->size () >= 2 && std::abs ((*at)[0] - 100.0) < 1e-6
			&& std::abs ((*at)[1] - 50.0) < 1e-6);
	    }

	    if (!replaced || !centred || !window.project ()->file ("materials/flag.tex")
		|| window.sceneSizeNow () != QSize (200, 100)
		|| window.replaceTemplateTexture ("../outside.png", picturePath, false, &error)) {
		std::cerr << "smoke: the template wizard's replace option: " << error.toStdString () << std::endl;

		return false;
	    }
	}
    }

    if (!window.assetsFolder ().isEmpty ()) {
	const auto templates = NewWallpaperDialog::listTemplates (window.assetsFolder () + "/..");
	const auto gifTemplate = std::find_if (templates.begin (), templates.end (), [] (const auto& entry) {
	    return QFileInfo (entry.folder).fileName () == "gif";
	});
	const QByteArray gif = QByteArray::fromBase64 (
	    "R0lGODlhBAACAIEAAP8AAAAAAAAAAAAAACH/"
	    "C05FVFNDQVBFMi4wAwEAAAAh+QQEFAAAACwAAAAABAACAAAIBwABCBwoMCAAIfkEBRQAAQAsAA"
	    "AAAAQAAgCBAP8AAAAAAAAAAAAACAcAAQgcKDAgADs="
	);
	const QString gifPath = QDir::tempPath () + "/lwe-editor-smoke-anim.gif";
	QFile gifFile (gifPath);

	if (!gifFile.open (QIODevice::WriteOnly)) {
	    std::cerr << "smoke: the test gif could not be written" << std::endl;

	    return false;
	}

	gifFile.write (gif);
	gifFile.close ();

	QString error;

	if (gifTemplate != templates.end ()) {
	    const QString name = "Smoke gif " + QString::number (QDateTime::currentMSecsSinceEpoch ());

	    if (!window.newFromTemplate (name, gifTemplate->folder, QSize (), &error)
		|| !window.replaceTemplateTexture ("materials/background.gif", gifPath, true, &error)) {
		QFile::remove (gifPath);
		std::cerr << "smoke: the GIF template: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto sheet = window.project ()->file ("materials/background.tex");
	    const std::string bytes = sheet ? std::string (sheet->begin (), sheet->end ()) : std::string ();

	    if (bytes.find ("TEXS0003") == std::string::npos || window.sceneSizeNow () != QSize (4, 2)) {
		QFile::remove (gifPath);
		std::cerr << "smoke: the GIF template's texture is not a sprite sheet" << std::endl;

		return false;
	    }
	}

	// the original's checkBadGIF: 4 * frames * width * height above 256 MiB (as a 32 bit number) is a size warning
	if (ImportImageDialog::gifTooLarge (10, 1920, 1080) || !ImportImageDialog::gifTooLarge (33, 1920, 1080)
	    || ImportImageDialog::gifTooLarge (2, 100, 100) || ImportImageDialog::gifFileTooLarge (gifPath)) {
	    QFile::remove (gifPath);
	    std::cerr << "smoke: the GIF size warning rule is not the original's" << std::endl;

	    return false;
	}

	const int added = window.addImageFile (gifPath, &error);
	const auto material = window.project ()->file ("materials/lwe-editor-smoke-anim.json");
	const std::string text = material ? std::string (material->begin (), material->end ()) : std::string ();

	QFile::remove (gifPath);

	if (added < 0 || text.find ("SPRITESHEET") == std::string::npos) {
	    std::cerr << "smoke: adding an animated GIF: " << error.toStdString () << std::endl;

	    return false;
	}

	std::cout << "animated GIF: template texture and Add > Image become sprite sheets" << std::endl;
    }

    return true;
}

static bool checkEffectMasks (EditorWindow& window) {
    if (!window.assetsFolder ().isEmpty ()) {
	const auto opacitySlots
	    = WallpaperEngine::Editor::EffectPackager::maskSlots (window.assetsFolder ().toStdString (), "opacity");
	const auto flow
	    = WallpaperEngine::Editor::EffectPackager::maskSlots (window.assetsFolder ().toStdString (), "waterflow");

	if (!opacitySlots.empty () && !flow.empty () && window.project ()->scene ().objectCount () > 0) {
	    QString error;
	    const json first = window.project ()->scene ().root ()["objects"][0];

	    window.selectObject (first.value ("id", 0));

	    const int effect = window.addEffect ("opacity", &error);
	    const int water = window.addEffect ("waterflow", &error);
	    const size_t before = window.project ()->scene ().objectCount ();
	    QImage grey (64, 64, QImage::Format_RGBA8888);
	    MaskPaintDialog paint (
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Grey, 128
	    );

	    grey.fill (Qt::black);
	    paint.setBrush (80, 100, 100);
	    paint.beginStroke ();
	    paint.dab ({ 64.0, 64.0 });

	    MaskPaintDialog flowDialog (
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Flow, 128
	    );

	    flowDialog.setBrush (30, 100, 100);
	    flowDialog.beginStroke ();

	    for (int x = 20; x < 100; x += 6) {
		flowDialog.dab ({ static_cast<double> (x), 64.0 });
	    }

	    const bool saved = effect >= 0 && water >= 0
		&& window.saveEffectMask (effect, 0, opacitySlots.front ().slot, "opacitymask", paint.mask ())
		&& window.saveEffectMask (water, 0, flow.front ().slot, "flowmask", flowDialog.mask ());
	    const json object = *window.project ()->scene ().object (first.value ("id", 0));
	    std::string opacityTexture;
	    std::string flowTexture;

	    for (const auto& entry : object["effects"]) {
		const json& textures = entry["passes"][0].value ("textures", json::array ());

		for (const auto& texture : textures) {
		    if (texture.is_string ()
			&& entry.value ("file", std::string ()).find ("opacity") != std::string::npos) {
			opacityTexture = texture.get<std::string> ();
		    } else if (
			texture.is_string ()
			&& entry.value ("file", std::string ()).find ("waterflow") != std::string::npos
		    ) {
			flowTexture = texture.get<std::string> ();
		    }
		}
	    }

	    const auto opacityBytes = opacityTexture.empty ()
		? std::nullopt
		: window.project ()->file ("materials/" + opacityTexture + ".tex");
	    const auto flowBytes
		= flowTexture.empty () ? std::nullopt : window.project ()->file ("materials/" + flowTexture + ".tex");
	    const auto opacityInfo
		= opacityBytes ? WallpaperEngine::Editor::describeTexture (*opacityBytes) : std::nullopt;
	    const auto flowPicture = flowBytes ? WallpaperEngine::Editor::previewTexture (*flowBytes) : std::nullopt;

	    if (!saved || !opacityTexture.starts_with ("masks/opacity_mask_")
		|| !flowTexture.starts_with ("masks/waterflow_mask_") || !opacityInfo || opacityInfo->width != 1024
		|| opacityInfo->height != 1024 || !flowPicture || flowPicture->width != 1024
		|| flowPicture->rgba.size () < 4) {
		std::cerr << "smoke: effect masks: " << error.toStdString () << " saved " << saved << " opacity "
			  << opacityTexture << " flow " << flowTexture << std::endl;

		return false;
	    }

	    const size_t middle = (static_cast<size_t> (512) * 1024 + 512) * 4;

	    if (flowPicture->rgba[middle] >= 120 || std::abs (flowPicture->rgba[middle + 1] - 127) > 3
		|| flowPicture->rgba[0] != 127) {
		std::cerr << "smoke: flow mask colours " << int (flowPicture->rgba[middle]) << " "
			  << int (flowPicture->rgba[middle + 1]) << " " << int (flowPicture->rgba[0]) << std::endl;

		return false;
	    }

	    window.setEffectTexture (effect, 0, opacitySlots.front ().slot, QString ());

	    const json after = *window.project ()->scene ().object (first.value ("id", 0));

	    if (after["effects"][0]["passes"][0].contains ("textures")
		|| window.project ()->scene ().objectCount () != before) {
		std::cerr << "smoke: effect masks: the slot is not back to the default" << std::endl;

		return false;
	    }

	    std::cout << "effect masks: opacity and flow masks painted, library texture format, slot reset"
		      << std::endl;
	}
    }

    return true;
}

static bool checkModelAndImageFiles (EditorWindow& window) {
    {
	const QString folder = QDir::tempPath () + "/lwe-editor-smoke-model";
	QString error;

	QDir ().mkpath (folder);

	QImage skin (4, 4, QImage::Format_RGBA8888);

	skin.fill (QColor (200, 120, 40));
	skin.save (folder + "/skin.png");

	QFile mtl (folder + "/tri.mtl");
	QFile obj (folder + "/tri.obj");

	if (!mtl.open (QIODevice::WriteOnly) || !obj.open (QIODevice::WriteOnly)) {
	    std::cerr << "smoke: the test model could not be written" << std::endl;

	    return false;
	}

	mtl.write ("newmtl skin\nKd 1 1 1\nmap_Kd skin.png\n");
	mtl.close ();
	obj.write ("mtllib tri.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl skin\nf 1/1 2/2 3/3\n");
	obj.close ();

	const size_t before = window.project ()->scene ().objectCount ();
	const int id = window.addModelFile (folder + "/tri.obj", &error);
	const bool filesThere = window.project ()->file ("models/tri/tri.mdl").has_value ()
	    && window.project ()->file ("materials/models/tri/skin.tex").has_value ();
	const size_t added = window.project ()->scene ().objectCount () - before;

	QDir (folder).removeRecursively ();

	if (id < 0 || !filesThere || added != 2) {
	    std::cerr << "smoke: importing a model: " << error.toStdString () << " files " << filesThere << " objects "
		      << added << std::endl;

	    return false;
	}

	window.undo ();

	if (window.project ()->scene ().objectCount () != before + 1
	    && window.project ()->scene ().objectCount () != before) {
	    std::cerr << "smoke: importing a model: Undo" << std::endl;

	    return false;
	}

	std::cout << "model import: .obj, .mtl, texture, light" << std::endl;
    }

    {
	QImage drawn (120, 80, QImage::Format_RGBA8888);

	drawn.fill (QColor (30, 90, 200));

	{
	    QPainter painter (&drawn);

	    painter.setPen (Qt::NoPen);
	    painter.setBrush (QColor (220, 40, 40));
	    painter.drawEllipse (QPointF (60, 40), 25, 25);
	}

	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-separation.png";
	QString error;

	drawn.save (picturePath);

	const int layer = window.addImageFile (picturePath, &error);

	QFile::remove (picturePath);

	const size_t before = window.project ()->scene ().objectCount ();
	const QString name = window.layerTextureNameOf (layer);
	const auto image = window.layerTextureOf (layer);

	if (layer < 0 || !image || name.isEmpty ()) {
	    std::cerr << "smoke: foreground separation: no layer picture: " << error.toStdString () << std::endl;

	    return false;
	}

	const auto original = window.project ()->file ("materials/" + name.toStdString () + ".tex");
	ForegroundSeparationDialog dialog (*image);

	dialog.markDisc (QPointF (60, 40), 6, WallpaperEngine::Editor::SeparationMark::Foreground);
	dialog.markDisc (QPointF (6, 6), 5, WallpaperEngine::Editor::SeparationMark::Background);
	dialog.markPolygon (
	    { { 100, 60 }, { 118, 60 }, { 118, 78 }, { 100, 78 } }, WallpaperEngine::Editor::SeparationMark::Background
	);
	dialog.recalculate ();

	const auto result = dialog.result ();

	if (!result || !window.applyForegroundSeparation (layer, result->foreground, result->background, &error)
	    || window.project ()->scene ().objectCount () != before + 1
	    || window.project ()->file ("materials/" + name.toStdString () + ".tex") == original) {
	    std::cerr << "smoke: foreground separation: " << error.toStdString () << std::endl;

	    return false;
	}

	window.undo ();

	if (window.project ()->scene ().objectCount () != before
	    || window.project ()->file ("materials/" + name.toStdString () + ".tex") != original) {
	    std::cerr << "smoke: foreground separation: one Undo does not take everything back" << std::endl;

	    return false;
	}

	std::cout << "foreground separation: mask, new layer, picture without it, one undo" << std::endl;

	{
	    PuppetSheetDialog sheetDialog (*image);
	    const int arm = sheetDialog.addLimb (0, "arm");
	    const int leg = sheetDialog.addLimb (0, "leg");
	    WallpaperEngine::Editor::SeparationMask halfLeft { image->width, image->height, {} };
	    WallpaperEngine::Editor::SeparationMask wider = halfLeft;

	    for (int y = 0; y < image->height; y++) {
		for (int x = 0; x < image->width; x++) {
		    halfLeft.alpha.push_back (x < 50 ? 255 : 0);
		    wider.alpha.push_back (x < 80 ? 255 : 0);
		}
	    }

	    // the second limb is cut from what the first left, so it cannot go first
	    const bool order = !sheetDialog.separate (leg, wider);
	    const bool cut = sheetDialog.separate (arm, halfLeft) && sheetDialog.separate (leg, wider);
	    const auto limbs = sheetDialog.limbs ();
	    const auto sheet = WallpaperEngine::Editor::makeCharacterSheet (limbs);

	    if (!order || !cut || !sheetDialog.complete () || limbs.size () != 3 || !sheet) {
		std::cerr << "smoke: character sheet: " << order << cut << " " << limbs.size () << std::endl;

		return false;
	    }

	    const int made = window.applyCharacterSheet (layer, sheet->image, &error);
	    const QString sheetName = made >= 0 ? window.layerTextureNameOf (made) : QString ();
	    const auto sheetPicture = made >= 0 ? window.layerTextureOf (made) : std::nullopt;

	    if (made < 0 || window.project ()->scene ().objectCount () != before || !sheetPicture
		|| sheetPicture->width != sheet->image.width || sheetPicture->height != sheet->image.height) {
		std::cerr << "smoke: character sheet layer: " << error.toStdString () << std::endl;

		return false;
	    }

	    window.undo ();

	    if (window.project ()->scene ().objectCount () != before
		|| window.project ()->scene ().object (layer) == nullptr
		|| window.project ()->scene ().object (made) != nullptr) {
		std::cerr << "smoke: character sheet: one Undo does not give the layer back" << std::endl;

		return false;
	    }

	    std::cout << "character sheet: limbs cut in order, packed, replaced the layer, one undo" << std::endl;
	}
    }

    {
	const auto projects = OpenProjectDialog::list (window.workspace ());
	const bool listed = window.folder ()
	    && std::any_of (projects.begin (), projects.end (), [&window] (const OpenProjectDialog::Entry& entry) {
				return entry.folder == *window.folder ();
			    });

	if (!listed || !OpenProjectDialog::deletable (window.workspace (), window.workspace () / "some project")
	    || OpenProjectDialog::deletable (window.workspace (), window.workspace ())
	    || OpenProjectDialog::deletable (window.workspace (), window.workspace () / "a" / "b")
	    || OpenProjectDialog::deletable (window.workspace (), window.workspace () / ".." / "elsewhere")) {
	    std::cerr << "smoke: the project list: " << projects.size () << " projects, listed " << listed << std::endl;

	    return false;
	}
    }

    return true;
}

static bool checkApplyWallpaper (EditorWindow& window) {
    if (window.project () != nullptr) {
	QTemporaryDir library;
	QString error;
	std::filesystem::path first, second;

	qputenv ("LWE_EDITOR_LIBRARY", library.path ().toUtf8 ());

	const bool made = window.exportForApplying (&first, &error) && window.exportForApplying (&second, &error);
	const bool inside = made && first == second
	    && first.parent_path () == std::filesystem::path (library.path ().toStdString ())
	    && std::filesystem::exists (first / "project.json");

	std::filesystem::remove (first / "project.json");
	std::ofstream (first / "mine.txt") << "keep";

	const bool refused
	    = !window.exportForApplying (&second, &error) && std::filesystem::exists (first / "mine.txt");

	qunsetenv ("LWE_EDITOR_LIBRARY");

	if (!inside || !refused) {
	    std::cerr << "smoke: apply export: made " << made << " inside " << inside << " refused " << refused << " "
		      << error.toStdString () << std::endl;

	    return false;
	}
    }

    return true;
}

static bool check3dViewKeys () {
    {
	QTemporaryDir empty;
	const QString assets = qEnvironmentVariable ("LWE_ASSETS_DIR");

	if (EditorWindow::assetsUsable (empty.path ()) || EditorWindow::assetsUsable (QString ())
	    || (!assets.isEmpty () && !EditorWindow::assetsUsable (assets))) {
	    std::cerr << "smoke: the assets folder test is wrong" << std::endl;

	    return false;
	}
    }

    // The 3D view keys (a perspective scene): eye and centre move along the camera, E down and Q up (measured on the
    // real editor: 3 units a second, forward x up is right), a new light sits at the point the view looks at, and Reset
    // Camera goes back
    {
	EditorWindow flyer;
	QString error;

	if (!flyer.newWallpaper ("flyer", 640, 360, &error)) {
	    std::cerr << "smoke: 3D view keys: " << error.toStdString () << std::endl;

	    return false;
	}

	flyer.project ()->scene ().setGeneral ("orthogonalprojection", json ());
	flyer.project ()->scene ().setCamera ("eye", "10.00000 10.00000 10.00000");
	flyer.project ()->scene ().setCamera ("center", "0.00000 0.00000 0.00000");
	flyer.project ()->scene ().setCamera ("up", "0.00000 1.00000 0.00000");

	flyer.flyView (QVector3D (0.0f, 0.0f, 6.0f));

	const QVector3D forward = flyer.flyOffset ();
	const float along = 6.0f / std::sqrt (3.0f);

	flyer.flyView (QVector3D (1.0f, 0.0f, 0.0f));

	const QVector3D afterRight = flyer.flyOffset () - forward;

	flyer.flyView (QVector3D (0.0f, -6.0f, 0.0f));

	const QVector3D afterDown = flyer.flyOffset () - forward - afterRight;
	const QVector3D focus = flyer.viewFocus ();

	if (!flyer.scenePerspective () || std::abs (forward.x () + along) > 1e-3
	    || std::abs (forward.y () + along) > 1e-3 || std::abs (forward.z () + along) > 1e-3
	    || std::abs (afterRight.x () - 1.0f / std::sqrt (2.0f)) > 1e-3 || std::abs (afterRight.y ()) > 1e-3
	    || std::abs (afterRight.z () + 1.0f / std::sqrt (2.0f)) > 1e-3 || afterDown.y () > -4.0f
	    || std::abs (afterDown.length () - 6.0f) > 1e-3 || (focus - flyer.flyOffset ()).length () > 1e-3) {
	    std::cerr << "smoke: 3D view keys: forward " << forward.x () << " " << forward.y () << " " << forward.z ()
		      << ", right " << afterRight.x () << " " << afterRight.y () << " " << afterRight.z () << ", down "
		      << afterDown.x () << " " << afterDown.y () << " " << afterDown.z () << std::endl;

	    return false;
	}

	const int light = flyer.addLight ("lpoint");
	const json lightObject = *flyer.project ()->scene ().object (light);
	const auto origin = PropertyEditors::parseVector (lightObject.value ("origin", std::string ()));

	if (!origin || origin->size () != 3 || std::abs ((*origin)[0] - focus.x ()) > 1e-3
	    || std::abs ((*origin)[1] - focus.y ()) > 1e-3 || lightObject.value ("radius", 0.0) != 5.0
	    || lightObject.value ("intensity", 0.0) != 5.0) {
	    std::cerr << "smoke: 3D view keys: the new light is not at the view's focus" << std::endl;

	    return false;
	}

	std::cout << "3D view keys: forward, right and down along the camera, a light at the focus" << std::endl;
    }

    return true;
}

static bool checkLayerTextures (EditorWindow& window) {
    {
	QImage pieces (64, 32, QImage::Format_RGBA8888);

	pieces.fill (Qt::transparent);

	{
	    QPainter painter (&pieces);

	    painter.fillRect (QRect (6, 6, 20, 20), QColor (200, 80, 160));
	    painter.fillRect (QRect (38, 6, 20, 20), QColor (80, 160, 200));
	}

	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-clip.png";
	QString error;

	pieces.save (picturePath);

	const int layer = window.addImageFile (picturePath, &error);

	QFile::remove (picturePath);

	const auto image = window.layerTextureOf (layer);

	if (layer < 0 || !image) {
	    std::cerr << "smoke: clipping masks: no layer " << error.toStdString () << std::endl;

	    return false;
	}

	PuppetWarpDialog dialog (*image, PuppetWarpDialog::defaultSettings (image->width, image->height));
	const size_t islands = dialog.findIslands ();
	QImage white (256, 256, QImage::Format_RGBA8888);

	white.fill (Qt::white);
	dialog.addClipMask ("One", white);

	const auto mdlSize = [&window, layer] () -> size_t {
	    const json object = *window.project ()->scene ().object (layer);
	    const json model
		= json::parse (window.projectFileText (object["image"].get<std::string> ()), nullptr, false, true);
	    const auto mdl = hasString (model, "puppet") ? window.project ()->file (model["puppet"].get<std::string> ())
							 : std::nullopt;

	    return mdl ? mdl->size () : 0;
	};
	const bool plainApplied
	    = dialog.clipMaskCount () == 1 && window.applyPuppetWarp (layer, dialog.settings (), &error);
	const size_t plain = mdlSize ();

	dialog.assignIsland (0, 0, false);

	const bool maskedApplied = window.applyPuppetWarp (layer, dialog.settings (), &error);
	const size_t clipped = mdlSize ();
	const json object = *window.project ()->scene ().object (layer);
	const json model
	    = json::parse (window.projectFileText (object["image"].get<std::string> ()), nullptr, false, true);
	bool maskFile = false;

	for (const std::string& path : window.project ()->filePaths ()) {
	    maskFile = maskFile || (path.find ("_clip_1.png") != std::string::npos && path.starts_with ("materials/"));
	}

	const auto mdlBytes = [&window, &model] () -> std::vector<uint8_t> {
	    const auto mdl = hasString (model, "puppet") ? window.project ()->file (model["puppet"].get<std::string> ())
							 : std::nullopt;

	    return mdl ? std::vector<uint8_t> (mdl->begin (), mdl->end ()) : std::vector<uint8_t> {};
	};
	const std::vector<uint8_t> flat = mdlBytes ();
	PuppetWarpDialog::Settings deep = dialog.settings ();

	deep.extrusion = true;
	deep.depth = std::vector<float> (64, 6.0f);

	const bool deepApplied = window.applyPuppetWarp (layer, deep, &error);
	const std::vector<uint8_t> lifted = mdlBytes ();

	if (!deepApplied || flat.empty () || lifted == flat) {
	    std::cerr << "smoke: clipping masks with depth: " << error.toStdString () << " " << flat.size () << " "
		      << lifted.size () << std::endl;

	    return false;
	}

	if (islands != 2 || !plainApplied || !maskedApplied || plain == 0 || clipped <= plain || !maskFile
	    || !model.contains ("lwepuppet") || model["lwepuppet"]["clipping"]["masks"].size () != 1
	    || model["lwepuppet"]["clipping"]["islands"].size () != 2
	    || model["lwepuppet"]["clipping"]["islands"][0]["mask"] != 0) {
	    std::cerr << "smoke: clipping masks: " << error.toStdString () << " islands " << islands << " plain "
		      << plain << " clipped " << clipped << " mask file " << maskFile << std::endl;

	    return false;
	}

	std::cout << "clipping masks: two islands, a mask on one, the parts split, the picture a project file, depth "
		     "carried in the vertices"
		  << std::endl;
    }

    {
	ModelEditorDialog::Input input;

	const auto place = [] (float x, float y) {
	    return std::array<float, 16> { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, 0, 1 };
	};
	const std::vector<std::vector<std::array<float, 16>>> swing { { place (0, 0), place (0, 1), place (0, 2) },
								      { place (0, 0), place (0.5f, 1), place (1, 2) },
								      { place (0, 0), place (1, 1), place (2, 2) } };

	input.animations = { { "run", 1, 24, 24.0f, swing }, { "idle", 2, 24, 24.0f, swing } };
	input.bones = { "RootNode", "b1", "b2" };
	input.parents = { -1, 0, 1 };
	input.bindPose = swing.front ();
	input.editor = json::parse (
	    R"({"animationmapping": {"run": 1}, "events": [{"name": "old", "frame": 3, "animation": "idle"}]})"
	);

	ModelEditorDialog model (input);

	model.addClip (1);
	model.setClipRange (0, 4, 12);
	model.pickBone (1);
	model.addAttachment ("b2");
	model.setTab (ModelEditorDialog::AttachmentsTab);
	model.pickBone (1);
	model.addEvent (0, "step", 6);
	model.setConstraint ("b1", json::parse (R"({"a": "0 1 0", "s": 50})"));
	model.choosePreset ("b2", "gravityrotation", 100);

	const json answer = model.editor ();

	if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
	    model.show ();
	    model.grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT"));
	}

	if (model.clipCount () != 1 || !answer.contains ("animationmapping") || !answer.contains ("clips")
	    || answer["clips"][0]["id"] != 3 || answer["clips"][0]["start"] != 4 || answer["clips"][0]["end"] != 12
	    || answer["clips"][0]["animation"] != "idle" || answer["clips"][0]["rootmotion"] != "b1"
	    || answer["attachments"].size () != 1 || answer["attachments"][0]["bone"] != "b1"
	    || answer["events"].size () != 2 || answer["events"][0]["clip"] != 2 || answer["events"][1]["clip"] != 1
	    || answer["constraints"].size () != 2 || answer["constraints"][0]["bone"] != "b1"
	    || answer["constraints"][1]["bone"] != "b2" || answer["constraints"][1]["config"]["re"] != true
	    || answer["constraints"][1]["config"]["ge"] != true || answer["constraints"][1]["config"]["rf"] != 5
	    || answer["constraints"][1]["config"]["preset"] != "gravityrotation") {
	    std::cerr << "smoke: the Model Editor answer is wrong: " << answer.dump () << std::endl;

	    return false;
	}

	const auto options = WallpaperEngine::Editor::skeletalOptionsFromJson (json { { "editor", answer } }.dump ());

	if (options.clips.size () != 1 || options.attachments.size () != 1 || options.events.size () != 2
	    || options.constraints.size () != 2 || options.animationIds.count ("run") != 1) {
	    std::cerr << "smoke: the compiler does not read the Model Editor answer" << std::endl;

	    return false;
	}

	std::cout << "model editor: clips, attachments, events and bone constraints written as the compiler reads them"
		  << std::endl;
    }

    {
	ModelEditorDialog::Input input;
	const auto place = [] (float x, float y) {
	    return std::array<float, 16> { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, 0, 1 };
	};
	const std::vector<std::array<float, 16>> pose { place (0, 0), place (0, 1), place (0, 2), place (0, 3) };
	const std::vector<std::array<float, 16>> reached { place (0, 0), place (0, 1), place (1, 2), place (2, 2) };
	int solves = 0;

	input.animations = { { "run", 1, 2, 24.0f, { pose, pose, pose } } };
	input.bones = { "RootNode", "b1", "b2", "b3" };
	input.parents = { -1, 0, 1, 2 };
	input.bindPose = pose;
	input.ikPoses = [&solves, reached] (const json&) {
	    solves++;
	    return WallpaperEngine::Editor::IkPoses { { 1, { reached, reached, reached } } };
	};

	ModelEditorDialog model (input);
	QCheckBox* box = nullptr;

	for (QCheckBox* candidate : model.findChildren<QCheckBox*> ()) {
	    if (candidate->text () == "Solve IK") {
		box = candidate;
	    }
	}

	model.show ();

	const double before = model.bonePosition (3)[0];

	if (box != nullptr) {
	    box->click ();
	}

	const double ticked = model.bonePosition (3)[0];
	const int solvedOnTick = solves;

	if (box != nullptr) {
	    box->click ();
	}

	if (box == nullptr || before != 0.0 || ticked != 2.0 || solvedOnTick != 1 || model.bonePosition (3)[0] != 0.0
	    || solves != 1) {
	    std::cerr << "smoke: the Model Editor's Solve IK box: " << (box != nullptr) << " " << before << " "
		      << ticked << " " << solvedOnTick << " " << model.bonePosition (3)[0] << std::endl;

	    return false;
	}

	std::cout << "model editor: the Solve IK box shows the solved pose and the clip again when cleared"
		  << std::endl;
    }

    {
	ModelEditorDialog::Input input;
	const auto place = [] (float x, float y) {
	    return std::array<float, 16> { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, 0, 1 };
	};
	const std::vector<std::array<float, 16>> pose { place (0, 0), place (0, 1), place (0, 2), place (0, 3) };

	input.animations = { { "run", 1, 2, 24.0f, { pose, pose, pose } } };
	input.bones = { "RootNode", "b1", "b2", "b3" };
	input.parents = { -1, 0, 1, 2 };
	input.bindPose = pose;
	input.layers
	    = json::parse (R"([{"id": 5, "name": "base", "animation": 1, "rate": {"user": "speed", "value": 1}}])");
	input.firstLayerId = 10;
	input.animationsWith = [pose] (const std::vector<std::string>& files) {
	    std::vector<ModelEditorDialog::Animation> out { { "run", 1, 2, 24.0f, { pose, pose, pose } } };

	    for (const std::string& file : files) {
		out.push_back (
		    { file + " wave", static_cast<uint32_t> (out.size () + 1), 2, 24.0f, { pose, pose, pose } }
		);
	    }

	    return out;
	};
	input.inProject = [] (const std::string& file) { return file != "models/gone.fbx"; };

	ModelEditorDialog model (input);

	model.setTab (ModelEditorDialog::ConstraintsTab);
	model.choosePreset ("b3", "ik2limbs", 50);

	QLabel* lweOnly = nullptr;

	for (QLabel* label : model.findChildren<QLabel*> ()) {
	    if (label->text ().startsWith ("Only linux-wallpaperengine-kde")) {
		lweOnly = label;
	    }
	}

	const bool warnedOnIk = lweOnly != nullptr && lweOnly->isVisibleTo (&model);

	if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
	    model.show ();
	    model.grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".ik_warning.png");
	}

	model.pickBone (0);

	const bool quietOutsideChains = lweOnly != nullptr && !lweOnly->isVisibleTo (&model);

	model.pickBone (3);

	if (!warnedOnIk || !quietOutsideChains) {
	    std::cerr << "smoke: Model Editor IK warning: shown on the IK bone " << warnedOnIk << ", hidden elsewhere "
		      << quietOutsideChains << std::endl;

	    return false;
	}

	const bool endTakesIk = model.presetAllowed ("b3", "ikrope4");
	const bool jointOnlyConstrained
	    = model.presetAllowed ("b2", "ikconstrained") && !model.presetAllowed ("b2", "gravityrotation");
	const bool rootLocked = !model.presetAllowed ("b1", "ikconstrained");

	model.addFbxFile ("models/extra.fbx");
	model.addFbxFile ("models/gone.fbx");
	model.addLayer (2);
	model.setLayerValue (0, "rate", 2.0);
	model.setLayerValue (1, "blendin", true);

	const json answer = model.editor ();
	const json layers = model.animationLayers ();
	json ik;

	for (const json& entry : answer.value ("constraints", json::array ())) {
	    if (entry["bone"] == "b3") {
		ik = entry["config"];
	    }
	}

	if (!endTakesIk || !jointOnlyConstrained || !rootLocked || ik.value ("ik", false) != true
	    || ik.value ("ikd", 0) != 2 || model.animationCount () != 3
	    || !model.fileLabel (1).endsWith ("(not in the project)") || model.fileLabel (0) != "models/extra.fbx"
	    || layers.size () != 2 || layers[0]["rate"]["user"] != "speed" || layers[0]["rate"]["value"] != 2.0
	    || layers[1]["id"] != 10 || layers[1]["animation"] != 2 || layers[1]["blendin"] != true
	    || layers[1]["name"] != "models/extra.fbx wave") {
	    std::cerr << "smoke: Model Editor IK, further files or layers: " << endTakesIk << jointOnlyConstrained
		      << rootLocked << " " << answer.dump () << " " << layers.dump () << std::endl;

	    return false;
	}

	if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
	    model.show ();

	    json advanced = ik;

	    advanced["layout"] = "advanced";
	    model.setConstraint ("b3", advanced);
	    if (!model.presetAllowed ("b3", "ik2limbs")) {
		std::cerr << "model editor: ik2limbs not offered on b3 in the screenshot state" << std::endl;
	    }

	    for (int tab = ModelEditorDialog::ConstraintsTab; tab <= ModelEditorDialog::TransitionsTab; tab++) {
		model.setTab (static_cast<ModelEditorDialog::Tab> (tab));
		model.grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".tab" + QString::number (tab) + ".png");
	    }
	}

	std::cout << "model editor: IK presets by chain role, further files' animations at once, blend layers and "
		     "transitions"
		  << std::endl;
    }

    {
	QImage strip (48, 120, QImage::Format_RGBA8888);

	strip.fill (Qt::transparent);

	{
	    QPainter painter (&strip);

	    painter.fillRect (QRect (12, 4, 24, 112), QColor (200, 80, 160));
	}

	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-warp.png";
	QString error;

	strip.save (picturePath);

	const int layer = window.addImageFile (picturePath, &error);

	QFile::remove (picturePath);

	const auto image = window.layerTextureOf (layer);

	if (layer < 0 || !image) {
	    std::cerr << "smoke: puppet warp: no layer " << error.toStdString () << std::endl;

	    return false;
	}

	PuppetWarpDialog dialog (*image, PuppetWarpDialog::defaultSettings (image->width, image->height));

	dialog.addJointAt ({ 24, 30 });
	dialog.addJointAt ({ 24, 60 });

	const auto before = window.project ()->filePaths ().size ();
	const bool applied = dialog.jointCount () == 4 && window.applyPuppetWarp (layer, dialog.settings (), &error);
	const json object = *window.project ()->scene ().object (layer);
	const std::string modelText = window.projectFileText (object["image"].get<std::string> ());
	const json model = json::parse (modelText, nullptr, false, true);
	const auto mdl = hasString (model, "puppet") ? window.project ()->file (model["puppet"].get<std::string> ())
						     : std::nullopt;
	const auto outline
	    = mdl ? WallpaperEngine::Editor::puppetOutline (*mdl) : WallpaperEngine::Editor::PuppetOutline {};

	if (!applied || !object.contains ("animationlayers") || !mdl || outline.bones.size () != 4
	    || !model.contains ("lwepuppet") || model["lwepuppet"]["joints"].size () != 4) {
	    std::cerr << "smoke: puppet warp: " << error.toStdString () << " applied " << applied << " bones "
		      << outline.bones.size () << std::endl;

	    return false;
	}

	dialog.selectJoint (1);
	dialog.addJointAt ({ 4, 40 });
	dialog.addJointAt ({ 4, 20 });

	const size_t withBranch = dialog.jointCount ();
	const auto branched = dialog.settings ();

	dialog.removeJoint (4);

	if (withBranch != 6 || branched.parents.size () != 6 || branched.parents[4] != 1 || branched.parents[5] != 4
	    || dialog.jointCount () != 4 || dialog.settings ().parents.size () != 4) {
	    std::cerr << "smoke: puppet warp: a branch " << withBranch << " joints, " << dialog.jointCount ()
		      << " after removing it" << std::endl;

	    return false;
	}

	// the bones of the weights mode are coloured like the original's: hue index * 0.38196665
	// turns, the saturation falls to 0.5 every other group of 7 and the value to 0.75 every other group of 14
	{
	    const QColor first = PuppetWarpDialog::boneColour (0);
	    const QColor second = PuppetWarpDialog::boneColour (1);

	    if (first.red () != 255 || first.green () != 0 || first.blue () != 0
		|| std::abs (second.hueF () - 0.38196665) > 0.003 || std::abs (second.saturationF () - 1.0) > 0.003
		|| std::abs (PuppetWarpDialog::boneColour (7).saturationF () - 0.5) > 0.003
		|| std::abs (PuppetWarpDialog::boneColour (14).valueF () - 0.75) > 0.003
		|| std::abs (PuppetWarpDialog::boneColour (21).saturationF () - 0.5) > 0.003
		|| std::abs (PuppetWarpDialog::boneColour (28).saturationF () - 1.0) > 0.003
		|| std::abs (PuppetWarpDialog::boneColour (28).valueF () - 1.0) > 0.003) {
		std::cerr << "smoke: the weights mode bone colours are not the original's" << std::endl;

		return false;
	    }
	}

	{
	    PuppetWarpDialog painter (*image, dialog.settings ());

	    painter.setWeightsMode (true);
	    painter.selectJoint (0);

	    const float before = painter.weightNear ({ 24, 6 }, 0);

	    painter.paintAt ({ 24, 6 }, 0);

	    const float after = painter.weightNear ({ 24, 6 }, 0);
	    auto painted = painter.settings ();

	    painted.physics = { "", "gravityrotation", "", "" };
	    painted.responsiveness = { 50, 50, 50, 50 };

	    if (!painter.hasPaintedWeights () || !(after > before) || !painted.weights.is_array ()
		|| painted.weights.empty () || !window.applyPuppetWarp (layer, painted, &error)) {
		std::cerr << "smoke: puppet warp: painting weights " << before << " -> " << after << " "
			  << error.toStdString () << std::endl;

		return false;
	    }

	    const auto physicsModel = json::parse (
		window.projectFileText (window.project ()->scene ().object (layer)->at ("image").get<std::string> ()),
		nullptr, false, true
	    );
	    const auto physicsMdl = physicsModel.is_object () && physicsModel.contains ("puppet")
		? window.project ()->file (physicsModel["puppet"].get<std::string> ())
		: std::nullopt;

	    if (!physicsMdl
		|| std::string (physicsMdl->begin (), physicsMdl->end ()).find ("\"rf\":28") == std::string::npos
		|| physicsModel["lwepuppet"]["physics"][1] != "gravityrotation") {
		std::cerr << "smoke: puppet warp: the physics preset did not reach the mdl" << std::endl;

		return false;
	    }

	    {
		auto limbs = painted;

		limbs.physics = { "", "", "", "ik2limbs" };
		limbs.constraintKeys = { json::object (), json::object (), json::object (), json { { "ikd", 3 } } };

		PuppetWarpDialog ikWindow (*image, limbs);

		ikWindow.selectJoint (3);

		const bool ikControls = ikWindow.ikValue ("ikd") == 3 && ikWindow.ikValue ("ikg") == true
		    && ikWindow.ikValue ("ikm") == "";

		if (ikWindow.jointRole (3) != 1 || ikWindow.jointRole (2) != 2 || ikWindow.jointRole (1) != 2
		    || ikWindow.jointRole (0) != 3) {
		    std::cerr << "smoke: puppet warp: the chain roles of the bones" << std::endl;

		    return false;
		}

		{
		    auto bouncy = painted;

		    bouncy.physics = { "", "bouncyrotation", "", "" };

		    PuppetWarpDialog springWindow (*image, bouncy);

		    springWindow.selectJoint (1);

		    const bool before = springWindow.ikValue ("rs") == 300 && springWindow.ikValue ("se") == true
			&& springWindow.ikValue ("gd") == "6.123233995736766e-17 -1 0";

		    const bool modeIsSpring = springWindow.simulationMode () == "spring";

		    springWindow.chooseSimulationMode ("rigid");

		    const bool rigid = springWindow.simulationMode () == "rigid" && springWindow.ikValue ("se") == false
			&& springWindow.ikValue ("m") == 20;

		    springWindow.chooseSimulationMode ("ik");

		    const bool chain = springWindow.simulationMode () == "ik" && springWindow.jointRole (1) == 1
			&& springWindow.ikValue ("ikg") == true;

		    springWindow.chooseSimulationMode ("spring");

		    if (!modeIsSpring || !rigid || !chain || springWindow.simulationMode () != "spring") {
			std::cerr << "smoke: puppet warp: the simulation mode " << modeIsSpring << rigid << chain
				  << std::endl;

			return false;
		    }

		    const bool simpleFirst = !springWindow.advancedLayout ();

		    springWindow.setIkValue ("layout", "advanced");

		    const bool advancedNow = springWindow.advancedLayout ()
			&& springWindow.settings ().constraintKeys[1].value ("layout", std::string ()) == "advanced";

		    springWindow.setIkValue ("layout", "simple");

		    if (!simpleFirst || !advancedNow || springWindow.advancedLayout ()) {
			std::cerr << "smoke: puppet warp: the layout " << simpleFirst << advancedNow << std::endl;

			return false;
		    }

		    springWindow.setIkValue ("rs", 123.0);
		    springWindow.setIkValue ("lamax", WallpaperEngine::Editor::ObjectTemplates::limitText (45.0));

		    if (!before || springWindow.settings ().constraintKeys[1].value ("rs", 0.0) != 123.0
			|| springWindow.settings ().constraintKeys[1].value ("lamax", std::string ())
			    != "0 0 0.7853981633974483") {
			std::cerr << "smoke: puppet warp: the spring fields " << before << std::endl;

			return false;
		    }

		    // the original's number boxes take what the file holds: its Max distance slider ends at 100, the
		    // window's own default is 200
		    springWindow.selectJoint (1);

		    if (springWindow.physicsFieldValue ("tm") != 200.0) {
			std::cerr << "smoke: puppet warp: Max distance shows " << springWindow.physicsFieldValue ("tm")
				  << std::endl;

			return false;
		    }

		    springWindow.setBone (1, "foo", { 20.0, 10.0, 30.0 });

		    const auto named = springWindow.settings ();

		    if (named.names.size () < 2 || named.names[1] != "foo" || named.angles[1][2] != 30.0) {
			std::cerr << "smoke: puppet warp: the bone panel" << std::endl;

			return false;
		    }

		    const json skeleton = WallpaperEngine::Editor::ObjectTemplates::skeletonPuppet (
			named.joints, named.parents, 2, 0.0, 0, {}, {}, named.names, named.angles
		    );
		    const auto& bone = skeleton["puppet"]["bones"][1];

		    if (bone["name"] != "foo" || bone["angles"] != "0.34907 0.17453 0.52360") {
			std::cerr << "smoke: puppet warp: the bone's angles " << bone["angles"] << std::endl;

			return false;
		    }
		}

		ikWindow.setIkValue ("ikm", "rope");
		ikWindow.setIkValue ("m", 600.0);

		if (!ikControls || ikWindow.settings ().constraintKeys[3].value ("m", 0.0) != 600.0
		    || ikWindow.settings ().constraintKeys[3].value ("ikm", std::string ()) != "rope") {
		    std::cerr << "smoke: puppet warp: the IK controls" << std::endl;

		    return false;
		}

		const bool applied = window.applyPuppetWarp (layer, limbs, &error);
		const auto limbModel = json::parse (
		    window.projectFileText (
			window.project ()->scene ().object (layer)->at ("image").get<std::string> ()
		    ),
		    nullptr, false, true
		);
		const auto limbMdl = limbModel.is_object () && limbModel.contains ("puppet")
		    ? window.project ()->file (limbModel["puppet"].get<std::string> ())
		    : std::nullopt;
		const std::string limbText
		    = limbMdl ? std::string (limbMdl->begin (), limbMdl->end ()) : std::string ();

		if (!applied || limbText.find ("\"ikd\":3") == std::string::npos
		    || limbModel["lwepuppet"]["physics"][3] != "ik2limbs") {
		    std::cerr << "smoke: puppet warp: the IK preset did not reach the mdl " << error.toStdString ()
			      << std::endl;

		    return false;
		}

		ikWindow.addBlendRule (1);
		ikWindow.addBlendRule (1);
		ikWindow.setBlendMode (0, "origin");

		auto blended = ikWindow.settings ();
		const bool rulesKept = ikWindow.blendRuleCount () == 1 && blended.blendRules.size () == 4
		    && blended.blendRules[3].size () == 1 && blended.blendRules[3][0]["mode"] == "origin";

		const auto& before = limbMdl;
		const bool appliedBlend = window.applyPuppetWarp (layer, blended, &error);
		const auto afterModel = json::parse (
		    window.projectFileText (
			window.project ()->scene ().object (layer)->at ("image").get<std::string> ()
		    ),
		    nullptr, false, true
		);
		const auto afterMdl = afterModel.is_object () && afterModel.contains ("puppet")
		    ? window.project ()->file (afterModel["puppet"].get<std::string> ())
		    : std::nullopt;

		if (!rulesKept || !appliedBlend || !afterMdl || (before && *before == *afterMdl)
		    || afterModel["lwepuppet"]["blendrules"][3].empty ()) {
		    std::cerr << "smoke: puppet warp: the blend rule " << rulesKept << appliedBlend << " "
			      << error.toStdString () << std::endl;

		    return false;
		}

		window.undo ();
		window.undo ();
	    }

	    {
		PuppetWarpDialog lifter (*image, painted);

		lifter.setDepthMode (true);

		const float flat = lifter.depthNear ({ 24, 6 });

		lifter.paintDepthAt ({ 24, 6 }, 0);

		const float raised = lifter.depthNear ({ 24, 6 });

		const QImage exported = lifter.exportDepth ();
		bool grey
		    = exported.size () == QSize (image->width, image->height) && qRed (exported.pixel (24, 6)) > 0;

		grey = grey && lifter.importDepth (exported) && lifter.depthNear ({ 24, 6 }) > 0.0f;

		if (!grey) {
		    std::cerr << "smoke: puppet warp: export / import depth " << exported.width () << "x"
			      << exported.height () << std::endl;

		    return false;
		}

		auto lifted = lifter.settings ();

		lifted.extrusion = true;

		const bool applied = window.applyPuppetWarp (layer, lifted, &error);
		const auto liftedModel = json::parse (
		    window.projectFileText (
			window.project ()->scene ().object (layer)->at ("image").get<std::string> ()
		    ),
		    nullptr, false, true
		);
		const auto liftedMdl = liftedModel.is_object () && liftedModel.contains ("puppet")
		    ? window.project ()->file (liftedModel["puppet"].get<std::string> ())
		    : std::nullopt;

		if (!(raised > flat) || !lifter.hasPaintedDepth () || !applied || !liftedMdl
		    || *liftedMdl == *physicsMdl || liftedModel["lwepuppet"]["extrusion"] != true
		    || liftedModel["lwepuppet"]["depth"].empty ()) {
		    std::cerr << "smoke: puppet warp: 3D extrusion " << flat << " -> " << raised << " " << applied
			      << " " << error.toStdString () << std::endl;

		    return false;
		}

		window.undo ();
	    }

	    {
		PuppetWarpDialog turner (*image, painted);

		turner.setDepthMode (true);
		turner.view3d ().orbit (0.4f, 0.1f, turner.view3d ().view);
		turner.paintDepthAt ({ 24, 6 }, 0);

		const auto before = turner.depthPositions ();
		const bool turnedOn = turner.view3d ().turned ();

		turner.strokeStarted ();
		turner.paintDepthAt ({ 24, 6 }, 4);
		turner.paintDepthAt ({ 32, 6 }, 4);

		const bool smudged
		    = turner.depthPositions () != before && turner.settings ().depthPositions.size () == before.size ();

		turner.resetView3d ();

		if (!turnedOn || !smudged || turner.view3d ().turned () || !turner.hasPaintedDepth ()) {
		    std::cerr << "smoke: puppet warp: 3D view " << turnedOn << " " << smudged << " "
			      << turner.hasPaintedDepth () << std::endl;

		    return false;
		}
	    }

	    PuppetWarpDialog again (*image, painted);

	    again.setWeightsMode (true);

	    const bool kept = std::abs (again.weightNear ({ 24, 6 }, 0) - after) < 1e-4f;

	    again.addJointAt ({ 24, 100 });

	    if (!kept || !again.settings ().weights.is_null ()) {
		std::cerr << "smoke: puppet warp: painted weights kept " << kept << std::endl;

		return false;
	    }

	    {
		PuppetWarpDialog channelDialog (*image, painted);
		QString problem;
		WallpaperEngine::Editor::TextureImage changed = *image;

		for (int y = 10; y < 30; y++) {
		    for (int x = 20; x < 50; x++) {
			changed.rgba[(static_cast<size_t> (y) * changed.width + x) * 4] = 7;
			changed.rgba[(static_cast<size_t> (y) * changed.width + x) * 4 + 3] = 255;
		    }
		}

		const bool wrongSize = !channelDialog.addChannel (
		    WallpaperEngine::Editor::TextureImage { 3, 3, std::vector<uint8_t> (36, 0) }, &problem
		);
		const bool added = channelDialog.addChannel (changed);
		auto withChannel = channelDialog.settings ();

		withChannel.alphaWriting = false;

		const std::string baseName
		    = std::filesystem::path (
			  window.project ()->scene ().object (layer)->at ("image").get<std::string> ()
		    )
			  .stem ()
			  .string ();

		if (!wrongSize || problem.isEmpty () || !added || channelDialog.channelCount () != 1
		    || !window.applyPuppetWarp (layer, withChannel, &error)) {
		    std::cerr << "smoke: puppet warp: texture channels " << error.toStdString () << std::endl;

		    return false;
		}

		const auto channelMdl = window.project ()->file (
		    json::parse (
			window.projectFileText (window.project ()->scene ().object (layer)->at ("image")), nullptr,
			false, true
		    )["puppet"]
			.get<std::string> ()
		);
		const auto atlas = window.project ()->file ("materials/" + baseName + "_channelmap.tex");
		const json material = json::parse (
		    window.projectFileText ("materials/" + baseName + "_channelmap.json"), nullptr, false, true
		);
		uint32_t meshes = 0;

		if (channelMdl && channelMdl->size () > 20) {
		    std::memcpy (&meshes, channelMdl->data () + 17, sizeof (meshes));
		}

		if (!channelMdl || meshes != 2 || !atlas || atlas->empty () || !material.is_object ()
		    || material["passes"][0].value ("shader", std::string ()) != "puppettexturechannels"
		    || material["passes"][0].value ("alphawriting", std::string ()) != "disabled"
		    || !window.project ()->file ("materials/" + baseName + "_channel_1.png")) {
		    std::cerr << "smoke: puppet warp: the texture channel files: meshes " << meshes << std::endl;

		    return false;
		}

		const json& channelLayer = *window.project ()->scene ().object (layer);

		if (!window.assetsFolder ().isEmpty ()
		    && (!channelLayer.contains ("effects") || channelLayer["effects"].empty ())) {
		    std::cerr << "smoke: puppet warp: the channel layer has no effect" << std::endl;

		    return false;
		}

		const auto reopened = [&] {
		    const json model = json::parse (
			window.projectFileText (window.project ()->scene ().object (layer)->at ("image")), nullptr,
			false, true
		    );

		    return model["lwepuppet"]["channels"].size () == 1 && model["lwepuppet"]["alphaWriting"] == false;
		}();

		if (!reopened) {
		    std::cerr << "smoke: puppet warp: the channel is not remembered" << std::endl;

		    return false;
		}

		window.undo ();
	    }

	    window.undo ();
	}

	window.undo ();

	const json undone = *window.project ()->scene ().object (layer);

	if (undone.contains ("animationlayers")
	    || json::parse (window.projectFileText (undone["image"].get<std::string> ()), nullptr, false, true)
		   .contains ("puppet")
	    || window.project ()->filePaths ().size () != before) {
	    std::cerr << "smoke: puppet warp: one Undo does not take the puppet away" << std::endl;

	    return false;
	}

	std::cout << "puppet warp: chain of joints, mesh, weights, sway clip, texture channels, one undo" << std::endl;
    }

    {
	QImage drawn (16, 16, QImage::Format_RGBA8888);

	drawn.fill (QColor (10, 200, 90));

	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-shared.png";
	QString error;

	drawn.save (picturePath);

	const int first = window.addImageFile (picturePath, &error);

	QFile::remove (picturePath);

	json twin = *window.project ()->scene ().object (first);

	twin.erase ("id");
	twin["name"] = "twin";

	const int second = window.project ()->scene ().addObject (twin);
	const QString name = window.layerTextureNameOf (first);
	const bool shared = window.textureShared (name);
	const bool copied = window.duplicateLayerTexture (second, &error);
	const QString own = window.layerTextureNameOf (second);
	const bool separate = copied && own != name && window.layerTextureNameOf (first) == name
	    && window.project ()->file ("materials/" + own.toStdString () + ".tex").has_value ()
	    && !window.textureShared (name);

	window.undo ();

	if (!shared || !separate || window.layerTextureNameOf (second) != name
	    || window.project ()->file ("materials/" + own.toStdString () + ".tex").has_value ()) {
	    std::cerr << "smoke: duplicate texture: " << error.toStdString () << " shared " << shared << " separate "
		      << separate << std::endl;

	    return false;
	}

	std::cout << "duplicate texture: own copies for a shared texture, one undo" << std::endl;
    }

    {
	QImage plain (16, 16, QImage::Format_RGBA8888);
	QImage other (16, 16, QImage::Format_RGBA8888);

	plain.fill (QColor (200, 40, 40));
	other.fill (QColor (200, 40, 40));

	for (int y = 4; y < 9; y++) {
	    for (int x = 2; x < 11; x++) {
		other.setPixelColor (x, y, QColor (30, 200, 50));
	    }
	}

	const QString picturePath = QDir::tempPath () + "/lwe-editor-smoke-variant.png";
	QString error;

	plain.save (picturePath);

	const int layer = window.addImageFile (picturePath, &error);

	QFile::remove (picturePath);

	const QString name = window.layerTextureNameOf (layer);
	const std::string texturePath = "materials/" + name.toStdString () + ".tex";
	const auto before = window.project ()->file (texturePath);
	std::vector<std::vector<WallpaperEngine::Editor::TextureVariant>> variants;

	variants.push_back (
	    { WallpaperEngine::Editor::TextureVariant { textureFromImage (other), R"({"condition":"mode"})", false } }
	);

	const bool written = layer >= 0 && before
	    && window.writeTextureVariants (QString::fromStdString (texturePath), variants, &error);
	const auto after = window.project ()->file (texturePath);
	const std::string bytes = after ? std::string (after->begin (), after->end ()) : std::string ();
	const bool found = bytes.find (R"({"condition":"mode"})") != std::string::npos;

	window.undo ();

	if (!written || !found || window.project ()->file (texturePath) != before) {
	    std::cerr << "smoke: texture variants: " << error.toStdString () << " written " << written << " found "
		      << found << std::endl;

	    return false;
	}

	std::cout << "texture variants: conditions and patches written, one undo" << std::endl;
    }

    return true;
}

static bool checkMaskBrushes (EditorWindow& window) {
    {
	MaskPaintDialog grey (QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Grey, 64);

	grey.setBrush (40, 100, 100);
	grey.setAmount (200);
	grey.beginStroke ();
	grey.dab ({ 16.0, 32.0 });
	grey.setAmount (10);

	const bool dropped = grey.takeAmountAt ({ 16.5, 32.5 }) && grey.amount () == 200;

	grey.setAmount (255);
	grey.setBrush (20, 100, 100);

	const QImage hard = grey.mask ();

	grey.setBrushType (MaskPaintDialog::BrushType::Smooth);
	grey.beginStroke ();
	grey.dab ({ 36.0, 32.0 });

	int changed = 0;

	for (int y = 0; y < 64; y++) {
	    for (int x = 0; x < 64; x++) {
		changed += hard.constScanLine (y)[x] != grey.mask ().constScanLine (y)[x];
	    }
	}

	const bool smoothed = changed > 20 && grey.mask ().constScanLine (60)[60] == hard.constScanLine (60)[60];
	const auto flowAt = [] (MaskPaintDialog::BrushType type, int angle) {
	    MaskPaintDialog flow (QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Flow, 64);

	    flow.setBrush (40, 100, 100);
	    flow.setBrushType (type);
	    flow.setAngle (angle);
	    flow.beginStroke ();
	    flow.dab ({ 32.0, 32.0 });

	    return flow.mask ();
	};
	const auto near = [] (const QImage& mask, int x, int y, int red, int green) {
	    const uchar* pixel = mask.constScanLine (y) + x * 4;

	    return std::abs (pixel[0] - red) <= 2 && std::abs (pixel[1] - green) <= 2 && pixel[2] == 0;
	};
	const bool spin = near (flowAt (MaskPaintDialog::BrushType::Spin, 0), 40, 32, 128, 153);
	const bool pinch = near (flowAt (MaskPaintDialog::BrushType::Pinch, 0), 40, 32, 153, 128);
	const bool spread = near (flowAt (MaskPaintDialog::BrushType::Spread, 0), 40, 32, 102, 128);
	const bool fixedUp = near (flowAt (MaskPaintDialog::BrushType::FixedDirection, 0), 32, 32, 128, 255);
	const bool fixedLeft = near (flowAt (MaskPaintDialog::BrushType::FixedDirection, 90), 32, 32, 255, 128);

	if (!dropped || !smoothed || !spin || !pinch || !spread || !fixedUp || !fixedLeft) {
	    std::cerr << "smoke: brush types: dropper " << dropped << " smooth " << smoothed << " (" << changed
		      << ") spin " << spin << " pinch " << pinch << " spread " << spread << " fixed " << fixedUp
		      << fixedLeft << std::endl;

	    return false;
	}

	std::cout << "brush types: eye dropper, smooth, spin, pinch, spread, fixed direction" << std::endl;
    }

    {
	window.show ();
	QApplication::processEvents ();

	ViewportWidget* view = window.viewport ();
	const int target = window.addSolid ("paint-over", 300, 200);

	if (!view->hasImage ()) {
	    QImage stand (window.sceneSize (), QImage::Format_RGBA8888);

	    stand.fill (Qt::darkGray);
	    view->setImage (stand);
	}

	const auto stroke = [view] (QEvent::Type type, QPointF at) {
	    QMouseEvent event (
		type, at, view->mapToGlobal (at), Qt::LeftButton,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier
	    );

	    QApplication::sendEvent (view, &event);
	};
	const auto lit = [] (const QImage& mask) {
	    int count = 0;

	    for (int y = 0; y < mask.height (); y++) {
		for (int x = 0; x < mask.width (); x++) {
		    count += qGray (mask.pixel (x, y)) > 0 || (mask.pixelColor (x, y).red () > 0);
		}
	    }

	    return count;
	};
	const auto run = [&] (bool accept, QImage* handed) {
	    auto painter = std::make_unique<MaskPaintDialog> (
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Grey, 128, &window, true
	    );
	    MaskPaintDialog* raw = painter.get ();
	    bool saved = false;

	    if (!window.paintOverPreview (std::move (painter), target, [&saved, handed] (const QImage& painted) {
		    saved = true;
		    *handed = painted;
		})) {
		return std::make_pair (false, false);
	    }

	    const QPointF middle
		= view->toWidget ({ window.sceneSize ().width () / 2.0, window.sceneSize ().height () / 2.0 });
	    const bool over = window.paintingOverPreview () && view->painting ();

	    raw->setBrush (60, 100, 100);
	    stroke (QEvent::MouseButtonPress, middle);
	    stroke (QEvent::MouseMove, middle + QPointF (20, 0));
	    stroke (QEvent::MouseButtonRelease, middle + QPointF (20, 0));

	    const int drawn = lit (raw->mask ());

	    if (accept) {
		raw->accept ();
	    } else {
		raw->reject ();
	    }

	    QApplication::processEvents ();

	    return std::make_pair (over && drawn > 20 && !window.paintingOverPreview () && !view->painting (), saved);
	};
	QImage cancelled;
	QImage handed;
	const auto cancel = run (false, &cancelled);
	const auto accepted = run (true, &handed);

	if (!cancel.first || cancel.second || !accepted.first || !accepted.second || lit (handed) <= 20
	    || !window.menuBar ()->isEnabled ()) {
	    std::cerr << "smoke: painting over the preview: cancel " << cancel.first << cancel.second << " ok "
		      << accepted.first << accepted.second << " lit " << lit (handed) << std::endl;

	    return false;
	}

	window.undo ();
	std::cout << "paint over the preview: brush tab, strokes on the viewport, cancel and ok" << std::endl;
    }

    return true;
}

static bool checkLayoutsAndSaving (EditorWindow& window) {
    {
	Editor::EditorWindow::deleteNamedLayout ("smoke");
	window.saveNamedLayout ("smoke");

	const auto before = Editor::EditorWindow::savedLayouts ();

	window.setBottomTabVisible (1, false);
	window.setSplitterSizes ({ 100, 800, 100 }, { 500, 265 });

	const bool applied = window.applyNamedLayout ("smoke");
	const bool restored = window.mainSplitterSizes ().size () == 3 && window.mainSplitterSizes ()[0] != 100
	    && window.bottomTabVisible (1);

	Editor::EditorWindow::deleteNamedLayout ("smoke");

	if (!before.contains ("smoke") || !applied || !restored
	    || Editor::EditorWindow::savedLayouts ().contains ("smoke") || window.applyNamedLayout ("smoke")) {
	    std::cerr << "smoke: named layouts" << std::endl;

	    return false;
	}

	std::cout << "layouts: saved, applied, deleted" << std::endl;
    }

    {
	QTemporaryDir root;
	const QString assets = root.path () + "/assets";

	QDir ().mkpath (assets);
	QDir ().mkpath (root.path () + "/locale");

	QFile english (root.path () + "/locale/ui_en-us.json");
	QFile other (root.path () + "/locale/ui_zz-zz.json");

	if (!english.open (QIODevice::WriteOnly) || !other.open (QIODevice::WriteOnly)) {
	    std::cerr << "smoke: translation: no temporary folder" << std::endl;

	    return false;
	}

	english.write (R"({"ui_a": "Save", "ui_b": "Cancel", "ui_c": "Layers"})");
	other.write (R"({"ui_a": "Speichern", "ui_b": "Abbrechen", "ui_c": "Ebenen"})");
	english.close ();
	other.close ();

	const bool installed = UiTranslation::install (assets, "zz-zz");
	QLabel label ("Save");
	QPushButton button (" Cancel...");
	QMenu menu;
	QAction* entry = menu.addAction ("&Layers");
	QLabel unknown ("Something else");
	const auto languages = UiTranslation::languages (assets);

	label.show ();
	button.show ();
	unknown.show ();
	menu.show ();
	QCoreApplication::processEvents ();

	const bool good = installed && label.text () == "Speichern" && button.text () == " Abbrechen..."
	    && entry->text () == "Ebenen" && unknown.text () == "Something else"
	    && languages == QStringList { "zz-zz" };

	UiTranslation::uninstall ();

	if (!good) {
	    std::cerr << "smoke: translation: " << label.text ().toStdString () << " / "
		      << button.text ().toStdString () << " / " << entry->text ().toStdString () << std::endl;

	    return false;
	}

	std::cout << "translation: labels, buttons and menus follow a locale" << std::endl;
    }

    {
	const size_t objects = window.project () != nullptr ? window.project ()->scene ().objectCount () : 0;
	QString error;

	if (window.project () != nullptr && window.folder () && window.save (&error) && !window.closeProject ()) {
	    std::cerr << "smoke: closing the project" << std::endl;

	    return false;
	}

	if (window.project () != nullptr && window.folder ()) {
	    std::cerr << "smoke: the project is still open after Close Project" << std::endl;

	    return false;
	}

	std::cout << "editor smoke check: PASS (" << objects << " objects)" << std::endl;

	return true;
    }

    return true;
}

bool runSmokeCheck (EditorWindow& window) {
    {
	using namespace PropertyEditors;

	const auto vector = parseVector ("320.00000 180 0.5");
	const bool vectors = vector && vector->size () == 3 && formatVector (*vector) == "320.00000 180.00000 0.50000"
	    && !parseVector ("hello 1") && !parseVector ("1") && !parseVector ("1 2 3 4 5") && !parseVector ("1 2x");
	const bool kinds = kindOf ("visible", json (true)) == Kind::Bool && kindOf ("alpha", json (1.0)) == Kind::Number
	    && kindOf ("id", json (3)) == Kind::Integer && kindOf ("origin", json ("1 2 3")) == Kind::Vector
	    && kindOf ("color", json ("1 0.5 0")) == Kind::Color && kindOf ("name", json ("abc")) == Kind::Text
	    && kindOf ("effects", json::array ()) == Kind::Json && kindOf ("size", json ("1 2 3")) == Kind::Vector;

	if (!vectors || !kinds) {
	    std::cerr << "smoke: the property editors' parsing is wrong (vectors " << vectors << ", kinds " << kinds
		      << ")" << std::endl;

	    return false;
	}
    }

    if (window.project () == nullptr) {
	window.newProject (1920, 1080);
    }

    auto& scene = window.project ()->scene ();
    const size_t before = scene.objectCount ();
    const int id = window.addObject ({ { "name", "smoke" }, { "origin", "0 0 0" }, { "size", "100 100" } });
    const auto nameOf = [&scene, id] () -> std::string {
	const json* object = scene.object (id);

	return object != nullptr ? stringField (*object, "name", std::string ()) : std::string ("<gone>");
    };

    window.selectObject (id);

    if (window.selectedObject () != id || scene.objectCount () != before + 1) {
	std::cerr << "smoke: the object was not added or selected" << std::endl;

	return false;
    }

    window.editProperty ("name", "\"renamed\"");

    if (nameOf () != "renamed") {
	std::cerr << "smoke: the rename did not apply: " << nameOf () << std::endl;

	return false;
    }

    window.undo ();

    if (nameOf () != "smoke") {
	std::cerr << "smoke: undo did not restore the name: " << nameOf () << std::endl;

	return false;
    }

    window.redo ();

    if (nameOf () != "renamed") {
	std::cerr << "smoke: redo did not apply: " << nameOf () << std::endl;

	return false;
    }

    return checkSceneObjects (window) && checkResolutionAndImports (window) && checkAttachmentsAndImages (window)
	&& checkCompositionsAndPuppets (window) && checkLightsSoundsAndEffects (window) && checkViewportMouse (window)
	&& checkMaterialsAndCameras (window) && checkViewMenu (window) && checkLivePreview (window)
	&& checkExportsAndSave (window, id) && checkNewWallpaperWorkflow (window) && checkVideoWallpapers (window)
	&& checkWebWallpapers (window) && checkPictureWallpapers (window) && checkStartFromPicture (window)
	&& checkNewFromTemplates (window) && checkEffectMasks (window) && checkModelAndImageFiles (window)
	&& checkApplyWallpaper (window) && check3dViewKeys () && checkLayerTextures (window)
	&& checkMaskBrushes (window) && checkLayoutsAndSaving (window);
}
}
