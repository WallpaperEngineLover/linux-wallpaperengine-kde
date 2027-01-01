#include "EditorWindow.h"

#include "AddAssetDialog.h"
#include "AnimationEventsDialog.h"
#include "AnimationGraphPage.h"
#include "AppearancesDialog.h"
#include "BlendPlaneCanvas.h"
#include "CameraPathDialog.h"
#include "ClipsDialog.h"
#include "EditorTheme.h"
#include "ForegroundSeparationDialog.h"
#include "ImportImageDialog.h"
#include "ImportModelDialog.h"
#include "MachinePreview.h"
#include "MaskPaintDialog.h"
#include "MaterialPanel.h"
#include "ModelEditorDialog.h"
#include "NewWallpaperDialog.h"
#include "OpenProjectDialog.h"
#include "ParticleEditorDialog.h"
#include "PropertyForm.h"
#include "PsdImport.h"
#include "PuppetSheetDialog.h"
#include "PuppetWarpDialog.h"
#include "QuickEffectsDialog.h"
#include "ShaderDialog.h"
#include "ShapesDialog.h"
#include "StateMachineCanvas.h"
#include "TexturePanel.h"
#include "TexturePickerDialog.h"
#include "TimelineDialog.h"
#include "TimelineView.h"
#include "TopologyDialog.h"
#include "TranslationsDialog.h"
#include "UiTranslation.h"
#include "UserPropertyDialog.h"
#include "WallpaperEngine/Editor/AnimationGraphWriter.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/CustomEffect.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Editor/PathEdit.h"
#include "WallpaperEngine/Editor/PsdDocument.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/PuppetFile.h"
#include "WallpaperEngine/Editor/ShaderSnippets.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/TextureChannels.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"
#include "WallpaperEngine/Testing/Cases/OpenSpaceFixtures.h"
#include "WallpaperEngine/Testing/Cases/SkeletalFixtures.h"
#include "WallpaperEngine/Testing/PsdFixture.h"
#include "WelcomeDialog.h"

#include "PresetThumbnails.h"
#include "PreviewRenderer.h"
#include "PropertyEditors.h"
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
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/PublishFolder.h"
#include "WallpaperEngine/Editor/PuppetAttachments.h"
#include "WallpaperEngine/Editor/PuppetDepth.h"
#include "WallpaperEngine/Editor/TexturePreview.h"
#include "WallpaperEngine/Editor/WebWallpaper.h"

#include <array>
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
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEvent>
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
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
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
#include <QTableWidget>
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
#include <glm/gtc/matrix_transform.hpp>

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
    // in a real session the window manager hands out the focus some events after the window is shown, or never
    bool takesFocus (QWidget& window) {
	window.activateWindow ();

	for (int wait = 0; wait < 200 && !window.isActiveWindow (); wait++) {
	    QCoreApplication::processEvents ();
	    QThread::msleep (10);
	}

	if (!window.isActiveWindow ()) {
	    std::cout << "typing skipped: the window gets no focus here" << std::endl;
	}

	return window.isActiveWindow ();
    }

    json warpOf (const EditorWindow& window, const json& model) {
	return WallpaperEngine::Editor::PuppetFile::ownPart (
	    json::parse (
		window.projectFileText (WallpaperEngine::Editor::PuppetFile::pathFor (stringField (model, "puppet"))),
		nullptr, false, true
	    )
	);
    }

    QString pathUseWorks (EditorWindow& window, int image, int path) {
	const auto at = [&window] (int id, const char* key) {
	    return PropertyEditors::vectorField (window.inScene (*window.project ()->scene ().object (id)), key)
		.value_or (std::vector<double> (3, 1e9));
	};
	const auto stays = [&] (const std::vector<double>& origin, const std::vector<double>& scale) {
	    for (size_t axis = 0; axis < 3; axis++) {
		if (std::abs (at (image, "origin")[axis] - origin[axis]) > 0.01
		    || std::abs (at (image, "scale")[axis] - scale[axis]) > 0.001) {
		    return false;
		}
	    }

	    return true;
	};
	const auto field
	    = [&] (const char* key) { return (*window.project ()->scene ().object (image)).value (key, json ()); };

	window.setPropertyValue ("origin", "300 200 0");
	window.setPropertyValue ("scale", "2 0.5 1");
	window.setPropertyValue ("pathprogress", 0.3);
	window.setPropertyValue ("pathalign", true);

	if (window.setPropertyValue ("pathfollow", true) || window.setPropertyValue ("pathsource", image)) {
	    return "a layer follows a path that is not there";
	}

	const auto rows = [&window] {
	    QApplication::processEvents ();
	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

	    return window.findChild<PropertyForm*> ()->findChildren<QWidget*> ("panel-pathfollow").size ();
	};

	if (rows () != 0) {
	    return "the rows of a follower are shown without a path";
	}

	const size_t steps = window.project ()->scene ().undoDepth ();
	const std::string placed = field ("origin").get<std::string> ();

	if (!window.setPropertyValue ("pathsource", path) || field ("pathfollow") != true
	    || !stays ({ 300, 200, 0 }, { 2, 0.5, 1 }) || field ("origin") == placed) {
	    return "a layer that starts to follow a path moves";
	}

	if (rows () != 1) {
	    return "the rows of a follower are not shown";
	}

	window.project ()->scene ().undo ();

	if (window.project ()->scene ().undoDepth () != steps || field ("origin") != placed
	    || field ("pathfollow") == true) {
	    return "choosing a path is not undone in one step";
	}

	window.project ()->scene ().redo ();

	if (!window.setPropertyValue ("pathsource", json ()) || field ("pathfollow") != false
	    || field ("pathsource") != 0 || !stays ({ 300, 200, 0 }, { 2, 0.5, 1 })) {
	    return "a layer that leaves its path moves";
	}

	const auto chooseNone = [&window] (const char* key) {
	    QApplication::processEvents ();
	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

	    for (const QWidget* row : window.findChild<PropertyForm*> ()->findChildren<QWidget*> ()) {
		if (auto* combo = row->property ("rowKey") == key ? row->findChild<QComboBox*> () : nullptr) {
		    combo->setCurrentIndex (0);
		    emit combo->activated (0);

		    return true;
		}
	    }

	    return false;
	};

	window.setPropertyValue ("pathsource", path);

	if (!chooseNone ("pathsource") || field ("pathfollow") != false || !stays ({ 300, 200, 0 }, { 2, 0.5, 1 })) {
	    return "choosing no path in the form moves the layer";
	}

	window.setPropertyValue ("pathdeformsource", path);

	if (at (image, "origin") != at (path, "origin")
	    || glm::distance (window.worldMatrix (image)[3], window.worldMatrix (path)[3]) > 0.01) {
	    return "a bent layer's handles are not at its path";
	}

	if (!chooseNone ("pathdeformsource") || field ("pathdeform") != false) {
	    return "choosing no path in the form leaves the layer bent";
	}

	window.setPropertyValue ("origin", "300 200 0");
	window.setPropertyValue ("scale", "2 0.5 1");

	const size_t hung = window.project ()->scene ().undoDepth ();
	const auto starts = [&field] {
	    return field ("pathfollow") == true && field ("origin") == "0 0 0" && field ("angles") == "0 0 0";
	};

	if (!window.attachToParent (image, path) || !starts ()) {
	    return "a layer hung below a path does not follow it from its start";
	}

	window.project ()->scene ().undo ();

	if (window.project ()->scene ().undoDepth () != hung || !stays ({ 300, 200, 0 }, { 2, 0.5, 1 })) {
	    return "hanging a layer below a path is not undone in one step";
	}

	window.project ()->scene ().redo ();
	window.setPropertyValue ("pathfollow", false);
	window.setPropertyValue ("pathfollow", true);

	if (!starts ()) {
	    return "a layer that follows the path above it does not start on the path";
	}

	window.selectObject (path);

	if (window.setPropertyValue ("pathsource", image)) {
	    return "a path follows what hangs below it";
	}

	window.selectObject (image);
	window.setPropertyValue ("pathfollow", false);
	window.detachFromParent (image);
	window.setPropertyValue ("scale", "2 0.5 1");

	if (!window.setPropertyValue ("pathdeformsource", path) || field ("pathdeform") != true
	    || field ("origin") != "0 0 0" || field ("scale") != "1 1 1" || !field ("pathdeformorientation").is_null ()
	    || !field ("pathdeformwidth").is_null ()) {
	    return "a layer bent along a path does not start over";
	}

	window.setPropertyValue ("origin", "5 0 0");
	window.setPropertyValue ("pathdeformsource", path);

	if (field ("origin") != "5 0 0") {
	    return "choosing the same path again moves the layer";
	}

	window.setPropertyValue ("pathsource", path);
	window.removeProperty ("pathprogress");
	window.removeProperty ("pathalign");

	return {};
    }

    bool pathUseIn3dWorks (const QString& assets) {
	EditorWindow window;

	window.setAssets (assets);
	window.newProject (1920, 1080);
	window.setSceneValue ("general", "orthogonalprojection", json ());

	const int path = window.addPath ();
	const int bar = window.addSolid ("Bar", 400, 100);

	window.selectObject (path);
	window.setPropertyValue ("scale", "2 4 1");
	window.selectObject (bar);
	window.setPropertyValue ("scale", "0.01 0.02 1");
	window.setPropertyValue ("pathdeformsource", path);

	const json& bent = *window.project ()->scene ().object (bar);

	if (std::abs (numberField (bent, "pathdeformlength", 0.0) - 2.0) > 1e-6
	    || std::abs (numberField (bent, "pathdeformwidth", 0.0) - 0.5) > 1e-6
	    || intField (bent, "pathdeformorientation", 0) != 1) {
	    std::cerr << "smoke: a layer bent along a path in a 3D scene: " << bent.dump () << std::endl;

	    return false;
	}

	return true;
    }

    bool pathEditingWorks (const QString& assets) {
	const auto fail = [] (const std::string& what) {
	    std::cerr << "smoke: " << what << std::endl;

	    return false;
	};
	EditorWindow window;

	window.setAssets (assets);
	window.newProject (1920, 1080);

	const int image = window.addSolid ("Bar", 400, 100);
	const int path = window.addPath ();
	const auto points = [&window, path] {
	    return WallpaperEngine::Editor::PathEdit::read ((*window.project ()->scene ().object (path))["path"])
		.points;
	};

	if (image < 0 || path < 0 || !window.pathEditing () || !points ().empty ()) {
	    return fail ("a new path is not an empty one that is being edited");
	}

	for (const QPointF at : { QPointF (500, 500), QPointF (960, 800), QPointF (1400, 500) }) {
	    window.pressOnPath (at);
	}

	if (points ().size () != 3 || std::abs (points ()[0].position.x + 460.0f) > 1.0f) {
	    return fail ("three clicks made " + std::to_string (points ().size ()) + " path points");
	}

	window.undo ();
	window.pressOnPath (QPointF (1300, 400));

	const size_t again = points ().size ();

	window.undo ();
	window.undo ();
	window.redo ();
	window.pressOnPath (QPointF (1400, 500));

	if (again != 3 || points ().size () != 3) {
	    return fail (
		"a click after Undo and Redo does not go on from the end of the path: " + std::to_string (again) + " "
		+ std::to_string (points ().size ())
	    );
	}

	const auto curve = points ();
	const glm::vec3 middle = WallpaperEngine::Editor::PathEdit::pointOf ({ false, curve }, 0, 0.5f);

	window.pressOnPath (QPointF (960.0 + middle.x, 540.0 + middle.y));

	if (points ().size () != 4) {
	    return fail ("a click on the curve does not add a point");
	}

	window.pressOnPath (QPointF (960, 800));
	window.dragPath (QPointF (960, 900), false);
	window.dragPath (QPointF (960, 900), true);

	if (std::abs (points ()[2].position.y - 360.0f) > 1.0f) {
	    return fail ("a dragged path point is at " + std::to_string (points ()[2].position.y));
	}

	using Action = PropertyForm::PathAction;

	{
	    window.editPath (Action::Select, 0);

	    const json before = (*window.project ()->scene ().object (path))["path"];
	    QLineEdit* position = nullptr;

	    for (auto* row : window.findChildren<QWidget*> ()) {
		if (position == nullptr && row->property ("rowKey") == "path" && !row->isHidden ()) {
		    position = row->findChild<QLineEdit*> ();
		}
	    }

	    if (position == nullptr) {
		return fail ("a selected path point has no position");
	    }

	    const QString shown = position->text ();

	    position->setText ("12,5 20");
	    position->setModified (true);
	    emit position->editingFinished ();

	    if (position->text () != shown || (*window.project ()->scene ().object (path))["path"] != before) {
		return fail (
		    "the position of a path point shows what was not taken: " + position->text ().toStdString ()
		);
	    }

	    position->setText ("12,5 20 0");
	    position->setModified (true);
	    emit position->editingFinished ();

	    const bool taken = points ()[0].position == glm::vec3 (12.5f, 20.0f, 0.0f);

	    window.undo ();

	    if (!taken || (*window.project ()->scene ().object (path))["path"] != before) {
		return fail ("a decimal comma in the position of a path point is not read");
	    }
	}

	if (!window.editPath (Action::CycleMode, 2) || points ()[2].mode != 1 || !window.setPathVector (2, 2, "50 20 0")
	    || points ()[2].incoming != glm::vec3 (-50.0f, -20.0f, 0.0f) || !window.editPath (Action::Reverse, -1)
	    || !window.editPath (Action::ToggleClosed, -1) || !window.editPath (Action::Remove, 0)
	    || points ().size () != 3) {
	    return fail ("the actions of a path point");
	}

	window.editPath (Action::Edit, -1);
	window.selectObject (image);
	QApplication::processEvents ();

	if (const QString wrong = pathUseWorks (window, image, path); !wrong.isEmpty ()) {
	    return fail (wrong.toStdString ());
	}

	QApplication::processEvents ();

	const auto sliderOf = [&window] (const QString& label, const char* key) {
	    const QString plain = PropertyEditors::panelLabel (json::object (), key);
	    int found = 0;

	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

	    for (const QLabel* shown : window.findChild<PropertyForm*> ()->findChildren<QLabel*> ()) {
		found += (shown->text () == label || shown->text () == plain) && !shown->isHidden () ? 1 : 0;
	    }

	    return found;
	};

	if (window.pathEditing () || sliderOf ("Length", "ui_editor_properties_length") != 1
	    || sliderOf ("Reveal feather width", "ui_editor_path_deformation_feather") != 0) {
	    return fail ("the rows of an image on a path");
	}

	if (window.findChild<PropertyForm*> ()->findChildren<QPushButton*> ("animate-pathprogress").empty ()
	    || !window.animatePathProgress (image, "pathprogress", { 2.0, "loop", true, false })) {
	    return fail ("the path following is not animated");
	}

	const json progress = (*window.project ()->scene ().object (image))["pathprogress"];

	if (progress.value ("value", -1.0) != 0.0 || progress["animation"]["options"]["length"] != 60
	    || progress["animation"]["c0"][0]["value"] != 1 || progress["animation"]["c0"][1]["frame"] != 60) {
	    return fail ("the animation of the path following: " + progress.dump ());
	}

	window.setPropertyValue ("pathdeformmode", 2);
	QApplication::processEvents ();

	if (sliderOf ("Length", "ui_editor_properties_length") != 0
	    || sliderOf ("Reveal feather width", "ui_editor_path_deformation_feather") != 1) {
	    return fail ("the rows of an image on a path do not follow its mode");
	}

	return true;
    }

    // a layer on a point of its parent's puppet is outlined, picked and dragged where it is drawn
    // below a mirrored layer everything turns the other way
    bool mirroredParentsWork () {
	EditorWindow window;

	window.newProject (1000, 1000);

	const int group = window.addTransform ();

	window.setPropertyValue ("origin", "500 500 0");
	window.setPropertyValue ("angles", "0 0 0.2");
	window.setPropertyValue ("scale", "-1 1 1");

	const int arm = window.addObject (
	    { { "name", "arm" }, { "origin", "100 0 0" }, { "angles", "0 0 0.5" }, { "size", "200 20" } }
	);
	const int hand = window.addObject ({ { "name", "hand" }, { "origin", "100 0 0" }, { "size", "20 20" } });
	auto& scene = window.project ()->scene ();

	scene.setProperty (arm, "parent", group);
	scene.setProperty (hand, "parent", arm);

	for (const int id : { arm, hand }) {
	    const json placed = window.inScene (*scene.object (id));
	    const glm::dmat4 drawn = window.worldMatrix (id);
	    const auto at = PropertyEditors::vectorField (placed, "origin").value ();
	    const double turned = PropertyEditors::vectorField (placed, "angles").value ()[2];

	    if (std::hypot (at[0] - drawn[3].x, at[1] - drawn[3].y) > 1e-3
		|| std::abs (std::sin (turned - std::atan2 (drawn[0].y, drawn[0].x))) > 1e-4) {
		std::cerr << "smoke: a layer below a mirrored one is outlined at " << at[0] << " " << at[1]
			  << " turned by " << turned << ", drawn at " << drawn[3].x << " " << drawn[3].y << std::endl;

		return false;
	    }
	}

	auto* view = window.findChild<ViewportWidget*> ();

	view->resize (960, 600);
	window.selectObject (arm);
	window.useGizmo (ViewportWidget::Gizmo::Rotate);

	const glm::dvec3 centre (window.worldMatrix (arm)[3]);
	const QPointF from = view->rotationHandle ().value_or (QPointF ());
	const QPointF to = view->toWidget ({ centre.x - 100.0 * std::sin (0.3), centre.y + 100.0 * std::cos (0.3) });

	for (const auto& [type, at] :
	     { std::pair { QEvent::MouseButtonPress, from }, std::pair { QEvent::MouseMove, to },
	       std::pair { QEvent::MouseButtonRelease, to } }) {
	    QMouseEvent event (
		type, at, view->mapToGlobal (at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier
	    );

	    QCoreApplication::sendEvent (view, &event);
	}

	const glm::dmat4 turned = window.worldMatrix (arm);

	if (const double angle = std::atan2 (turned[0].y, turned[0].x); std::abs (std::sin (angle - 0.3)) > 1e-3) {
	    std::cerr << "smoke: a layer below a mirrored one was turned to 0.3 and is at " << angle << std::endl;

	    return false;
	}

	return true;
    }

    bool attachedLayersWork (const QString& assets) {
	QTemporaryDir folder;
	QImage drawing (64, 64, QImage::Format_RGBA8888);
	EditorWindow window;

	drawing.fill (Qt::red);
	drawing.save (folder.filePath ("hero.png"));
	window.setAssets (assets);
	window.newProject (1920, 1080);

	const int hero = window.addPuppetFile (folder.filePath ("hero.png"), 1, 8.0);

	window.setPropertyValue ("origin", "900 500 0");
	window.setPropertyValue ("scale", "2 2 1");

	const int hat = window.addSolid ("hat", 40, 20);
	const std::string mdl = stringField (window.puppetModelOf (hero), "puppet");
	std::vector<uint8_t> bytes = window.puppetOf (hero);
	uint32_t end = 0;

	std::memcpy (&end, bytes.data () + std::string (bytes.begin (), bytes.end ()).find ("MDLS") + 9, sizeof (end));
	bytes.resize (end);

	const auto add = [&bytes] (const auto& value) {
	    const auto* raw = reinterpret_cast<const uint8_t*> (&value);

	    bytes.insert (bytes.end (), raw, raw + sizeof (value));
	};
	const std::string tag = "MDAT0001", name = "hand";
	const std::array<float, 16> quarter { 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 50, 60, 0, 1 };

	bytes.insert (bytes.end (), tag.c_str (), tag.c_str () + tag.size () + 1);
	add (static_cast<uint32_t> (end + 9 + 4 + 2 + 2 + 5 + sizeof (quarter)));
	add (uint16_t { 1 });
	add (uint16_t { 0 });
	bytes.insert (bytes.end (), name.c_str (), name.c_str () + name.size () + 1);
	add (quarter);
	window.editProjectFile (mdl, bytes);

	const auto& scene = window.project ()->scene ();

	if (!window.parentAttachments (hero).contains ("hand") || !window.attachToParent (hat, hero)
	    || !window.setAttachment (hat, "hand")) {
	    std::cerr << "smoke: a layer cannot hang on a point of the puppet" << std::endl;

	    return false;
	}

	window.setPropertyValue ("origin", "3 4 0");

	const glm::dvec3 drawn (window.worldMatrix (hat)[3]);
	const auto outlined = PropertyEditors::vectorField (window.inScene (*scene.object (hat)), "origin").value ();
	const bool picked = window.pickObject (drawn.x + 7.0, drawn.y + 17.0) == hat;

	window.translateObject (hat, 10.0, 0.0);

	const glm::dvec3 dragged (window.worldMatrix (hat)[3]);

	if (std::hypot (drawn.x - 900.0, drawn.y - 500.0) < 50.0
	    || std::hypot (outlined[0] - drawn.x, outlined[1] - drawn.y) > 1e-3 || !picked
	    || glm::length (dragged - drawn - glm::dvec3 (10.0, 0.0, 0.0)) > 1e-3) {
	    std::cerr << "smoke: a layer on a puppet's point is drawn at " << drawn.x << " " << drawn.y
		      << ", outlined at " << outlined[0] << " " << outlined[1] << ", picked " << picked
		      << ", dragged to " << dragged.x << " " << dragged.y << std::endl;

	    return false;
	}

	return true;
    }

    bool effectBindingsWork (EditorWindow& window) {
	const auto fail = [] (const std::string& what) {
	    std::cerr << "smoke: bindings of an effect: " << what << std::endl;

	    return false;
	};
	const auto& scene = window.project ()->scene ();
	const size_t depth = scene.undoDepth ();
	const int layer = window.addSolid ("bound", 64, 64);
	const int effect = window.addEffect ("blend");

	window.setUserProperty ("mix", { { "type", "slider" }, { "text", "Mix" }, { "value", 1.0 } });

	const auto stored = [&] () -> const json& { return (*scene.object (layer))["effects"][0]; };
	const auto entries = [&window] (const EditorWindow::BindingTarget& target) {
	    QMenu menu;
	    QStringList out;

	    window.fillBindingMenu (&menu, target);

	    for (const QAction* action : menu.actions ()) {
		out << action->text ();
	    }

	    return out;
	};
	const EditorWindow::BindingTarget strength { "multiply", effect, 0 };

	if (layer < 0 || effect < 0 || !entries (strength).contains ("Bind User Property")
	    || !entries ({ "visible", effect }).contains ("Bind Script")
	    || entries ({ "visible", effect }).contains ("Bind Timeline Animation")) {
	    return fail ("the menu is not complete: " + entries (strength).join (", ").toStdString ());
	}

	window.storeBound (strength, { { "user", "mix" }, { "value", 0.5 } });

	if (!entries (strength).contains ("Unbind User Property")
	    || entries (strength).contains ("Bind Timeline Animation")) {
	    return fail ("a bound setting has the wrong menu");
	}

	window.setEffectConstant (effect, 0, "multiply", 0.25);

	if (stored ()["passes"][0]["constantshadervalues"]["multiply"]
	    != json ({ { "user", "mix" }, { "value", 0.25 } })) {
	    return fail ("a new value loses the binding");
	}

	window.setEffectCombo (effect, 0, "BLENDMODE", 7);
	window.setEffectUserTexture (effect, 0, 1, "$mediaThumbnail");
	window.setEffectShown (effect, false);

	if (stored ()["visible"] != false || stored ()["passes"][0]["combos"]["BLENDMODE"] != 7
	    || stored ()["passes"][0]["usertextures"][1]["type"] != "system") {
	    return fail ("options, album cover or visibility are not stored: " + stored ().dump ());
	}

	window.setStatsMode (2);
	window.storeBound ({ "visible", effect }, { { "user", "shown" }, { "value", true } });

	const size_t rows = window.findChild<QTreeWidget*> ("layers")->topLevelItemCount ();

	window.setStatsMode (0);

	if (rows != scene.objectCount ()) {
	    return fail ("the stats overlay cannot count an effect whose visibility is bound");
	}

	if (const QString picture = qEnvironmentVariable ("LWE_EDITOR_EFFECTS_PICTURE"); !picture.isEmpty ()) {
	    if (auto* tree = window.effectTree (); tree != nullptr) {
		tree->resize (420, 260);
		tree->grab ().save (picture);
	    }
	}

	window.unbind (strength, "user");

	if (stored ()["passes"][0]["constantshadervalues"]["multiply"] != 0.25) {
	    return fail ("unbinding does not leave the value");
	}

	window.setUserProperty ("glow", { { "type", "bool" }, { "text", "Glow" }, { "value", true } });

	const EditorWindow::BindingTarget bloom { .key = "bloom", .section = "general", .fallback = false };

	if (!entries (bloom).contains ("Bind User Property")
	    || !window.storeBound (bloom, { { "user", "glow" }, { "value", true } })
	    || !entries (bloom).contains ("Unbind User Property") || !window.unbind (bloom, "user")
	    || scene.root ()["general"]["bloom"] != true) {
	    return fail ("a scene setting cannot be bound");
	}

	window.addClip (1, "Walk");
	window.addClip (2, "Wave");

	const auto clips = [&] () -> const json& { return (*scene.object (layer))["animationlayers"]; };
	const int walk = clips ()[0]["id"].get<int> ();
	const EditorWindow::BindingTarget rate { .key = "rate", .clip = walk };

	window.storeBound (rate, { { "script", "s" }, { "value", 1.0 } });
	window.setPropertyValue (QString ("animationlayers.%1.rate").arg (walk), 2.0);
	window.changeClip (walk, PropertyForm::ClipAction::Duplicate);

	if (clips ().size () != 3 || clips ()[0]["rate"] != json ({ { "script", "s" }, { "value", 2.0 } })
	    || clips ()[1]["name"] != "Walk" || clips ()[1]["id"] == walk
	    || !window.changeClip (walk, PropertyForm::ClipAction::Remove) || clips ().size () != 2) {
	    return fail ("the animation layers: " + clips ().dump ());
	}

	{
	    const json shown {
		{ "id", 1 },
		{ "origin", "0 0 0" },
		{ "image", "models/a.json" },
		{ "animationlayers",
		  json::array ({ { { "id", 3 }, { "name", "Walk" }, { "visible", { { "value", true } } } } }) }
	    };
	    PropertyForm form;
	    const auto offered = [&form] {
		QStringList names;

		for (auto* menu : form.findChildren<QMenu*> ()) {
		    for (auto* action : menu->actions ()) {
			names << action->text ();
		    }
		}

		return names;
	    };

	    form.setClips ({ { 1, "Walk" } });
	    form.setObject (1, &shown, nullptr);
	    form.setClips ({ { 2, "Run" } });
	    form.setObject (1, &shown, nullptr);
	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

	    if (!offered ().contains ("Run") || offered ().contains ("Walk")) {
		return fail ("the clips to add are the ones from before: " + offered ().join (", ").toStdString ());
	    }
	}

	{
	    const json text { { "id", 1 }, { "origin", "0 0 0" }, { "text", "first" } };
	    const json other { { "id", 2 }, { "origin", "0 0 0" }, { "text", "second" } };
	    QWidget page;
	    PropertyForm form;
	    QLineEdit next;
	    QVBoxLayout column (&page);
	    QStringList stored;
	    const auto type = [&form] (const char* words) {
		auto* edit = form.findChildren<QPlainTextEdit*> ().back ();

		edit->setFocus ();
		edit->setPlainText (words);

		return edit;
	    };

	    QObject::connect (&form, &PropertyForm::valueChanged, [&stored] (const QString& key, const json& value) {
		stored << key + "=" + QString::fromStdString (value.get<std::string> ());
	    });
	    column.addWidget (&form);
	    column.addWidget (&next);
	    form.setObject (1, &text, nullptr);
	    page.show ();

	    const bool focused = takesFocus (page);

	    type ("typed")->clearFocus ();

	    if (focused && stored != QStringList { "text=typed" }) {
		return fail ("a text is lost when its field is left: " + stored.join (", ").toStdString ());
	    }

	    stored.clear ();
	    type ("late");
	    form.setObject (2, &other, nullptr);
	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

	    if (!stored.isEmpty ()) {
		return fail ("the text of a layer goes to the next one: " + stored.join (", ").toStdString ());
	    }
	}

	{
	    PropertyForm form;
	    const auto switches = [&form] {
		QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

		QStringList texts;

		for (const auto* label : form.findChildren<QLabel*> ()) {
		    texts << label->text ();
		}

		const auto boxes = form.findChildren<QCheckBox*> ();
		const bool bloomed = !boxes.isEmpty () && boxes.front ()->isChecked ();

		return std::pair { bloomed, texts.contains ("Threshold") };
	    };

	    // the engine blooms a scene that says nothing about it
	    form.setScene (json::parse (R"({"general": {}})"), nullptr);

	    if (switches () != std::pair { true, true }) {
		return fail ("a scene without a bloom key is shown without bloom");
	    }

	    form.setScene (json::parse (R"({"general": {"bloom": false}})"), nullptr);

	    if (switches () != std::pair { false, false }) {
		return fail ("a scene with bloom off is shown with bloom");
	    }
	}

	const QString picture = QDir::tempPath () + "/lwe-editor-smoke-drop.png";
	QImage pixels (30, 20, QImage::Format_RGBA8888);

	pixels.fill (Qt::red);
	pixels.save (picture);

	const int image = window.addImageFile (picture);
	const json model = image > 0 ? *scene.object (image) : json::object ();
	const std::string file = stringField (model, "image", "");
	const QPoint over = window.viewport ()->mapTo (&window, window.viewport ()->rect ().center ());
	QMimeData asset;

	asset.setData ("application/x-lwe-asset", QByteArray::fromStdString (file));

	QDragEnterEvent enter (over, Qt::CopyAction, &asset, Qt::LeftButton, Qt::NoModifier);
	QDragMoveEvent move (over, Qt::CopyAction, &asset, Qt::LeftButton, Qt::NoModifier);
	QDragLeaveEvent leave;

	// Qt hands a move only to the widget that took the drag when it came in
	QCoreApplication::sendEvent (&window, &enter);
	QCoreApplication::sendEvent (&window, &move);

	if (!move.isAccepted ()) {
	    return fail ("a picture cannot be dragged over the scene");
	}

	QCoreApplication::sendEvent (&window, &leave);

	const int dropped = window.dropAsset (file, window.viewport ()->toWidget ({ 100.0, 50.0 }));

	QFile::remove (picture);

	if (dropped < 0 || stringField (*scene.object (dropped), "size", "") != stringField (model, "size", "-")
	    || window.dropAsset ("sounds/a.ogg", {}) < 0) {
	    return fail (
		"a picture dropped again: " + (dropped > 0 ? scene.object (dropped)->dump () : file) + " / "
		+ model.dump ()
	    );
	}

	while (scene.undoDepth () > depth) {
	    window.undo ();
	}

	return true;
    }

    bool customEffectsWork (EditorWindow& window) {
	const auto fail = [] (const std::string& what) {
	    std::cerr << "smoke: an effect of the wallpaper's own: " << what << std::endl;

	    return false;
	};
	QString error;
	const int layer = window.addSolid ("effect test", 64, 64);
	const QString made = window.createEffect ("tint", "Smoke Tint", &error);

	if (layer < 0 || made != "effects/smoke_tint/effect.json"
	    || !window.createEffect ("tint", "smoke tint").isEmpty ()) {
	    return fail ("not created: " + error.toStdString ());
	}

	if (!window.ownEffects ().contains ("smoke_tint") || window.ownEffects ().contains ("tint")) {
	    return fail ("not offered as an asset before it is saved");
	}

	if (window.createEffect ("_empty", "Smoke New", &error) != "effects/smoke_new/effect.json"
	    || !window.deleteCustomEffect ("effects/smoke_new/effect.json", &error)) {
	    return fail ("no new one: " + error.toStdString ());
	}

	window.undo ();
	window.undo ();

	if (window.customEffects () != std::vector<std::string> { made.toStdString () }
	    || window.addEffect (made, &error) < 0) {
	    return fail ("not added: " + error.toStdString ());
	}

	const std::string file = made.toStdString ();
	const auto constants = [&] {
	    return WallpaperEngine::Editor::EffectPackager::constants (window.effectReader (file), file).size ();
	};
	const auto shaders = WallpaperEngine::Editor::CustomEffect::shadersOf (
	    json::parse (window.projectFileText (file), nullptr, false)
	);
	const size_t before = constants ();
	const auto fragment = std::find_if (shaders.begin (), shaders.end (), [] (const std::string& path) {
	    return path.ends_with (".frag");
	});

	if (before == 0 || fragment == shaders.end ()) {
	    return fail ("no constants or no shader");
	}

	ShaderDialog dialog (
	    "test",
	    { .paths = { *fragment },
	      .read = [&window] (const std::string& path) { return window.projectFileText (path); },
	      .write
	      = [&window] (const std::string& path, const std::string& text) { window.writeShader (path, text); } },
	    {}
	);
	auto* edit = dialog.findChild<QPlainTextEdit*> ();

	edit->setPlainText (
	    QString::fromStdString (
		WallpaperEngine::Editor::ShaderSnippets::addUniform (
		    edit->toPlainText ().toStdString (),
		    WallpaperEngine::Editor::ShaderSnippets::variables ().front ().uniform
		)
	    )
	);

	for (auto* button : dialog.findChildren<QPushButton*> ()) {
	    if (button->text () == "Apply") {
		button->click ();
	    }
	}

	if (constants () != before + 1) {
	    return fail ("a new uniform is not among the constants");
	}

	{
	    const json placed = (*window.project ()->scene ().object (layer))["effects"][0];
	    const auto constant
		= WallpaperEngine::Editor::EffectPackager::constants (window.effectReader (file), file).front ();
	    const size_t depth = window.project ()->scene ().undoDepth ();

	    window.selectObject (layer);

	    const bool animated
		= window.animateGlobally ({ constant.key, placed["id"].get<int> (), static_cast<int> (constant.pass) });
	    const auto tracks = window.allTracks ();
	    const auto track = std::ranges::find_if (tracks, [layer] (const auto& one) {
		return one.object == layer && one.effect == 0;
	    });
	    const std::string label = track != tracks.end () ? track->label : "none";
	    const auto rows = window.timelineRows ();
	    const auto row = std::ranges::find_if (rows, [&] (const auto& one) {
		return one.track.object == layer
		    && one.track.label
		    == window.settingLabel (constant.label.empty () ? constant.key : constant.label).toStdString ();
	    });

	    if (row == rows.end () || row->folders.size () != 3 || row->folders[1].name != "Effects"
		|| row->folders[2].name != "Smoke Tint" || row->track.animation.empty ()) {
		std::string seen;

		for (const auto& one : rows) {
		    if (one.track.object == layer) {
			seen += " " + one.track.pointer + "=" + one.track.label
			    + (one.track.animation.empty () ? "" : "*");
		    }
		}

		return fail ("its setting has no row on the global timeline:" + seen);
	    }

	    while (window.project ()->scene ().undoDepth () > depth) {
		window.undo ();
	    }

	    if (!animated
		|| label
		    != "Smoke Tint: "
			+ window.settingLabel (constant.label.empty () ? constant.key : constant.label).toStdString ()
		|| label.find ("ui_") != std::string::npos) {
		return fail ("its setting on the global timeline: " + label);
	    }
	}

	if (window.deleteCustomEffect (made, &error)) {
	    return fail ("deleted while a layer uses it");
	}

	window.undo ();
	window.undo ();

	if (!window.deleteCustomEffect (made, &error) || !window.projectFileText (*fragment).empty ()) {
	    return fail ("not deleted: " + error.toStdString ());
	}

	window.undo ();

	if (window.projectFileText (*fragment).empty ()) {
	    return fail ("undo does not bring it back");
	}

	window.undo ();
	window.undo ();

	return true;
    }

    bool translationsWork (EditorWindow& window) {
	const auto fail = [] (const std::string& what) {
	    std::cerr << "smoke: property translations: " << what << std::endl;

	    return false;
	};

	if (!window.setUserProperty ("smoketext", { { "type", "bool" }, { "text", "Hello" }, { "value", true } })) {
	    return fail ("no property to translate");
	}

	const QTemporaryDir locales;

	for (const char* language : { "en-us", "de-de" }) {
	    QFile file (locales.filePath (QString ("ui_%1.json").arg (language)));

	    if (!file.open (QIODevice::WriteOnly) || file.write (R"({"ui_editor_properties_speed": "Speed"})") < 0) {
		return fail ("no languages to test with");
	    }
	}

	const json before = window.project ()->project ();
	TranslationsDialog dialog (window.userProperties (), window.projectLocalization (), locales.path ());
	auto* ok = dialog.findChild<QDialogButtonBox*> ()->button (QDialogButtonBox::Ok);
	QLineEdit* text = nullptr;

	for (auto* line : dialog.findChildren<QLineEdit*> ()) {
	    text = line->objectName ().startsWith ("text") && line->text () == "Hello" ? line : text;
	}

	if (text == nullptr || dialog.findChild<QComboBox*> ("language")->count () < 2) {
	    return fail ("the text or the languages are missing");
	}

	const auto type = [text] (const QString& value) {
	    text->setText (value);
	    emit text->textEdited (value);
	};

	dialog.selectLanguage ("de-de");

	if (!text->text ().isEmpty ()) {
	    return fail ("another language shows the English text");
	}

	type ("Hallo");

	if (!ok->isEnabled ()) {
	    return fail ("two languages are refused");
	}

	const auto [properties, localization] = dialog.result ();

	window.storeUserProperties (properties, localization);

	if (window.userProperties ()["smoketext"]["text"] != "user_smoketext"
	    || window.projectLocalization ()["de-de"]["user_smoketext"] != "Hallo") {
	    return fail ("the texts are not in the project");
	}

	window.undo ();

	if (window.project ()->project () != before) {
	    return fail ("undo does not take them back");
	}

	window.undo ();

	return true;
    }

    bool userPropertyDialogWorks () {
	const auto fail = [] (const std::string& what) {
	    std::cerr << "smoke: user property window: " << what << std::endl;

	    return false;
	};
	const auto pick = [] (UserPropertyDialog& dialog, const char* type) {
	    auto* types = dialog.findChild<QComboBox*> ();
	    const int index = types->findData (QString (type));

	    types->setCurrentIndex (index);
	    emit types->activated (index);

	    return index >= 0;
	};
	UserPropertyDialog dialog ({}, {}, { "newproperty" }, {});
	auto* ok = dialog.findChild<QDialogButtonBox*> ()->button (QDialogButtonBox::Ok);

	if (dialog.name () != "newproperty" || !ok->isEnabled () || dialog.made ().name != "newproperty1") {
	    return fail ("a taken key got no number: " + dialog.made ().name);
	}

	auto* title = dialog.findChildren<QLineEdit*> ().front ();

	title->setText ("2 Fast!");
	emit title->textEdited (title->text ());

	if (dialog.name () != "_2fast" || !ok->isEnabled () || dialog.property ()["value"] != true) {
	    return fail ("the key does not follow the title: " + dialog.name ());
	}

	const bool described = pick (dialog, "text") && dialog.property ()["text"] == "2 Fast!";

	for (auto* edit : dialog.findChildren<QPlainTextEdit*> ()) {
	    if (edit->toPlainText () == "2 Fast!") {
		edit->setPlainText ("Read this");
	    }
	}

	if (!described || !pick (dialog, "bool") || dialog.property ()["text"] != "Read this"
	    || dialog.name () != "_2fast") {
	    return fail ("the title is not the description's text: " + dialog.property ().dump ());
	}

	if (!pick (dialog, "slider") || dialog.property ()["step"] != 1 || pick (dialog, "directory")) {
	    return fail ("wrong slider or a type a scene has not: " + dialog.property ().dump ());
	}

	{
	    const json speed { { "type", "slider" }, { "text", "Speed" }, { "value", 5 }, { "min", 0 }, { "max", 10 } };
	    UserPropertyDialog again ("speed", speed, {}, {});
	    const json before = again.property ();

	    if (!pick (again, "slider") || again.property () != before) {
		return fail ("the same type picked again: " + again.property ().dump ());
	    }
	}

	if (!pick (dialog, "divider") || dialog.property ()["style"] != "fade"
	    || dialog.property ().contains ("text")) {
	    return fail ("wrong divider: " + dialog.property ().dump ());
	}

	{
	    UserPropertyDialog typed ({}, {}, {}, {});

	    typed.findChildren<QLineEdit*> ().at (1)->setText ("my key");

	    auto* accept = typed.findChild<QDialogButtonBox*> ()->button (QDialogButtonBox::Ok);
	    const bool refused = !accept->isEnabled ();

	    if (!refused || !pick (typed, "divider") || !accept->isEnabled () || typed.name () != "mykey") {
		return fail ("a wrong key that is not shown keeps OK off: " + typed.name ());
	    }
	}

	if (!pick (dialog, "image") || ok->isEnabled ()) {
	    return fail ("an image without a picture is accepted");
	}

	QTemporaryDir pictures;
	const QString file = pictures.filePath ("hello.png");
	QImage picture (8, 8, QImage::Format_RGBA8888);
	QString problem;

	picture.fill (Qt::red);
	picture.save (file);

	if (!dialog.usePicture (file, &problem) || dialog.property ()["image"] != "assets/hello.png"
	    || !dialog.made ().picture || !ok->isEnabled ()) {
	    return fail ("a picture was refused: " + problem.toStdString ());
	}

	QImage (1001, 4, QImage::Format_RGB32).save (file);

	if (dialog.usePicture (file, &problem)) {
	    return fail ("a picture over 1000 pixels was taken");
	}

	return true;
    }

    bool particleRowsWork (const QString& assets) {
	int files = 0;

	for (QDirIterator it (assets, { "*.json" }, QDir::Files, QDirIterator::Subdirectories); it.hasNext ();) {
	    QFile file (it.next ());

	    if (!it.filePath ().contains ("/particles/") || !file.open (QIODevice::ReadOnly)) {
		continue;
	    }

	    const json particle = json::parse (file.readAll ().toStdString (), nullptr, false);

	    if (!particle.is_object ()) {
		continue;
	    }

	    ParticleEditorDialog form (particle, "rows");
	    auto* tree = form.findChild<QTreeWidget*> ();

	    for (QTreeWidgetItemIterator item (tree); *item != nullptr; ++item) {
		tree->setCurrentItem (*item);
	    }

	    tree->setCurrentItem (tree->topLevelItem (0));

	    if (form.particle () != particle) {
		std::cerr << "smoke: looking at " << it.filePath ().toStdString ()
			  << " changed it: " << json::diff (particle, form.particle ()).dump () << std::endl;

		return false;
	    }

	    files++;
	}

	if (!assets.isEmpty () && files < 20) {
	    std::cerr << "smoke: only " << files << " particle files of the installation read" << std::endl;

	    return false;
	}

	{
	    ParticleEditorDialog rope (
		json::parse (R"({"renderer": [{"id": 1, "name": "rope", "subdivision": 0.5}]})"), "rope"
	    );
	    auto* cells = rope.findChild<QTableWidget*> ();
	    auto* sections = rope.findChild<QTreeWidget*> ();

	    sections->setCurrentItem (sections->topLevelItem (1)->child (0));

	    for (const int moved : { 0, 3 }) {
		for (int row = 0; row < cells->rowCount (); row++) {
		    if (cells->item (row, 0)->toolTip () != "subdivision") {
			continue;
		    }

		    const QModelIndex at = cells->model ()->index (row, 1);
		    auto* delegate = cells->itemDelegateForColumn (1);
		    const std::unique_ptr<QWidget> cell (delegate->createEditor (cells->viewport (), {}, at));

		    delegate->setEditorData (cell.get (), at);

		    if (auto* spin = cell->findChild<QSpinBox*> (); spin != nullptr && moved > 0) {
			spin->setValue (moved);
		    }

		    delegate->setModelData (cell.get (), cells->model (), at);
		}

		sections->setCurrentItem (sections->topLevelItem (0));
		sections->setCurrentItem (sections->topLevelItem (1)->child (0));

		if (rope.particle ()["renderer"][0]["subdivision"] != (moved > 0 ? json (moved) : json (0.5))) {
		    std::cerr << "smoke: the slider of a particle's cell: " << moved << " " << rope.particle ().dump ()
			      << std::endl;

		    return false;
		}
	    }
	}

	const json particle
	    = json::parse (R"({"operator": [{"id": 1, "name": "controlpointattract", "flags": 32, "own": 5}]})");
	ParticleEditorDialog form (particle, "edit");
	auto* tree = form.findChild<QTreeWidget*> ();
	auto* table = form.findChild<QTableWidget*> ();

	tree->setCurrentItem (tree->topLevelItem (4)->child (0));

	const auto rowOf = [table] (const QString& key, const QString& label = {}) {
	    for (int row = 0; row < table->rowCount (); row++) {
		if (table->item (row, 0)->toolTip () == key
		    && (label.isEmpty () || table->item (row, 0)->text () == label)) {
		    return row;
		}
	    }

	    return -1;
	};
	const int ray = rowOf ("flags", "Use cursor ray");
	const int lift = rowOf ("lift");

	if (ray < 0 || lift < 0 || rowOf ("own") < 0 || !table->isRowHidden (lift)
	    || table->isRowHidden (rowOf ("offset"))) {
	    std::cerr << "smoke: the attract operator does not show the original's rows" << std::endl;

	    return false;
	}

	table->item (ray, 1)->setCheckState (Qt::Checked);
	table->item (lift, 1)->setText ("1.5");

	if (table->isRowHidden (lift) || !table->isRowHidden (rowOf ("offset"))) {
	    std::cerr << "smoke: rows do not follow the flag they depend on" << std::endl;

	    return false;
	}

	tree->setCurrentItem (tree->topLevelItem (0));

	const json expected
	    = { { "id", 1 }, { "name", "controlpointattract" }, { "flags", 36 }, { "own", 5 }, { "lift", 1.5 } };

	if (form.particle ()["operator"][0] != expected) {
	    std::cerr << "smoke: an edited particle element is " << form.particle ()["operator"][0].dump ()
		      << std::endl;

	    return false;
	}

	return true;
    }

    // what a window does not show, and what nobody touched in it, is in the file afterwards as it was before
    bool dialogsKeepValues () {
	const auto fail = [] (const std::string& what, const json& now) {
	    std::cerr << "smoke: a window does not keep " << what << ": " << now.dump () << std::endl;

	    return false;
	};
	const auto type = [] (const QWidget& window, const QString& before, const QString& now) {
	    for (auto* edit : window.findChildren<QLineEdit*> ()) {
		if (edit->text () == before) {
		    edit->setText (now);
		    emit edit->textEdited (now);
		}
	    }
	};

	{
	    const json path = json::parse (R"({"name": "a", "visible": {"user": "x", "value": true},
		"options": {"fps": 23.976, "length": 90, "wraploop": null},
		"eye": {"c0": [{"frame": 0, "value": 1.123456789, "front": {"x": 5}}, {"frame": 90, "value": 2}]},
		"fov": [{"frame": 30, "value": 50.5}]})");
	    const json file { { "paths", { path, path } } };
	    CameraPathDialog dialog (file);
	    auto* paths = dialog.findChild<QListWidget*> ();
	    auto* keys = dialog.findChild<QTableWidget*> ();

	    paths->setCurrentRow (1);
	    paths->setCurrentRow (0);

	    if (dialog.file () != file) {
		return fail ("a camera path", dialog.file ());
	    }

	    for (auto* button : dialog.findChildren<QPushButton*> ()) {
		if (button->text () == "Add key") {
		    button->click ();
		}
	    }

	    keys->item (3, 0)->setText ("60");
	    keys->item (0, 1)->setText ("7");
	    paths->setCurrentRow (1);

	    json wanted = file;

	    wanted["paths"][0]["eye"]["c0"][0]["value"] = 7;
	    wanted["paths"][0]["eye"]["c0"].insert (
		wanted["paths"][0]["eye"]["c0"].begin () + 1, json { { "frame", 60 }, { "value", 2 } }
	    );
	    wanted["paths"][0]["fov"].push_back ({ { "frame", 60 }, { "value", 50.5 } });

	    if (dialog.file () != wanted) {
		return fail ("the other keys of a camera path", dialog.file ()["paths"][0]);
	    }
	}

	if (const json events
	    = AnimationEventsDialog (
		  json::parse (R"([{"frame": 1.123456789, "name": "a"}, {"frame": 3, "name": "b", "own": 1}])")
	    )
		  .events ();
	    events != json::parse (R"([{"frame": 1.123456789, "name": "a"}, {"frame": 3, "name": "b", "own": 1}])")) {
	    return fail ("animation events", events);
	}

	for (const char* text :
	     { R"({"text": "T", "value": 7})", R"({"type": "file", "text": "F", "fileType": "audio"})",
	       R"({"type": "slider", "text": "S", "value": 0.123456789, "min": 0, "max": 1,
				      "fraction": true, "precision": 2, "step": 0.1})" }) {
	    const json property = json::parse (text);

	    if (const json now = UserPropertyDialog ("p", property, {}, {}).property (); now != property) {
		return fail ("a user property", now);
	    }
	}

	{
	    const json line { { "type", "divider" }, { "style", "wave" }, { "hue", 0.1 } };
	    UserPropertyDialog divider ("d", line, {}, {});

	    for (auto* box : divider.findChildren<QComboBox*> ()) {
		if (box->currentData () == "wave") {
		    emit box->activated (box->currentIndex ());
		}
	    }

	    if (divider.property () != line) {
		return fail ("a divider whose style is picked again", divider.property ());
	    }
	}

	{
	    TexturePanel panel;
	    WallpaperEngine::Editor::TextureInfo info;
	    WallpaperEngine::Editor::TextureOptions options;

	    info.writable = true;
	    info.encoding = WallpaperEngine::Editor::TextureEncoding::Bc7;
	    panel.setTexture ("a", {}, info, {});
	    panel.apply (options);

	    if (options.encoding != WallpaperEngine::Editor::TextureEncoding::Bc7) {
		return fail ("a texture's format", static_cast<int> (options.encoding));
	    }
	}

	{
	    ParticleEditorDialog form (json::parse (R"({"maxcount": 5, "loop": 1})"), "a");
	    ParticleEditorDialog::Host host;
	    int saves = 0;

	    host.files = { "particles/a.json", "particles/b.json" };
	    host.current = "particles/a.json";
	    host.load = [] (const QString&) { return json (); };
	    host.save = [&saves] (const QString&, const json&) { saves++; };
	    form.setHost (host);
	    form.switchTo ("particles/b.json");
	    form.switchTo ("particles/a.json");

	    if (saves != 0) {
		return fail ("particle files nobody edited", saves);
	    }

	    form.addElement ("renderer", "sprite");
	    form.reject ();

	    if (form.result () != QDialog::Accepted || !form.edited ()) {
		return fail ("a particle closed with Escape", form.particle ());
	    }
	}

	{
	    ParticleEditorDialog rope (json::parse (R"({"renderer": [{"id": 1, "name": "rope"}]})"), "rope");
	    auto* cells = rope.findChild<QTableWidget*> ();
	    auto* sections = rope.findChild<QTreeWidget*> ();

	    sections->setCurrentItem (sections->topLevelItem (1)->child (0));

	    for (int row = 0; row < cells->rowCount (); row++) {
		if (cells->item (row, 0)->toolTip () == "subdivision") {
		    cells->editItem (cells->item (row, 1));
		}
	    }

	    if (auto* spin = cells->findChild<QSpinBox*> ()) {
		spin->setValue (2);
	    }

	    rope.reject ();

	    if (rope.particle ()["renderer"][0].value ("subdivision", json ()) != 2) {
		return fail ("a slider that was moved last", rope.particle ());
	    }
	}

	{
	    // a photo from a camera that was held upright: 80 x 40 pixels with the EXIF orientation 6
	    QTemporaryDir photos;
	    const QString file = photos.filePath ("photo.jpg");
	    QImage photo (80, 40, QImage::Format_RGB32);
	    QByteArray bytes;
	    QBuffer buffer (&bytes);

	    photo.fill (Qt::red);
	    buffer.open (QIODevice::WriteOnly);
	    photo.save (&buffer, "JPEG");
	    bytes.insert (
		2,
		QByteArray::fromHex (
		    "ffe1002245786966000049492a00080000000100120103000100000006000000"
		    "00000000"
		)
	    );

	    QFile written (file);

	    if (!written.open (QIODevice::WriteOnly) || written.write (bytes) != bytes.size ()) {
		return fail ("a photo to test with", file.toStdString ());
	    }

	    written.close ();

	    if (const QSize size = NewWallpaperDialog (file, "photo", false).result ().resolution;
		size != QSize (64, 80)) {
		return fail ("a turned photo's size", { size.width (), size.height () });
	    }

	    if (!written.open (QIODevice::WriteOnly) || written.write ("no picture") < 0) {
		return fail ("a file to test with", file.toStdString ());
	    }

	    written.close ();

	    if (NewWallpaperDialog (file, "photo", false)
		    .findChild<QDialogButtonBox*> ()
		    ->button (QDialogButtonBox::Ok)
		    ->isEnabled ()) {
		return fail ("OK off for a picture that cannot be read", file.toStdString ());
	    }
	}

	{
	    // a small sheet with one drawing: the vertex with the highest number goes, a new one gets another
	    WallpaperEngine::Editor::TextureImage sheet { 8, 8, std::vector<uint8_t> (8 * 8 * 4, 255) };
	    WallpaperEngine::Editor::PuppetMesh::Mesh mesh;

	    mesh.points = { { -3, -3 }, { 3, -3 }, { 3, 3 }, { -3, 3 } };
	    mesh.ids = { 1, 2, 3, 4 };
	    mesh.faces = { { 0, 1, 2 }, { 0, 2, 3 } };

	    TopologyDialog topology (sheet, mesh, json::array ());

	    topology.canvas ().points = { 3 };
	    topology.removeSelected ();
	    topology.drawFace ({ { 0, {} }, { 2, {} }, { -1, { 0.0, 2.0 } } });

	    const auto& ids = topology.mesh ().ids;

	    if (ids.size () != 4 || std::ranges::find (ids, 4) != ids.end ()) {
		return fail ("the numbers of removed vertices", ids);
	    }
	}

	{
	    TexturePickerDialog picker ({ { "a", "a" } }, {});

	    picker.show ();

	    QKeyEvent enter (QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);

	    QApplication::sendEvent (picker.findChild<QLineEdit*> (), &enter);

	    if (picker.fileRequested () || !picker.isVisible ()) {
		return fail ("the texture window open after Return in its search field", picker.fileRequested ());
	    }
	}

	{
	    const json clips = json::parse (R"([{"id": 5, "name": "cut", "animation": "gone", "start": 3, "end": 8,
		"frameoffset": -2, "matchloop": false, "rootmotion": "lost", "motionflags": 2048}])");
	    ModelEditorDialog::Input input;

	    input.bones = { "root" };
	    input.parents = { -1 };
	    input.bindPose = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };
	    input.animations = { { "walk", 1, 10, 30.0f, { input.bindPose }, {} } };
	    input.editor = { { "clips", clips },
			     { "attachments", json::parse (R"([{"name": "hold", "bone": "lost",
						 "transform": "1 0 0 0 0 1 0 0 0 0 1 0 1 2 3 1"}])") },
			     { "events", json::parse (R"([{"name": "e", "frame": 2, "animation": "gone"}])") } };

	    ModelEditorDialog model (input);

	    type (model, "cut", "cut 2");
	    type (model, "hold", "hold 2");

	    const json now = model.editor ();
	    json wanted = clips;

	    wanted[0]["name"] = "cut 2";

	    if (now["clips"] != wanted || now["attachments"][0]["bone"] != "lost"
		|| now["attachments"][0]["name"] != "hold 2" || now["events"] != input.editor["events"]) {
		return fail ("a clip, attachment or event of what is not loaded", now);
	    }
	}

	{
	    const json machine = json::parse (R"({"animationstatemachines": [{"id": "1", "name": "m",
		"defaulttarget": "3", "states": [{"id": "2", "name": "walks", "source": "99", "flags": 0,
		"entryevents": [{"name": "x, y", "own": 1}]}], "transitions": [],
		"targets": [{"id": "3", "name": "start", "entrystate": "2"}]}]})");
	    const AnimationGraphPage page (machine, [] {
		return std::vector<std::pair<uint32_t, std::string>> { { 1, "walk" } };
	    });

	    type (page, "walks", "walks 2");

	    json now = json::object (), wanted = machine["animationstatemachines"][0]["states"][0];

	    page.store (now);
	    wanted["name"] = "walks 2";

	    if (const json& state = now["animationstatemachines"][0]["states"][0]; state["source"] != "99"
		|| state["entryevents"] != wanted["entryevents"] || state["name"] != wanted["name"]) {
		return fail ("a state's missing source", state);
	    }
	}

	return true;
    }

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
	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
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
	    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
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
	// no event loop runs here, the panels replaced by the edit would pile up
	QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
    }

    while (scene.canRedo ()) {
	window.redo ();
	QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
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

static QTabWidget* bottomTabs (const EditorWindow& window) {
    const auto all = window.findChildren<QTabWidget*> ();

    return *std::ranges::find_if (all, [] (const QTabWidget* tabs) { return tabs->tabText (3) == "Global Timeline"; });
}

static bool timelineWorks (EditorWindow& window, int layer, const json& plain) {
    auto& scene = window.project ()->scene ();
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: timeline: " << what << std::endl;

	return false;
    };
    const QString shot = qEnvironmentVariable ("LWE_SMOKE_SHOT");
    const size_t depth = scene.undoDepth ();
    const json before = scene.root ();

    {
	TimelineDialog dialog ("Origin", plain["origin"], (*scene.object (layer))["origin"]["animation"], json ());
	TimelineView* timeline = dialog.timeline ();

	// wrapped: the key on the last frame is the first one again
	if (timeline->tracks ().front ().animation["c0"].size () != 1) {
	    return fail ("the keys of a loop: " + timeline->tracks ().front ().animation.dump ());
	}

	timeline->setFrame (12);
	timeline->insertKeys ();

	const bool moved = timeline->moveSelected (5);

	timeline->copySelected ();
	timeline->setFrame (25);
	timeline->paste ();
	timeline->select ({ { 0, { 1, 17 } } });
	timeline->removeSelected ();

	const json made = dialog.animation ();

	if (!moved || made["c0"].size () != 3 || made["c1"].size () != 2 || made["c0"][1]["frame"] != 17
	    || made["options"]["name"] != "move" || made.contains ("scope")) {
	    return fail ("editing keys: " + made.dump ());
	}

	// a touchpad: small steps, and an empty one at the end of the swipe
	const auto wheel = [timeline] (int delta) {
	    QWidget* canvas = timeline->childAt (400, timeline->height () / 2);
	    QWheelEvent event (
		{ 300.0, 60.0 }, canvas->mapToGlobal (QPointF (300.0, 60.0)), {}, { 0, delta }, Qt::NoButton,
		Qt::NoModifier, delta == 0 ? Qt::ScrollEnd : Qt::ScrollUpdate, false
	    );

	    QApplication::sendEvent (canvas, &event);
	};

	dialog.resize (900, 600);
	timeline->grab ();

	const QImage unzoomed = timeline->grab ().toImage ();

	wheel (0);

	if (timeline->grab ().toImage () != unzoomed) {
	    return fail ("the end of a swipe zooms");
	}

	wheel (12);

	if (timeline->grab ().toImage () == unzoomed) {
	    return fail ("a small wheel step does not zoom");
	}

	if (!shot.isEmpty ()) {
	    timeline->showCurves (true);
	    timeline->select ({ { 0, { 0, 17 } } });
	    dialog.grab ().save (shot + ".timeline.png");
	}

	dialog.setGlobal (true);

	if (!window.setPropertyAnimation (layer, "origin", dialog.animation ())) {
	    return fail ("a global animation");
	}
    }

    // the library's files say null for no smooth loop or nothing at all, and have rates like this one
    for (const json& wraps : { json (nullptr), json (), json (false) }) {
	json animation = (*scene.object (layer))["origin"]["animation"];

	animation.erase ("scope");
	animation["c0"] = json::array ({ { { "frame", 0 }, { "value", 1.0 } }, { { "frame", 30 }, { "value", 2.0 } } });
	animation["options"] = { { "fps", 0.0033333333 }, { "length", 30 }, { "mode", "loop" }, { "wraploop", wraps } };

	const json made = TimelineDialog ("Origin", plain["origin"], animation, json ()).animation ();

	if (made["c0"].size () != 2 || made["options"]["wraploop"] != false || made["options"]["fps"] != 0.0033333333) {
	    return fail ("looking at an animation changes it: " + made.dump ());
	}
    }

    {
	namespace Edit = WallpaperEngine::Editor::TimelineEdit;

	TimelineView view;
	json animation;

	for (const char* channel : { "c0", "c1", "c2" }) {
	    animation[channel] = json::array ({ Edit::makeKey (0, channel[1] - '0') });
	}

	view.setTracks ({ { .group = {}, .label = "Origin", .animation = animation, .values = { 0, 0, 0 } } });
	view.select ({ { 0, { 0, 0 } }, { 0, { 1, 0 } }, { 0, { 2, 0 } } });

	auto* value = view.findChild<QDoubleSpinBox*> ("keyValue");

	emit value->editingFinished ();

	const json kept = view.tracks ().front ().animation;

	view.setPlayable ("loop");
	view.setPlaying (true);
	value->setValue (7.0);
	QThread::msleep (80);
	QCoreApplication::processEvents ();

	const double typed = value->value ();

	emit value->editingFinished ();
	view.setPlaying (false);

	const json& entered = view.tracks ().front ().animation;

	if (kept["c1"][0]["value"] != 1.0 || kept["c2"][0]["value"] != 2.0 || typed != 7.0
	    || entered["c2"][0]["value"] != 7.0) {
	    return fail (
		"the value of the selected keys: " + kept.dump () + " " + std::to_string (typed) + " " + entered.dump ()
	    );
	}
    }

    const json bound = (*scene.object (layer))["origin"]["animation"];

    if (!scene.root ().contains ("globalanimations")
	|| bound["globalanimation"] != scene.root ()["globalanimations"][0]["id"] || bound["scope"] != "global") {
	return fail ("the global timeline of the scene: " + bound.dump ());
    }

    window.setBottomTabVisible (3, true);

    bottomTabs (window)->setCurrentIndex (3);
    window.refreshGlobalTimeline ();

    TimelineView* global = window.globalTimeline ();
    const auto mine = std::ranges::find_if (global->tracks (), [] (const auto& track) {
	return !track.readOnly && !track.animation.empty ();
    });

    if (mine == global->tracks ().end () || global->clock ().length != 300) {
	return fail ("the panel has " + std::to_string (global->tracks ().size ()) + " tracks");
    }

    const auto index = static_cast<size_t> (mine - global->tracks ().begin ());

    global->setFrame (200);
    global->insertKeys (index);

    for (QAction* action : window.findChildren<QAction*> ()) {
	if (action->text () == "Show Bottom Panel") {
	    const bool held = !window.previewedTimeline ().isEmpty ();

	    action->setChecked (false);

	    if (!held || !window.previewedTimeline ().isEmpty ()) {
		return fail ("the scene stays held at the playhead without the panel");
	    }

	    action->setChecked (true);
	}
    }

    json options = scene.root ()["globalanimations"][0]["options"];

    options["length"] = 150;

    if ((*scene.object (layer))["origin"]["animation"]["c0"].size () != 4 || !window.setGlobalTimelineOptions (options)
	|| global->clock ().length != 150) {
	return fail ("a key on the global timeline or its length");
    }

    {
	window.selectObject (layer);
	window.refreshGlobalTimeline ();

	const auto& all = global->tracks ();
	const auto scale = std::ranges::find_if (all, [layer] (const auto& track) {
	    return track.label == "Scale" && !track.folders.empty ()
		&& track.folders.back ().id == "layer" + QString::number (layer);
	});

	if (scale == all.end () || !global->rowLabels ().contains ("Scale") || !global->rowLabels ().contains ("Scene")
	    || global->rowLabels ().contains ("Background color")) {
	    return fail ("the values without keys: " + global->rowLabels ().join (", ").toStdString ());
	}

	const auto at = static_cast<size_t> (scale - all.begin ());
	const json plain = scene.object (layer)->value ("scale", json ());
	const size_t depth = scene.undoDepth ();

	global->setFrame (30);
	global->insertKeys (at);

	const json keyed = scene.object (layer)->value ("scale", json ());
	const bool started = keyed.is_object () && keyed["animation"]["scope"] == "global"
	    && keyed["animation"]["globalanimation"] == scene.root ()["globalanimations"][0]["id"]
	    && keyed["animation"]["c0"][0]["frame"] == 30 && keyed["animation"]["c2"].size () == 1;

	global->select ({ { at, { 0, 30 } }, { at, { 1, 30 } }, { at, { 2, 30 } } });
	global->removeSelected ();

	const json ended = scene.object (layer)->value ("scale", json ());

	while (scene.undoDepth () > depth) {
	    window.undo ();
	}

	if (!started || ended.is_object () || scene.object (layer)->value ("scale", json ()) != plain) {
	    return fail ("the first and the last key: " + keyed.dump () + " / " + ended.dump ());
	}
    }

    // Auto Key: moving the layer makes a key at the playhead, its animation stays; one Undo takes both back
    for (auto* button : global->findChildren<QToolButton*> ()) {
	if (button->text () == "Auto Key") {
	    button->setChecked (true);
	}
    }

    {
	const json still = (*scene.object (layer))["origin"];

	global->setFrame (70);
	window.refreshGlobalTimeline ();

	const bool moved = window.translateObject (layer, 10.0, 0.0);

	window.refreshGlobalTimeline ();

	const json keyed = (*scene.object (layer))["origin"];
	const bool one = keyed["animation"]["c0"].size () == still["animation"]["c0"].size () + 1
	    && keyed["animation"]["c1"].size () == still["animation"]["c1"].size () && keyed["value"] != still["value"];

	window.undo ();
	window.refreshGlobalTimeline ();

	if (!moved || !one || (*scene.object (layer))["origin"] != still) {
	    return fail (
		"auto key: " + std::to_string (moved) + std::to_string (one) + " "
		+ json::diff (still, (*scene.object (layer))["origin"]).dump ()
	    );
	}
    }

    {
	// a quarter turn and twice the size: the child stands 20 left of its parent and 200 above it
	const int parent = window.addObject (
	    { { "name", "turned" },
	      { "origin", "300 200 0" },
	      { "angles", "0 0 1.5707963267948966" },
	      { "scale", "2 2 1" } }
	);
	const int child = window.addObject (
	    { { "name", "child" },
	      { "origin", "100 10 0" },
	      { "angles", "0 0 0" },
	      { "scale", "1 1 1" },
	      { "size", "10 10" },
	      { "parent", parent } }
	);
	const auto place = [&] { return PropertyEditors::vectorField (*scene.object (child), "origin").value (); };
	const int hit = window.pickObject (280.0, 400.0);
	const int beside = window.pickObject (100.0, 10.0);

	window.translateObject (child, 20.0, 0.0);

	const auto moved = place ();

	if (parent < 0 || hit != child || beside == child || std::abs (moved[0] - 100.0) > 1e-3
	    || std::abs (moved[1]) > 1e-3) {
	    return fail (
		"a child of a turned layer: picked " + std::to_string (hit) + ", moved to " + std::to_string (moved[0])
		+ " " + std::to_string (moved[1])
	    );
	}

	for (int step = 0; step < 3; step++) {
	    window.undo ();
	}
    }

    {
	const int path = window.addPath ();
	json drawn = { { "closed", false },
		       { "points",
			 json::array (
			     { { { "id", 1 }, { "position", "0 0 0" }, { "mode", 1 }, { "outgoing", "5 5 0" } },
			       { { "id", 2 }, { "position", "100 0 0" }, { "mode", 3 } } }
			 ) } };

	scene.setProperty (path, "path", drawn);

	if (!window.animatePath (path)
	    || WallpaperEngine::Editor::PathEdit::animationOf ((*scene.object (path))["path"]).size () != 3) {
	    return fail ("animating a path: " + (*scene.object (path))["path"].dump ());
	}
    }

    if (!shot.isEmpty ()) {
	global->resize (1000, 260);
	global->grab ().save (shot + ".global.png");
    }

    while (scene.undoDepth () > depth) {
	window.undo ();
    }

    return scene.root () == before || fail ("undo leaves " + json::diff (before, scene.root ()).dump ());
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
	const std::string material = R"({"passes": [{"shader": "genericparticle", "textures": ["particle/halo"]}]})";
	const std::string system = R"({"material": "materials/particle/own.json", "maxcount": 5})";
	const auto bytesOf = [] (const std::string& text) { return std::vector<uint8_t> (text.begin (), text.end ()); };

	window.editProjectFile ("materials/particle/own.json", bytesOf (material));
	window.editProjectFile ("particles/own.json", bytesOf (system));

	const size_t depth = scene.undoDepth ();
	const auto before = window.project ()->files ();
	const QString made = window.createParticleFile ("copy", "particles/own.json");
	const auto after = window.project ()->files ();

	if (made != "particles/copy.json" || !after.contains ("materials/particle/copy.json")) {
	    std::cerr << "smoke: a particle file was not copied with its material" << std::endl;

	    return false;
	}

	window.undo ();

	if (window.project ()->files () != before || scene.undoDepth () != depth) {
	    std::cerr << "smoke: undoing a new particle file took " << depth - scene.undoDepth ()
		      << " edits before it along" << std::endl;

	    return false;
	}

	window.undo ();
	window.undo ();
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

	if (!timelineWorks (window, top, untouched)) {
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

	if (!userPropertyDialogWorks () || !translationsWork (window)
	    || (!window.assetsFolder ().isEmpty () && (!customEffectsWork (window) || !effectBindingsWork (window)))) {
	    return false;
	}

	if (!window.setSchemeColor (QColor::fromRgbF (0.25, 0.5, 0.75))
	    || std::abs (window.schemeColor ().redF () - 0.25) > 0.01
	    || std::abs (window.schemeColor ().blueF () - 0.75) > 0.01) {
	    std::cerr << "smoke: the scheme colour did not round trip" << std::endl;

	    return false;
	}

	window.setUserProperty ("late", { { "type", "bool" }, { "text", "Late" }, { "value", true } });
	window.setSchemeColor (QColor::fromRgbF (0.75, 0.5, 0.25));
	window.undo ();

	if (window.userProperties ().contains ("late") || std::abs (window.schemeColor ().redF () - 0.75) > 0.01) {
	    std::cerr << "smoke: Undo of a user property takes the scheme colour along" << std::endl;

	    return false;
	}

	json scheme = window.userProperties ()["schemecolor"];

	scheme["text"] = "Tint";
	window.setUserProperty ("schemecolor", scheme);
	window.undo ();

	const bool renamed = window.userProperties ()["schemecolor"]["text"] == "Tint";

	window.removeUserProperty ("schemecolor");
	window.undo ();

	const bool back = window.userProperties ().contains ("schemecolor");

	window.redo ();

	if (renamed || !back || window.userProperties ().contains ("schemecolor")) {
	    std::cerr << "smoke: a changed or removed scheme colour property does not follow Undo and Redo"
		      << std::endl;

	    return false;
	}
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
		    std::cerr << "smoke: the particle window's undo and redo: "
			      << json::diff (example, untouched).dump ()
			      << json::diff (full, numbered.particle ()).dump () << numbered.canUndo ()
			      << numbered.canRedo () << std::endl;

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
		&& (emitters.size () != 4
		    || std::ranges::none_of (
			emitters,
			[] (const auto& entry) { return entry.title == "Box random" && !entry.description.isEmpty (); }
		    )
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

    if (!pathEditingWorks (window.assetsFolder ()) || !pathUseIn3dWorks (window.assetsFolder ())
	|| !attachedLayersWork (window.assetsFolder ()) || !mirroredParentsWork ()) {
	return false;
    }

    if (!dialogsKeepValues () || !particleRowsWork (window.assetsFolder ())) {
	return false;
    }

    if (ParticleEditorDialog::statsRows (76, 500, 41943, 0.0321) != QStringList { "76 / 500", "0.04", "0.032" }) {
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

	    // the original's viewport settings: the background is a middle grey, the axis starts in the middle
	    const QImage plain = [&live] {
		live.setViewport ({ .stats = false, .axis = false });

		return live.shownPicture ();
	    }();

	    live.setViewport ({});

	    const QImage marked = live.shownPicture ();
	    const QColor corner = plain.pixelColor (2, 2);

	    if (plain == marked || plain.size () != marked.size () || std::abs (corner.red () - 128) > 2
		|| corner.red () != corner.green () || corner.red () != corner.blue ()) {
		std::cerr << "smoke: the viewport of the particle window, corner " << corner.name ().toStdString ()
			  << std::endl;

		return false;
	    }

	    QString asked;
	    ParticleEditorDialog::Host owner;

	    owner.material = [&asked] (const QString& name) -> QWidget* {
		asked = name;

		return new QWidget;
	    };
	    live.setHost (owner);
	    live.showMaterial ();

	    if (asked.toStdString () != stringField (particle, "material") || live.particle () != particle) {
		std::cerr << "smoke: the material in the particle window: " << asked.toStdString () << std::endl;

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

	// the original's 3D template has no projection at all, other 3D scenes say null
	const json flat = scene.root ()["general"];

	for (const bool named : { false, true }) {
	    json deep = flat;

	    deep.erase ("orthogonalprojection");

	    if (named) {
		deep["orthogonalprojection"] = nullptr;
	    }

	    scene.setRoot ("general", deep);
	    window.setSceneResolution (before.width () + 10, before.height ());

	    if (scene.root ()["general"] != deep) {
		std::cerr << "smoke: a resolution turns a 3D scene into a flat one" << std::endl;

		return false;
	    }
	}

	scene.setRoot ("general", flat);

	if (window.folder ()) {
	    QImage picture (100, 60, QImage::Format_RGB32);

	    picture.fill (QColor (10, 120, 200));

	    if (!window.setPreviewImage (picture) || !std::filesystem::exists (*window.folder () / "preview.jpg")) {
		std::cerr << "smoke: the preview picture was not written" << std::endl;

		return false;
	    }
	}

	std::error_code gone;
	std::optional<std::filesystem::path> texture;

	if (window.folder ()) {
	    const uint32_t header[4] { 0, 0, 4096, 4096 };

	    texture = *window.folder () / "materials/counted.tex";
	    std::filesystem::create_directories (texture->parent_path (), gone);
	    std::ofstream (*texture, std::ios::binary)
		.write ("TEXV0005\0TEXI0001\0", 18)
		.write (reinterpret_cast<const char*> (header), sizeof header);
	}

	window.setStatsMode (2);

	const auto& statRows = window.viewport ()->statsRows ();
	const auto memory
	    = std::ranges::find (statRows, "Active texture memory (MB):", [] (const auto& row) { return row.first; });

	if (memory == statRows.end () || (texture && memory->second.toInt () < 85)) {
	    std::cerr << "smoke: the stats overlay does not count the folder's textures" << std::endl;

	    return false;
	}

	if (texture) {
	    std::filesystem::remove (*texture, gone);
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
	    const size_t steps = scene.undoDepth ();
	    const auto oldTexture = window.project ()->file ("materials/" + material + ".tex");
	    const int again = window.importImage (widerPath, QString::fromStdString (material), asked, true, &error);
	    const auto newTexture = window.project ()->file ("materials/" + material + ".tex");
	    const auto newInfo = newTexture ? WallpaperEngine::Editor::describeTexture (*newTexture) : std::nullopt;
	    const bool kept = again == cropped && scene.objectCount () == layers && newInfo && newInfo->width == 20
		&& newInfo->height == 10 && newTexture != oldTexture;

	    window.undo ();

	    const bool undone = window.project ()->file ("materials/" + material + ".tex") == oldTexture
		&& scene.undoDepth () == steps;

	    QFile::remove (widerPath);

	    const auto source = window.project ()->file ("materials/" + material + ".png");
	    const QString texture = QString::fromStdString ("materials/" + material + ".tex");
	    const auto packed = WallpaperEngine::Editor::TextureEncoding::Dxt5;

	    const bool retargeted = source
		&& window.retargetTexture (texture, [&] (auto& options) { options.encoding = packed; })
		&& window.project ()->file (texture.toStdString ()) != oldTexture
		&& window.project ()->file ("materials/" + material + ".png") == source;
	    const auto cropKept = window.previousImport (QString::fromStdString (material));

	    window.undo ();

	    if (!retargeted || !cropKept || !stored || cropKept->bounds != stored->bounds
		|| window.project ()->file (texture.toStdString ()) != oldTexture) {
		std::cerr << "smoke: a texture property changed the imported picture: " << retargeted
			  << cropKept.has_value () << std::endl;

		return false;
	    }

	    // "Reduce Noise" on a JPEG, which the compiler otherwise puts into the texture as it is
	    {
		const QString photoPath = QDir::tempPath () + "/lwe-editor-smoke-noise.jpg";
		QImage photo (200, 160, QImage::Format_RGB32);
		std::mt19937 noise (7);

		for (int y = 0; y < photo.height (); y++) {
		    for (int x = 0; x < photo.width (); x++) {
			const int grey = 120 + static_cast<int> (noise () % 24);

			photo.setPixel (x, y, qRgb (grey, grey, grey));
		    }
		}

		photo.save (photoPath, "JPEG", 95);

		const int noisy = window.addImageFile (photoPath, &error);
		const QString photoTexture = "materials/" + window.layerTextureName (noisy) + ".tex";
		const auto spread = [&window, &photoTexture] {
		    const auto bytes = window.project ()->file (photoTexture.toStdString ());
		    const auto shown = bytes ? WallpaperEngine::Editor::previewTexture (*bytes) : std::nullopt;
		    int steps = 0;

		    for (size_t i = 4; shown && i < shown->rgba.size (); i += 4) {
			steps += std::abs (shown->rgba[i] - shown->rgba[i - 4]);
		    }

		    return steps;
		};
		const int before = spread ();

		QFile::remove (photoPath);

		const bool filtered = noisy >= 0 && window.retargetTexture (photoTexture, [&] (auto& options) {
		    options.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
		    options.bilateralKernel = 9;
		    options.bilateralStrength = 1.0f;
		}) && spread () * 2 < before;

		// a PNG in the JPEG's place: it is what the texture is made from afterwards
		const QString otherPath = QDir::tempPath () + "/lwe-editor-smoke-other.png";
		const std::string stem = photoTexture.chopped (4).toStdString ();
		const auto kept = [&window, &stem] (const char* extension) {
		    return window.project ()->hasFile (stem + extension);
		};

		photo.invertPixels ();
		photo.save (otherPath);

		const bool replaced = window.replaceTexturePicture (photoTexture, otherPath, {}, &error);
		const auto other = window.project ()->file (stem + ".png");
		const bool alone = replaced && other && !kept (".jpg");
		const bool untouched = window.retargetTexture (photoTexture, [] (auto& options) {
		    options.encoding = WallpaperEngine::Editor::TextureEncoding::Dxt1;
		}) && window.project ()->file (stem + ".png") == other;

		QFile::remove (otherPath);
		window.undo ();
		window.undo ();

		const bool back = kept (".jpg") && !kept (".png");

		window.undo ();
		window.undo ();

		if (!filtered) {
		    std::cerr << "smoke: the noise filter does not reach a JPEG: " << before << std::endl;

		    return false;
		}

		if (!alone || !untouched || !back) {
		    std::cerr << "smoke: a PNG in place of a texture's JPEG: " << alone << untouched << back << " "
			      << error.toStdString () << std::endl;

		    return false;
		}
	    }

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

	const size_t steps = scene.undoDepth ();

	window.removeSelected ();
	window.undo ();

	if (scene.undoDepth () != steps || scene.object (parent) == nullptr || scene.object (child) == nullptr
	    || intField (*scene.object (child), "parent", -1) != parent) {
	    std::cerr << "smoke: one Undo did not bring a deleted parent back with its child" << std::endl;

	    return false;
	}

	window.redo ();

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
	const json* object = puppet >= 0 ? scene.object (puppet) : nullptr;
	// a project that was opened again has the picture already
	const std::string name
	    = object != nullptr ? std::filesystem::path (stringField (*object, "image")).stem ().string () : "";
	const auto first = window.project ()->file ("materials/" + name + ".tex");

	disc.setPixelColor (48, 48, QColor (0, 0, 255));
	disc.save (picturePath);

	const int second = window.addPuppetFile (picturePath, 1, 8.0, &error);

	QFile::remove (picturePath);

	if (second < 0 || !first || window.project ()->file ("materials/" + name + ".tex") != first) {
	    std::cerr << "smoke: a second puppet of the same name replaces the first one's picture" << std::endl;

	    return false;
	}

	window.undo ();

	if (scene.object (second) != nullptr) {
	    std::cerr << "smoke: one Undo leaves an added puppet's layer without its files" << std::endl;

	    return false;
	}

	window.selectObject (puppet);
	object = scene.object (puppet);

	const auto files = window.project ()->files ();

	if (object == nullptr || !object->contains ("animationlayers")
	    || files.find ("models/" + name + "_puppet.mdl") == files.end ()) {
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

	    // living particles of the layer behind it may be nearer
	    const auto under = [&] (const QPointF& at) {
		const auto layers = window.layersUnder (at);

		return std::ranges::find (layers, mouse) != layers.end ();
	    };

	    if (!under (inside) || under (oldCorner + QPointF (5.0, 5.0))) {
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

static bool checkMaterialStates (EditorWindow& window, const QString& path) {
    const auto choose = [&window] (const char* key, const char* value) {
	auto* box = window.materialPanel ()->findChild<QComboBox*> (key);
	const int index = box != nullptr ? box->findData (QString (value)) : -1;

	if (index >= 0) {
	    const QPointer<QComboBox> used = box;

	    box->setCurrentIndex (index);
	    emit box->activated (index);

	    // Qt goes on with the box after its signal
	    return !used.isNull ();
	}

	return false;
    };
    const auto shadow = [&window] (const char* key) { return window.materialPanel ()->findChild<QCheckBox*> (key); };
    const auto locked
	= [&window] { return !window.materialPanel ()->findChild<QComboBox*> ("depthwrite")->isEnabled (); };

    if (locked () || shadow ("castshadow") == nullptr || shadow ("castshadowalphatocoverage") != nullptr) {
	std::cerr << "smoke: the rendering rows of a solid material" << std::endl;

	return false;
    }

    if (!choose ("blending", "modulate2x") || !choose ("colorwrite", "disabled") || !locked ()
	|| shadow ("castshadowalphatocoverage") == nullptr) {
	std::cerr << "smoke: the rendering rows of a blended material" << std::endl;

	return false;
    }

    shadow ("castshadowalphatocoverage")->setChecked (true);
    shadow ("castshadow")->setChecked (false);

    const json pass = json::parse (window.projectText (path.toStdString ()), nullptr, false, true)["passes"][0];

    if (pass.value ("blending", "") != "modulate2x" || pass.value ("colorwrite", "") != "disabled"
	|| pass.value ("depthwrite", "") != "enabled" || !pass.value ("castshadowalphatocoverage", false)
	|| pass.value ("castshadow", true)) {
	std::cerr << "smoke: the rendering rows did not reach the file: " << pass.dump () << std::endl;

	return false;
    }

    if (!choose ("blending", "normal") || !choose ("depthtest", "disabled") || !locked ()
	|| !choose ("depthtest", "enabled") || locked () || !choose ("colorwrite", "enabled")) {
	std::cerr << "smoke: depth write follows blending and depth test" << std::endl;

	return false;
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

	const auto describe = [&window, &texture] () -> std::optional<WallpaperEngine::Editor::TextureInfo> {
	    const auto bytes = window.project ()->file (texture.toStdString ());

	    return bytes ? WallpaperEngine::Editor::describeTexture (*bytes) : std::nullopt;
	};

	if (name.isEmpty () || !window.showTexture (texture) || !window.retargetTexture (texture, [&] (auto& options) {
		options.encoding = WallpaperEngine::Editor::TextureEncoding::Dxt1;
		options.mipmaps = false;
		options.clampUvs = true;
	    })) {
	    std::cerr << "smoke: the texture properties: " << error.toStdString () << std::endl;

	    return false;
	}

	const auto info = describe ();

	if (!info || info->encoding != WallpaperEngine::Editor::TextureEncoding::Dxt1 || info->mipmaps != 1
	    || !info->clampUvs || info->width != 64 || info->height != 32) {
	    std::cerr << "smoke: the texture was not written again with the asked format" << std::endl;

	    return false;
	}

	auto* panel = window.findChild<TexturePanel*> ();
	auto* clamp = panel->findChild<QComboBox*> ("clampmode");
	auto* mirrorU = panel->findChild<QCheckBox*> ("mirroru");
	auto* mirrorV = panel->findChild<QCheckBox*> ("mirrorv");
	const bool bothLocked = !mirrorU->isEnabled () && !mirrorV->isEnabled ();

	clamp->setCurrentIndex (clamp->findData (QString ("clampu")));
	emit clamp->activated (clamp->currentIndex ());

	const bool oneLocked = !mirrorU->isEnabled () && mirrorV->isEnabled ();

	mirrorV->setChecked (true);

	const auto axes = describe ();

	if (!bothLocked || !oneLocked || !axes || axes->clampUvs || !axes->clampU || axes->clampV || axes->mirrorU
	    || !axes->mirrorV || clamp->currentData ().toString () != "clampu") {
	    std::cerr << "smoke: the clamp and mirror settings of a texture" << std::endl;

	    return false;
	}

	window.undo ();
	window.undo ();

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

	if (!checkMaterialStates (window, path)) {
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

	window.setShowParticleCollision (true);
	QTimer::singleShot (0, &window, [] {
	    if (auto* dialog = qobject_cast<ParticleEditorDialog*> (QApplication::activeModalWidget ())) {
		dialog->addElement ("operator", "collisionsphere");
		dialog->accept ();
	    }
	});
	emit window.findChild<PropertyForm*> ()->editParticleRequested ("particles/" + collideName + ".json");

	const size_t added = window.viewport ()->collisionShapeCount ();

	window.setShowParticleCollision (false);

	if (added <= drawn) {
	    std::cerr << "smoke: the collision overlay misses what the particle editor added" << std::endl;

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

	TimelineView* global = window.globalTimeline ();
	QTabWidget* tabs = bottomTabs (window);
	const int tab = tabs->currentIndex ();

	tabs->setCurrentIndex (3);
	global->setFrame (0);
	global->setPlaying (true);

	const bool shown = window.collectLiveFrames (3, 60000) == 3;
	const QString played = window.previewedTimeline ();

	tabs->setCurrentIndex (tab);

	if (!shown || !played.startsWith ("play:") || played.mid (5).toDouble () <= 0.0) {
	    std::cerr << "smoke: an engine that starts while the timeline plays begins at " << played.toStdString ()
		      << std::endl;

	    return false;
	}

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

	    if (scene.objectCount () != count) {
		std::cerr << "smoke: one Undo did not bring both layers back" << std::endl;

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
	const QString own
	    = window.assetsFolder ().isEmpty () ? QString () : window.createEffect ("_empty", "Smoke Saved", &error);

	if (!window.save (&error) || !window.openFolder (folder, &error)) {
	    std::cerr << "smoke: save and reopen failed: " << error.toStdString () << std::endl;

	    return false;
	}

	if (!own.isEmpty ()) {
	    const auto known = window.customEffects ();
	    const bool deleted
		= window.deleteCustomEffect (own, &error) && window.customEffects ().size () + 1 == known.size ();

	    window.undo ();

	    const bool back = window.customEffects () == known;

	    window.redo ();

	    if (!deleted || !back || !window.save (&error) || std::filesystem::exists (folder / own.toStdString ())) {
		std::cerr << "smoke: deleting an effect of a saved project: " << deleted << back << " "
			  << error.toStdString () << std::endl;

		return false;
	    }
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

	{
	    EditorWindow space;

	    space.setEngine (window.previewEngine ());
	    space.setAssets (window.assetsFolder ());

	    const auto axis = [] (const QImage& shown) {
		int green = 0;

		for (int y = 0; y < shown.height (); y++) {
		    for (int x = 0; x < shown.width (); x++) {
			const QColor colour = shown.pixelColor (x, y);

			green += colour.green () > colour.red () + 90 && colour.green () > colour.blue () + 90 ? 1 : 0;
		    }
		}

		return green;
	    };
	    QImage seen;

	    if (!space.newWallpaper ("floor", 640, 360, &error)) {
		std::cerr << "smoke: a 3D scene: " << error.toStdString () << std::endl;

		return false;
	    }

	    auto& scene = space.project ()->scene ();

	    scene.setGeneral ("orthogonalprojection", json ());
	    scene.setCamera ("eye", "2 2 8");
	    scene.setCamera ("center", "0 0 0");
	    scene.setCamera ("up", "0 1 0");

	    const bool drawn = space.renderPreviewNow (&seen, &error);
	    const int before = axis (seen);
	    const QImage kept = space.wallpaperPicture ();

	    if (!drawn || before < 50 || kept.isNull () || axis (kept) != 0) {
		std::cerr << "smoke: the floor of a 3D scene: " << error.toStdString () << " " << before << " / "
			  << axis (kept) << (kept.isNull () ? " no picture" : "") << std::endl;

		return false;
	    }
	}
    } else {
	std::cout << "preview skipped: " << missing.toStdString () << std::endl;
    }

    return true;
}

static bool checkPuppetWarpButton () {
    const json layer = { { "id", 1 }, { "image", "models/a.json" } };
    const auto offered = [&layer] (bool perspective) {
	PropertyForm form;

	form.setPerspective (perspective);
	form.setObject (1, &layer, nullptr);

	return std::ranges::any_of (form.findChildren<QPushButton*> (), [] (const QPushButton* button) {
	    return button->text ().contains ("Edit Puppet Warp");
	});
    };

    if (!offered (false) || offered (true)) {
	std::cerr << "smoke: Edit Puppet Warp belongs to the image layers of 2D scenes" << std::endl;

	return false;
    }

    return true;
}

static bool checkSpriteRows (EditorWindow& window) {
    QString error;
    const int sprite = window.addSprite (QString (), &error);

    if (sprite < 0) {
	std::cerr << "smoke: a sprite in a 3D wallpaper: " << error.toStdString () << std::endl;

	return false;
    }

    window.selectObject (sprite);

    auto* form = window.findChild<PropertyForm*> ();
    const auto row = [form] (const char* key) {
	const auto found = form->findChildren<QWidget*> ("panel-" + QString (key));

	return found.empty () ? nullptr : found.back ();
    };
    const auto states = [&row] {
	std::string text;

	for (const char* key : { "axis", "rotation", "orienttowardsscreencenter", "occlusiontestscale", "sortorder" }) {
	    const QWidget* field = row (key);

	    text += field == nullptr ? '-' : field->isEnabled () ? '1' : '0';
	}

	return text;
    };
    std::string seen = states ();

    window.formValue ("orientation", 1);
    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
    seen += " " + states ();
    window.formValue ("occlusion", false);
    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
    seen += " " + states ();

    const json layer = *window.project ()->scene ().object (sprite);

    if (seen != "-1111 10011 100-1" || layer.value ("orientation", 0) != 1 || layer.value ("occlusion", true)
	|| layer.contains ("axis") || layer.contains ("sortorder")) {
	std::cerr << "smoke: the rows of a sprite: " << seen << " " << layer.dump () << std::endl;

	return false;
    }

    auto* pivot = row ("pivot");
    auto* anchor = pivot != nullptr ? pivot->findChild<QToolButton*> ("anchor-7") : nullptr;

    if (anchor != nullptr) {
	anchor->click ();
    }

    if (const json moved = *window.project ()->scene ().object (sprite);
	moved.value ("pivot", std::string ()) != "0.5 1"
	&& moved.value ("pivot", std::string ()) != "0.50000 1.00000") {
	std::cerr << "smoke: the anchor of a sprite: " << moved.dump () << std::endl;

	return false;
    }

    QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

    auto* material = form->findChild<MaterialPanel*> ("spriteMaterial");

    if (material == nullptr || material->findChildren<QComboBox*> ().empty ()) {
	std::cerr << "smoke: a sprite's material is not in its properties" << std::endl;

	return false;
    }

    QApplication::processEvents ();

    const std::string file = layer["sprite"].get<std::string> ();
    const auto cull = [&window, &file] {
	return json::parse (window.project ()->fileText (file).value_or ("{}"))["passes"][0].value (
	    "cullmode", std::string ()
	);
    };
    const std::string culled = cull ();
    json changed = material->material ();

    changed["passes"][0]["cullmode"] = culled == "normal" ? "nocull" : "normal";
    emit material->changed (changed);

    const bool written = cull () != culled;

    window.undo ();

    if (!written || cull () != culled || material->material ()["passes"][0].value ("cullmode", "") != culled
	|| material->height () < 200 || material->height () < material->widget ()->sizeHint ().height ()) {
	std::cerr << "smoke: editing a sprite's material in its properties: " << written << " " << culled << " "
		  << cull () << " " << material->height () << " " << material->widget ()->sizeHint ().height ()
		  << std::endl;

	return false;
    }

    window.selectObject (sprite);
    window.removeSelected ();

    return true;
}

static bool checkImageRows (EditorWindow& window, int layer) {
    window.selectObject (layer);

    auto* form = window.findChild<PropertyForm*> ();
    const auto combo = [form] () -> QComboBox* {
	for (auto* one : form->findChildren<QComboBox*> ()) {
	    if (one->count () == 33) {
		return one;
	    }
	}

	return nullptr;
    };

    if (combo () == nullptr || form->findChild<QPushButton*> ("layerTexture") == nullptr
	|| form->findChild<QPushButton*> ("layerMaterial") == nullptr) {
	std::cerr << "smoke: an image layer's rows are not all there" << std::endl;

	return false;
    }

    const json before = *window.project ()->scene ().object (layer);

    combo ()->setCurrentIndex (4);
    emit combo () -> activated (4);

    const json changed = *window.project ()->scene ().object (layer);

    window.undo ();

    const auto shows = [form] (const QString& wanted) {
	QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);

	return std::ranges::any_of (form->findChildren<QLabel*> (), [&wanted] (const QLabel* label) {
	    return label->text () == wanted;
	});
    };
    const size_t depth = window.project ()->scene ().undoDepth ();

    window.setSceneValue ("general", "cameraparallax", false);

    const bool without = shows ("Parallax depth");

    window.setSceneValue ("general", "cameraparallax", true);

    const bool with = shows ("Parallax depth");

    const bool sized = shows ("Size");

    while (window.project ()->scene ().undoDepth () > depth) {
	window.undo ();
    }

    if (without || !with || sized) {
	std::cerr << "smoke: the parallax and size rows of an image: " << without << with << sized << std::endl;

	return false;
    }

    if (changed.value ("colorBlendMode", json ()) != json (2)
	|| *window.project ()->scene ().object (layer) != before) {
	std::cerr << "smoke: the blend mode of an image: " << changed.dump () << std::endl;

	return false;
    }

    return true;
}

static bool checkPsdPuppet (EditorWindow& window) {
    using WallpaperEngine::Testing::PsdFixture;

    const QString path = QDir::tempPath () + "/lwe-editor-smoke-hero.psd";
    const auto write = [&path] (const PsdFixture& fixture) {
	const auto bytes = fixture.bytes ();
	std::ofstream out (path.toStdString (), std::ios::binary | std::ios::trunc);

	out.write (reinterpret_cast<const char*> (bytes.data ()), static_cast<std::streamsize> (bytes.size ()));
    };
    QString error, asked;
    const size_t before = window.project ()->scene ().objectCount ();

    write (PsdFixture::character ());

    const bool refused = window.importPsdPuppet (path, &error, [] (const QString&) { return false; }) < 0;
    const int id = window.importPsdPuppet (path, &error);
    auto first = window.puppetWarpSettings (id);
    bool ok = refused && id >= 0 && first && window.isPsdPuppet (id) && first->joints.size () == 4
	&& first->placed.size () == 4 && first->appearances.size () == 1
	&& window.project ()->scene ().objectCount () == before + 1;

    if (ok) {
	first->physics[1] = "bouncyrotation";
	first->appearanceKeys = json::array (
	    { { { "group", first->appearances[0]["id"] },
		{ "keys",
		  json::array (
		      { { { "frame", 0 }, { "appearance", first->appearances[0]["appearances"][1]["id"] } } }
		  ) } } }
	);

	const PuppetWarpDialog dialog (*window.layerTextureOf (id), *first);
	const auto through = dialog.settings ();

	ok = through.placed == first->placed && through.psd == first->psd
	    && window.applyPuppetWarp (id, through, &error);
	write (PsdFixture::character (10, false));
	ok = ok && window.reimportPsdPuppet (id, path, &error, [&asked] (const QString& text) {
	    asked = text;

	    return true;
	});

	const auto second = window.puppetWarpSettings (id);

	ok = ok && second && second->joints.size () == 3 && second->physics[1] == "bouncyrotation"
	    && second->appearances[0]["id"] == first->appearances[0]["id"]
	    && second->appearanceKeys == through.appearanceKeys && asked.contains ("Bone removed: Arm")
	    && asked.contains ("Bone moved: Head");
	window.undo ();

	const auto back = window.puppetWarpSettings (id);

	ok = ok && back && back->joints.size () == 4;

	auto painted = *back;
	const json parts = painted.psd["parts"];
	const auto sampleIn = [] (const PuppetWarpDialog::Settings& of, const std::string& layer, float x, float y) {
	    const json& box = of.psd["parts"][layer];
	    const json& size = of.psd["sheet"];

	    return WallpaperEngine::Editor::ObjectTemplates::vector3 (
		box[2].get<float> () + x - size[0].get<float> () * 0.5f,
		size[1].get<float> () * 0.5f - box[3].get<float> () - y, 0.0f
	    );
	};
	const std::string marked = sampleIn (painted, "20", 11.0f, 13.0f);

	painted.weights.push_back (
	    { { "localpos", marked }, { "indices", "2 0 0 0" }, { "weights", "0.25 0.75 0 0" } }
	);
	painted.mesh.points = { { -10, -10 }, { 10, -10 }, { 0, 10 } };
	painted.mesh.ids = { 1, 2, 3 };
	painted.mesh.faces = { { 0, 1, 2 } };

	for (auto& point : painted.mesh.points) {
	    const json& box = parts["20"];
	    const json& size = painted.psd["sheet"];

	    point[0] += box[2].get<float> () + 30.0f - size[0].get<float> () * 0.5f;
	    point[1] += size[1].get<float> () * 0.5f - box[3].get<float> () - 30.0f;
	}

	const auto document = [] (const PsdFixture& fixture) {
	    using namespace WallpaperEngine::Editor;

	    return PsdPuppet::build (PsdPuppet::read (PsdDocument::read (fixture.bytes ())));
	};
	const auto smaller = document (PsdFixture::character (10, false));
	const auto same = document (PsdFixture::character (10));
	const auto carried = PsdImport::settingsOf (smaller, "hero.psd", &painted);
	const auto locked = PsdImport::settingsOf (same, "hero.psd", &painted);
	const auto has = [] (const PuppetWarpDialog::Settings& of, const std::string& place) {
	    return std::ranges::any_of (of.weights, [&place] (const json& sample) {
		return sample["localpos"] == place && sample["weights"] == "0.25 0.75 0 0";
	    });
	};

	if (!has (carried, sampleIn (carried, "20", 11.0f, 23.0f)) || !carried.mesh.empty ()
	    || !has (locked, sampleIn (locked, "20", 11.0f, 13.0f)) || locked.mesh.points.size () != 3) {
	    std::cerr << "smoke: painted weights over a psd reimport: " << marked << " -> "
		      << sampleIn (carried, "20", 11.0f, 23.0f) << " " << carried.weights.size () << " of "
		      << painted.weights.size () << ", " << sampleIn (locked, "20", 11.0f, 13.0f) << " "
		      << locked.weights.size () << " " << carried.mesh.points.size () << " "
		      << locked.mesh.points.size () << " " << carried.weights.back ().dump () << std::endl;

	    return false;
	}

	// what WE's own editor writes about such a puppet
	json limbs = json::array (), joints = json::array (), drawings = json::array ();

	for (const auto& [layer, box] : parts.items ()) {
	    limbs.push_back (
		{ { "id", "psd_variant_" + layer },
		  { "packing",
		    { { "source", { { "x", box[0] }, { "y", box[1] }, { "width", box[4] }, { "height", box[5] } } },
		      { "destination",
			{ { "x", box[2] }, { "y", box[3] }, { "width", box[4] }, { "height", box[5] } } } } } }
	    );
	}

	for (const auto& [layer, drawing] : back->psd["drawings"].items ()) {
	    drawings.push_back ({ { "id", "psd_variant_" + layer }, { "appearanceid", drawing } });
	}

	auto theirs = *back;

	theirs.boneIds = { 32, 33, 34, 35 };
	theirs.psd = nullptr;

	for (size_t i = 0; i < theirs.placed.size (); i++) {
	    joints.push_back (
		{ { "id", "psd_joint_" + std::to_string (back->placed[i].source) }, { "boneid", theirs.boneIds[i] } }
	    );
	    theirs.placed[i].source = 0;
	}

	const json group = back->psd["groups"].items ().begin ().value ();
	const json sheet {
	    { "editor",
	      { { "charactersheet",
		  { { "sheetwidth", back->psd["sheet"][0] },
		    { "sheetheight", back->psd["sheet"][1] },
		    { "limbs", limbs },
		    { "psdsource",
		      { { "source", "C:\\art\\hero.psd" },
			{ "joints", joints },
			{ "limbs",
			  json::array (
			      { { { "groupid", group }, { "sourcegroupid", 31 }, { "variants", drawings } } }
			  ) } } } } } } }
	};
	const bool taken = PsdImport::takeSource (sheet, nullptr, theirs);

	theirs.psd["weightshash"] = back->psd["weightshash"];

	json wanted = back->psd;

	wanted["file"] = "hero.psd";

	if (!taken || theirs.placed != back->placed || theirs.psd != wanted) {
	    std::cerr << "smoke: WE's own psd puppet: " << theirs.psd.dump () << " " << wanted.dump () << std::endl;

	    return false;
	}

	window.undo ();
    }

    if (id >= 0 && !checkImageRows (window, id)) {
	return false;
    }

    window.undo ();

    const bool gone = window.project ()->scene ().objectCount () == before;

    QFile::remove (path);

    if (!ok || !gone) {
	std::cerr << "smoke: psd puppet: " << refused << id << gone << " " << error.toStdString () << " | "
		  << asked.toStdString () << std::endl;

	return false;
    }

    return true;
}

// a picture with rain on its depth map as a project of its own; only with Wallpaper Engine 2.9's assets
static bool checkQuickEffects (EditorWindow& window) {
    const std::filesystem::path assets = qEnvironmentVariable ("LWE_ASSETS_DIR").toStdString ();

    if (assets.empty () || !std::filesystem::exists (assets / "quickeffects/quickeffects.json")) {
	return true;
    }

    const auto effects = WallpaperEngine::Editor::QuickEffects::catalogue (assets);
    QuickEffectsDialog dialog (effects, json::object (), false);
    QuickEffectsDialog automatic (effects, json::object (), true);
    auto* haze = dialog.findChild<QCheckBox*> ("heathaze");
    const QString path = QDir::tempPath () + "/lwe-editor-smoke-quick.png";
    const bool lockedBefore = haze != nullptr && !haze->isEnabled ();
    QImage picture (64, 48, QImage::Format_RGBA8888);
    QString error;

    picture.fill (Qt::darkCyan);
    picture.save (path);
    dialog.setMaps (path, QString ());

    const auto* clouds = dialog.findChild<QCheckBox*> ("cloudmotion");
    const auto* madeClouds = automatic.findChild<QCheckBox*> ("cloudmotion");
    const bool usable = haze != nullptr && haze->isEnabled () && clouds != nullptr && !clouds->isEnabled ()
	&& madeClouds != nullptr && madeClouds->isEnabled ();
    const bool made = window.newQuickEffects (path, { "heathaze", "rain" }, path, QString (), &error);

    QFile::remove (path);

    const json scene = window.project () != nullptr ? window.project ()->scene ().root () : json ();

    if (!lockedBefore || !usable || !made || scene["objects"].size () != 4
	|| !window.project ()->project ()["general"]["properties"].contains ("rainamount")) {
	std::cerr << "smoke: quick effects: " << error.toStdString () << " " << scene.dump ().substr (0, 300)
		  << std::endl;

	return false;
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
	    const auto defaults = window3D.options (0);
	    const auto boxes = window3D.findChildren<QCheckBox*> ();

	    if (defaults.encoding != WallpaperEngine::Editor::TextureEncoding::Dxt5 || !defaults.mipmaps
		|| defaults.pointFilter || defaults.clampUvs || boxes.size () != 6) {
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

	    if (!picked.at ("red").texture.isEmpty () || !picked.at ("red").normal.isEmpty ()
		|| picked.at ("blue").texture != "chosen.png" || picked.at ("blue").normal != "nrm.png") {
		std::cerr << "smoke: the Import Model window's picks" << std::endl;

		return false;
	    }

	    const auto changed = window3D.options (0);

	    const auto other = window3D.options (1);

	    if (!changed.pointFilter || changed.mipmaps || !changed.clampUvs || other.pointFilter || !other.mipmaps
		|| other.clampUvs) {
		std::cerr << "smoke: the Import Model window's boxes" << std::endl;

		return false;
	    }
	}

	if (!checkPsdPuppet (window) || !checkQuickEffects (window)) {
	    return false;
	}

	if (!window.newWallpaper ("Flat Test 3D", 800, 450, &error, true)
	    || window.project ()->scene ().root ()["general"]["orthogonalprojection"] != nullptr
	    || !window.project ()->scene ().root ().contains ("camera")
	    || !std::filesystem::exists (*window.folder () / "scene.json")) {
	    std::cerr << "smoke: a new 3D wallpaper was not made: " << error.toStdString () << std::endl;

	    return false;
	}

	if (!checkPuppetWarpButton () || !checkSpriteRows (window)) {
	    return false;
	}

	if (window.previewProblem ().isEmpty ()) {
	    window.addParticles ("new particle system");

	    const json made = json::parse (
		window.projectFileText ("materials/particle/new_particle_system.json"), nullptr, false, true
	    );
	    const json system
		= json::parse (window.projectFileText ("particles/new_particle_system.json"), nullptr, false, true);

	    if (!made.is_object () || made["passes"][0]["depthtest"] != "enabled"
		|| made["passes"][0]["depthwrite"] != "disabled"
		|| stringField (system, "material") != "materials/particle/new_particle_system.json") {
		std::cerr << "smoke: a new particle system has no material of its own that tests the depth"
			  << std::endl;

		return false;
	    }

	    window.undo ();

	    if (!window.projectFileText ("materials/particle/new_particle_system.json").empty ()) {
		std::cerr << "smoke: undoing a particle system left its material" << std::endl;

		return false;
	    }
	}

	{
	    const QString objPath = QDir::tempPath () + "/lwe-editor-smoke-tri.obj";
	    QFile obj (objPath);

	    if (obj.open (QIODevice::WriteOnly)) {
		obj.write ("v 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\nf 1/1/1 2/2/1 3/3/1\n");
		obj.close ();
	    }

	    const int model = window.addModelFile (objPath, &error);
	    ImportModelDialog::Result bare;

	    bare.autoScale = bare.placeInView = false;

	    const int plain = window.addModelFile (objPath, &error, &bare);

	    if (plain <= 0
		|| stringField (*window.project ()->scene ().object (plain), "model")
		    == stringField (*window.project ()->scene ().object (model), "model")) {
		std::cerr << "smoke: a second model of the same name replaces the first one" << std::endl;

		return false;
	    }

	    if (window.project ()->scene ().object (plain)->contains ("origin")
		|| window.project ()->scene ().object (plain)->contains ("scale")) {
		std::cerr << "smoke: a model without auto scale and place in view" << std::endl;

		return false;
	    }

	    window.undo ();
	    QFile::remove (objPath);

	    const json layer = model > 0 ? *window.project ()->scene ().object (model) : json ();
	    const auto mdl = window.project ()->file ("models/lwe-editor-smoke-tri/lwe-editor-smoke-tri.mdl");

	    if (model <= 0 || !mdl || mdl->size () < 8 || std::string (mdl->begin (), mdl->begin () + 8) != "MDLV0026"
		|| stringField (layer, "scale") != "1 1 1" || stringField (layer, "origin") != "0 0 0"
		|| layer.value ("model", std::string ()) != "models/lwe-editor-smoke-tri/lwe-editor-smoke-tri.mdl"
		|| !window.project ()->file ("materials/models/lwe-editor-smoke-tri/DefaultMaterial.json")) {
		std::cerr << "smoke: a model in a new 3D wallpaper: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto camera = window.cameraMatrix ();
	    const glm::dvec4 seen = camera ? *camera * glm::dvec4 (0.2, 0.2, 0.0, 1.0) : glm::dvec4 (1.0);
	    const QPointF at = window.findChild<ViewportWidget*> ()->toWidget ({ seen.x / seen.w, seen.y / seen.w });
	    const int dropped = window.dropAsset ("particles/any.json", at);
	    const auto place = dropped > 0
		? PropertyEditors::vectorField (*window.project ()->scene ().object (dropped), "origin")
		: std::nullopt;

	    if (!place || std::abs ((*place)[0] - 0.2) > 0.01 || std::abs ((*place)[1] - 0.2) > 0.01
		|| std::abs ((*place)[2]) > 0.01 || window.dropAsset ("models/a.json", at) >= 0
		|| window.dropAsset ("shaders/a.frag", at) >= 0) {
		std::cerr << "smoke: an asset dropped on a model is not on it" << std::endl;

		return false;
	    }

	    window.undo ();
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
	    const QString folder = QDir::tempPath () + "/lwe-editor-smoke-osmodel";
	    const auto buffer = OpenSpaceFixtures::bytesOfHex (OpenSpaceFixtures::TREE_BUFFER);

	    QDir ().mkpath (folder);

	    for (const auto& [file, bytes] : std::vector<std::pair<QString, QByteArray>> {
		     { "/tree.osmodel", QByteArray (OpenSpaceFixtures::TREE_OSMODEL) },
		     { "/tree.bin",
		       QByteArray (
			   reinterpret_cast<const char*> (buffer.data ()), static_cast<qsizetype> (buffer.size ())
		       ) },
		     { "/tree.features.json",
		       QByteArray (R"({"schema": "raymap.engine_features.v1", "materials": [{"obj_material": "leafy",
			"required_features": ["two_sided_geometry"]}]})") } }) {
		QFile out (folder + file);

		if (out.open (QIODevice::WriteOnly)) {
		    out.write (bytes);
		}
	    }

	    const int model = window.addModelFile (folder + "/tree.osmodel", &error);

	    QDir (folder).removeRecursively ();

	    const auto leaf = window.project ()->fileText ("materials/models/tree/leaf_billboard.json");

	    if (model <= 0 || !window.project ()->file ("models/tree/tree.mdl")
		|| !window.project ()->file ("models/tree/tree.bin") || !leaf
		|| leaf->find ("billboard4") == std::string::npos || leaf->find ("nocull") == std::string::npos) {
		std::cerr << "smoke: an .osmodel in a new 3D wallpaper: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto before = window.project ()->file ("models/tree/tree.mdl");
	    const std::string bone = nlohmann::json::parse (OpenSpaceFixtures::TREE_OSMODEL)
					 .at ("nodes")
					 .at (0)
					 .at ("name")
					 .get<std::string> ();
	    const nlohmann::json keys = {
		{ "attachments",
		  { { { "name", "hand" }, { "bone", bone }, { "transform", "1 0 0 0 0 1 0 0 0 0 1 0 5 6 7 1" } } } }
	    };
	    const bool applied = window.applyModelEditor ("models/tree/tree.mdl", keys, &error);
	    const auto after = window.project ()->file ("models/tree/tree.mdl");
	    const std::string text = after ? std::string (after->begin (), after->end ()) : std::string ();

	    if (!applied || !before || before == after || text.find ("MDAT0001") == std::string::npos) {
		std::cerr << "smoke: the Model Editor of an .osmodel: " << error.toStdString () << std::endl;

		return false;
	    }

	    window.undo ();

	    if (window.project ()->file ("models/tree/tree.mdl") != before) {
		std::cerr << "smoke: undoing the Model Editor of an .osmodel" << std::endl;

		return false;
	    }

	    ModelEditorDialog::Input input;

	    input.embedded = true;
	    input.bones = { "root", "tip" };
	    input.parents = { -1, 0 };
	    input.bindPose = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 },
			       { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 1, 0, 1 } };

	    ModelEditorDialog (input).setTab (ModelEditorDialog::ConstraintsTab);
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

	    details.sexualContent = "full";
	    window.setProjectDetails (details);

	    if (window.exportForPublishing (&published, &error)) {
		std::cerr << "smoke: full nudity below Mature was published" << std::endl;

		return false;
	    }

	    details.sexualContent = "mild";
	    window.setProjectDetails (details);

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

	    const auto sizeOf = [&window] { return std::filesystem::file_size (*window.folder () / "smoke clip.mp4"); };
	    const auto whole = sizeOf ();

	    if (!window.replaceVideo (QString::fromStdString ((*window.folder () / "smoke clip.mp4").string ()), &error)
		|| sizeOf () != whole || !window.setVideoPreviewFraction (0.5)) {
		std::cerr << "smoke: the project's own video as its new one: " << error.toStdString () << std::endl;

		return false;
	    }

	    const auto reread = VW::readSettings (*window.folder ());

	    if (!reread || reread->tags.size () != 2 || reread->preview != "preview.jpg"
		|| reread->file != "smoke clip.mp4") {
		std::cerr << "smoke: the video settings were not saved" << std::endl;

		return false;
	    }

	    // a project.json may name a video outside of its folder, which stays where it is
	    {
		const std::filesystem::path outside
		    = std::filesystem::path (temp.path ().toStdString ()) / "outside.mp4";
		auto named = VW::readSettings (*window.folder ()).value ();

		std::filesystem::copy_file (*window.folder () / "smoke clip.mp4", outside);
		named.file = std::filesystem::relative (outside, *window.folder ()).generic_string ();
		VW::writeSettings (*window.folder (), named);

		const std::filesystem::path folder = *window.folder ();

		if (!window.openVideoFolder (folder, &error)
		    || !window.replaceVideo (QString::fromStdString ((folder / "smoke clip.mp4").string ()), &error)
		    || !std::filesystem::exists (outside)) {
		    std::cerr << "smoke: a video outside of the project: " << error.toStdString () << std::endl;

		    return false;
		}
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
    // the steps after this one still work in its workspace
    static const QTemporaryDir temp;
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
    const auto madeSettings = json::parse (
	window.project ()->fileText ("materials/lwe-editor-smoke-unusual.tex-json").value_or ("{}"), nullptr, false
    );

    QFile::remove (picturePath);

    const auto keptPicture = window.project ()->file ("materials/lwe-editor-smoke-unusual.png");
    const QImage kept
	= keptPicture ? QImage::fromData (keptPicture->data (), static_cast<int> (keptPicture->size ())) : QImage ();

    if (madeSettings.value ("cropandresize", false) != true || madeSettings.value ("cropresizewidth", 0) != 1024
	|| madeSettings.value ("cropresizeheight", 0) != 768 || kept.size () != QSize (1000, 700)) {
	std::cerr << "smoke: the scaled picture's settings: " << madeSettings.dump () << " kept " << kept.width ()
		  << "x" << kept.height () << std::endl;

	return false;
    }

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
	const int asked = window.importImage (
	    gifPath, "lwe-editor-smoke-asked", WallpaperEngine::Editor::importedImageOptions (), true, &error
	);
	const auto second = window.project ()->file ("materials/lwe-editor-smoke-asked.json");

	QFile::remove (gifPath);

	if (added < 0 || text.find ("SPRITESHEET") == std::string::npos || asked < 0 || !second
	    || std::string (second->begin (), second->end ()).find ("SPRITESHEET") == std::string::npos) {
	    std::cerr << "smoke: adding an animated GIF: " << error.toStdString () << std::endl;

	    return false;
	}

	// a frame of the GIF is 4 x 2, its sheet larger
	if (const auto frame = window.puppetPictureOf (added); !frame || frame->width != 4 || frame->height != 2) {
	    std::cerr << "smoke: the picture for a puppet on an animated GIF is not one frame large" << std::endl;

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
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Grey, { 160, 128 }
	    );

	    grey.fill (Qt::black);
	    paint.setBrush (80, 100, 100);
	    paint.beginStroke ();
	    paint.dab ({ 64.0, 64.0 });

	    MaskPaintDialog flowDialog (
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Flow, { 128, 128 }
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
	    const auto flowInfo = flowBytes ? WallpaperEngine::Editor::describeTexture (*flowBytes) : std::nullopt;
	    const auto flowPicture
		= flowBytes ? WallpaperEngine::Editor::previewTexture (*flowBytes, true) : std::nullopt;
	    using Encoding = WallpaperEngine::Editor::TextureEncoding;

	    if (!saved || !opacityTexture.starts_with ("masks/opacity_mask_")
		|| !flowTexture.starts_with ("masks/waterflow_mask_") || !opacityInfo || opacityInfo->width != 160
		|| opacityInfo->height != 128 || opacityInfo->encoding != Encoding::R8 || !flowInfo
		|| flowInfo->encoding != Encoding::Rg88 || !flowPicture || flowPicture->width != 128
		|| flowPicture->rgba.size () < 4) {
		std::cerr << "smoke: effect masks: " << error.toStdString () << " saved " << saved << " opacity "
			  << opacityTexture << " flow " << flowTexture << std::endl;

		return false;
	    }

	    const size_t middle = (static_cast<size_t> (64) * 128 + 64) * 4;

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

	{
	    dialog.setBox (QRectF (10, 12, 50, 40));
	    dialog.addPoint (QPointF (30, 20), true);
	    dialog.addPoint (QPointF (8, 70), false);

	    const json state = dialog.state ();
	    ForegroundSeparationDialog again (*image);

	    again.loadState (state, dialog.mask (), {});

	    if (again.state () != state || again.mask ().alpha != dialog.mask ().alpha || state["points"].size () != 2
		|| !state.contains ("box") || !state.contains ("editMode")) {
		std::cerr << "smoke: foreground separation: the state does not come back: " << state.dump () << " "
			  << again.state ().dump () << std::endl;

		return false;
	    }
	}

	const auto result = dialog.result ();
	const size_t depth = window.project ()->scene ().undoDepth ();
	const auto files = window.project ()->filePaths ();

	// the background is in place before the empty foreground fails
	if (!result || window.applyForegroundSeparation (layer, {}, result->background, &error)
	    || window.project ()->scene ().undoDepth () != depth || window.project ()->scene ().canRedo ()
	    || window.project ()->filePaths () != files
	    || window.project ()->file ("materials/" + name.toStdString () + ".tex") != original) {
	    std::cerr << "smoke: a foreground separation that failed is not taken back" << std::endl;

	    return false;
	}

	if (!window.applyForegroundSeparation (layer, result->foreground, result->background, &error)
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

	if (ForegroundSeparationDialog models (*image, nullptr, window.assetsFolder ()); models.usesModels ()) {
	    models.setBox (QRectF (20, 10, image->width - 40, image->height - 20));
	    models.addPoint (QPointF (image->width / 2.0, image->height / 2.0), true);
	    models.recalculate ();

	    const auto cut = models.result ();

	    if (!cut || cut->background.rgba.size () != image->rgba.size ()) {
		std::cerr << "smoke: foreground separation with SAM 2: no cut from a box and a point" << std::endl;

		return false;
	    }

	    std::cout << "foreground separation with SAM 2 and LaMa: box, point, cut, painted background" << std::endl;
	}

	if (ForegroundSeparationDialog limb (*image, nullptr, window.assetsFolder ()); limb.usesModels ()) {
	    auto* canvas = limb.layout ()->itemAt (0)->widget ();
	    const auto choose = [&limb] (const char* text) {
		for (auto* button : limb.findChildren<QRadioButton*> ()) {
		    if (button->text () == text) {
			button->setChecked (true);
		    }
		}
	    };
	    const auto mouse = [canvas] (QEvent::Type type, QPointF at) {
		QMouseEvent event (
		    type, at, canvas->mapToGlobal (at), Qt::LeftButton,
		    type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier
		);

		QCoreApplication::sendEvent (canvas, &event);
	    };
	    const auto painted = [&limb] {
		const auto marks = limb.underlapMarks ();

		return marks.size () - static_cast<size_t> (std::ranges::count (marks, 0));
	    };

	    limb.setSheet (false);
	    limb.setBox (QRectF (20, 10, image->width - 40, image->height - 20));
	    limb.markDisc (
		QPointF (image->width / 2.0, image->height / 2.0), 20,
		WallpaperEngine::Editor::SeparationMark::Foreground
	    );

	    for (auto* automatic : limb.findChildren<QCheckBox*> ()) {
		if (automatic->text () == "Auto Recalculate") {
		    automatic->setChecked (false);
		}
	    }

	    canvas->resize (520, 380);

	    const json state = limb.state ();
	    const auto marks = limb.marks ();
	    const QPointF middle (canvas->width () / 2.0, canvas->height () / 2.0);
	    double down = -60.0;

	    for (const char* mode : { "Bounding Box", "Prompt Points", "Polygon" }) {
		choose ("Mark Foreground");
		choose (mode);
		choose ("Paint Underlap");

		const size_t before = painted ();

		for (const QPointF step : { QPointF (-30, down), QPointF (30, down), QPointF (0, down + 30) }) {
		    mouse (QEvent::MouseButtonPress, middle + step);
		    mouse (QEvent::MouseMove, middle + step + QPointF (20, 15));
		    mouse (QEvent::MouseButtonRelease, middle + step + QPointF (20, 15));
		}

		mouse (QEvent::MouseButtonDblClick, middle + QPointF (0, down + 30));
		down += 60.0;

		const json now = limb.state ();

		if (painted () <= before || limb.marks () != marks || now["box"] != state["box"]
		    || now.contains ("points")) {
		    std::cerr << "smoke: painting the underlap in the mode " << mode << ": " << before << " -> "
			      << painted () << (limb.marks () == marks ? "" : ", marks changed") << " " << now.dump ()
			      << std::endl;

		    return false;
		}
	    }

	    std::cout << "the underlap is painted in every mode, box, points and marks stay" << std::endl;
	}

	if (WallpaperEngine::Editor::AiSeparation::available (window.assetsFolder ().toStdString ())) {
	    const auto partOf = [&image] (int right) {
		WallpaperEngine::Editor::SeparationMask part { image->width, image->height, {} };

		for (int i = 0; i < image->width * image->height; i++) {
		    part.alpha.push_back (i % image->width < right ? 255 : 0);
		}

		return part;
	    };
	    const auto cutLimbs = [&] (PuppetSheetDialog& sheet, bool behind) {
		for (const auto& [limb, right] : { std::pair { 1, 50 }, std::pair { 2, 80 } }) {
		    const auto mask = partOf (right);
		    WallpaperEngine::Editor::AiSeparation models (
			window.assetsFolder ().toStdString (), *sheet.sourceOf (limb)
		    );

		    sheet.separate (limb, mask, models.sheetLayers (mask, {}, { 50, behind && limb == 1, true }));
		}
	    };
	    const auto pictures = [] (const PuppetSheetDialog& sheet) {
		std::vector<std::vector<uint8_t>> list;

		for (const auto& source : sheet.sources ()) {
		    list.push_back (source.image.rgba);
		}

		return list;
	    };
	    PuppetSheetDialog first (*image, nullptr, window.assetsFolder ());
	    PuppetSheetDialog late (*image, nullptr, window.assetsFolder ());

	    for (PuppetSheetDialog* sheet : { &first, &late }) {
		sheet->addLimb (0, "arm");
		sheet->addLimb (0, "leg");
	    }

	    first.setBackground (1, true);
	    cutLimbs (first, true);
	    cutLimbs (late, false);

	    const bool differ = pictures (first) != pictures (late);

	    late.setBackground (1, true);

	    if (!differ || !late.complete () || pictures (first) != pictures (late)) {
		std::cerr << "smoke: a limb that becomes a background limb after its cut: " << differ
			  << late.complete () << (pictures (first) == pictures (late)) << std::endl;

		return false;
	    }

	    std::cout << "a cut limb that becomes a background limb is rebuilt, the limbs after it too" << std::endl;
	}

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
	    const auto limbs = sheetDialog.sources ();
	    const auto sheet = WallpaperEngine::Editor::packSheet (limbs);

	    if (!order || !cut || !sheetDialog.complete () || limbs.size () != 3 || !sheet) {
		std::cerr << "smoke: character sheet: " << order << cut << " " << limbs.size () << std::endl;

		return false;
	    }

	    {
		PuppetSheetDialog fills (*image);
		const int one = fills.addLimb (0, "hand");
		WallpaperEngine::Editor::SheetLayers layers { foregroundOf (*image, halfLeft),
							      backgroundWithout (*image, halfLeft, true),
							      std::vector<uint8_t> (halfLeft.alpha.size (), 0) };

		layers.fill[0] = 200;

		const bool split = fills.separate (one, halfLeft, layers);
		const auto masks = fills.depthFills ();

		if (!split || masks.size () != 1 || !masks.contains ("sheet_body")
		    || masks.at ("sheet_body").front ().rgba[3] != 200) {
		    std::cerr << "smoke: puppet sheet: depth fill masks " << split << " " << masks.size () << std::endl;

		    return false;
		}
	    }

	    sheetDialog.setPivot (arm, { 0.25f, 0.5f });
	    sheetDialog.setBackground (leg, true);

	    PuppetSheetJob job;

	    job.sources = sheetDialog.sources ();
	    job.saved = sheetDialog.saved ();
	    job.fills = sheetDialog.depthFills ();
	    job.nextLimbId = sheetDialog.nextLimbId ();

	    const QString plainName = window.layerTextureNameOf (layer);
	    const int rigged = window.applyPuppetSheet (layer, job, &error);
	    const auto rig = rigged >= 0 ? window.puppetWarpSettings (rigged) : std::nullopt;
	    const QString riggedName = rigged >= 0 ? window.layerTextureNameOf (rigged) : QString ();
	    const std::string meta
		= rigged >= 0 ? window.projectFileText ("materials/" + riggedName.toStdString () + ".tex-json") : "";

	    if (rigged != layer || riggedName == plainName || !rig || rig->joints.size () != 2
		|| rig->placed.size () != 2 || meta.find ("charactersheet") == std::string::npos
		|| meta.find ("limb_1") == std::string::npos || window.project ()->scene ().objectCount () != before
		|| sheetDialog.withoutPivot () != QStringList { "leg" }) {
		std::cerr << "smoke: puppet sheet: " << rigged << " " << (rig ? rig->joints.size () : 0) << " "
			  << error.toStdString () << std::endl;

		return false;
	    }

	    {
		auto hand = *rig;
		const size_t count = hand.joints.size ();
		const auto grow = [count] (auto& list, auto value) {
		    if (list.size () == count) {
			list.push_back (value);
		    }
		};
		const auto [armX, armY] = hand.joints[1];
		int painted = 0;

		hand.joints.emplace_back (armX + 4.0f, armY - 2.0f);
		hand.parents.push_back (1);
		grow (hand.names, std::string ("hand"));
		grow (hand.physics, std::string ());
		grow (hand.responsiveness, 0);
		grow (hand.angles, std::array<double, 3> {});
		grow (hand.constraintKeys, json ());
		grow (hand.blendRules, json::array ());
		grow (hand.placed, PuppetWarpDialog::Settings::Placed { .shift = hand.placed[1].shift });

		for (json& sample : hand.weights) {
		    std::istringstream at (sample.value ("localpos", std::string ()));
		    float x = 0.0f, y = 0.0f;

		    at >> x >> y;

		    if (std::hypot (x - armX - 4.0f, y - armY + 2.0f) < 12.0f) {
			sample["indices"] = std::to_string (count) + " 1 0 0";
			sample["weights"] = "0.70000 0.30000 0.00000 0.00000";
			painted++;
		    }
		}

		if (painted == 0 || !window.applyPuppetWarp (rigged, hand, &error)) {
		    std::cerr << "smoke: puppet sheet: no bone added by hand (" << painted << " "
			      << error.toStdString () << ")" << std::endl;

		    return false;
		}
	    }

	    {
		const auto again = window.puppetSheetToUpdate (rigged);
		PuppetSheetDialog reopened (again ? *again->source : *image);
		const bool restored = again && again->saved.size () == 3 && !again->saved[1].cut.alpha.empty ()
		    && reopened.restore (again->saved, again->nextLimbId) && reopened.complete ();

		if (!restored) {
		    std::cerr << "smoke: puppet sheet: update could not restore the limbs" << std::endl;

		    return false;
		}

		reopened.setPivot (2, { 0.75f, 0.5f });

		PuppetSheetJob update = *again;

		update.sources = reopened.sources ();
		update.saved = reopened.saved ();
		update.nextLimbId = reopened.nextLimbId ();

		const int same = window.applyPuppetSheet (rigged, update, &error);
		const auto updated = same >= 0 ? window.puppetWarpSettings (same) : std::nullopt;

		const auto handAt
		    = updated ? std::ranges::find (updated->names, std::string ("hand")) - updated->names.begin () : 0;
		int carried = 0;

		if (updated && static_cast<size_t> (handAt) < updated->names.size ()) {
		    for (const json& sample : updated->weights) {
			std::istringstream ids (sample.value ("indices", std::string ()));
			std::istringstream amounts (sample.value ("weights", std::string ()));

			for (int k = 0; k < 4; k++) {
			    int bone = -1;
			    float w = 0.0f;

			    ids >> bone;
			    amounts >> w;
			    carried += bone == handAt && w > 0.5f ? 1 : 0;
			}
		    }
		}

		if (same != rigged || !updated || updated->joints.size () != 4
		    || static_cast<size_t> (handAt) >= updated->names.size ()
		    || updated->parents[static_cast<size_t> (handAt)] != 1 || carried == 0
		    || window.project ()->scene ().objectCount () != before) {
		    std::cerr << "smoke: puppet sheet: update " << same << " "
			      << (updated ? updated->joints.size () : 0) << " carried " << carried << " "
			      << error.toStdString () << std::endl;

		    return false;
		}

		window.undo ();
	    }

	    {
		const auto before = window.puppetWarpSettings (rigged);
		const auto oldSheet = window.layerTextureOf (rigged);
		PuppetWarpDialog warp (*oldSheet, *before);
		PuppetWarpDialog wider (*oldSheet, *before);

		wider.selectJoint (0);
		wider.addJointAt ({ 10.0, 10.0 });

		auto third = wider.settings ();
		const json own { { "bone", third.joints.size () - 1 }, { "x", 1.0f }, { "y", 2.0f } };

		third.islandHints.push_back (own);

		PuppetWarpDialog fewer (*oldSheet, third);

		fewer.removeJoint (1);

		// joint 1 and those below it take their hints along, the last one keeps its own under its new number
		const auto left = fewer.settings ();
		const bool hinted = left.joints.size () < third.joints.size () && left.islandHints.size () == 2
		    && left.islandHints[0] == before->islandHints[0] && left.islandHints[1]["x"] == own["x"]
		    && left.islandHints[1]["bone"] == left.joints.size () - 1;

		if (before->islandHints.empty () || warp.settings ().islandHints != before->islandHints || !hinted) {
		    std::cerr << "smoke: puppet sheet: the island hints of the joints after Edit Puppet Warp: "
			      << before->islandHints.dump () << " -> " << warp.settings ().islandHints.dump () << ", "
			      << left.islandHints.dump () << std::endl;

		    return false;
		}

		warp.lockGeometry ();

		auto fixed = warp.settings ();
		QImage mask (oldSheet->width, oldSheet->height, QImage::Format_Grayscale8);

		mask.fill (255);
		fixed.motion.shapes.push_back (
		    { .id = 1, .name = "open", .points = { { fixed.mesh.ids.front (), { { 3.0f, 2.0f } } } } }
		);
		fixed.clipMasks.push_back ({ .name = "cover", .picture = mask });

		const bool stored = window.applyPuppetWarp (rigged, fixed, &error);
		const auto again = stored ? window.puppetSheetToUpdate (rigged) : std::nullopt;
		PuppetSheetDialog reopened (again ? *again->source : *image);
		WallpaperEngine::Editor::SeparationMask tail { image->width, image->height, {} };

		for (int i = 0; i < image->width * image->height; i++) {
		    tail.alpha.push_back (i % image->width < 90 ? 255 : 0);
		}

		const bool ready = again && reopened.restore (again->saved, again->nextLimbId)
		    && reopened.separate (reopened.addLimb (0, "tail"), tail);
		PuppetSheetJob update = again ? *again : PuppetSheetJob {};

		if (ready) {
		    reopened.setPivot (static_cast<int> (reopened.saved ().size ()) - 1, { 0.1f, 0.5f });
		}

		update.sources = reopened.sources ();
		update.saved = reopened.saved ();
		update.nextLimbId = reopened.nextLimbId ();

		const auto now = ready && window.applyPuppetSheet (rigged, update, &error) >= 0
		    ? window.puppetWarpSettings (rigged)
		    : std::nullopt;
		const auto newSheet = window.layerTextureOf (rigged);
		const auto right = static_cast<float> (newSheet->width - oldSheet->width);
		const auto down = static_cast<float> (newSheet->height - oldSheet->height);
		const size_t kept = fixed.mesh.points.size ();
		const bool placed = now && now->mesh.points.size () > kept
		    && std::equal (fixed.mesh.points.begin (), fixed.mesh.points.end (), now->mesh.points.begin (),
				   [right, down] (auto b, auto a) {
				       return std::abs (a[0] + right / 2.0f - b[0]) < 0.01f
					   && std::abs (a[1] - down / 2.0f - b[1]) < 0.01f;
				   });
		// the new limb has a mesh of its own on its picture, which hangs on its bone
		const auto newBone = placed ? std::ranges::find (now->names, "tail") - now->names.begin () : 0;
		bool limbMeshed = placed && now->weights.size () == now->mesh.points.size ()
		    && newBone < static_cast<std::ptrdiff_t> (now->names.size ());

		for (size_t i = kept; limbMeshed && i < now->mesh.points.size (); i++) {
		    const std::string bones = now->weights[i].value ("indices", std::string ());

		    limbMeshed = (" " + bones + " ").find (" " + std::to_string (newBone) + " ") != std::string::npos;
		}

		limbMeshed = limbMeshed && std::ranges::any_of (now->mesh.faces, [kept] (const auto& face) {
				 return face.front () >= kept;
			     });

		if (right + down <= 0.0f || !placed || !limbMeshed || now->motion.shapes.size () != 1
		    || now->clipMasks.size () != 1 || now->clipMasks.front ().picture.width () != newSheet->width) {
		    std::cerr << "smoke: puppet sheet: a locked mesh over an update: grown " << right << " " << down
			      << " placed " << placed << " limb mesh " << limbMeshed << " shapes "
			      << (now ? now->motion.shapes.size () : 0) << " masks "
			      << (now ? now->clipMasks.size () : 0) << " " << error.toStdString () << std::endl;

		    return false;
		}

		window.undo ();
		window.undo ();
	    }

	    window.undo ();
	    window.undo ();

	    if (window.project ()->scene ().object (layer) == nullptr
		|| window.layerTextureNameOf (layer) != plainName) {
		std::cerr << "smoke: puppet sheet: one Undo does not give the picture back" << std::endl;

		return false;
	    }

	    std::cout << "character sheet: limbs cut in order, packed, replaced the layer, one undo; puppet sheet: "
			 "root + pivot bone, metadata, update in place with a new pivot, one undo"
		      << std::endl;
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

static bool viewportMouseWorks () {
    EditorWindow window;
    QString error;
    const auto fail = [] (const QString& what) {
	std::cerr << "smoke: viewport mouse: " << what.toStdString () << std::endl;

	return false;
    };

    if (!window.newWallpaper ("mouse", 640, 360, &error)) {
	return fail (error);
    }

    auto* view = window.findChild<ViewportWidget*> ();
    auto& scene = window.project ()->scene ();

    view->resize (960, 600);

    const auto mouse = [view] (QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::KeyboardModifiers with = {}) {
	QMouseEvent event (
	    type, at, view->mapToGlobal (at), type == QEvent::MouseMove ? Qt::NoButton : button,
	    type == QEvent::MouseButtonRelease ? Qt::NoButton : button, with
	);

	QCoreApplication::sendEvent (view, &event);
    };
    const auto click = [&mouse] (QPointF at, Qt::KeyboardModifiers with = {}) {
	mouse (QEvent::MouseButtonPress, at, Qt::LeftButton, with);
	mouse (QEvent::MouseButtonRelease, at, Qt::LeftButton, with);
    };
    const auto drag = [&mouse] (QPointF from, QPointF to, Qt::MouseButton button) {
	mouse (QEvent::MouseButtonPress, from, button);
	mouse (QEvent::MouseMove, (from + to) / 2.0, button);
	mouse (QEvent::MouseMove, to, button);
	mouse (QEvent::MouseButtonRelease, to, button);
    };

    {
	const auto layer = [&window] (const char* name, const char* origin) {
	    return window.addObject (
		{ { "name", name }, { "origin", origin }, { "scale", "1 1 1" }, { "size", "100 100" } }
	    );
	};
	const int below = layer ("below", "300 180 0");
	const int above = layer ("above", "310 180 0");
	const int beside = layer ("beside", "550 180 0");
	const QPointF both = view->toWidget ({ 305, 180 });
	const QPointF other = view->toWidget ({ 550, 180 });

	window.selectObject (beside);
	click (both);

	const bool top = window.selectedObject () == above;

	mouse (QEvent::MouseButtonPress, both, Qt::LeftButton);
	window.stepThroughLayers ();

	const bool behind = window.selectedObject () == below;

	window.stepThroughLayers ();

	const bool round = window.selectedObject () != below;

	window.stepThroughLayers ();
	mouse (QEvent::MouseButtonRelease, both, Qt::LeftButton);

	const bool kept = window.selectedObject () == below;

	const auto before = PropertyEditors::vectorField (*scene.object (below), "origin").value ();

	drag (both, view->toWidget ({ 325, 180 }), Qt::LeftButton);

	const auto after = PropertyEditors::vectorField (*scene.object (below), "origin").value ();
	const bool dragged = std::abs (after[0] - before[0] - 20.0) < 0.5;

	click (other);
	click (both, Qt::ShiftModifier);

	const size_t added = window.selectedLayerIds ().size ();

	click (both, Qt::ShiftModifier);

	const size_t still = window.selectedLayerIds ().size ();

	click (both, Qt::ControlModifier);

	const size_t taken = window.selectedLayerIds ().size ();

	click (other);
	window.selectObject (below);
	click (both);

	const bool topAgain = window.selectedObject () == above;

	if (!top || !behind || !round || !kept || !dragged || added != 2 || still != 2 || taken != 1 || !topAgain) {
	    return fail (QString ("2D: top %1 behind %2 round %3 kept %4 dragged %5, selected %6 %7 %8, top again %9")
			     .arg (top)
			     .arg (behind)
			     .arg (round)
			     .arg (kept)
			     .arg (dragged)
			     .arg (added)
			     .arg (still)
			     .arg (taken)
			     .arg (topAgain));
	}
    }

    scene.setGeneral ("orthogonalprojection", json ());
    scene.setCamera ("eye", "0 0 10");
    scene.setCamera ("center", "0 0 0");
    scene.setCamera ("up", "0 1 0");

    const int far = window.addObject (
	{ { "name", "far" },
	  { "light", "lpoint" },
	  { "origin", "0 0 -2" },
	  { "angles", "0 0 0" },
	  { "scale", "1 1 1" } }
    );
    const int near = window.addObject (
	{ { "name", "near" },
	  { "light", "lpoint" },
	  { "origin", "0 0 0" },
	  { "angles", "0 0 0" },
	  { "scale", "1 1 1" } }
    );
    const QPointF middle = view->sceneRect ().center ();
    const auto field = [&scene, near] (const char* key) {
	return PropertyEditors::vectorField (*scene.object (near), key).value ();
    };
    const auto partAt = [view] (ViewportWidget::SpacePart kind, int axis, double share) -> std::optional<QPointF> {
	if (view->shownSpaceGizmo ()) {
	    for (const auto& part : view->shownSpaceGizmo ()->parts) {
		if (part.kind == kind && part.axis == axis && !part.line.isEmpty ()) {
		    return view->toWidget (part.line[static_cast<qsizetype> (share * (part.line.size () - 1))]);
		}
	    }
	}

	return std::nullopt;
    };

    const int aside = window.addObject (
	{ { "name", "aside" },
	  { "light", "lpoint" },
	  { "origin", "4 3 0" },
	  { "angles", "0 0 0" },
	  { "scale", "1 1 1" } }
    );

    window.selectObject (aside);
    window.useGizmo (ViewportWidget::Gizmo::Translate);
    click (middle + QPointF (3, 3));

    if (window.selectedObject () != near || window.layersUnder (view->toScene (middle)) != std::vector { near, far }) {
	return fail (
	    "3D: the click took " + QString::number (window.selectedObject ()) + ", not " + QString::number (near)
	);
    }

    const auto tip = partAt (ViewportWidget::SpacePart::Move, 0, 1.0);

    if (!tip || view->shownSpaceGizmo ()->box.size () != 12) {
	return fail ("3D: no gizmo");
    }

    drag (*tip, *tip + QPointF (tip->x () - middle.x (), 0), Qt::LeftButton);

    const auto moved = field ("origin");
    const double length = moved[0];
    const bool along = length > 0.1 && std::abs (moved[1]) < 1e-4 && std::abs (moved[2]) < 1e-4;
    const bool still = window.cameraView ()->at (1).length () < 1e-4;

    window.undo ();
    window.useGizmo (ViewportWidget::Gizmo::Rotate);

    const auto ring = partAt (ViewportWidget::SpacePart::Turn, 2, 0.125);
    const auto quarter = partAt (ViewportWidget::SpacePart::Turn, 2, 0.375);

    if (!ring || !quarter) {
	return fail ("3D: no rings");
    }

    drag (*ring, *quarter, Qt::LeftButton);

    const auto angles = field ("angles");
    const bool turned = std::abs (angles[2] - M_PI / 2.0) < 0.01 && std::abs (angles[0]) + std::abs (angles[1]) < 1e-3;

    window.undo ();
    window.useGizmo (ViewportWidget::Gizmo::Scale);

    const auto top = partAt (ViewportWidget::SpacePart::Scale, 1, 1.0);

    if (!top) {
	return fail ("3D: no scale axes");
    }

    drag (*top, *top + QPointF (0, top->y () - middle.y ()), Qt::LeftButton);

    const auto scale = field ("scale");
    const bool scaled = std::abs (scale[1] - 2.0) < 0.05 && scale[0] == 1.0 && scale[2] == 1.0;

    window.undo ();

    if (!along || !still || !turned || !scaled) {
	return fail (QString ("3D: along %1 (%2) view still %3 turned %4 (%5) scaled %6 (%7)")
			 .arg (along)
			 .arg (length)
			 .arg (still)
			 .arg (turned)
			 .arg (angles[2])
			 .arg (scaled)
			 .arg (scale[1]));
    }

    const QPointF empty = middle + QPointF (-300, 150);

    drag (empty, empty + QPointF (100, 0), Qt::LeftButton);

    const auto looked = *window.cameraView ();
    const bool lookedRight
	= std::abs (looked[1].x () - 10.0 * std::sin (0.7)) < 1e-3 && window.selectedObject () == near;

    drag (middle, middle + QPointF (-100, 0), Qt::RightButton);

    const bool back = window.cameraView ()->at (1).length () < 1e-3;

    drag (empty, empty + QPointF (50, 0), Qt::MiddleButton);

    const bool rolled = std::abs (window.cameraView ()->at (2).x () + std::sin (0.5)) < 1e-3;

    mouse (QEvent::MouseButtonPress, empty, Qt::RightButton);

    // one notch, the way a high resolution wheel sends it
    for (int i = 0; i < 8; i++) {
	QWheelEvent wheel (
	    empty, view->mapToGlobal (empty), {}, { 0, 15 }, Qt::RightButton, {}, Qt::NoScrollPhase, false
	);

	QCoreApplication::sendEvent (view, &wheel);
    }

    mouse (QEvent::MouseButtonRelease, empty, Qt::RightButton);

    const double speed = view->flySpeed ();

    view->resetView ();

    const auto reset = *window.cameraView ();

    if (!lookedRight || !back || !rolled || std::abs (speed - 2.0) > 1e-6 || reset[1].length () > 1e-5
	|| reset[2].y () != 1.0f) {
	return fail (QString ("3D view: looked %1 back %2 rolled %3 speed %4")
			 .arg (lookedRight)
			 .arg (back)
			 .arg (rolled)
			 .arg (speed));
    }

    {
	const int path = window.addObject (
	    { { "name", "path" },
	      { "origin", "0 0 0" },
	      { "angles", "0 0 0" },
	      { "scale", "1 1 1" },
	      { "path",
		{ { "points", json::array ({ { { "position", "-2 -2 0" } }, { { "position", "2 -2 0" } } }) } } } }
	);
	const QPointF curve = view->toWidget (*window.sceneSpot ({ 0.0, -2.0, 0.0 }));
	const auto takes = [&] (double below) {
	    const auto layers = window.layersUnder (view->toScene (curve + QPointF (60, below)));

	    return std::find (layers.begin (), layers.end (), path) != layers.end ();
	};

	if (path < 0 || !takes (0.0) || !takes (7.0) || takes (9.5)) {
	    return fail (
		QString ("3D: the path's curve %1 %2 %3").arg (takes (0.0)).arg (takes (7.0)).arg (takes (9.5))
	    );
	}

	window.selectObject (path);
	window.editPath (PropertyForm::PathAction::Edit, -1);
	click (middle);

	if ((*scene.object (path))["path"]["points"].size () != 3 || window.selectedObject () != path
	    || !window.pathEditing ()) {
	    return fail ("3D: a click that adds a point to a path takes the layer behind it");
	}
    }

    {
	window.selectLayers ({ near, aside });
	window.useGizmo (ViewportWidget::Gizmo::Scale);

	const auto end = partAt (ViewportWidget::SpacePart::Scale, 1, 1.0);

	if (!end) {
	    return fail ("3D: no scale axes for two layers");
	}

	const auto other
	    = [&scene, aside] { return PropertyEditors::vectorField (*scene.object (aside), "scale").value (); };

	drag (*end, *end + QPointF (0, -40), Qt::LeftButton);

	if (field ("scale")[1] <= 1.0 || other ()[1] <= 1.0 || window.selectedLayerIds ().size () != 2) {
	    return fail ("3D: scaling two layers lets go of one");
	}

	window.undo ();
	scene.setProperty (aside, "locktransforms", true);
	drag (*end, *end + QPointF (0, -40), Qt::LeftButton);
	window.forSelectedLayers ([&window] { window.formValue ("angles", "0 0 1"); });

	if (field ("scale")[1] <= 1.0 || field ("angles")[2] != 1.0 || other ()[1] != 1.0
	    || stringField (*scene.object (aside), "angles", "") != "0 0 0") {
	    return fail ("3D: a locked layer is scaled or turned with another one");
	}
    }

    std::cout << "viewport mouse: picks, steps, adds and takes away, moves, turns and scales in 3D, looks around"
	      << std::endl;

    return true;
}

static bool severalLayersWork () {
    EditorWindow window;
    QString error;
    const auto fail = [] (const QString& what) {
	std::cerr << "smoke: several layers: " << what.toStdString () << std::endl;

	return false;
    };

    if (!window.newWallpaper ("several", 640, 360, &error)) {
	return fail (error);
    }

    window.show ();

    auto& scene = window.project ()->scene ();
    auto* form = window.findChild<PropertyForm*> ();
    const int first = window.addSolid ("first", 100, 50);
    const int second = window.addSolid ("second", 100, 80);
    const int light = window.addLight ("lpoint");

    window.translateObject (first, 30.0, 0.0);
    QCoreApplication::processEvents ();

    const auto editsOf = [form] (const QString& key) {
	QList<QLineEdit*> edits;

	for (auto* row : form->findChildren<QWidget*> ()) {
	    if (row->property ("rowKey") == key && !row->isHidden ()) {
		edits = row->findChildren<QLineEdit*> ();
	    }
	}

	return edits;
    };
    const auto placeOf
	= [&scene] (int id) { return PropertyEditors::vectorField (*scene.object (id), "origin").value (); };

    window.selectObject (first);
    window.selectLayers ({ first, second });
    QCoreApplication::processEvents ();

    const auto origin = editsOf ("origin");
    const auto name = editsOf ("name");
    const QString dash = QString (QChar (0x2014));

    if (origin.size () != 3 || origin[0]->text () != dash || origin[1]->text () == dash || name.size () != 1
	|| name[0]->text () != dash) {
	return fail (QString ("the rows: %1 origin fields").arg (origin.size ()));
    }

    const size_t depth = scene.undoDepth ();
    const auto before = std::pair { placeOf (first), placeOf (second) };

    origin[1]->setFocus ();
    origin[1]->selectAll ();

    for (const char letter : { '7', '7' }) {
	QKeyEvent key (QEvent::KeyPress, letter, {}, QString (QLatin1Char (letter)));

	QCoreApplication::sendEvent (origin[1], &key);
    }

    emit origin[1]->editingFinished ();
    QCoreApplication::processEvents ();

    const bool moved = placeOf (first)[1] == 77.0 && placeOf (second)[1] == 77.0
	&& placeOf (first)[0] == before.first[0] && placeOf (second)[0] == before.second[0];
    const bool kept = window.selectedLayerIds ().size () == 2;

    window.undo ();

    const bool back
	= scene.undoDepth () == depth && placeOf (first) == before.first && placeOf (second) == before.second;

    if (!moved || !kept || !back) {
	return fail (
	    QString ("typing a number: moved %1 selection kept %2 one undo %3").arg (moved).arg (kept).arg (back)
	);
    }

    const auto settle = [] {
	QCoreApplication::processEvents ();
	QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
    };

    {
	const auto solidBox = [form] () -> QCheckBox* {
	    for (auto* box : form->findChildren<QCheckBox*> ()) {
		if (box->property ("rowKey") == "solid" && !box->isHidden ()) {
		    return box;
		}
	    }

	    return nullptr;
	};

	scene.setProperty (first, "solid", true);
	scene.setProperty (second, "solid", false);
	window.selectObject (second);
	window.selectLayers ({ first, second });
	settle ();

	auto* box = solidBox ();
	const bool half = box != nullptr && box->checkState () == Qt::PartiallyChecked;

	if (half) {
	    box->click ();
	}

	settle ();

	if (!half || (*scene.object (first))["solid"] != true || (*scene.object (second))["solid"] != true) {
	    return fail (QString ("the checkboxes of several layers: %1").arg (half));
	}

	window.selectLayers ({ first, second });
	settle ();
    }

    // typed and not entered: the number is gone with the form, it does not go to the layer that is shown next
    {
	const auto placeBefore = placeOf (first);

	settle ();

	const auto edits = editsOf ("origin");

	if (edits.size () != 3) {
	    return fail (QString ("%1 origin fields after Undo").arg (edits.size ()));
	}

	edits[0]->setFocus ();
	edits[0]->selectAll ();

	QKeyEvent key (QEvent::KeyPress, '9', {}, "9");

	QCoreApplication::sendEvent (edits[0], &key);

	const int other = window.addLight ("lpoint");

	settle ();
	window.selectObject (first);

	if (placeOf (other)[0] == 9.0 || placeOf (first) != placeBefore) {
	    return fail ("a number that was not entered goes to another layer");
	}

	window.undo ();
	settle ();
    }

    {
	auto* tree = window.findChild<QTreeWidget*> ("layers");
	const auto clickRow = [tree] (int row, Qt::KeyboardModifiers with) {
	    const QPointF at = QPointF (tree->visualItemRect (tree->topLevelItem (row)).topLeft ()) + QPointF (60, 6);

	    for (const auto type : { QEvent::MouseButtonPress, QEvent::MouseButtonRelease }) {
		QMouseEvent event (
		    type, at, tree->viewport ()->mapToGlobal (at), Qt::LeftButton,
		    type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, with
		);

		QCoreApplication::sendEvent (tree->viewport (), &event);
	    }
	};
	const auto alphaOf = [&scene] (int id) { return numberField (*scene.object (id), "alpha", 1.0); };

	for (const int id : { first, second }) {
	    scene.setProperty (id, "alpha", 1.0);
	}

	clickRow (0, {});
	clickRow (1, Qt::ControlModifier);
	QCoreApplication::processEvents ();

	const int main = window.selectedObject ();
	QPointer<QSlider> slider;

	for (const auto* row : form->findChildren<QWidget*> ()) {
	    if (row->property ("rowKey") == "alpha" && !row->isHidden ()) {
		slider = row->findChild<QSlider*> ();
	    }
	}

	if (main != second || slider == nullptr) {
	    return fail (QString ("no slider for two layers, the first of them is %1").arg (main));
	}

	const auto slide = [&slider, &settle] (QEvent::Type type, double share) {
	    if (slider == nullptr) {
		return;
	    }

	    const QPointF at (slider->width () * share, slider->height () / 2.0);
	    QMouseEvent event (
		type, at, slider->mapToGlobal (at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
		type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {}
	    );

	    QCoreApplication::sendEvent (slider, &event);
	    settle ();
	};

	slide (QEvent::MouseButtonPress, 0.98);

	for (const double share : { 0.8, 0.6, 0.4 }) {
	    slide (QEvent::MouseMove, share);
	}

	slide (QEvent::MouseButtonRelease, 0.4);

	if (std::abs (alphaOf (first) - 0.4) > 0.05 || alphaOf (second) != alphaOf (first)
	    || window.selectedObject () != main || window.selectedLayerIds ().size () != 2) {
	    return fail (QString ("a slider stops at %1 and %2, the main layer is %3 of %4")
			     .arg (alphaOf (first))
			     .arg (alphaOf (second))
			     .arg (window.selectedObject ())
			     .arg (window.selectedLayerIds ().size ()));
	}

	clickRow (1, Qt::ControlModifier);

	if (window.selectedLayerIds () != std::vector { first } || window.selectedObject () != first) {
	    return fail (
		QString ("a layer taken out of the selection stays the shown one: %1").arg (window.selectedObject ())
	    );
	}

	while (scene.undoDepth () > depth) {
	    window.undo ();
	}

	window.selectLayers ({ first, second });
    }

    // the numbers WE saves for two layers 40 apart that are moved, scaled and turned together
    {
	const auto near = [&scene] (int id, const char* key, std::array<double, 3> wanted) {
	    const auto is = PropertyEditors::vectorField (*scene.object (id), key).value ();

	    return std::abs (is[0] - wanted[0]) < 1e-3 && std::abs (is[1] - wanted[1]) < 1e-3
		&& std::abs (is[2] - wanted[2]) < 1e-3;
	};
	const glm::dvec3 middle (1150.0, 620.0, 0.0);
	const auto about = [&middle] (const glm::dmat4& change) {
	    return glm::translate (glm::dmat4 (1.0), middle) * change * glm::translate (glm::dmat4 (1.0), -middle);
	};

	scene.setValue (first, "origin", "1130 620 0");
	scene.setValue (second, "origin", "1170 620 0");

	const size_t start = scene.undoDepth ();

	const auto undo = [&] {
	    window.undo ();

	    return scene.undoDepth () == start && near (first, "origin", { 1130, 620, 0 })
		&& near (second, "origin", { 1170, 620, 0 }) && window.selectedLayerIds ().size () == 2;
	};

	window.changeSelected (glm::translate (glm::dmat4 (1.0), glm::dvec3 (-254.304626, 0.0, 0.0)));

	const bool together
	    = near (first, "origin", { 875.695374, 620, 0 }) && near (second, "origin", { 915.695374, 620, 0 });

	const bool undone1 = undo ();
	window.changeSelected (about (glm::scale (glm::dmat4 (1.0), glm::dvec3 (0.5))));

	const bool sized = near (first, "origin", { 1140, 620, 0 }) && near (second, "origin", { 1160, 620, 0 })
	    && near (first, "scale", { 0.5, 0.5, 0.5 }) && near (second, "scale", { 0.5, 0.5, 0.5 });

	const bool undone2 = undo ();
	window.changeSelected (about (glm::rotate (glm::dmat4 (1.0), 1.584602, glm::dvec3 (0.0, 0.0, 1.0))));

	const bool round = near (first, "origin", { 1150.276123, 600.001892, 0 })
	    && near (second, "origin", { 1149.723877, 639.998108, 0 }) && near (first, "angles", { 0, 0, 1.584602 })
	    && near (second, "angles", { 0, 0, 1.584602 });

	const bool undone3 = undo ();

	if (!together || !sized || !round || !undone1 || !undone2 || !undone3) {
	    return fail (QString ("the gizmo: moved %1 sized %2 turned %3, undone %4 %5 %6")
			     .arg (together)
			     .arg (sized)
			     .arg (round)
			     .arg (undone1)
			     .arg (undone2)
			     .arg (undone3));
	}
    }

    window.selectLayers ({ first, second, light });
    QCoreApplication::processEvents ();

    const bool transformOnly = editsOf ("scale").size () == 3 && editsOf ("name").isEmpty ();

    window.selectObject (first);
    QCoreApplication::processEvents ();

    if (!transformOnly || editsOf ("name").size () != 1 || editsOf ("name")[0]->text () != "first") {
	return fail (QString ("different kinds show only the transform: %1").arg (transformOnly));
    }

    auto* tree = window.findChild<QTreeWidget*> ("layers");

    if (tree == nullptr) {
	return fail ("no layer list");
    }

    for (QTreeWidgetItemIterator it (tree); *it != nullptr; ++it) {
	if ((*it)->text (0) != "second") {
	    continue;
	}

	const QPointF at = QPointF (tree->visualItemRect (*it).topLeft ()) + QPointF (6, 6);

	for (const bool on : { true, false }) {
	    QMouseEvent press (
		QEvent::MouseButtonPress, at, tree->viewport ()->mapToGlobal (at), Qt::LeftButton, Qt::LeftButton, {}
	    );

	    QCoreApplication::sendEvent (tree->viewport (), &press);

	    if (scene.object (second)->contains ("locktransforms") != on || window.selectedObject () != first) {
		return fail (QString ("the icon does not lock (%1)").arg (on));
	    }
	}

	std::cout << "several layers: shared rows, one number for all, one undo, the icon locks" << std::endl;

	return true;
    }

    return fail ("the layer is not in the list");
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
    // real editor: 3 units a second, forward x up is right), a new light sits where the view meets the ground, and
    // Reset Camera goes back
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
	const QVector3D eye = QVector3D (10.0f, 10.0f, 10.0f) + flyer.flyOffset ();
	const QVector3D ground (eye.x () - eye.y (), 0.0f, eye.z () - eye.y ());

	if (!flyer.scenePerspective () || std::abs (forward.x () + along) > 1e-3
	    || std::abs (forward.y () + along) > 1e-3 || std::abs (forward.z () + along) > 1e-3
	    || std::abs (afterRight.x () - 1.0f / std::sqrt (2.0f)) > 1e-3 || std::abs (afterRight.y ()) > 1e-3
	    || std::abs (afterRight.z () + 1.0f / std::sqrt (2.0f)) > 1e-3 || afterDown.y () > -4.0f
	    || std::abs (afterDown.length () - 6.0f) > 1e-3 || (focus - ground).length () > 1e-3) {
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

	// a path of a 3D scene by mouse, seen from 10 away with a vertical field of view of 90 degrees: a scene unit at
	// that distance is 54 of the 1080 the viewport counts
	for (const char* key : { "eye", "center" }) {
	    flyer.project ()->scene ().setCamera (key, std::string (key) == "eye" ? "0 0 10" : "0 0 0");
	}

	const QVector3D flown = flyer.flyOffset ();

	flyer.flyView (QVector3D (-flown.x (), -flown.y (), flown.z ()));
	flyer.project ()->scene ().setGeneral ("fov", 90.0);

	const int path = flyer.addPath ();
	auto& scene = flyer.project ()->scene ();

	scene.setProperty (path, "origin", "1 0 0");
	flyer.selectObject (path);
	flyer.editPath (PropertyForm::PathAction::Edit, -1);
	flyer.flyView ({});

	const auto pointsOf
	    = [&] { return WallpaperEngine::Editor::PathEdit::read ((*scene.object (path))["path"]).points; };
	const auto middle = [] (double x, double y) { return QPointF (1920.0 / 2 + x * 54.0, 1080.0 / 2 + y * 54.0); };
	const auto views = flyer.viewport ()->pathViews ();
	const bool drawn = views.size () == 1 && views[0].points.size () == 2
	    && QLineF (views[0].points[0], middle (1, 0)).length () < 0.1
	    && QLineF (views[0].points[1], middle (3, 0)).length () < 0.1;
	const bool taken = flyer.pressOnPath (middle (3, 0));

	flyer.dragPath (middle (4, 2), false);
	flyer.dragPath (middle (4, 2), true);

	const auto dragged = pointsOf ();
	const bool extended = flyer.pressOnPath (middle (6, -1)) && pointsOf ().size () == 3;

	if (!drawn || !taken || !extended || dragged.size () != 2
	    || glm::distance (dragged[1].position, glm::vec3 (3, 2, 0)) > 1e-3f
	    || glm::distance (pointsOf ()[2].position, glm::vec3 (5, -1, 0)) > 1e-3f) {
	    std::cerr << "smoke: a path of a 3D scene by mouse: " << drawn << taken << extended << " "
		      << (*scene.object (path))["path"].dump () << std::endl;

	    return false;
	}

	std::cout << "3D view keys: forward, right and down along the camera, a light at the focus, a path by mouse"
		  << std::endl;
    }

    return true;
}

// types "0.5" key by key into the fractions of a window, answers the first box that did not take it
static QString refusedFraction (QWidget& dialog) {
    for (auto* box : dialog.findChildren<QDoubleSpinBox*> ()) {
	if (!box->isEnabled () || !box->isVisibleTo (&dialog) || box->decimals () == 0 || box->minimum () > 0.0
	    || box->maximum () < 0.5) {
	    continue;
	}

	box->selectAll ();

	for (const char letter : { '0', '.', '5' }) {
	    QKeyEvent key (QEvent::KeyPress, letter, {}, QString (QLatin1Char (letter)));

	    QCoreApplication::sendEvent (box, &key);
	}

	if (box->value () != 0.5) {
	    return "\"" + box->text () + "\" instead of 0.5";
	}
    }

    return {};
}

static bool checkAppearances (EditorWindow& window, int layer) {
    const auto image = window.layerTextureOf (layer);
    QString error;
    PuppetWarpDialog warp (*image, PuppetWarpDialog::defaultSettings (image->width, image->height));
    AppearancesDialog dialog (*image, {}, 0, nullptr);

    dialog.selectShapes ({ 1 });

    const bool created = dialog.createGroup ();

    dialog.selectShapes ({ 1 });
    dialog.addAppearance ();

    const bool sharedRefused = !dialog.problem ().isEmpty ();

    dialog.removeAppearance ();
    dialog.selectShapes ({ 2 });

    const bool added = dialog.addAppearance ();

    dialog.alignAppearance (2.0, 1.0);
    dialog.setKey (0, 1);
    dialog.setKey (30, 0);

    const auto setup = dialog.setup ();

    if (!created || !sharedRefused || !added || !dialog.problem ().isEmpty () || setup.selections.size () != 1
	|| setup.selections[0]["animation"].size () != 2 || setup.groups[0]["appearances"][1]["offset"] != "30 -1") {
	std::cerr << "smoke: the Appearances window: " << dialog.problem ().toStdString () << " "
		  << setup.groups.dump () << setup.selections.dump () << std::endl;

	return false;
    }

    if (const QString shot = qEnvironmentVariable ("LWE_SMOKE_SHOT"); !shot.isEmpty ()) {
	dialog.grab ().save (shot + ".appearances.png");
    }

    if (const QString refused = refusedFraction (dialog); !refused.isEmpty ()) {
	std::cerr << "smoke: a number typed in the Appearances window is " << refused.toStdString () << std::endl;

	return false;
    }

    {
	json keys = setup.selections;

	keys[0]["animation"][0].erase ("frame");

	AppearancesDialog damaged (*image, { setup.groups, keys, setup.frames, {} }, 0, nullptr);

	damaged.selectGroup (0);

	if (damaged.setup ().selections[0]["animation"].size () != 1) {
	    std::cerr << "smoke: an appearance key without a frame stays: " << damaged.setup ().selections.dump ()
		      << std::endl;

	    return false;
	}
    }

    {
	AppearancesDialog again (*image, { setup.groups, setup.selections, setup.frames, {} }, 0, nullptr);

	again.selectGroup (0);

	for (auto* button : again.findChildren<QPushButton*> ()) {
	    if (button->text () == "Remove appearance group") {
		button->click ();
	    }
	}

	again.selectShapes ({ 1 });
	again.createGroup ();
	again.selectShapes ({ 2 });
	again.addAppearance ();

	const auto fresh = again.setup ();

	if (fresh.groups.size () != 1 || !fresh.selections.empty ()
	    || fresh.groups[0]["id"] <= setup.groups[0]["appearances"][1]["id"]) {
	    std::cerr << "smoke: a new appearance group has the keys or the ids of the removed one: "
		      << fresh.selections.dump () << fresh.groups.dump () << std::endl;

	    return false;
	}
    }

    {
	namespace PuppetMesh = WallpaperEngine::Editor::PuppetMesh;

	PuppetWarpDialog locked (*image, PuppetWarpDialog::defaultSettings (image->width, image->height));
	AppearancesDialog lists (
	    *image, { setup.groups, setup.selections, setup.frames, locked.lockGeometry () }, 0, nullptr
	);

	lists.pickIsland (PuppetMesh::FIRST_ISLAND, true, true);

	const json asSource = lists.setup ().groups[0].value (PuppetMesh::PICKED, json::object ());

	lists.pickIsland (PuppetMesh::FIRST_ISLAND, false, true);

	const json asShared = lists.setup ().groups[0].value (PuppetMesh::PICKED, json::object ());

	for (auto* box : lists.findChildren<QComboBox*> ()) {
	    if (box->findData ("uv") >= 0) {
		emit box->activated (box->currentIndex ());
	    }
	}

	if (asSource.empty () || asSource["sourceislands"].empty () || asShared["sourceislands"].size () != 0
	    || asShared["vertexislands"].empty ()
	    || lists.setup ().groups[0].value (PuppetMesh::PICKED, json ()) != asShared) {
	    std::cerr << "smoke: a group's mesh lists: " << asSource.dump () << asShared.dump () << std::endl;

	    return false;
	}
    }

    {
	PuppetWarpDialog painted (*image, PuppetWarpDialog::defaultSettings (image->width, image->height));
	json renamed = setup.groups;

	painted.setWeightsMode (true);
	painted.selectJoint (1);
	painted.paintAt ({ image->width / 4.0, image->height / 2.0 }, 0);
	painted.setWeightsMode (false);
	painted.setAppearances (setup.groups, setup.selections, setup.frames);

	const json grouped = painted.settings ().weights;

	renamed[0]["name"] = "Eyes";
	painted.setAppearances (renamed, setup.selections, setup.frames);

	if (!grouped.is_array () || painted.settings ().weights != grouped) {
	    std::cerr << "smoke: the painted weights are gone after the Appearances window: " << grouped.is_array ()
		      << painted.settings ().weights.is_array () << std::endl;

	    return false;
	}
    }

    warp.setAppearances (setup.groups, setup.selections, setup.frames);

    PuppetWarpDialog::Settings settings = warp.settings ();

    settings.sway = false;

    for (const char* mode : { "uv", "mesh" }) {
	settings.appearances[0]["type"] = mode;

	const bool applied = window.applyPuppetWarp (layer, settings, &error);
	const json object = *window.project ()->scene ().object (layer);
	const json model
	    = json::parse (window.projectFileText (object["image"].get<std::string> ()), nullptr, false, true);
	const std::string mdl = window.projectFileText (stringField (model, "puppet"));

	if (!applied || mdl.find (std::string ("Reference\0", 10)) == std::string::npos
	    || mdl.find ("Appearances") == std::string::npos || warpOf (window, model)["appearances"].size () != 1
	    || !object.contains ("animationlayers")) {
	    std::cerr << "smoke: appearances in a puppet (" << mode << "): " << error.toStdString () << std::endl;

	    return false;
	}

	window.undo ();
    }

    return true;
}

static bool checkPuppetMotion (EditorWindow& window, int layer) {
    namespace Motion = WallpaperEngine::Editor::PuppetMotion;

    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: puppet motion: " << what << std::endl;

	return false;
    };
    const auto image = window.layerTextureOf (layer);
    PuppetWarpDialog warp (*image, PuppetWarpDialog::defaultSettings (image->width, image->height));

    warp.setWeightsMode (true);
    warp.selectJoint (1);
    warp.paintAt ({ image->width / 4.0, image->height / 2.0 }, 0);
    warp.setWeightsMode (false);

    const json painted = warp.settings ().weights;
    TopologyDialog topology (*image, warp.lockGeometry (), json::array ());
    const auto whole = topology.mesh ();

    if (warp.settings ().weights != painted) {
	return fail ("locking the geometry changed the painted weights");
    }

    topology.canvas ().points = { 0 };
    topology.removeSelected ();

    const size_t fewer = topology.mesh ().points.size ();

    topology.undo ();

    const bool undone = topology.mesh () == whole;

    topology.redo ();
    topology.drawFace ({ { -1, { 1.0, 1.0 } }, { -1, { 5.0, 1.0 } }, { -1, { 1.0, 5.0 } } });

    if (fewer >= whole.points.size () || !undone || topology.mesh ().points.size () != fewer + 3
	|| WallpaperEngine::Editor::PuppetMesh::pieces (topology.mesh ()).second
	    != WallpaperEngine::Editor::PuppetMesh::pieces (whole).second + 1) {
	return fail ("editing the topology");
    }

    warp.setMesh (topology.mesh ());

    ShapesDialog shapes (*image, warp.settings ().mesh, {}, { "base", "bone 1" });

    shapes.addShape ();
    shapes.canvas ().points = { 0, 1 };
    shapes.movePoints ({ 6.0, -4.0 });
    shapes.setPointOpacity (0.5);
    shapes.addExpression ();
    shapes.setWeight (1, 0, 1.0);
    shapes.preview (0.5);
    warp.setMotion (shapes.motion ());

    const auto settings = warp.settings ();
    ClipsDialog::Puppet puppet {
	settings.mesh, settings.weights, { settings.joints, settings.parents, {} }, { "base", "bone 1" }
    };
    ClipsDialog clips (*image, std::move (puppet), settings.motion);

    clips.addClip ();
    clips.selectJoint (1);
    clips.setFrame (10);
    clips.setChannel (Motion::Turn, 30.0);
    clips.setExpression (0, 1.0);
    clips.savePose ("bent");
    clips.setFrame (0);
    clips.setChannel (Motion::Turn, 0.0);
    clips.setExpression (0, 0.0);
    clips.setFrame (30);
    clips.applyPose (0);
    clips.setFrame (20);

    if (const QString shot = qEnvironmentVariable ("LWE_SMOKE_SHOT"); !shot.isEmpty ()) {
	topology.grab ().save (shot + ".topology.png");
	shapes.grab ().save (shot + ".shapes.png");
	clips.grab ().save (shot + ".clips.png");
	warp.grab ().save (shot + ".warp.png");
    }

    const auto& made = clips.motion ();
    const auto framesAndValues = [] (const Motion::Track& track) {
	std::ostringstream text;

	for (const auto& key : track) {
	    text << key.frame << ":" << key.value << " ";
	}

	return text.str ();
    };

    if (made.clips.size () != 1 || made.poses.size () != 1
	|| framesAndValues (made.clips[0].joints.at (1)[Motion::Turn]) != "0:0 10:30 30:30 "
	|| made.clips[0].expressions.size () != 1) {
	return fail ("keys of a clip: " + Motion::write (made).dump ());
    }

    // the rows of the timeline are others with another joint picked, the keys stay with theirs
    clips.selectJoint (0);

    auto& timeline = clips.timeline ();
    const auto& rows = timeline.tracks ();
    const auto angle
	= std::ranges::find_if (rows, [] (const auto& row) { return row.group == "bone 1" && row.label == "Angle"; });

    if (angle == rows.end ()) {
	return fail ("the timeline has no row for the keyed joint");
    }

    timeline.select ({ { static_cast<size_t> (angle - rows.begin ()), { 0, 10 } } });
    timeline.copySelected ();
    clips.selectJoint (1);

    const bool followed
	= timeline.selection ().size () == 1 && rows[timeline.selection ().begin ()->track].label == "Angle";

    clips.setFrame (15);
    timeline.paste ();

    const std::string pasted = framesAndValues (made.clips[0].joints.at (1)[Motion::Turn]);

    timeline.removeSelected ();

    if (!followed || pasted != "0:0 10:30 15:30 30:30 "
	|| framesAndValues (made.clips[0].joints.at (1)[Motion::Turn]) != "0:0 10:30 30:30 ") {
	return fail ("keys copied before another joint was picked: " + Motion::write (made).dump ());
    }

    warp.setMotion (made);

    if (const QString refused = refusedFraction (clips); !refused.isEmpty ()) {
	return fail ("a number typed for a clip is " + refused.toStdString ());
    }

    QString error;
    const auto applied = warp.settings ();

    const json objectBefore = *window.project ()->scene ().object (layer);

    if (!window.applyPuppetWarp (layer, applied, &error)) {
	return fail (error.toStdString ());
    }

    const json object = *window.project ()->scene ().object (layer);
    const json model = json::parse (window.projectFileText (object["image"].get<std::string> ()), nullptr, false, true);
    const json material = json::parse (window.projectFileText (stringField (model, "material")), nullptr, false, true);
    const std::string mdl = window.projectFileText (stringField (model, "puppet"));
    const auto again = window.puppetWarpSettings (layer);

    if (mdl.find ("MDMP0001") == std::string::npos || mdl.find ("Shape 1") == std::string::npos
	|| material["passes"][0]["shader"] != "genericimage4" || object["animationlayers"][0]["animation"] != 2) {
	return fail ("the compiled puppet or its layer: " + object["animationlayers"].dump ());
    }

    auto numbered = applied.motion;

    numbered.clips.front ().id = 2;

    if (!again || again->mesh != applied.mesh || again->motion != numbered || again->weights != applied.weights) {
	return fail ("the settings do not come back as they were");
    }

    {
	auto& scene = window.project ()->scene ();
	auto more = *again;
	json layers = object["animationlayers"];

	layers[0]["rate"] = 2.5;
	layers.push_back (layers[0]);
	layers[1]["animation"] = 1;
	scene.setProperty (layer, "animationlayers", layers);
	more.motion.clips.insert (more.motion.clips.begin (), more.motion.clips.front ());
	more.motion.clips.front ().id = 0;

	const bool changed = window.applyPuppetWarp (layer, *again, &error);
	const json kept = (*scene.object (layer))["animationlayers"];
	const auto ids = [&] {
	    const auto settings = window.puppetWarpSettings (layer);
	    std::vector<int> found;

	    for (const auto& clip : settings->motion.clips) {
		found.push_back (clip.id);
	    }

	    return found;
	};

	const bool grown = window.applyPuppetWarp (layer, more, &error);
	const auto found = ids ();

	if (!changed || kept != layers || !grown || found != std::vector { 3, 2 }) {
	    return fail (
		"the animation layers after another change: " + kept.dump () + ", clips " + json (found).dump () + " "
		+ error.toStdString ()
	    );
	}

	window.undo ();
	window.undo ();
	window.undo ();
    }

    PuppetWarpDialog reopened (*image, *again);

    if (reopened.settings ().weights != applied.weights || reopened.settings ().mesh != applied.mesh) {
	return fail ("a reopened puppet lost its mesh or weights");
    }

    reopened.setMesh ({});

    if (!reopened.settings ().motion.shapes.empty () || reopened.settings ().motion.clips.size () != 1) {
	return fail ("unlocking the geometry");
    }

    {
	const auto rows = static_cast<qsizetype> (image->width) * 4;
	const QImage old (image->rgba.data (), image->width, image->height, rows, QImage::Format_RGBA8888);
	const QString texture = "materials/" + QString::fromStdString (material["passes"][0]["textures"][0]) + ".tex";
	const QTemporaryDir folder;
	const QString file = folder.filePath ("grown.png");
	QImage grown (image->width + 20, image->height + 10, QImage::Format_RGBA8888);

	grown.fill (Qt::transparent);
	QPainter (&grown).drawImage (0, 0, old);
	grown.save (file);

	const std::pair<const char*, std::function<bool ()>> ways[] = {
	    { "a larger picture for the puppet",
	      [&] { return window.replaceTexturePicture (texture, file, {}, &error); } },
	    { "a larger picture from an external image editor",
	      [&] { return window.importLayerPicture (layer, file, &error); } },
	};

	for (const auto& [name, replace] : ways) {
	    const std::string what = name;

	    if (!replace ()) {
		return fail (what + ": " + error.toStdString ());
	    }

	    const auto moved = window.puppetWarpSettings (layer);
	    const std::string movedMdl = window.projectFileText (stringField (model, "puppet"));

	    if (!moved || moved->mesh.points.size () != applied.mesh.points.size () || movedMdl == mdl
		|| std::abs (moved->mesh.points[0][0] - (applied.mesh.points[0][0] - 10.0f)) > 0.001f
		|| std::abs (moved->mesh.points[0][1] - (applied.mesh.points[0][1] + 5.0f)) > 0.001f) {
		return fail (what + ": the puppet did not follow it");
	    }

	    window.undo ();

	    if (window.projectFileText (stringField (model, "puppet")) != mdl
		|| window.puppetWarpSettings (layer)->mesh != applied.mesh) {
		return fail (what + ": undone");
	    }
	}
    }

    window.undo ();

    const json before = json::parse (window.projectFileText (stringField (model, "material")), nullptr, false, true);
    const json& layerNow = *window.project ()->scene ().object (layer);

    if (before["passes"][0]["shader"] != "genericimage4" || layerNow != objectBefore) {
	return fail ("one undo step for the whole change: " + before["passes"][0].dump () + layerNow.dump ());
    }

    return true;
}

static bool
checkDepthCamera (const WallpaperEngine::Editor::TextureImage& picture, const PuppetWarpDialog::Settings& settings) {
    const auto drawn = [&] (bool camera, float turn) {
	PuppetWarpDialog dialog (picture, settings);
	auto& view = dialog.view3d ();

	dialog.resize (900, 700);
	dialog.setDepthMode (true);

	if (camera) {
	    view.lookFrom ({}, { 0, 0, static_cast<float> (picture.width) * 1.5f }, { 0, 0, 0 }, { 0, 1, 0 });
	}

	if (turn != 0.0f) {
	    view.orbit (turn, 0.0f, view.view);
	}

	return dialog.grab ().toImage ();
    };
    const bool same = drawn (false, 0.0f) == drawn (true, 0.0f);
    const QImage plain = drawn (false, 0.7f), camera = drawn (true, 0.7f);
    const QString shots = qEnvironmentVariable ("LWE_SMOKE_SHOT");

    if (!shots.isEmpty ()) {
	plain.save (shots + ".depth_plain.png");
	camera.save (shots + ".depth_camera.png");
    }

    if (!same || plain == camera) {
	std::cerr << "smoke: puppet warp: the depth view's camera " << same << (plain != camera) << std::endl;

	return false;
    }

    return true;
}

// only what the other program saves comes back, not the picture that is handed to it
static bool externalEditorWorks () {
    editorSettings ().setValue ("imageEditor", "true");

    QTemporaryDir folder;
    QImage picture (32, 16, QImage::Format_RGB32);
    EditorWindow window;

    picture.fill (Qt::green);
    picture.save (folder.filePath ("photo.jpg"), "JPG");
    window.newProject (640, 360);

    const auto& scene = window.project ()->scene ();
    const int layer = window.addImageFile (folder.filePath ("photo.jpg"));
    const size_t depth = scene.undoDepth ();
    const auto wait = [] {
	QElapsedTimer waited;

	waited.start ();

	while (waited.elapsed () < 600) {
	    QCoreApplication::processEvents (QEventLoop::AllEvents, 20);
	}
    };

    for (int again = 0; again < 2; again++) {
	window.editLayerExternally ();
	wait ();
    }

    editorSettings ().remove ("imageEditor");

    if (layer < 0 || scene.undoDepth () != depth || !window.hasFile ("materials/photo.jpg")) {
	std::cerr << "smoke: opening a layer in the image editor again changes its picture" << std::endl;

	return false;
    }

    // a program that removes the file, and writes the new one in several parts
    const QString handed = window.externalPicture (layer);

    QFile::remove (handed);
    wait ();
    picture.fill (Qt::red);
    picture.save (handed, "PNG");
    QCoreApplication::processEvents (QEventLoop::AllEvents, 20);
    picture.save (handed, "PNG");
    wait ();

    const auto taken = window.layerTextureOf (layer);
    const bool red = taken && taken->rgba.size () > 2 && taken->rgba[0] > 200 && taken->rgba[1] < 60;

    window.undo ();

    if (!red || scene.undoDepth () != depth) {
	std::cerr << "smoke: a picture saved in the image editor: taken " << red << ", " << scene.undoDepth () - depth
		  << " steps too many" << std::endl;

	return false;
    }

    return true;
}

static bool checkLayerTextures (EditorWindow& window) {
    if (!externalEditorWorks ()) {
	return false;
    }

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

	dialog.setWeightsMode (true);

	const size_t allFaces = dialog.shownFaceCount ();

	dialog.showIsland (0, false);

	const size_t otherFaces = dialog.shownFaceCount ();

	dialog.showIsland (0, true);

	if (otherFaces >= allFaces || dialog.shownFaceCount () != allFaces || (islands == 1) != (otherFaces == 0)) {
	    std::cerr << "smoke: hiding an island: " << otherFaces << " of " << allFaces << std::endl;

	    return false;
	}

	dialog.setWeightsMode (false);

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

	{
	    auto sheet = *image;

	    for (size_t i = 3; i < sheet.rgba.size (); i += 4) {
		sheet.rgba[i]
		    = i / 4 % static_cast<size_t> (sheet.width) < static_cast<size_t> (sheet.width) / 2 ? 255 : 0;
	    }

	    auto whole = sheet;

	    for (size_t i = 3; i < whole.rgba.size (); i += 4) {
		whole.rgba[i] = 255;
	    }

	    const QPointF at (sheet.width / 4.0, sheet.height / 2.0);
	    PuppetWarpDialog painted (sheet, PuppetWarpDialog::defaultSettings (sheet.width, sheet.height));

	    painted.setWeightsMode (true);
	    painted.selectJoint (1);
	    painted.paintAt (at, 0);

	    const float weight = painted.weightNear (at, 1);

	    painted.addChannel (whole);
	    painted.grab ();

	    if (!painted.hasPaintedWeights () || weight <= 0.0f
		|| std::fabs (painted.weightNear (at, 1) - weight) > 0.2f) {
		std::cerr << "smoke: painted weights after a new texture channel: " << painted.weightNear (at, 1)
			  << " instead of " << weight << std::endl;

		return false;
	    }

	    const auto saved = painted.settings ();

	    if (!saved.weights.is_array () || PuppetWarpDialog (sheet, saved).settings ().weights != saved.weights) {
		std::cerr << "smoke: a puppet with a texture channel loses its painted weights when it is opened"
			  << std::endl;

		return false;
	    }

	    auto square = *image;

	    square.width = square.height = 64;
	    square.rgba.assign (64ull * 64 * 4, 255);

	    PuppetWarpDialog moved (square, PuppetWarpDialog::defaultSettings (64, 64));
	    const QPointF middle (32, 32);
	    const auto weightThere = [&moved, middle] {
		moved.setWeightsMode (true);

		const float shown = moved.weightNear (middle, 1);

		moved.setWeightsMode (false);

		return shown;
	    };

	    moved.selectJoint (1);
	    moved.placeJoint (10, 20);

	    const float automatic = weightThere ();

	    moved.setWeightsMode (true);
	    moved.paintAt (middle, 0);

	    const float byHand = weightThere ();

	    moved.setSubdivision (moved.settings ().subdivision + 1);

	    const float subdivided = weightThere ();

	    moved.placeJoint (5, 22);

	    const float afterMove = weightThere ();

	    if (byHand < automatic + 0.3f || std::fabs (subdivided - byHand) > 0.2f
		|| std::fabs (afterMove - subdivided) > 0.001f || !moved.settings ().weights.is_array ()) {
		std::cerr << "smoke: painted weights with another subdivision and a moved joint: " << automatic << " "
			  << byHand << " " << subdivided << " " << afterMove << std::endl;

		return false;
	    }

	    // the skeleton changes, what was painted stays; the share of a joint that goes is the root's
	    const auto rootThere = [&moved, middle] {
		moved.setWeightsMode (true);

		const float shown = moved.weightNear (middle, 0);

		moved.setWeightsMode (false);

		return shown;
	    };

	    moved.selectJoint (0);
	    moved.addJointAt ({ 60, 4 });

	    const float withThird = weightThere ();
	    const float rootBefore = rootThere ();

	    moved.removeJoint (1);

	    if (moved.jointCount () != 2 || std::fabs (withThird - afterMove) > 0.001f
		|| std::fabs (rootThere () - rootBefore - afterMove) > 0.01f || !moved.hasPaintedWeights ()) {
		std::cerr << "smoke: painted weights with another joint: " << withThird << " instead of " << afterMove
			  << ", the root " << rootBefore << " -> " << rootThere () << std::endl;

		return false;
	    }

	    // the automatic ones are saved too, once somebody looked at them
	    PuppetWarpDialog looked (square, PuppetWarpDialog::defaultSettings (64, 64));

	    looked.setWeightsMode (true);
	    looked.setWeightsMode (false);

	    PuppetWarpDialog reopened (square, looked.settings ());
	    PuppetWarpDialog fresh (square, PuppetWarpDialog::defaultSettings (64, 64));

	    for (PuppetWarpDialog* warp : { &reopened, &fresh }) {
		warp->selectJoint (1);
		warp->placeJoint (10, 20);
		warp->setWeightsMode (true);
	    }

	    if (!looked.settings ().weights.is_array () || reopened.settings ().weights != fresh.settings ().weights) {
		std::cerr << "smoke: automatic weights that were saved do not follow a moved joint" << std::endl;

		return false;
	    }
	}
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

	if (!checkPuppetMotion (window, layer) || !checkAppearances (window, layer)) {
	    return false;
	}

	if (islands != 2 || !plainApplied || !maskedApplied || plain == 0 || clipped <= plain || !maskFile
	    || !warpOf (window, model).is_object () || warpOf (window, model)["clipping"]["masks"].size () != 1
	    || warpOf (window, model)["clipping"]["islands"].size () != 2
	    || warpOf (window, model)["clipping"]["islands"][0]["mask"] != 0) {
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
	    R"({"animationmapping": {"run": 1}, "events": [{"name": "old", "frame": 3, "animation": "idle", "type": 1}]})"
	);

	ModelEditorDialog::Input::Mesh quad;

	quad.label = "leaf";
	quad.positions = { 0, 0, 0, 1, 0, 0, 1, 3, 0, 0, 3, 0 };
	quad.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	quad.indices = { 0, 1, 2, 0, 2, 3 };
	input.meshes = { quad, quad };
	input.transparentPasses = 1;
	input.hasVertexColors = input.vertexColors = true;

	ModelEditorDialog model (input);

	if (model.statistic ("Vertices") != "8" || model.statistic ("Triangles") != "4"
	    || model.statistic ("Materials") != "1" || model.statistic ("Opaque passes") != "1"
	    || model.statistic ("Bones") != "3" || model.statistic ("Events") != "1"
	    || !model.statistic ("Dimensions").startsWith ("1.00") || model.statistic ("Normals") != "Yes"
	    || model.statistic ("Tangent space") != "No" || !model.vertexColors ()) {
	    std::cerr << "smoke: the Model Editor's statistics" << std::endl;

	    return false;
	}

	{
	    ModelEditorDialog lit (input);
	    QWidget* view = nullptr;

	    lit.resize (1100, 700);
	    lit.show ();

	    for (auto* child : lit.findChildren<QWidget*> ()) {
		if (QByteArray (child->metaObject ()->className ()).endsWith ("SkeletonView")) {
		    view = child;
		}
	    }

	    const auto drag = [view] (Qt::MouseButton button, Qt::KeyboardModifiers with, const QPointF& by) {
		const QPointF from (40.0, 60.0);

		for (const auto& [type, at] :
		     { std::pair { QEvent::MouseButtonPress, from }, std::pair { QEvent::MouseMove, from + by },
		       std::pair { QEvent::MouseButtonRelease, from + by } }) {
		    QMouseEvent event (
			type, at, view->mapToGlobal (at), type == QEvent::MouseMove ? Qt::NoButton : button,
			type == QEvent::MouseButtonRelease ? Qt::NoButton : button, with
		    );

		    QCoreApplication::sendEvent (view, &event);
		}
	    };
	    const auto leaf = [view] (const QPoint& moved = {}) {
		const QImage shot = view->grab ().toImage ();

		return shot.pixelColor (
		    (view->rect ().center () + QPoint (-35, 25) + moved) * shot.devicePixelRatio ()
		);
	    };
	    const auto differs = [] (const QColor& a, const QColor& b) {
		return std::abs (a.red () - b.red ()) + std::abs (a.green () - b.green ())
		    + std::abs (a.blue () - b.blue ())
		    > 6;
	    };

	    if (view == nullptr) {
		std::cerr << "smoke: the model editor has no view" << std::endl;

		return false;
	    }

	    const QColor first = leaf ();

	    drag (Qt::LeftButton, {}, { 15.0, 0.0 });

	    const QColor looked = leaf ();

	    drag (Qt::LeftButton, Qt::ShiftModifier, { 30.0, -20.0 });

	    const QColor moved = leaf ({ 30, -20 });

	    drag (Qt::LeftButton, Qt::ShiftModifier, { -30.0, 20.0 });
	    drag (Qt::RightButton, {}, { -60.0, 0.0 });

	    const QColor turned = leaf ();

	    if (differs (first, looked) || differs (looked, moved) || !differs (looked, turned)) {
		std::cerr << "smoke: the model editor's view: " << first.name ().toStdString () << " looked "
			  << looked.name ().toStdString () << " moved " << moved.name ().toStdString () << " turned "
			  << turned.name ().toStdString () << std::endl;

		return false;
	    }
	}

	model.setDebug ("boundingbox", true);
	model.setDebug ("normalvectors", true);
	model.setTab (ModelEditorDialog::AnimationTab);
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
	    || answer["events"].size () != 2 || answer["events"][0]["clip"] != 2
	    || answer["events"][0].value ("type", 0) != 1 || answer["events"][1].contains ("type")
	    || answer["events"][1]["clip"] != 1 || answer["constraints"].size () != 2
	    || answer["constraints"][0]["bone"] != "b1" || answer["constraints"][1]["bone"] != "b2"
	    || answer["constraints"][1]["config"]["re"] != true || answer["constraints"][1]["config"]["ge"] != true
	    || answer["constraints"][1]["config"]["rf"] != 5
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

	json simulated = answer["constraints"][1]["config"];

	simulated["layout"] = "advanced"; //-V691
	model.setConstraint ("b1", simulated);
	model.setTip (1, true);
	model.choosePreset ("b1", "gravityposition", 60);

	const std::string tip = model.editor ()["constraints"][0]["config"].value ("tipposition", std::string ());

	model.setTip (1, false);

	if (tip != "0 1 0" || model.editor ()["constraints"][0]["config"].contains ("tipposition")) {
	    std::cerr << "smoke: the tip position of a bone is '" << tip << "' or stays after the reset" << std::endl;

	    return false;
	}

	json turned = input.editor;
	const std::string matrix = "0 2 0 0 -2 0 0 0 0 0 2 0 5 6 7 1";

	turned["attachments"] = { { { "name", "hand" }, { "bone", "b1" }, { "transform", matrix } } };
	input.editor = turned;

	const json kept = ModelEditorDialog (input).editor ()["attachments"][0];

	if (kept["transform"] != matrix || kept["lweorigin"] != "5 6 7"
	    || std::abs (std::stod (kept["lweangles"].get<std::string> ().substr (4)) - 90.0) > 0.01) {
	    std::cerr << "smoke: a turned attachment comes back as " << kept.dump () << std::endl;

	    return false;
	}

	// the Events page lists the clips as they are now, and an edit there goes to the one it names
	{
	    ModelEditorDialog listed (input);
	    const auto* names = listed.findChild<QListWidget*> ("eventTargets");
	    const int animations = names->count ();
	    const auto buttons = listed.findChildren<QPushButton*> ();
	    const auto remove = std::ranges::find (buttons, QString ("Remove Clip"), &QPushButton::text);
	    const auto reopen = [&listed] {
		listed.setTab (ModelEditorDialog::AnimationTab);
		listed.setTab (ModelEditorDialog::EventsTab);
	    };

	    listed.addClip (0);
	    listed.addClip (1);
	    reopen ();

	    const int both = names->count ();

	    listed.addEvent (static_cast<size_t> (animations), "first", 1);

	    const QString chosen = names->currentItem ()->text ();

	    (*remove)->click ();
	    reopen ();

	    if (both != animations + 2 || names->count () != animations + 1 || !chosen.endsWith ("(clip)")
		|| names->currentItem ()->text () != chosen) {
		std::cerr << "smoke: the Events page lists " << animations << ", " << both << ", " << names->count ()
			  << " and shows " << chosen.toStdString () << std::endl;

		return false;
	    }
	}

	const std::string fine = "0 2 0 0 -2 0 0 0 0 0 2 0 5.12345 6 7 1";

	input.editor["attachments"][0]["transform"] = fine;

	ModelEditorDialog moved (input);

	moved.setTab (ModelEditorDialog::AttachmentsTab);
	moved.pickBone (2);

	if (const json held = moved.editor ()["attachments"][0]; held["bone"] != "b2" || held["transform"] != fine) {
	    std::cerr << "smoke: an attachment on another bone is " << held.dump () << std::endl;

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
	    return [reached] { return WallpaperEngine::Editor::IkPoses { { 1, { reached, reached, reached } } }; };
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

	// the solve runs on a worker, the clip shows until its result is back
	const bool shownWhileSolving = model.solvingIk () && model.bonePosition (3)[0] == 0.0;
	QElapsedTimer waited;
	waited.start ();

	while (model.solvingIk () && waited.elapsed () < 10000) {
	    QCoreApplication::processEvents (QEventLoop::AllEvents, 50);
	}

	const double ticked = model.bonePosition (3)[0];
	const int solvedOnTick = solves;

	if (box != nullptr) {
	    box->click ();
	}

	if (box == nullptr || before != 0.0 || !shownWhileSolving || ticked != 2.0 || solvedOnTick != 1
	    || model.bonePosition (3)[0] != 0.0 || solves != 1) {
	    std::cerr << "smoke: the Model Editor's Solve IK box: " << (box != nullptr) << " " << before << " "
		      << shownWhileSolving << " " << ticked << " " << solvedOnTick << " " << model.bonePosition (3)[0]
		      << std::endl;

	    return false;
	}

	std::cout << "model editor: the Solve IK box shows the solved pose and the clip again when cleared"
		  << std::endl;
    }

    {
	ModelEditorDialog::Input input;
	const std::vector<std::array<float, 16>> pose { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };

	input.animations
	    = { { "idle", 1, 2, 24.0f, { pose, pose, pose } }, { "run", 2, 2, 24.0f, { pose, pose, pose } } };
	input.bones = { "RootNode" };
	input.parents = { -1 };
	input.bindPose = pose;

	ModelEditorDialog model (input);
	AnimationGraphPage* page = model.graphPage ();

	page->addParameter ();
	page->addBlend ();
	page->blendAt (0)["samples"] = json::array (
	    { { { "animation", "1" }, { "threshold", 0.0 } }, { { "animation", "2" }, { "threshold", 1.0 } } }
	);
	page->addMachine ();
	page->machineAt (0)["states"][0]["flags"] = 2;
	page->machineAt (0)["states"][0]["source"] = page->blendAt (0)["id"];
	page->refresh ();
	page->addState ();
	page->addTransition ();
	page->addTarget ();

	const json editor = model.editor ();
	const auto graph = WallpaperEngine::Editor::writeAnimationGraph (editor.dump (), { { 1 }, { 2 } });
	const auto countAt = [&graph] (size_t offset) {
	    uint32_t value = 0;
	    std::memcpy (&value, graph.data () + offset, sizeof (value));
	    return value;
	};
	const auto issues = page->issues ();

	if (!issues.empty () || graph.size () < 12 || countAt (0) != 1 || editor["animationstatemachines"].size () != 1
	    || editor["blendanimations"].size () != 1 || editor["blendanimationparameters"].size () != 1
	    || editor["animationstatemachines"][0]["states"].size () != 2
	    || editor["animationstatemachines"][0]["transitions"].size () != 1
	    || editor["animationstatemachines"][0]["targets"].size () != 2) {
	    std::cerr << "smoke: the State Machines tab: " << (issues.empty () ? "" : issues.front ()) << " "
		      << editor.dump ().substr (0, 400) << std::endl;

	    return false;
	}

	{
	    json& machine = page->machineAt (0);
	    const json kept = machine;
	    const auto reported = [page] (const std::string& text) {
		return std::ranges::any_of (page->issues (), [&text] (const std::string& issue) {
		    return issue.starts_with (text);
		});
	    };

	    machine["states"][1]["name"] = " " + machine["states"][0]["name"].get<std::string> ();
	    const bool duplicate = reported ("The state name is duplicated");
	    machine = kept;
	    machine["transitions"][0]["flags"] = 4;
	    const bool common = reported ("Each source animation must share");
	    machine["transitions"][0]["flags"] = 16;
	    machine["transitions"][0]["exitoffset"] = 1.0;
	    const bool outside = reported ("Source time must be");
	    machine = kept;
	    machine["states"].erase (0);
	    page->refresh ();
	    page->addState ();
	    const std::string added = machine["states"][1]["name"].get<std::string> ();
	    machine = kept;
	    page->refresh ();

	    if (!duplicate || !common || !outside || added != "State 3" || !page->issues ().empty ()) {
		std::cerr << "smoke: warnings of the State Machines tab: " << duplicate << common << outside << " "
			  << added << std::endl;

		return false;
	    }
	}

	{
	    json& machine = page->machineAt (0);
	    const json kept = machine;
	    auto* canvas = page->findChild<StateMachineCanvas*> ("stateMachineCanvas");
	    const std::string first = machine["states"][0]["id"].get<std::string> ();

	    machine["transitions"][0]["sources"][0] = "404";

	    const auto broken = page->issues ();

	    machine = kept;
	    machine["targets"][0]["entrystate"] = first;
	    page->refresh ();
	    emit canvas->statePicked (0);

	    for (QPushButton* candidate : page->findChildren<QPushButton*> ()) {
		if (candidate->text () == "Delete state") {
		    candidate->click ();
		}
	    }

	    const json without = machine;

	    machine = kept;
	    page->refresh ();

	    if (broken.size () != 1 || !broken.front ().starts_with ("A source state is missing")
		|| without["states"].size () != 1 || !without["transitions"].empty ()
		|| without["targets"][0]["entrystate"] != "") {
		std::cerr << "smoke: a deleted state leaves " << without.dump () << ", "
			  << (broken.empty () ? "no issue" : broken.front ()) << std::endl;

		return false;
	    }
	}

	{
	    json& machine = page->machineAt (0);
	    const json kept = machine;
	    const auto removeBlend = [page] {
		for (QPushButton* candidate : page->findChildren<QPushButton*> ()) {
		    if (candidate->text () == "Delete"
			&& candidate->parentWidget ()->findChild<QWidget*> ("blendPlane") != nullptr) {
			candidate->click ();
		    }
		}
	    };

	    page->addBlend ();

	    const json gone = page->blendAt (1)["id"];

	    machine["states"][0]["source"] = gone;
	    removeBlend ();
	    page->addBlend ();

	    const json next = page->blendAt (1)["id"];

	    removeBlend ();
	    page->keepIdsOf (json::array ({ json { { "statemachine", 5000 } } }));
	    page->addBlend ();

	    const json last = page->blendAt (1)["id"];

	    removeBlend ();
	    machine = kept;
	    page->refresh ();

	    if (next == gone || last != "5001" || page->blends ().size () != 1) {
		std::cerr << "smoke: a new blend animation takes the place of a deleted one: " << gone << next << last
			  << page->blends ().size () << std::endl;

		return false;
	    }
	}

	{
	    json& machine = page->machineAt (0);
	    const json kept = machine;
	    auto* target = page->findChild<QComboBox*> ("defaultTarget");

	    machine["defaulttarget"] = "999";
	    machine["targets"].erase (1);
	    page->refresh ();

	    const int shown = target->currentIndex ();

	    target->setCurrentIndex (0);

	    const bool picked = machine["defaulttarget"] == machine["targets"][0]["id"];

	    machine = kept;
	    page->refresh ();

	    if (shown != -1 || !picked) {
		std::cerr << "smoke: a default target that is gone shows entry " << shown << ", picked " << picked
			  << std::endl;

		return false;
	    }
	}

	{
	    json& machine = page->machineAt (0);
	    const json kept = machine;
	    const json blend = page->blendAt (0);
	    const std::string was = machine["states"][0]["name"].get<std::string> ();
	    const auto offered = [page] (const QString& name) {
		return std::ranges::any_of (page->findChildren<QComboBox*> (), [&name] (const QComboBox* box) {
		    return box->findText (name) >= 0;
		});
	    };

	    for (auto* list : page->findChildren<QListWidget*> ()) {
		if (list->count () == 2 && list->item (0)->text ().toStdString () == was
		    && (list->item (0)->flags () & Qt::ItemIsSelectable)) {
		    list->setCurrentRow (0);
		}
	    }

	    for (auto* edit : page->findChildren<QLineEdit*> ()) {
		if (edit->text ().toStdString () == was) {
		    edit->setText ("Renamed");
		    emit edit->textEdited ("Renamed");
		}
	    }

	    const bool renamed = machine["states"][0]["name"] == "Renamed" && offered ("Renamed")
		&& !offered (QString::fromStdString (was));
	    auto* samples = page->findChild<QTableWidget*> ();

	    samples->item (1, 1)->setText ("0,5");

	    const json comma = page->blendAt (0)["samples"][1]["threshold"];

	    samples->item (1, 1)->setText ("half");

	    const json word = page->blendAt (0)["samples"][1]["threshold"];
	    const QString shown = samples->item (1, 1)->text ();

	    machine = kept;
	    page->blendAt (0) = blend;
	    page->refresh ();

	    if (!renamed || comma != json (0.5) || word != json (0.5) || shown != "0.5") {
		std::cerr << "smoke: names and numbers of the State Machines tab: " << renamed << " " << comma << " "
			  << word << " " << shown.toStdString () << std::endl;

		return false;
	    }

	    const AnimationGraphPage damaged (
		{ { "animationstatemachines",
		    json::array (
			{ { { "id", "1" }, { "name", "m" }, { "transitions", json::array ({ { { "id", "2" } } }) } } }
		    ) } },
		{}
	    );

	    if (damaged.issues ().empty ()) {
		std::cerr << "smoke: a state machine without states has no issue" << std::endl;

		return false;
	    }

	    const json broken = json::array (
		{ 5,
		  nullptr,
		  { { "id", "1" },
		    { "type", "1" },
		    { "states", { 5 } },
		    { "samples", { 5 } },
		    { "transitions", { "a" } } } }
	    );
	    const AnimationGraphPage lists (
		{ { "blendanimationparameters", broken },
		  { "blendanimations", broken },
		  { "animationstatemachines", broken } },
		{}
	    );

	    if (lists.blends ().size () != 1 || lists.machines ().size () != 1) {
		std::cerr << "smoke: damaged entries of the State Machines tab: " << lists.machines ().dump ()
			  << std::endl;

		return false;
	    }

	    model.setTab (ModelEditorDialog::AnimationTab);
	    model.addClip (0);
	    page->machineAt (0)["states"][0]["flags"] = 0;
	    page->machineAt (0)["states"][0]["source"] = "1";
	    model.setTab (ModelEditorDialog::StateMachinesTab);

	    const auto boxes = page->findChildren<QComboBox*> ();
	    const bool clipOffered
		= std::ranges::any_of (boxes, [] (const QComboBox* one) { return one->findText ("idle (clip)") >= 0; });

	    machine = kept;
	    page->refresh ();

	    if (!clipOffered) {
		std::cerr << "smoke: a new clip is not offered as a state's animation" << std::endl;

		return false;
	    }
	}

	{
	    auto* canvas = page->findChild<StateMachineCanvas*> ("stateMachineCanvas");
	    const auto mouse = [canvas] (QEvent::Type type, QPointF at, Qt::MouseButtons held) {
		QMouseEvent event (type, at, canvas->mapToGlobal (at), Qt::LeftButton, held, Qt::NoModifier);

		QCoreApplication::sendEvent (canvas, &event);
	    };

	    model.setTab (ModelEditorDialog::StateMachinesTab);
	    canvas->resize (640, 300);
	    canvas->arrange ();
	    mouse (QEvent::MouseButtonPress, canvas->handle (1, true), Qt::LeftButton);
	    mouse (QEvent::MouseMove, canvas->middle (0), Qt::LeftButton);
	    mouse (QEvent::MouseButtonRelease, canvas->middle (0), Qt::NoButton);

	    const json drawn = model.editor ();
	    const json& machine = drawn["animationstatemachines"][0];
	    const bool joined = machine["transitions"].size () == 2 && machine["transitions"][1]["target"].is_null ()
		&& machine["transitions"][1]["sources"] == json::array ({ machine["states"][1]["id"] })
		&& machine["transitions"][1]["destination"] == machine["states"][0]["id"];
	    const bool started = page->startPreview ();
	    const std::string first = started ? page->preview ()->state () : std::string ();

	    page->choosePreviewTarget (1);
	    page->requestTarget (true);
	    page->stepPreview (0.03f);

	    const size_t posed = started ? page->preview ()->pose ().size () : 0;
	    const size_t parameters = started ? page->preview ()->parameters ().size () : 0;

	    page->stopPreview ();

	    if (!joined || !started || machine["states"][0]["id"] != json (first) || posed != 1 || parameters != 1
		|| drawn["animationstatemachinelayouts"]["machines"][0]["nodes"].size () != 2) {
		std::cerr << "smoke: the state machine graph: " << joined << started << posed << parameters << " "
			  << first << " " << drawn.dump ().substr (0, 1500) << std::endl;

		return false;
	    }

	    model.addLayer (1);
	    model.setLayerValue (0, "animation", nullptr);
	    model.setLayerValue (
		0, "blendanimation", std::stoull (drawn["blendanimations"][0]["id"].get<std::string> ())
	    );
	    model.setTab (ModelEditorDialog::BlendLayersTab);

	    const QString name = "parameter-"
		+ QString::fromStdString (drawn["blendanimationparameters"][0]["id"].get<std::string> ());

	    if (auto* value = model.findChild<QDoubleSpinBox*> (name)) {
		value->setValue (0.75);
	    }

	    if (const json layer = model.animationLayers ()[0];
		!layer.contains ("parameters") || layer["parameters"][0].value ("value", 0.0) != 0.75) {
		std::cerr << "smoke: a layer's blend parameters: " << layer.dump () << std::endl;

		return false;
	    }

	    const json layer = model.animationLayers ()[0];

	    for (auto* box : model.findChildren<QComboBox*> ()) {
		if (box->currentData ().toString ().startsWith ("b:")) {
		    emit box->activated (box->currentIndex ());
		}
	    }

	    if (model.animationLayers ()[0] != layer) {
		std::cerr << "smoke: the same animation picked again changes a layer: "
			  << model.animationLayers ()[0].dump () << std::endl;

		return false;
	    }
	}

	std::cout << "model editor: the State Machines tab makes parameters, blends and machines the compiler takes"
		  << std::endl;
    }

    {
	const auto place = [] (float x, float y) {
	    return std::array<float, 16> { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, x, y, 0, 1 };
	};
	ModelEditorDialog::Input input;
	std::vector<std::vector<std::array<float, 16>>> walk, idle;

	for (int frame = 0; frame <= 24; frame++) {
	    walk.push_back ({ place (static_cast<float> (frame), 0), place (static_cast<float> (frame), 2) });
	    idle.push_back ({ place (0, 0), place (0, 2) });
	}

	const auto state = [] (const char* id, const char* name, const char* source) {
	    return json { { "id", id },
			  { "name", name },
			  { "source", source },
			  { "playbackrate", 1.0 },
			  { "minimumadditionalrepetitions", 0 },
			  { "maximumadditionalrepetitions", 0 },
			  { "flags", 0 },
			  { "entryevents", json::array () },
			  { "exitevents", json::array () } };
	};
	const auto transition = [] (const char* id, const char* from, const char* to, const json& target) {
	    return json { { "id", id },          { "sources", { from } },      { "destination", to },
			  { "target", target },  { "blendduration", 0.0 },     { "weight", 1.0 },
			  { "exitoffset", 0.0 }, { "destinationoffset", 0.0 }, { "flags", target.is_null () ? 0 : 1 } };
	};

	input.animations = { { "idle", 1, 24, 24.0f, idle }, { "walk", 2, 24, 24.0f, walk } };
	input.bones = { "root", "head" };
	input.parents = { -1, 0 };
	input.bindPose = idle.front ();
	input.boxes = { { { 1, 3, 2 }, place (0, 0) }, { { 1, 1, 1 }, place (0, 0) } };
	input.editor = {
	    { "clips",
	      { { { "id", 50 },
		  { "name", "stride" },
		  { "animation", "walk" },
		  { "start", 0 },
		  { "end", 24 },
		  { "frameoffset", 0 },
		  { "matchloop", false },
		  { "rootmotion", "root" },
		  { "motionflags", 0x800 } } } },
	    { "events", { { { "name", "step" }, { "frame", 6 }, { "clip", 50 } } } },
	    { "blendanimationparameters",
	      { { { "id", "70" }, { "name", "speed" }, { "minimum", 0.0 }, { "maximum", 1.0 }, { "default", 0.0 } } } },
	    { "blendanimations",
	      { { { "id", "71" },
		  { "name", "gait" },
		  { "type", 0 },
		  { "parameters", { "70" } },
		  { "samples",
		    { { { "animation", "1" }, { "threshold", 0.0 } },
		      { { "animation", "50" }, { "threshold", 1.0 } } } } } } },
	    { "animationstatemachines",
	      { { { "id", "80" },
		  { "name", "main" },
		  { "defaulttarget", "91" },
		  { "states", { state ("81", "Idle", "1"), state ("82", "Start", "1"), state ("83", "Walk", "50") } },
		  { "targets",
		    { { { "id", "91" }, { "name", "idle" }, { "entrystate", "81" } },
		      { { "id", "92" }, { "name", "walk" }, { "entrystate", "83" } } } },
		  { "transitions",
		    { transition ("101", "81", "82", "92"), transition ("102", "82", "83", nullptr) } } } } }
	};

	ModelEditorDialog model (input);
	AnimationGraphPage* page = model.graphPage ();

	model.show ();
	model.setTab (ModelEditorDialog::StateMachinesTab);
	page->choosePreviewTarget (1);
	page->inspectRoute ();

	const QString route = page->previewText ();
	const bool started = page->startPreview ();
	const bool asked = page->requestTarget (false);

	page->stepPreview (0.5f);

	const bool waits = started && page->preview ()->status ().pendingTransition == "101";

	page->stepPreview (0.6f);
	page->stepPreview (1.0f);

	const QString queue = page->previewText ();
	const double before = model.bonePosition (1)[0];

	page->stepPreview (0.25f);

	const double carried = model.bonePosition (1)[0] - before;

	page->setPaused (true);
	page->stepPreview (0.25f);

	const double paused = model.bonePosition (1)[0] - before;

	page->setPaused (false);
	page->setRootMotion (false);
	page->stepPreview (0.0f);

	const double held = model.bonePosition (1)[0];

	page->setRootMotion (true);
	page->forceState (0);

	const std::string forced = started ? page->preview ()->state () : std::string ();
	const bool byState = page->requestState (2);
	const bool blended = page->startBlendPreview ();

	if (blended) {
	    page->preview ()->setParameter ("70", 0.25f);
	    page->stepPreview (0.5f);
	}

	const QString mixed = page->previewText ();

	page->stopPreview ();

	if (route != "Route: Idle -> Start -> Walk" || !asked || !waits || queue != "Queue: Idle -> Start -> Walk"
	    || std::abs (carried - 6.0) > 0.01 || paused != carried || std::abs (held) > 0.01 || forced != "81"
	    || !byState || !blended || !mixed.startsWith ("50.0 %") || !mixed.contains ("75 %")
	    || !mixed.contains ("25 %")) {
	    std::cerr << "smoke: the state machine preview: " << route.toStdString () << " | " << asked << waits
		      << " | " << queue.toStdString () << " | " << carried << " " << paused << " " << held << " | "
		      << forced << " " << byState << blended << " | " << mixed.toStdString () << std::endl;

	    return false;
	}

	// two boxes hang on the two bones, with no mesh to say which bones hold vertices
	model.setTab (ModelEditorDialog::GeneralTab);
	model.setDebug ("hitboxes", true);
	model.setDebug ("collisioncapsules", true);

	const size_t boxes = model.shownBoxes ();

	model.grab ();

	if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
	    model.grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".model_boxes.png");
	}

	model.setTab (ModelEditorDialog::EventsTab);
	model.addEvent (2, "stop", 24);
	model.findChild<QListWidget*> ("eventTargets")->setCurrentRow (0);
	model.findChild<QListWidget*> ("eventTargets")->setCurrentRow (2);

	const std::vector<int> marks = model.eventMarks ();

	model.setTab (ModelEditorDialog::ConstraintsTab);
	model.setConstraint ("head", { { "re", true }, { "r", true }, { "layout", "advanced" } });
	model.setTip (1, true);

	const QPointF handle = model.tipHandle ();
	const json tipBefore = model.editor ()["constraints"];

	model.dragTip (handle, handle + QPointF (30, -20));

	const QPointF moved = model.tipHandle () - handle;
	const json tipAfter = model.editor ()["constraints"];

	if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
	    model.grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".model_tip.png");
	}

	if (const QString refused = refusedFraction (model); !refused.isEmpty ()) {
	    std::cerr << "smoke: a number typed in the Model Editor is " << refused.toStdString () << std::endl;

	    return false;
	}

	if (boxes != 2 || marks != std::vector<int> { 6, 24 } || std::abs (moved.x () - 30) > 0.5
	    || std::abs (moved.y () + 20) > 0.5 || tipBefore == tipAfter) {
	    std::cerr << "smoke: boxes, event marks and tip handle of the Model Editor: " << boxes << " "
		      << marks.size () << " (" << moved.x () << ", " << moved.y () << ") " << tipBefore.dump () << " "
		      << tipAfter.dump () << std::endl;

	    return false;
	}

	std::cout
	    << "model editor: requests are traced, routes inspected, blends and root motion previewed, events marked "
	       "and tips dragged"
	    << std::endl;
    }

    {
	ModelEditorDialog::Input input;
	const std::vector<std::array<float, 16>> pose { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };

	input.animations
	    = { { "idle", 1, 2, 24.0f, { pose, pose, pose } }, { "run", 2, 2, 24.0f, { pose, pose, pose } } };
	input.bones = { "RootNode" };
	input.parents = { -1 };
	input.bindPose = pose;

	ModelEditorDialog model (input);
	AnimationGraphPage* page = model.graphPage ();
	auto* plane = page->findChild<BlendPlaneCanvas*> ("blendPlane");

	page->addParameter ();
	page->addParameter ();
	page->parameterAt (1)["minimum"] = -1.0;
	page->addBlend ();

	for (int i = 0; i < 3; i++) {
	    page->addSample ();
	}

	const auto send = [plane] (QEvent::Type type, const QPointF& at, Qt::KeyboardModifiers keys) {
	    const bool move = type == QEvent::MouseMove, up = type == QEvent::MouseButtonRelease;
	    QMouseEvent event (
		type, at, plane->mapToGlobal (at), move ? Qt::NoButton : Qt::LeftButton,
		up ? Qt::NoButton : Qt::LeftButton, keys
	    );

	    QApplication::sendEvent (plane, &event);
	};
	const auto drag = [&send] (const QPointF& from, const QPointF& to, Qt::KeyboardModifiers keys) {
	    send (QEvent::MouseButtonPress, from, keys);
	    send (QEvent::MouseMove, to, keys);
	    send (QEvent::MouseButtonRelease, to, keys);
	};
	const json& samples = page->blendAt (0)["samples"];
	const auto valueOf = [&samples] (size_t at, const char* key) { return samples[at].value (key, -9.0); };

	plane->resize (440, 64);

	const bool line
	    = valueOf (0, "threshold") == 0.0 && valueOf (1, "threshold") == 1.0 && valueOf (2, "threshold") == 0.5;
	// 400 pixels are the range 0 .. 1
	drag (plane->position (2), plane->position (2) + QPointF (30, 9), Qt::NoModifier);
	const double freely = valueOf (2, "threshold");
	drag (plane->position (2), plane->position (2) + QPointF (60, 0), Qt::ShiftModifier);
	const double snapped = valueOf (2, "threshold");

	page->chooseBlendType (1);
	page->blendAt (0)["parameters"] = json::array ({ page->parameterAt (0)["id"], page->parameterAt (1)["id"] });
	page->blendAt (0)["samples"] = json::array ();
	page->refresh ();

	for (int i = 0; i < 4; i++) {
	    page->addSample ();
	}

	plane->resize (440, 332);

	const bool corners = valueOf (0, "x") == 0.0 && valueOf (0, "y") == 0.0 && valueOf (1, "x") == 1.0
	    && valueOf (2, "y") == 1.0 && valueOf (3, "y") == -1.0;
	// 300 pixels are the range -1 .. 1, up is more
	drag (plane->position (1), plane->position (1) + QPointF (-90, -70), Qt::ShiftModifier);
	const double x = valueOf (1, "x"), y = valueOf (1, "y");
	drag (plane->position (2), plane->position (2) + QPointF (0, -500), Qt::NoModifier);
	const double held = valueOf (2, "y");

	const bool plays = page->startBlendPreview ();
	const QPointF corner = plane->position (2) + QPointF (100, 60);
	drag (corner, corner, Qt::NoModifier);
	page->stepPreview (0.1f);
	const QPointF off = plane->cursorPosition () - corner;
	const std::set<int> active = plane->active ();
	const bool unmoved = valueOf (2, "x") == 0.0 && valueOf (2, "y") == 1.0;

	if (!qEnvironmentVariable ("LWE_SMOKE_SHOT").isEmpty ()) {
	    plane->grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".blend_plane.png");

	    QWidget* tab = plane->parentWidget ();
	    tab->resize (900, 620);
	    tab->grab ().save (qEnvironmentVariable ("LWE_SMOKE_SHOT") + ".blend_tab.png");
	}

	if (!line || std::abs (freely - 0.575) > 1e-6 || snapped != 0.75 || !corners || x != 0.75 || y != 0.5
	    || held != 1.0 || !plays || !page->issues ().empty () || std::hypot (off.x (), off.y ()) > 0.1
	    || active != std::set<int> { 0, 1, 2 } || !unmoved) {
	    std::cerr << "smoke: the sample plane of a blend animation: " << line << " " << freely << " " << snapped
		      << " | " << corners << " " << x << " " << y << " " << held << " | " << plays << " " << off.x ()
		      << " " << off.y () << " " << active.size () << unmoved << " " << samples.dump () << std::endl;

	    return false;
	}

	page->stopPreview ();
	std::cout << "model editor: blend samples are dragged on their line and plane and new ones go to free places"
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

	ModelEditorDialog numbered (input);

	numbered.addClip (0);
	numbered.addFbxFile ("models/extra.fbx");
	numbered.addFbxFile ("models/more.fbx");

	const json full = numbered.editor ();

	numbered.removeFbxFile (0);

	const json fewer = numbered.editor ();
	const json expected = { { "run", 1 }, { "models/extra.fbx wave", 3 }, { "models/more.fbx wave", 4 } };

	if (full["clips"][0]["id"] != 2 || full["animationmapping"] != expected || numbered.animationCount () != 2
	    || fewer["animationmapping"] != expected || fewer["additionalfiles"].size () != 1) {
	    std::cerr << "smoke: the ids of the further files' animations: " << full.dump () << " " << fewer.dump ()
		      << std::endl;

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

	    for (int tab = ModelEditorDialog::GeneralTab; tab <= ModelEditorDialog::TransitionsTab; tab++) {
		model.setTab (static_cast<ModelEditorDialog::Tab> (tab));
		QApplication::processEvents ();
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
	    || !warpOf (window, model).is_object () || warpOf (window, model)["joints"].size () != 4) {
	    std::cerr << "smoke: puppet warp: " << error.toStdString () << " applied " << applied << " bones "
		      << outline.bones.size () << std::endl;

	    return false;
	}

	// cast shadow on a genericimage4 puppet layer recompiles it with virtual shadow geometry (vertex format bit
	// 0x4000000), off again without
	{
	    const std::string materialPath = model.value ("material", std::string ());
	    json material = json::parse (window.projectFileText (materialPath), nullptr, false, true);

	    if (!material.is_object () || !material.contains ("passes") || material["passes"].empty ()) {
		std::cerr << "smoke: puppet shadow: no material" << std::endl;

		return false;
	    }

	    material["passes"][0]["shader"] = "genericimage4";

	    const std::string materialText = material.dump ();

	    window.editProjectFile (materialPath, std::vector<uint8_t> (materialText.begin (), materialText.end ()));
	    window.selectObject (layer);

	    const auto shadowFormat = [&] () {
		const auto bytes = window.project ()->file (model["puppet"].get<std::string> ());

		if (!bytes || bytes->size () < 64) {
		    return -1;
		}

		const std::string text (bytes->begin (), bytes->end ());
		const size_t name = text.find ('\0', 21);

		if (name == std::string::npos || name + 33 > bytes->size ()) {
		    return -1;
		}

		uint32_t format = 0;

		std::memcpy (&format, bytes->data () + name + 1 + 4 + 24, 4);

		return (format & 0x4000000u) != 0 ? 1 : 0;
	    };

	    window.formValue ("castshadow", true);

	    const int on = shadowFormat ();

	    window.formValue ("castshadow", false);

	    const int off = shadowFormat ();
	    const std::string modelPath = object["image"].get<std::string> ();
	    json flagged = json::parse (window.projectFileText (modelPath), nullptr, false, true);

	    flagged["passthrough"] = true;

	    const std::string flaggedText = flagged.dump ();

	    window.editProjectFile (modelPath, std::vector<uint8_t> (flaggedText.begin (), flaggedText.end ()));
	    window.formValue ("castshadow", true);

	    const int refused = shadowFormat ();

	    window.undo ();
	    window.undo ();

	    if (on != 1 || off != 0 || refused != 0) {
		std::cerr << "smoke: puppet shadow: shadow data " << on << " with cast shadow, " << off << " without, "
			  << refused << " on a passthrough layer" << std::endl;

		return false;
	    }

	    // each toggle is one step with its recompile, then the material
	    window.undo ();
	    window.undo ();
	    window.undo ();

	    if (shadowFormat () != 0 || window.project ()->scene ().object (layer)->value ("castshadow", false)) {
		std::cerr << "smoke: puppet shadow: undo left the shadow geometry " << shadowFormat () << " "
			  << window.project ()->scene ().object (layer)->value ("castshadow", json ()).dump ()
			  << std::endl;

		return false;
	    }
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
		|| warpOf (window, physicsModel)["physics"][1] != "gravityrotation") {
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
		    || warpOf (window, limbModel)["physics"][3] != "ik2limbs") {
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
		    || warpOf (window, afterModel)["blendrules"][3].empty ()) {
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
		    || *liftedMdl == *physicsMdl || warpOf (window, liftedModel)["extrusion"] != true
		    || warpOf (window, liftedModel)["depth"].empty ()) {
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

	    if (!checkDepthCamera (*image, painted)) {
		return false;
	    }

	    PuppetWarpDialog again (*image, painted);

	    again.setWeightsMode (true);

	    const bool kept = std::abs (again.weightNear ({ 24, 6 }, 0) - after) < 1e-4f;

	    again.addJointAt ({ 24, 100 });

	    const bool still = std::abs (again.weightNear ({ 24, 6 }, 0) - after) < 1e-4f;

	    if (!kept || !still || again.settings ().weights.is_null ()) {
		std::cerr << "smoke: puppet warp: painted weights kept " << kept << ", with one more joint " << still
			  << std::endl;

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

		const auto& scene = window.project ()->scene ();
		const size_t depth = scene.undoDepth ();
		auto broken = withChannel;

		broken.weights = json::parse (R"([{ "indices": "0 0 0 0", "localpos": "1 2 3", "weights": "none" }])");

		// it fails after the channel's files are made
		if (window.applyPuppetWarp (layer, broken, &error) || scene.undoDepth () != depth || scene.canRedo ()) {
		    std::cerr << "smoke: a puppet warp that failed is left in the history" << std::endl;

		    return false;
		}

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

		    return warpOf (window, model)["channels"].size () == 1
			&& warpOf (window, model)["alphaWriting"] == false;
		}();

		if (!reopened) {
		    std::cerr << "smoke: puppet warp: the channel is not remembered" << std::endl;

		    return false;
		}

		{
		    const std::string puppetPath = WallpaperEngine::Editor::PuppetFile::pathFor (
			json::parse (
			    window.projectFileText (window.project ()->scene ().object (layer)->at ("image")), nullptr,
			    false, true
			)["puppet"]
			    .get<std::string> ()
		    );
		    json foreign = json::parse (window.projectFileText (puppetPath), nullptr, false, true);

		    foreign.erase ("lwe");

		    const std::string text = foreign.dump ();
		    QStringList left;

		    window.editProjectFile (puppetPath, std::vector<uint8_t> (text.begin (), text.end ()));

		    const auto taken = window.puppetWarpSettings (layer, &left);
		    const size_t inside = (static_cast<size_t> (20) * changed.width + 30) * 4;

		    if (!taken || taken->channels.size () != 1 || taken->alphaWriting || !left.isEmpty ()
			|| taken->channels[0].weight != withChannel.channels[0].weight
			|| taken->channels[0].picture.rgba.size () != changed.rgba.size ()
			|| taken->channels[0].picture.rgba[inside] != 7) {
			std::cerr << "smoke: puppet warp: the channel of a puppet without our settings: "
				  << left.join (", ").toStdString () << std::endl;

			return false;
		    }

		    window.undo ();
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
	MaskPaintDialog grey (
	    QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Grey, { 64, 64 }
	);
	MaskPaintDialog opened (
	    QImage (64, 64, QImage::Format_RGBA8888), QImage (128, 128, QImage::Format_Grayscale8),
	    MaskPaintDialog::Kind::Grey, { 64, 64 }
	);
	const bool untouched = grey.toStore () && !opened.toStore ();

	opened.beginStroke ();

	if (!untouched || !opened.toStore ()) {
	    std::cerr << "smoke: a mask that was only looked at is stored again" << std::endl;

	    return false;
	}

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
	    MaskPaintDialog flow (
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Flow, { 64, 64 }
	    );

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
		QImage (64, 64, QImage::Format_RGBA8888), QImage (), MaskPaintDialog::Kind::Grey, QSize (128, 128),
		&window, true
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

	    const int pressed = lit (raw->mask ());

	    const double reach = 40.0 * view->maskScale ();

	    stroke (QEvent::MouseMove, middle + QPointF (reach / 2.0, 0));
	    stroke (QEvent::MouseMove, middle + QPointF (reach, 0));
	    stroke (QEvent::MouseButtonRelease, middle + QPointF (reach, 0));

	    const int drawn = lit (raw->mask ()) - pressed;

	    stroke (QEvent::MouseMove, middle + QPointF (0, reach));

	    if (lit (raw->mask ()) != pressed + drawn) {
		std::cerr << "smoke: the brush paints on after the button was let go" << std::endl;

		return std::make_pair (false, false);
	    }

	    if (accept) {
		raw->accept ();
	    } else {
		raw->reject ();
	    }

	    QApplication::processEvents ();

	    if (pressed <= 20 || drawn <= 20) {
		std::cerr << "smoke: the first dab painted " << pressed << " pixels, the stroke " << drawn << std::endl;

		return std::make_pair (false, saved);
	    }

	    return std::make_pair (over && !window.paintingOverPreview () && !view->painting (), saved);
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

// what other programs do to the files of an open project stays
static bool foreignChangesStay (EditorWindow& window, const std::filesystem::path& root) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    QString error;

    if (!window.newWallpaper ("Shared", 640, 360, &error)) {
	return fail (error.toStdString ());
    }

    const std::filesystem::path folder = *window.folder ();
    const std::filesystem::path shader = folder / "shaders" / "effects" / "mine.frag";
    const int layer = window.addSolid ("one", 50, 50);

    window.writeShader ("shaders/effects/mine.frag", "first");

    if (!window.save (&error) || readText (shader) != "first") {
	return fail ("a shader was not saved " + error.toStdString ());
    }

    std::ofstream (shader) << "by another editor";
    window.selectObject (layer);
    window.renameSelected ("two");

    if (!window.save (&error) || readText (shader) != "by another editor"
	|| window.projectFileText ("shaders/effects/mine.frag") != "by another editor") {
	return fail ("a file that was changed outside is written over: " + readText (shader));
    }

    const std::string saved = readText (folder / "scene.json");

    std::ofstream (folder / "scene.json") << saved << "\n";
    window.renameSelected ("three");
    window.setAutosave (true);

    if (window.autosaveNow () || window.save (&error) || readText (folder / "scene.json") != saved + "\n"
	|| !window.hasUnsavedChanges ()) {
	return fail ("a scene that was changed outside is written over");
    }

    window.setAutosave (false);

    if (!window.saveAs (root / "shared copy", &error)
	|| readText (root / "shared copy" / "scene.json").find ("three") == std::string::npos
	|| readText (folder / "scene.json") != saved + "\n") {
	return fail ("Save As beside a scene that was changed outside: " + error.toStdString ());
    }

    window.renameSelected ("four");
    std::ofstream (root / "shared copy" / "scene.json") << "{}";
    window.takeOverDisk ();

    if (!window.save (&error)) {
	return fail ("a scene that may be written over is not: " + error.toStdString ());
    }

    // the scene is written before the file that fails, the next save must not take it for somebody else's
    const std::filesystem::path project = root / "shared copy" / "project.json";

    window.renameSelected ("five");
    window.setProjectTitle ("Shared again");
    std::filesystem::remove (project);
    std::filesystem::create_directory (project);

    if (window.save (&error)) {
	return fail ("a project.json that cannot be written is no failure");
    }

    std::filesystem::remove (project);

    if (!window.save (&error)) {
	return fail ("a save after one that failed: " + error.toStdString ());
    }

    if (!window.newWallpaper ("Cleaned", 640, 360, &error)) {
	return fail (error.toStdString ());
    }

    const std::filesystem::path cleaned = *window.folder ();
    const std::filesystem::path picture = root / "leaf.png";
    const auto unused = [&cleaned] {
	QStringList files;

	for (const std::string& file : WallpaperEngine::Editor::unusedAssets (cleaned)) {
	    files << QString::fromStdString (file);
	}

	return files;
    };
    const auto remove = [] (const QString& path) { return QFile::remove (path); };
    QImage leaf (16, 16, QImage::Format_RGBA8888);

    leaf.fill (Qt::green);
    leaf.save (QString::fromStdString (picture.string ()));

    const int imported = window.importImage (
	QString::fromStdString (picture.string ()), "leaf", WallpaperEngine::Editor::importedImageOptions (), false,
	&error
    );

    window.selectObject (imported);

    const bool stored = window.save (&error);

    window.removeSelected ();

    const bool emptied = window.save (&error);
    const QStringList files = unused ();
    const QStringList stayed = window.cleanFiles (files, remove);
    const bool left = std::filesystem::exists (cleaned / "materials" / "leaf.tex");

    if (imported < 0 || !stored || !emptied || files.isEmpty () || !stayed.isEmpty () || left
	|| window.hasUnsavedChanges ()) {
	return fail ("Clean Project: " + files.join (", ").toStdString () + " " + error.toStdString ());
    }

    for (qsizetype i = 0; i <= files.size (); i++) {
	window.undo ();
    }

    if (!window.save (&error) || !unused ().isEmpty () || !std::filesystem::exists (cleaned / "materials/leaf.tex")) {
	return fail ("Undo after Clean Project leaves files out " + error.toStdString ());
    }

    for (qsizetype i = 0; i <= files.size (); i++) {
	window.redo ();
    }

    if (!window.save (&error) || std::filesystem::exists (cleaned / "materials" / "leaf.tex")) {
	return fail ("Redo of Clean Project leaves files behind " + error.toStdString ());
    }

    // the project.json of a page is written by hand as well
    const std::filesystem::path page = root / "page" / "index.html";

    std::filesystem::create_directories (page.parent_path ());
    std::ofstream (page) << "<html></html>";

    if (!window.newWebWallpaper (QString::fromStdString (page.string ()), "By editor", &error)) {
	return fail ("no page: " + error.toStdString ());
    }

    const std::filesystem::path file = *window.folder () / "project.json";
    json written = json::parse (readText (file));
    auto settings = window.videoSettings ();

    written["title"] = "By hand";
    std::ofstream (file) << written.dump ();
    settings.description = "by editor";

    const bool described = window.setVideoSettings (settings) && window.save (&error);

    written = json::parse (readText (file));

    return described && written["title"] == "By hand" && written["description"] == "by editor"
	    && window.projectTitle () == "By hand"
	? true
	: fail ("what another program wrote into a page's project.json: " + written.dump ());
}

// two projects of one title have exports of their own, and a new title keeps the Workshop item
static bool exportsKeepApart (EditorWindow& window) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    std::filesystem::path first, second;
    QString error;

    if (!window.newWallpaper ("Twin", 320, 180, &error) || !window.exportForPublishing (&first, &error)
	|| !WallpaperEngine::Editor::PublishFolder::carryItemId (first, { "815", "steam://url/x" })
	|| window.uploadedItemId () != "815") {
	return fail ("no first export: " + error.toStdString ());
    }

    window.setProjectTitle ("Twin renamed");

    if (window.uploadedItemId () != "815") {
	return fail ("a new title loses the Workshop item");
    }

    if (!window.exportForPublishing (&second, &error, true)
	|| !WallpaperEngine::Editor::PublishFolder::carryItemId (second, { "816", "steam://url/x" })) {
	return fail ("no export as a new item: " + error.toStdString ());
    }

    // both exports can fall into one tick of the file system's clock
    std::filesystem::last_write_time (
	first / "project.json", std::filesystem::last_write_time (second / "project.json") - std::chrono::seconds (1)
    );
    window.setProjectTitle ("Twin renamed again");

    if (window.uploadedItemId () != "816") {
	return fail (
	    "a new title goes back to the item before the last one: " + window.uploadedItemId ().toStdString ()
	);
    }

    if (!window.newWallpaper ("Twin", 320, 180, &error) || !window.uploadedItemId ().isEmpty ()
	|| !window.exportForPublishing (&second, &error) || second == first
	|| WallpaperEngine::Editor::PublishFolder::readItemId (second)) {
	return fail ("another project of the same title takes the item: " + second.string ());
    }

    std::filesystem::remove_all (first.parent_path ());

    return true;
}

// Delete, Copy and Paste with the timeline in use are for its keys, an arrow moves a group once
static bool keysGoWhereTheyShould (EditorWindow& window) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    const auto overrides = [] (QWidget* widget, int key, Qt::KeyboardModifiers modifiers) {
	QKeyEvent event (QEvent::ShortcutOverride, key, modifiers);

	event.ignore ();
	QApplication::sendEvent (widget, &event);

	return event.isAccepted ();
    };

    if (!overrides (window.globalTimeline (), Qt::Key_Delete, Qt::NoModifier)
	|| !overrides (window.globalTimeline (), Qt::Key_C, Qt::ControlModifier)
	|| overrides (window.globalTimeline (), Qt::Key_Z, Qt::ControlModifier)) {
	return fail ("the keys of the timeline");
    }

    auto& scene = window.project ()->scene ();
    const auto x = [&scene] (int id) {
	return PropertyEditors::vectorField (*scene.object (id), "origin").value_or (std::vector<double> { -1.0 })[0];
    };
    const int parent = window.addSolid ("parent", 50, 50);
    const int child = window.addSolid ("child", 50, 50);
    const int locked = window.addSolid ("locked", 50, 50);

    window.attachToParent (child, parent);
    window.toggleLayerLock (locked);

    const double before = x (parent);
    const double inside = x (child);
    const double fixed = x (locked);

    window.selectLayers ({ parent, child, locked });
    window.nudgeSelected (7.0, 0.0);

    if (std::abs (x (parent) - before - 7.0) > 1e-6 || std::abs (x (child) - inside) > 1e-6
	|| std::abs (x (locked) - fixed) > 1e-6 || window.selectedLayerIds ().size () != 3) {
	return fail ("a nudged group");
    }

    return true;
}

static bool typedAndSavedWorks (EditorWindow& window, const std::filesystem::path& root) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    const auto sceneOf = [] (const std::filesystem::path& folder) { return readText (folder / "scene.json"); };
    QString error;

    if (!window.newWallpaper ("Kept", 640, 360, &error)) {
	return fail (error.toStdString ());
    }

    window.addText ("words");
    window.renameSelected ("before");

    const std::filesystem::path first = *window.folder ();
    const auto actions = window.findChildren<QAction*> ();
    const auto save = std::ranges::find (actions, QString ("Save"), &QAction::text);

    if (!window.save (&error) || save == actions.end ()) {
	return fail ("nothing to save with " + error.toStdString ());
    }

    window.show ();

    const bool focused = takesFocus (window);
    QPointer<QLineEdit> name;

    for (auto* form : window.findChildren<PropertyForm*> ()) {
	for (auto* field : form->findChildren<QLineEdit*> ()) {
	    if (field->text () == "before") {
		name = field;
	    }
	}
    }

    if (name == nullptr) {
	return fail ("no field for the name");
    }

    name->setFocus ();
    name->selectAll ();

    QKeyEvent key (QEvent::KeyPress, Qt::Key_Z, Qt::NoModifier, "z");

    QApplication::sendEvent (name, &key);
    (*save)->trigger ();

    if (focused && (sceneOf (first).find ("\"z\"") == std::string::npos || window.hasUnsavedChanges ())) {
	return fail ("what is typed when Save comes is not in the file");
    }

    // an undo leaves the focus in the field, which shows the value of now all the same
    window.undo ();

    const bool followed = !focused || (name != nullptr && name->text () == "before");

    window.redo ();

    if (focused && name != nullptr) {
	QApplication::sendEvent (name, &key);
	window.undo ();
    }

    if (!followed || (focused && (name == nullptr || name->text () != "z"))) {
	return fail ("the field with the focus after an undo: " + (name ? name->text ().toStdString () : "gone"));
    }

    // Save As: the project it is made from stays as it was saved
    const std::string saved = sceneOf (first);

    window.addSolid ("only in the copy", 50, 50);

    if (!window.saveAs (root / "copy", &error) || sceneOf (first) != saved
	|| sceneOf (root / "copy").find ("only in the copy") == std::string::npos || window.hasUnsavedChanges ()
	|| *window.folder () != root / "copy") {
	return fail ("Save As " + error.toStdString ());
    }

    return true;
}

static bool bindingsAndUndoWork (EditorWindow& window) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    auto& scene = window.project ()->scene ();
    const int text = window.addText ("words");
    const json bound { { "script", "s" }, { "value", "words" } };

    scene.setProperty (text, "text", bound);
    scene.setProperty (text, "visible", { { "script", "v" }, { "value", true } });
    window.selectObject (text);
    window.formValue ("text", "other");
    window.setVisible (text, false);

    const json* changed = scene.object (text);

    if (changed == nullptr || (*changed)["text"] != json { { "script", "s" }, { "value", "other" } }
	|| (*changed)["visible"] != json { { "script", "v" }, { "value", false } }) {
	return fail ("a new value took the script: " + (changed != nullptr ? changed->dump () : std::string ()));
    }

    if (window.setPropertyValue ("id", 4711) || window.editProperty ("id", "4711") || scene.object (text) == nullptr) {
	return fail ("a layer got another id");
    }

    const int source = window.addSolid ("source", 70, 80);

    window.setPropertyValue ("origin", "123.00000 45.00000 0.00000");
    window.setPropertyValue ("perspective", true);

    const int target = window.addSolid ("target", 10, 10);
    const json before = *scene.object (target);

    window.selectObject (source);
    window.copyProperties ();
    window.selectObject (target);
    window.pasteProperties ();
    window.undo ();

    return *scene.object (target) == before ? true : fail ("one Undo leaves pasted properties");
}

static bool projectFilesStay (EditorWindow& window, const std::filesystem::path& root) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    const QString picture = QString::fromStdString ((root / "leaf.png").string ());
    const QString exported = QString::fromStdString ((root / "exported.png").string ());
    QImage drawn (32, 32, QImage::Format_RGBA8888);
    QString error;

    drawn.fill (QColor (10, 200, 90, 0));

    for (int at = 0; at < 24 * 28; at++) {
	drawn.setPixelColor (4 + at % 24, 2 + at / 24, QColor (10, 200, 90, 255));
    }

    drawn.save (picture);

    const int layer = window.addImageFile (picture, &error);
    const std::string texture = "materials/" + window.layerTextureNameOf (layer).toStdString () + ".tex";
    const std::string before = window.projectFileText (texture);

    drawn.fill (Qt::red);
    drawn.save (picture);

    if (layer < 0 || window.importTexture (picture, &error).isEmpty () || window.projectFileText (texture) != before) {
	return fail ("a texture of the same name took the layer's " + error.toStdString ());
    }

    // the colour under see-through pixels is part of the picture
    window.retargetTexture (QString::fromStdString (texture), [] (auto& options) {
	options.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
	options.bleedTransparent = false;
    });

    if (!window.exportTexturePicture (QString::fromStdString (texture), exported)
	|| QImage (exported).convertToFormat (QImage::Format_RGBA8888).constScanLine (20)[1] < 150) {
	return fail ("an exported picture lost its colours");
    }

    std::filesystem::create_directories (root / "a");
    std::filesystem::create_directories (root / "b");
    std::ofstream (root / "a" / "rain.wav") << "first";
    std::ofstream (root / "b" / "rain.wav") << "second";

    const auto soundOf = [&window] (int id) {
	const json* object = window.project ()->scene ().object (id);

	return object != nullptr ? window.projectFileText ((*object)["sound"][0].get<std::string> ()) : std::string ();
    };
    const int one = window.addSoundFile (QString::fromStdString ((root / "a" / "rain.wav").string ()), &error);
    const int two = window.addSoundFile (QString::fromStdString ((root / "b" / "rain.wav").string ()), &error);

    if (soundOf (one) != "first" || soundOf (two) != "second") {
	return fail ("two sounds of one name: " + soundOf (one) + ", " + soundOf (two));
    }

    // a puppet's own copy of its texture shows that texture
    auto settings = Editor::PuppetWarpDialog::defaultSettings (32, 32);

    settings.joints = { { 16.0f, 26.0f }, { 16.0f, 6.0f } };
    settings.parents = { -1, 0 };

    if (!window.applyPuppetWarp (layer, settings, &error)) {
	return fail ("no puppet: " + error.toStdString ());
    }

    const std::string puppet = window.puppetModelOf (layer)["puppet"].get<std::string> ();
    const std::string shared = window.projectFileText (puppet);
    const bool copied = window.duplicateLayerTexture (layer, &error);
    const json model = window.puppetModelOf (layer);
    const std::string own = stringField (model, "puppet");

    if (!copied || own == puppet || window.projectFileText (puppet) != shared
	|| window.projectFileText (own).find (stringField (model, "material").substr (0, 14)) == std::string::npos
	|| window.projectFileText (own) == shared) {
	return fail ("a puppet with its own texture: " + own + " " + error.toStdString ());
    }

    return true;
}

static bool earlierExportStays (EditorWindow& window) {
    const auto fail = [] (const std::string& what) {
	std::cerr << "smoke: kept work: " << what << std::endl;

	return false;
    };
    std::filesystem::path folder;
    QString error;

    if (!window.exportForPublishing (&folder, &error)
	|| !WallpaperEngine::Editor::PublishFolder::carryItemId (folder, { "4711", "steam://url/x" })) {
	return fail ("no export: " + error.toStdString ());
    }

    const std::filesystem::path locked = *window.folder () / "materials" / "locked.bin";

    std::ofstream (locked) << "x";
    std::filesystem::permissions (locked, std::filesystem::perms::none);

    // nothing is locked for root
    if (!std::ifstream (locked).is_open ()) {
	if (window.exportForPublishing (&folder, &error) || !std::filesystem::exists (folder / "scene.pkg")
	    || window.uploadedItemId () != "4711") {
	    return fail ("an export that failed took the one before");
	}
    }

    std::filesystem::remove (locked);

    if (!window.exportForPublishing (&folder, &error) || window.uploadedItemId () != "4711"
	|| std::distance (
	       std::filesystem::directory_iterator (folder.parent_path ()), std::filesystem::directory_iterator ()
	   ) != 1) {
	return fail ("the next export: " + error.toStdString ());
    }

    return true;
}

static bool effectsTravelWork (EditorWindow& window) {
    QString error;

    if (window.assetsFolder ().isEmpty ()) {
	return true;
    }

    window.addSolid ("carrier", 50, 50);

    const QString made = window.createEffect ("tint", "Traveller", &error);

    window.writeShader ("materials/masks/here.tex", "a mask");

    const int effect = made.isEmpty () ? -1 : window.addEffect (made, &error);
    const bool copied = window.setEffectTexture (effect, 0, 1, "masks/here") && window.copyEffectAt (0);

    if (!copied || !window.save (&error) || !window.newWallpaper ("Elsewhere", 320, 180, &error)) {
	std::cerr << "smoke: kept work: no effect to copy: " << error.toStdString () << std::endl;

	return false;
    }

    const int layer = window.addSolid ("target", 50, 50);

    if (!window.pasteEffect () || window.customEffects () != std::vector<std::string> { made.toStdString () }
	|| window.projectFileText ("materials/masks/here.tex") != "a mask") {
	std::cerr << "smoke: kept work: an effect came into another wallpaper without its files" << std::endl;

	return false;
    }

    window.undo ();

    return window.customEffects ().empty () && !window.project ()->scene ().object (layer)->contains ("effects");
}

static bool fieldsStoreEntriesOnly () {
    const json object { { "id", 1 }, { "origin", "1.123456789 2 3" }, { "brightness", 0.123456789 } };
    PropertyForm form;
    QStringList stored;

    QObject::connect (&form, &PropertyForm::valueChanged, [&stored] (const QString& key, const json& value) {
	stored << key + "=" + QString::fromStdString (value.dump ());
    });
    form.setObject (1, &object, nullptr);

    const auto fields = form.findChildren<QLineEdit*> ();
    const auto first = std::ranges::find (fields, QString ("1.12346"), &QLineEdit::text);

    for (QLineEdit* field : fields) {
	emit field->editingFinished ();
    }

    if (first == fields.end () || !stored.isEmpty ()) {
	std::cerr << "smoke: a field that was only left stores " << stored.join (", ").toStdString () << std::endl;

	return false;
    }

    (*first)->setText ("no number");
    emit (*first)->editingFinished ();

    const bool back = (*first)->text () == "1.12346" && stored.isEmpty ();

    (*first)->setText ("5");
    emit (*first)->editingFinished ();
    emit (*first)->editingFinished ();

    if (!back || stored != QStringList { "origin=\"5.00000 2.00000 3.00000\"" }) {
	std::cerr << "smoke: a field stores " << stored.join (", ").toStdString () << ", back " << back << std::endl;

	return false;
    }

    // the other two show rounded degrees
    const json turned { { "id", 2 }, { "angles", "0.10000 0.70000 0.00000" } };

    stored.clear ();
    form.setObject (2, &turned, nullptr);

    for (QLineEdit* field : form.findChildren<QLineEdit*> ()) {
	if (field->text () == "40.107") {
	    field->setText ("90");
	    emit field->editingFinished ();
	}
    }

    if (stored != QStringList { "angles=\"0.10000 1.57080 0.00000\"" }) {
	std::cerr << "smoke: an angle beside the one that was typed: " << stored.join (", ").toStdString ()
		  << std::endl;

	return false;
    }

    return true;
}

static bool titleFollowsLayer () {
    json layer { { "id", 1 }, { "origin", "0 0 0" }, { "visible", true }, { "locktransforms", false } };
    PropertyForm form;
    int told = 0;

    QObject::connect (&form, &PropertyForm::visibleToggled, [&told] { told++; });
    QObject::connect (&form, &PropertyForm::valueChanged, [&told] { told++; });
    form.setObject (1, &layer, nullptr);
    layer["visible"] = false;
    layer["locktransforms"] = true;
    form.setObject (1, &layer, nullptr);

    const auto* eye = form.findChild<QToolButton*> ("layerEye");
    const auto* lock = form.findChild<QToolButton*> ("layerLock");

    if (eye == nullptr || lock == nullptr || eye->isChecked () || !lock->isChecked () || !form.locked () || told != 0) {
	std::cerr << "smoke: the form's eye and lock stay as they were, told " << told << std::endl;

	return false;
    }

    return true;
}

static bool controlPointsHaveNumbers () {
    ParticleEditorDialog dialog (json { { "controlpoint", { { { "id", 0 } }, { { "id", 2 } } } } }, "points");

    dialog.addElement ("controlpoint", "");
    dialog.duplicateElement ();

    const json made = dialog.particle ();
    std::vector<int> ids;

    for (const json& point : made["controlpoint"]) {
	ids.push_back (WallpaperEngine::Editor::intField (point, "id", -1));
    }

    if (ids != std::vector { 0, 2, 1, 3 }) {
	std::cerr << "smoke: the control points are " << made.dump () << std::endl;

	return false;
    }

    return true;
}

static bool returnStays () {
    ModelEditorDialog::Input input;

    input.animations = { { "run", 1, 10, 30.0, {}, {} } };

    ModelEditorDialog dialog (input);
    int closed = 0;

    QObject::connect (&dialog, &QDialog::finished, [&closed] { closed++; });
    dialog.show ();

    for (QWidget* field : { static_cast<QWidget*> (dialog.findChild<QSpinBox*> ()),
			    static_cast<QWidget*> (dialog.findChild<QLineEdit*> ()) }) {
	QKeyEvent press (QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, "\r");

	QApplication::sendEvent (field, &press);
    }

    if (closed != 0 || !dialog.isVisible ()) {
	std::cerr << "smoke: Return closes the model editor" << std::endl;

	return false;
    }

    return true;
}

static bool vectorIsEdited () {
    size_t shown = 0;

    QTimer::singleShot (0, qApp, [&shown] {
	auto* window = QApplication::activeModalWidget ();

	if (window == nullptr) {
	    return;
	}

	for (auto* box : window->findChildren<QDoubleSpinBox*> ()) {
	    shown += box->isVisible () ? 1 : 0;
	    box->setValue (5.0);
	}

	window->findChild<QDialogButtonBox*> ()->button (QDialogButtonBox::Ok)->click ();
    });

    const auto made = PropertyEditors::edit (nullptr, "origin", json ("1 2 3"));

    if (shown != 3 || !made || *made != "5.00000 5.00000 5.00000") {
	std::cerr << "smoke: the window of a vector shows " << shown << " numbers" << std::endl;

	return false;
    }

    return true;
}

static bool formFollowsLayer (EditorWindow& window, const std::filesystem::path& root) {
    bool good = true;
    const auto expect = [&good] (bool held, const std::string& what) {
	if (!held) {
	    std::cerr << "smoke: the form follows its layer: " << what << std::endl;
	    good = false;
	}
    };
    auto& scene = window.project ()->scene ();
    const auto rowOf = [&window] (const QString& key) -> QWidget* {
	for (auto* one : window.findChildren<PropertyForm*> ()) {
	    for (auto* row : one->findChildren<QWidget*> ()) {
		if (row->property ("rowKey").toString () == key && !row->isHidden ()) {
		    return row;
		}
	    }
	}

	return nullptr;
    };
    const auto settle = [] {
	QCoreApplication::processEvents ();
	QCoreApplication::sendPostedEvents (nullptr, QEvent::DeferredDelete);
    };
    QString error;

    // a slider of a value the layer has not stored yet, one drag is one step
    const int solid = window.addSolid ("slid", 50, 50);

    settle ();

    QWidget* row = rowOf ("alpha");
    QPointer<QSlider> slider = row != nullptr ? row->findChild<QSlider*> () : nullptr;
    const size_t depth = scene.undoDepth ();

    if (slider != nullptr) {
	slider->setSliderDown (true);

	for (const int place : { 900, 700, 400 }) {
	    if (slider != nullptr && !slider->isHidden () && !rowOf ("alpha")->isHidden ()) {
		slider->setValue (place);
		settle ();
	    }
	}

	expect (slider != nullptr, "the slider goes while it is dragged");

	if (slider != nullptr) {
	    slider->setSliderDown (false);
	}
    }

    settle ();
    expect (
	numberField (*scene.object (solid), "alpha", 1.0) == 0.4, "a drag ends at " + scene.object (solid)->dump ()
    );
    if (scene.undoDepth () > depth) {
	window.undo ();
    }

    expect (scene.undoDepth () == depth, "one Undo leaves a part of a drag");

    // what is not stored can be bound too
    settle ();
    row = rowOf ("alpha");

    for (auto* cog : row != nullptr ? row->findChildren<QToolButton*> () : QList<QToolButton*> {}) {
	if (cog->menu () != nullptr) {
	    emit cog->menu ()->aboutToShow ();
	    expect (!cog->menu ()->actions ().isEmpty (), "a value that is not stored cannot be bound");
	}
    }

    QImage drawn (32, 32, QImage::Format_RGBA8888);

    drawn.fill (Qt::red);
    drawn.save (QString::fromStdString ((root / "corner.png").string ()));

    const int picture = window.addImageFile (QString::fromStdString ((root / "corner.png").string ()), &error);
    const std::string size = stringField (*scene.object (picture), "size");

    window.resizeObject (picture, 2.0);
    expect (
	stringField (*scene.object (picture), "size") == size
	    && stringField (*scene.object (picture), "scale").starts_with ("2.0"),
	"a picture takes its size from its texture: " + scene.object (picture)->dump ()
    );

    const int sound = window.addSoundFile (QString::fromStdString ((root / "a" / "rain.wav").string ()), &error);

    std::ofstream (root / "a" / "wind.wav") << "third";
    window.addFileToSelectedSound (QString::fromStdString ((root / "a" / "wind.wav").string ()), &error);
    settle ();

    int listed = -1;

    for (auto* list : window.findChildren<QListWidget*> ()) {
	if (list->count () > 0 && list->item (0)->text ().startsWith ("sounds/")) {
	    listed = list->count ();
	}
    }

    expect (sound >= 0 && listed == 2, "sound files listed: " + std::to_string (listed));

    window.addParticles ("first");
    window.setPropertyValue ("particle", "particles/other.json");
    settle ();

    bool named = false;

    for (const auto* label : window.findChildren<QLabel*> ()) {
	named = named || label->text () == "particles/other.json";
    }

    expect (named, "another particle file is not shown");
    window.addCamera ();
    window.setCameraPaths (window.cameraPaths (true));
    settle ();
    listed = 0;

    for (auto* list : window.findChildren<QListWidget*> ()) {
	listed += list->count () == 1 && list->item (0)->text () == "Path 1" ? 1 : 0;
    }

    expect (listed == 1, "a camera's new path is not listed");

    // the number of a path that is gone is nobody else's while a layer follows it
    const int follower = window.addSolid ("follower", 50, 50);
    const int path = window.addPath ();

    window.selectObject (follower);
    window.setPropertyValue ("pathsource", path);
    window.selectObject (path);
    window.removeSelected ();

    expect (window.addPath () != path, "a new path takes the followers of a deleted one");

    window.showTabs (-1, 3);
    window.globalTimeline ()->setFrame (12);
    expect (!window.previewedTimeline ().isEmpty (), "no playhead");
    expect (window.newWallpaper ("After", 320, 180, &error), error.toStdString ());
    expect (
	window.previewedTimeline ().isEmpty () && window.globalTimeline ()->frame () == 0,
	"the next project is held at " + window.previewedTimeline ().toStdString ()
    );
    window.showTabs (-1, 0);

    return good;
}

// what lies under a place of the viewport is what the engine drew there, and a stroke goes to the pixel it is made on
static bool boxesMatchPicture (EditorWindow& window, const std::filesystem::path& root) {
    if (!window.previewProblem ().isEmpty ()) {
	return true;
    }

    QString error;
    QImage halves (64, 32, QImage::Format_RGBA8888);

    halves.fill (Qt::blue);

    for (int y = 0; y < halves.height (); y++) {
	for (int x = 0; x < halves.width () / 2; x++) {
	    halves.setPixelColor (x, y, Qt::red);
	}
    }

    halves.save (QString::fromStdString ((root / "halves.png").string ()));

    if (!window.newWallpaper ("Boxes", 320, 180, &error)) {
	std::cerr << "smoke: no wallpaper for the boxes: " << error.toStdString () << std::endl;

	return false;
    }

    const int id = window.addImageFile (QString::fromStdString ((root / "halves.png").string ()), &error);
    auto& scene = window.project ()->scene ();

    window.show ();

    for (const auto& [alignment, scale, turn] :
	 { std::tuple { "center", "-1.5 1 1", 0.5 }, std::tuple { "left", "1 1 1", 0.0 },
	   std::tuple { "topright", "1.5 -1 1", 0.5 }, std::tuple { "bottom", "-1 1 1", -0.7 } }) {
	QImage seen;

	scene.setProperty (id, "alignment", alignment);
	scene.setProperty (id, "scale", scale);
	scene.setProperty (id, "angles", PropertyEditors::formatVector ({ 0.0, 0.0, turn }));
	window.selectObject (id);

	if (!window.renderPreviewNow (&seen, &error) || seen.isNull ()) {
	    std::cerr << "smoke: no picture of the boxes: " << error.toStdString () << std::endl;

	    return false;
	}

	auto painter = std::make_unique<MaskPaintDialog> (
	    halves, QImage (), MaskPaintDialog::Kind::Grey, QSize (128, 128), &window, true
	);
	MaskPaintDialog* raw = painter.get ();
	int drawn = 0;
	int elsewhere = 0;
	int otherHalf = 0;

	if (!window.paintOverPreview (std::move (painter), id, [] (const QImage&) { })) {
	    std::cerr << "smoke: the picture of a layer cannot be painted" << std::endl;

	    return false;
	}

	for (int y = 2; y < seen.height (); y += 4) {
	    for (int x = 2; x < seen.width (); x += 4) {
		const QPointF at ((x + 0.5) * 320.0 / seen.width (), 180.0 - (y + 0.5) * 180.0 / seen.height ());
		const QColor colour = seen.pixelColor (x, y);
		const bool red = colour.red () > 200 && colour.blue () < 50;
		const bool blue = colour.blue () > 200 && colour.red () < 50;
		const bool hit = !window.layersUnder (at).empty ();

		drawn += red || blue ? 1 : 0;
		elsewhere += (red || blue) != hit ? 1 : 0;

		if (const auto place = window.viewport ()->maskFraction (window.viewport ()->toWidget (at));
		    red || blue) {
		    otherHalf += !place || (place->x () < 0.5) != red ? 1 : 0;
		}
	    }
	}

	raw->reject ();

	// a few places are on an edge
	if (drawn < 50 || elsewhere > drawn / 8 || otherHalf > drawn / 8) {
	    std::cerr << "smoke: the box of a picture aligned " << alignment << ", scale " << scale << ": " << drawn
		      << " places, " << elsewhere << " beside it, " << otherHalf << " in the other half" << std::endl;

	    return false;
	}
    }

    window.hide ();

    return true;
}

static bool wheelScrollsOnly () {
    QScrollArea area;
    auto* slider = new QSlider (Qt::Horizontal);
    QSlider alone (Qt::Horizontal);

    slider->setValue (50);
    alone.setValue (50);
    area.setWidget (slider);

    for (QSlider* one : { slider, &alone }) {
	QWheelEvent wheel (
	    QPointF (5, 5), one->mapToGlobal (QPointF (5, 5)), {}, { 0, 120 }, Qt::NoButton, Qt::NoModifier,
	    Qt::NoScrollPhase, false
	);

	QApplication::sendEvent (one, &wheel);
    }

    if (slider->value () != 50 || alone.value () == 50) {
	std::cerr << "smoke: the wheel over a panel's slider: " << slider->value () << ", " << alone.value ()
		  << std::endl;

	return false;
    }

    return true;
}

static bool checkKeptWork (const EditorWindow& window) {
    const QTemporaryDir temp;
    const std::filesystem::path root = temp.path ().toStdString ();
    EditorWindow own;

    own.setAssets (window.assetsFolder ());
    own.setEngine (window.previewEngine ());
    own.setWorkspace (root / "workspace");

    if (!foreignChangesStay (own, root) || !exportsKeepApart (own) || !keysGoWhereTheyShould (own)
	|| !typedAndSavedWorks (own, root) || !bindingsAndUndoWork (own) || !projectFilesStay (own, root)
	|| !earlierExportStays (own) || !fieldsStoreEntriesOnly () || !titleFollowsLayer ()
	|| !controlPointsHaveNumbers () || !returnStays () || !vectorIsEdited () || !wheelScrollsOnly ()) {
	return false;
    }

    if (!formFollowsLayer (own, root) || !boxesMatchPicture (own, root) || !effectsTravelWork (own)) {
	return false;
    }

    QImage drawn;
    QString error;

    if (own.renderPreviewNow (&drawn, &error)
	&& (own.previewPicture ().isNull () || !own.newWallpaper ("Next", 320, 180, &error)
	    || !own.previewPicture ().isNull ())) {
	std::cerr << "smoke: kept work: the next project starts with the picture of the one before" << std::endl;

	return false;
    }

    std::cout << "kept work: typed values, Save As, bindings, files of one name, earlier exports, wheel" << std::endl;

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
    // its files have fixed names: a folder of its own for two runs at a time, gone after the window that still uses it
    static const QTemporaryDir scratch;

    qputenv ("TMPDIR", scratch.path ().toUtf8 ());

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
	&& checkApplyWallpaper (window) && viewportMouseWorks () && severalLayersWork () && check3dViewKeys ()
	&& checkLayerTextures (window) && checkMaskBrushes (window) && checkKeptWork (window)
	&& checkLayoutsAndSaving (window);
}
}
