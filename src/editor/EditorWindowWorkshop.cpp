#include "EditorWindow.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>

#include "EditorHelpers.h"
#include "ExportVideoDialog.h"
#include "PreviewRenderer.h"
#include "PropertyEditors.h"
#include "ShareAssetsDialog.h"
#include "ViewportWidget.h"
#include "WallpaperEngine/Editor/AssetJson.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/ProjectStorage.h"

#include <QColor>
#include <QImage>

using WallpaperEngine::Editor::readText;
using WallpaperEngine::Editor::stringField;

namespace Editor {
using json = nlohmann::json;
namespace AssetPack = WallpaperEngine::Editor::AssetPack;
namespace fs = std::filesystem;

namespace {
    QString settingsKey (const char* name) { return QString ("workshop/") + name; }
}

bool EditorWindow::cameraPreviewOn () const { return sceneFlag ("camerapreview"); }

bool EditorWindow::setCameraPreview (bool on) {
    if (m_project == nullptr) {
	return false;
    }

    if (cameraPreviewOn () != on && !setSceneValue ("general", "camerapreview", on)) {
	return false;
    }

    if (m_cameraPreviewAction != nullptr) {
	m_cameraPreviewAction->setChecked (on);
    }

    updateViewportMode ();

    return true;
}

void EditorWindow::updateViewportMode () {
    if (m_viewport != nullptr) {
	m_viewport->setPointOfView (m_pointOfView >= 0 || cameraPreviewOn ());
    }
}

void EditorWindow::applyPreviewMode () {
    m_preview->setCameraPreview (previewThroughCamera ());
    useLocalStorage (*m_preview);
    m_preview->setMarks (true, m_project != nullptr && scenePerspective () && m_gridAction->isChecked ());
    updateViewportMode ();
}

void EditorWindow::useLocalStorage (PreviewRenderer& renderer) const {
    if (m_folder) {
	renderer.setLocalStorage (
	    localStorageFolder (),
	    QString::fromStdString (WallpaperEngine::Editor::ProjectStorage::identityFor (*m_folder))
	);
    } else {
	renderer.setLocalStorage ({}, {});
    }
}

QImage EditorWindow::wallpaperPicture () {
    const bool marked = m_project != nullptr && !isWebProject ()
	&& ((scenePerspective () && m_gridAction->isChecked ())
	    || m_project->scene ().root ().dump ().find ("editorDraw") != std::string::npos);

    if (!marked || previewPicture ().isNull ()) {
	return previewPicture ();
    }

    // one picture by an engine of its own, the preview goes on
    PreviewRenderer renderer;
    QEventLoop loop;
    QTimer limit;
    QImage taken;

    renderer.setEngine (m_preview->engine ());
    renderer.setAssets (m_assets);
    renderer.setDelayFrames (std::max (30, m_preview->delayFrames ()));
    renderer.setProperties (m_preview->properties ());
    renderer.setCameraPreview (previewThroughCamera ());
    renderer.setViewShift (m_preview->viewShift ());
    renderer.setMarks (false, false);
    useLocalStorage (renderer);
    connect (&renderer, &PreviewRenderer::rendered, &loop, [&] (const QImage& picture) {
	taken = picture;
	loop.quit ();
    });
    connect (&renderer, &PreviewRenderer::failed, &loop, &QEventLoop::quit);
    connect (&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
    limit.setSingleShot (true);
    limit.start (30000);
    renderer.render (*m_project, m_folder, previewSize ());

    // the project must not be closed or changed below the caller
    if (renderer.busy ()) {
	loop.exec (QEventLoop::ExcludeUserInputEvents);
    }

    renderer.stop ();

    return taken;
}

QString EditorWindow::localStorageFolder () const {
    if (!m_folder) {
	return {};
    }

    return QString::fromStdString (
	WallpaperEngine::Editor::ProjectStorage::folderFor (
	    fs::path ((dataRoot () + "/editor-storage").toStdString ()), *m_folder
	)
	    .string ()
    );
}

bool EditorWindow::hasLocalStorage () const {
    const QString folder = localStorageFolder ();

    return !folder.isEmpty () && WallpaperEngine::Editor::ProjectStorage::hasData (folder.toStdString ());
}

int EditorWindow::cleanLocalStorage () {
    const QString folder = localStorageFolder ();

    if (folder.isEmpty ()) {
	return 0;
    }

    const bool live = m_preview->live ();

    m_preview->stop ();

    const int removed = WallpaperEngine::Editor::ProjectStorage::clean (folder.toStdString ());

    if (live || removed > 0) {
	refreshPreview ();
    }

    return removed;
}

void EditorWindow::exportVideo () {
    if (m_project == nullptr || m_video) {
	return;
    }

    if (const QString missing = m_preview->problem (); !missing.isEmpty ()) {
	QMessageBox::information (this, "Export", "The scene is drawn by the engine: " + missing);

	return;
    }

    m_previewTimer->stop ();
    applyPreviewMode ();

    ExportVideoDialog dialog (
	m_preview,
	[this] (QSize size, const QString& directory, int count, int fps) {
	    m_preview->renderSequence (*m_project, m_folder, size, directory, count, fps);
	},
	sceneSize (), this
    );

    dialog.exec ();

    if (dialog.succeeded ()) {
	statusBar ()->showMessage (dialog.message (), 10000);
    }

    refreshPreview ();
}

bool EditorWindow::exportVideoTo (
    const WallpaperEngine::Editor::VideoExport::Settings& settings, const QString& output, QString* message
) {
    if (m_project == nullptr) {
	return false;
    }

    applyPreviewMode ();

    ExportVideoDialog dialog (
	m_preview,
	[this] (QSize size, const QString& directory, int count, int fps) {
	    m_preview->renderSequence (*m_project, m_folder, size, directory, count, fps);
	},
	sceneSize (), this
    );
    QEventLoop loop;
    QTimer limit;

    limit.setSingleShot (true);
    connect (&limit, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect (&dialog, &ExportVideoDialog::finished, &loop, &QEventLoop::quit);
    dialog.setSettings (settings);
    limit.start (10 * 60 * 1000);
    dialog.run (output);

    if (!dialog.succeeded () && dialog.message ().isEmpty ()) {
	loop.exec ();
    }

    if (message != nullptr) {
	*message = dialog.message ().isEmpty () ? QString ("the export did not end") : dialog.message ();
    }

    return dialog.succeeded ();
}

bool EditorWindow::assetCreationOn () {
    return editorSettings ().value (settingsKey ("assetCreation"), false).toBool ();
}

void EditorWindow::setAssetCreation (bool on) {
    editorSettings ().setValue (settingsKey ("assetCreation"), on);
    showAssetCreationEntries ();
}

void EditorWindow::showAssetCreationEntries () {
    if (m_shareAssetsAction != nullptr) {
	m_shareAssetsAction->setVisible (assetCreationOn ());
    }

    if (m_assetCreationAction != nullptr) {
	m_assetCreationAction->setChecked (assetCreationOn ());
    }
}

bool EditorWindow::startManager (const QStringList& arguments, const QString& title, const QString& fallback) {
    const QString program = weManagerProgram ();

    if (program.isEmpty () || !QProcess::startDetached (program, arguments)) {
	QMessageBox::information (
	    this, title,
	    fallback
		+ "\n\n(we_manager was not found on the PATH, set LWE_WE_MANAGER to its program to open it from here.)"
	);

	return false;
    }

    return true;
}

bool EditorWindow::browseWorkshopAssets (const QString& kind) {
    const bool started = startManager (
	{ "--browse-assets", kind }, "Browse Assets on Workshop",
	"The assets of the Workshop are browsed in we_manager: open it, go to Workshop and filter by the Asset "
	"category. Subscribed assets appear in Add Asset."
    );

    if (started) {
	statusBar ()->showMessage (
	    "opened the Workshop's assets in we_manager; subscribed ones show up in Add Asset", 8000
	);
    }

    return started;
}

bool EditorWindow::deleteWorkshopUploads () {
    return startManager (
	{ "--delete-uploads" }, "Delete Workshop Uploads",
	"Your Workshop uploads are listed and deleted in we_manager: open it and use the Workshop page's \"Delete "
	"uploads\" button."
    );
}

bool EditorWindow::chooseUploadedWallpaper () {
    return startManager (
	{ "--choose-upload" }, "Choose From My Uploaded Wallpapers",
	"Your uploaded wallpapers are listed in we_manager (start it with --choose-upload): pick one there to open it "
	"in the editor."
    );
}

bool EditorWindow::setUploadTarget (const QString& itemId, QString* error) {
    using WallpaperEngine::Editor::PublishFolder::carryItemId;

    const std::string id = itemId.toStdString ();
    const std::string url = "steam://url/CommunityFilePage/" + id;

    if (id.empty () || id.find_first_not_of ("0123456789") != std::string::npos) {
	if (error != nullptr) {
	    *error = "not a Workshop item id: " + itemId;
	}

	return false;
    }

    if (m_project != nullptr && m_folder) {
	m_project->setProjectValue ("workshopid", id);
	m_project->setProjectValue ("workshopurl", url);

	if (!save (error)) {
	    return false;
	}

	WallpaperEngine::Editor::PublishFolder::writeUpdateMarker (*m_folder, id);

	return true;
    }

    if (m_video && m_folder) {
	WallpaperEngine::Editor::PublishFolder::writeUpdateMarker (*m_folder, id);

	if (!carryItemId (*m_folder, { id, url })) {
	    if (error != nullptr) {
		*error = "the item id could not be written into project.json";
	    }

	    return false;
	}

	return true;
    }

    if (error != nullptr) {
	*error = "there is no project open";
    }

    return false;
}

bool EditorWindow::stageProject (const fs::path& folder, QString* error) {
    std::error_code failure;

    fs::remove_all (folder, failure);
    fs::create_directories (folder, failure);

    if (m_folder) {
	for (const auto& entry : fs::directory_iterator (*m_folder, failure)) {
	    const std::string name = entry.path ().filename ().string ();

	    if (name.starts_with (".") || name == "scene.json") {
		continue;
	    }

	    fs::copy (
		entry.path (), folder / name, fs::copy_options::recursive | fs::copy_options::overwrite_existing,
		failure
	    );

	    if (failure) {
		if (error != nullptr) {
		    *error = "cannot copy " + QString::fromStdString (name) + ": "
			+ QString::fromStdString (failure.message ());
		}

		return false;
	    }
	}
    }

    std::string failed;
    const auto write = [&folder] (const std::string& name, const std::vector<uint8_t>& bytes) {
	std::error_code ignored;

	fs::create_directories ((folder / name).parent_path (), ignored);

	return WallpaperEngine::Editor::writeBytes (folder / name, bytes);
    };

    if (!m_project->applyTo (folder, failed, write)) {
	if (error != nullptr) {
	    *error = "cannot write " + QString::fromStdString (failed);
	}

	return false;
    }

    return true;
}

bool EditorWindow::writeAssetPack (const AssetPack::Request& wanted, fs::path* folder, QString* error) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "there is no scene to share from";
	}

	return false;
    }

    const fs::path workspace
	= m_workspace.empty () ? fs::path ((dataRoot () + "/editor-assets").toStdString ()) : m_workspace;
    const fs::path stage = workspace / ".assets" / ".stage";
    AssetPack::Request request = wanted;

    if (!stageProject (stage, error)) {
	return false;
    }

    request.project = stage;
    request.assets = m_assets.toStdString ();

    const fs::path out = AssetPack::folderFor (workspace, request.title);
    const auto result = AssetPack::write (m_project->scene ().root (), request, out);
    std::error_code ignored;

    fs::remove_all (stage, ignored);

    if (!result.ok) {
	if (error != nullptr) {
	    *error = QString::fromStdString (result.error);
	}

	return false;
    }

    if (folder != nullptr) {
	*folder = out;
    }

    return true;
}

static bool acceptAssetTerms (QWidget* parent, const std::function<bool ()>& rules) {
    QSettings settings = editorSettings ();

    if (!settings.value (settingsKey ("assetSharingAccepted"), false).toBool ()) {
	const auto answer = QMessageBox::question (
	    parent, "Asset Sharing Agreement",
	    "By uploading an asset to the Steam Workshop, you agree that other users may re-use and possibly re-upload "
	    "modified versions of your asset without notice to you. "
	    "Deleted assets will still persist in already created wallpapers.",
	    QMessageBox::Ok | QMessageBox::Cancel
	);

	if (answer != QMessageBox::Ok) {
	    return false;
	}

	settings.setValue (settingsKey ("assetSharingAccepted"), true);
    }

    if (!settings.value ("workshopRulesSeen", false).toBool ()) {
	if (!rules ()) {
	    return false;
	}

	settings.setValue ("workshopRulesSeen", true);
    }

    return true;
}

static QString previewFor (
    const std::optional<fs::path>& folder, const nlohmann::json* project, const QImage& viewport,
    const fs::path& scratch
) {
    if (folder && project != nullptr) {
	const std::string name = stringField (*project, "preview");

	if (!name.empty () && fs::exists (*folder / name)) {
	    return QString::fromStdString ((*folder / name).string ());
	}
    }

    if (viewport.isNull ()) {
	return {};
    }

    const QString target = QString::fromStdString ((scratch / "preview.jpg").string ());

    QDir ().mkpath (QString::fromStdString (scratch.string ()));

    return viewport.scaledToWidth (std::min (viewport.width (), 640), Qt::SmoothTransformation)
	       .convertToFormat (QImage::Format_RGB32)
	       .save (target, "JPEG", 90)
	? target
	: QString ();
}

// the folders of the effects the project carries that are not Wallpaper Engine's own, saved or not
std::set<std::string> EditorWindow::ownEffects () const {
    std::set<std::string> names;

    for (const std::string& path : m_project->filePaths ()) {
	if (path.starts_with ("effects/") && path.ends_with ("/effect.json")) {
	    names.insert (fs::path (path).parent_path ().filename ().string ());
	}
    }

    if (m_folder) {
	std::error_code ignored;

	for (const auto& entry : fs::directory_iterator (*m_folder / "effects", ignored)) {
	    names.insert (entry.path ().filename ().string ());
	}
    }

    std::erase_if (names, [this] (const std::string& name) { return !hasFile ("effects/" + name + "/effect.json"); });

    if (!m_assets.isEmpty ()) {
	for (const std::string& name : WallpaperEngine::Editor::EffectPackager::listEffects (m_assets.toStdString ())) {
	    names.erase (name);
	}
    }

    return names;
}

void EditorWindow::shareAssets () {
    if (m_project == nullptr || m_video) {
	return;
    }

    if (!acceptAssetTerms (this, [this] { return showWorkshopRules (); })) {
	return;
    }

    std::vector<ShareAssetsDialog::Layer> layers;

    for (const auto& layer : AssetPack::layers (m_project->scene ().root ())) {
	if (layer.parent < 0) {
	    layers.push_back ({ layer.id, QString::fromStdString (layer.name), QString::fromStdString (layer.kind) });
	}
    }

    std::vector<ShareAssetsDialog::Effect> effects;

    for (const std::string& name : ownEffects ()) {
	effects.push_back (
	    { QString::fromStdString (name), QString::fromStdString ("effects/" + name + "/effect.json") }
	);
    }

    const auto choice = ShareAssetsDialog::ask (this, layers, effects, projectTitle ());

    if (!choice) {
	return;
    }

    if (choice->wallpaper) {
	publishToWorkshop ();

	return;
    }

    AssetPack::Request request;

    request.title = choice->title.toStdString ();
    request.description = choice->description.toStdString ();
    request.contentRating = projectDetails ().rating.toStdString ();
    request.variants = choice->variants;

    if (choice->type == "layers") {
	request.layers = choice->layers;
    } else {
	request.effect = choice->effect.toStdString ();
    }

    handOverPack (std::move (request), "Share Assets", "The asset item is ready:");
}

void EditorWindow::handOverPack (AssetPack::Request request, const QString& title, const QString& ready) {
    const fs::path scratch
	= fs::temp_directory_path () / ("lwe-editor-preview-" + std::to_string (QCoreApplication::applicationPid ()));

    const QImage picture = wallpaperPicture ();

    request.preview = previewFor (m_folder, m_project != nullptr ? &m_project->project () : nullptr, picture, scratch)
			  .toStdString ();

    QString error;
    fs::path folder;
    const bool written = writeAssetPack (request, &folder, &error);
    std::error_code ignored;

    fs::remove_all (scratch, ignored);

    if (!written) {
	QMessageBox::warning (this, title, error);

	return;
    }

    const QString shown = QString::fromStdString (folder.string ());

    if (startManager (
	    { "--publish", shown }, title,
	    ready + "\n\n" + shown
		+ "\n\nOpen we_manager, go to Workshop, press \"Publish a wallpaper...\" and choose this folder."
	)) {
	statusBar ()->showMessage ("handed " + shown + " to we_manager", 8000);
    }
}

void EditorWindow::shareScript (const QString& source, const QString& type) {
    if (source.trimmed ().isEmpty ()) {
	return;
    }

    if (!acceptAssetTerms (this, [this] { return showWorkshopRules (); })) {
	return;
    }

    bool ok = false;
    const QString title
	= QInputDialog::getText (this, "Share Script on Workshop", "Title of the script", QLineEdit::Normal, "", &ok)
	      .trimmed ();

    if (!ok || title.isEmpty ()) {
	return;
    }

    AssetPack::Request request;

    request.title = title.toStdString ();
    request.script = source.toStdString ();
    request.scriptType = type.toStdString ();
    handOverPack (std::move (request), "Share Script", "The script item is ready:");
}

std::vector<AssetPack::Pack> EditorWindow::assetPacks () const {
    std::vector<fs::path> roots = libraryRoots ();
    const fs::path workspace
	= m_workspace.empty () ? fs::path ((dataRoot () + "/editor-assets").toStdString ()) : m_workspace;

    roots.push_back (workspace / ".assets");

    return AssetPack::find (roots);
}

std::vector<AddAssetDialog::Group> EditorWindow::assetPackGroups () const {
    std::vector<AddAssetDialog::Entry> entries;

    for (const auto& pack : assetPacks ()) {
	if (pack.kind != "assets" || pack.objects.empty ()) {
	    continue;
	}

	const QString folder = QString::fromStdString (pack.folder.string ());
	const QString picture = pack.preview.empty () ? QString () : QString::fromStdString (pack.preview.string ());
	const QString title
	    = QString::fromStdString (pack.title.empty () ? pack.folder.filename ().string () : pack.title);
	const auto top = AssetPack::topLevel (pack);

	if (pack.variants && top.size () > 1) {
	    for (const auto& layer : top) {
		entries.push_back (
		    { title + " - " + QString::fromStdString (layer.name),
		      QString ("pack:%1|%2").arg (folder).arg (layer.id),
		      {},
		      picture }
		);
	    }
	} else {
	    entries.push_back ({ title, QString ("pack:%1|").arg (folder), {}, picture });
	}
    }

    if (entries.empty ()) {
	return {};
    }

    return { { "Workshop assets", entries } };
}

void EditorWindow::addAssetPackById (const QString& id) {
    const QString rest = id.mid (5);
    const int bar = rest.lastIndexOf ('|');
    const QString folder = bar >= 0 ? rest.left (bar) : rest;
    const QString layer = bar >= 0 ? rest.mid (bar + 1) : QString ();
    const auto pack = AssetPack::read (folder.toStdString ());

    if (!pack) {
	QMessageBox::warning (this, "Add Asset", "The asset item cannot be read: " + folder);

	return;
    }

    QString error;

    if (addAssetPack (*pack, layer.isEmpty () ? std::vector<int> {} : std::vector<int> { layer.toInt () }, &error)
	    .empty ()) {
	QMessageBox::warning (this, "Add Asset", error);
    }
}

// the timeline an asset's animations were on stays in the scene it came from, a link to none leaves them still
void EditorWindow::linkToTimeline (const std::vector<int>& ids) {
    namespace Edit = WallpaperEngine::Editor::TimelineEdit;

    std::set<std::string> cameraPaths;

    for (const Edit::Track& track : allTracks ()) {
	if (std::ranges::find (ids, track.object) == ids.end () || !Edit::isGlobal (track.animation)) {
	    continue;
	}

	if (track.file.empty ()) {
	    setTrackAnimation (track.object, track.pointer, Edit::toGlobal (track.animation, ensureGlobalTimeline ()));
	} else if (cameraPaths.insert (track.file + track.pointer.substr (0, track.pointer.rfind ('/'))).second) {
	    setCameraPathScope (track, true);
	}
    }
}

std::vector<int>
EditorWindow::addAssetPack (const AssetPack::Pack& pack, const std::vector<int>& roots, QString* error) {
    if (m_project == nullptr) {
	return {};
    }

    const AssetPack::Taken taken = AssetPack::take (pack, roots);

    if (taken.objects.empty ()) {
	if (error != nullptr) {
	    *error = "the asset item holds no layers";
	}

	return {};
    }

    const WallpaperEngine::Editor::UndoStep step (m_project->scene ());
    std::vector<int> ids;
    std::map<int, int> made;
    int kept = 0;

    for (size_t i = 0; i < taken.objects.size (); i++) {
	json object = taken.objects[i];

	// the pack's own ids, `linkCopies` gives them all their new ones at once
	if (taken.parents[i] >= 0) {
	    object["parent"] = taken.oldIds[static_cast<size_t> (taken.parents[i])];
	}

	const int id = m_project->scene ().addObject (std::move (object));

	ids.push_back (id);
	made[taken.oldIds[i]] = id;

	if (i == 0) {
	    for (const auto& [name, source] : taken.files) {
		const auto bytes = WallpaperEngine::Editor::tryReadBytes (source);

		if (!bytes) {
		    continue;
		}

		if (const auto current = currentFile (name); current && *current != *bytes) {
		    kept++;

		    continue;
		}

		addCompanionFile (name, *bytes);
	    }
	}
    }

    m_project->scene ().linkCopies (made, true);
    linkToTimeline (ids);
    // a layer can come before the one it hangs on
    m_selected = ids[static_cast<size_t> (std::ranges::find (taken.parents, -1) - taken.parents.begin ())];
    rebuildObjects ();

    if (kept > 0) {
	statusBar ()->showMessage (
	    QString ("%1 files of the asset were left as they are: the project has other files of those names")
		.arg (kept),
	    8000
	);
    }

    return ids;
}

namespace {
    bool smokeFail (const std::string& what) {
	std::cerr << "smoke: workshop: " << what << std::endl;

	return false;
    }

    bool checkAssetCreation (EditorWindow& window) {
	window.setAssetCreation (true);

	if (!Editor::EditorWindow::assetCreationOn ()) {
	    return smokeFail ("Enable Asset Creation did not stick");
	}

	window.setAssetCreation (false);

	if (Editor::EditorWindow::assetCreationOn ()) {
	    return smokeFail ("Enable Asset Creation did not turn off");
	}

	return true;
    }

    bool checkCameraPreviewOption (EditorWindow& window) {
	if (window.cameraPreviewOn () || !window.setCameraPreview (true) || !window.cameraPreviewOn ()
	    || window.project ()->scene ().root ()["general"].value ("camerapreview", false) != true) {
	    return smokeFail ("Camera preview did not turn on");
	}

	window.undo ();

	if (window.cameraPreviewOn ()) {
	    return smokeFail ("undo did not take Camera preview back");
	}

	window.redo ();

	if (!window.cameraPreviewOn () || !window.previewThroughCamera ()) {
	    return smokeFail ("redo did not bring Camera preview back");
	}

	window.setCameraPreview (false);

	return true;
    }

    bool checkLocalStorage (EditorWindow& window) {
	const QString folder = window.localStorageFolder ();

	if (folder.isEmpty () || window.hasLocalStorage ()) {
	    return smokeFail ("the storage of a new project is not empty");
	}

	QDir ().mkpath (folder);

	{
	    std::ofstream store (folder.toStdString () + "/0123.bin", std::ios::binary);

	    store << "LSBK0001" << std::string (4, '\1') << "some stored text";
	}

	if (!window.hasLocalStorage () || window.cleanLocalStorage () != 1 || window.hasLocalStorage ()) {
	    return smokeFail ("Clean Local Storage did not remove the store");
	}

	return true;
    }

    bool checkAssetItemWrite (EditorWindow& window, int parent, fs::path& folder) {
	QString error;
	AssetPack::Request request;

	request.title = "Shop pack";
	request.description = "from the smoke check";
	request.layers = { parent };
	request.variants = false;

	if (!window.writeAssetPack (request, &folder, &error)) {
	    return smokeFail ("the asset item was not written: " + error.toStdString ());
	}

	const auto pack = AssetPack::read (folder);

	if (!pack || pack->kind != "assets" || pack->objects.size () != 2 || !fs::exists (folder / "project.json")) {
	    return smokeFail ("the asset item does not read back");
	}

	bool hasTexture = false;

	for (const auto& entry : fs::recursive_directory_iterator (folder / "contents")) {
	    hasTexture = hasTexture || entry.path ().extension () == ".tex";
	}

	if (!hasTexture) {
	    return smokeFail ("the asset item holds no texture of the shared image");
	}

	AssetPack::Request empty;

	if (window.writeAssetPack (empty, nullptr, &error) || error.isEmpty ()) {
	    return smokeFail ("an empty request was not refused");
	}

	std::vector<std::string> titles;

	for (const auto& item : window.assetPacks ()) {
	    titles.push_back (item.title);
	}

	if (std::find (titles.begin (), titles.end (), "Shop pack") == titles.end ()) {
	    return smokeFail ("Add Asset does not list the shared item");
	}

	return true;
    }

    bool checkAssetItemAdd (EditorWindow& window, const fs::path& folder) {
	QString error;
	const auto pack = AssetPack::read (folder);

	if (!window.newWallpaper ("Shop Target", 640, 360, &error)) {
	    return smokeFail ("no second project");
	}

	const auto ids = window.addAssetPack (*pack, {}, &error);

	if (ids.size () != 2) {
	    return smokeFail ("the asset item was not added: " + error.toStdString ());
	}

	const json* top = window.project ()->scene ().object (ids[0]);
	const json* below = window.project ()->scene ().object (ids[1]);

	if (top == nullptr || below == nullptr || !below->contains ("parent")
	    || (*below)["parent"].get<int> () != ids[0] || top->contains ("parent")) {
	    return smokeFail ("the layers of the asset item lost their hierarchy");
	}

	bool texture = false;

	for (const auto& [name, bytes] : window.project ()->assetFiles ()) {
	    texture = texture || (name.size () > 4 && name.ends_with (".tex"));
	}

	if (!texture) {
	    return smokeFail ("the files of the asset item did not come along");
	}

	window.undo ();

	if (window.project ()->scene ().object (ids[0]) != nullptr
	    || window.project ()->scene ().object (ids[1]) != nullptr) {
	    return smokeFail ("one undo did not take the asset item out again");
	}

	return true;
    }

    bool checkPathItem (EditorWindow& window) {
	QString error;
	fs::path folder;
	AssetPack::Request request;

	const int group = window.addTransform ();
	const int path = window.addObject ({ { "name", "Way" }, { "parent", group }, { "path", json::object () } });
	const int follower = window.addObject (
	    { { "name", "Walker" }, { "parent", group }, { "pathfollow", true }, { "pathsource", path } }
	);

	window.selectObject (follower);

	if (!window.animateGlobally ({ .key = "alpha", .fallback = 1.0 })) {
	    return smokeFail ("the layer of the path item has no animation");
	}

	request.title = "Shop path";
	request.layers = { group };

	if (follower < 0 || !window.writeAssetPack (request, &folder, &error)) {
	    return smokeFail ("the path item was not written: " + error.toStdString ());
	}

	const auto pack = AssetPack::read (folder);
	const auto ids = pack ? window.addAssetPack (*pack, {}, &error) : std::vector<int> {};

	if (ids.size () != 3) {
	    return smokeFail ("the path item was not added: " + error.toStdString ());
	}

	const auto& scene = window.project ()->scene ();

	for (const int id : { ids[1], ids[2] }) {
	    const json& layer = *scene.object (id);

	    if (layer["parent"] != ids[0]
		|| (layer.contains ("pathsource") && !scene.object (layer["pathsource"].get<int> ())->contains ("path"))
		|| layer.value ("pathsource", ids[1]) == path) {
		return smokeFail ("a layer of the asset item follows the path of another one: " + layer.dump ());
	    }
	}

	EditorWindow other;

	other.setAssets (window.assetsFolder ());
	other.newProject (640, 360);

	const auto there = other.addAssetPack (*pack, {}, &error);
	const json& root = other.project ()->scene ().root ();
	const json* linked = there.size () == 3 ? other.project ()->scene ().object (there[2]) : nullptr;

	if (linked == nullptr || !root.contains ("globalanimations")
	    || (*linked)["alpha"]["animation"]["globalanimation"] != root["globalanimations"][0]["id"]) {
	    return smokeFail ("the animation of an asset item is on no timeline of its new scene");
	}

	return true;
    }

    bool checkScriptItem (EditorWindow& window) {
	QString error;
	fs::path folder;
	AssetPack::Request script;

	script.title = "Shop script";
	script.script = "export function update(v) { return v; }";
	script.scriptType = "Vec3";

	if (!window.writeAssetPack (script, &folder, &error)) {
	    return smokeFail ("the script item was not written: " + error.toStdString ());
	}

	const auto readScript = AssetPack::read (folder);

	if (!readScript || readScript->kind != "script" || readScript->script != script.script) {
	    return smokeFail ("the script item does not read back");
	}

	return true;
    }

    bool checkAssetItems (EditorWindow& window, int parent) {
	fs::path folder;

	return checkAssetItemWrite (window, parent, folder) && checkAssetItemAdd (window, folder)
	    && checkPathItem (window) && checkScriptItem (window);
    }

    bool startedWith (const fs::path& note, const std::string& expected) {
	for (int waited = 0; waited < 4000; waited += 50) {
	    if (readText (note) == expected) {
		return true;
	    }

	    QCoreApplication::processEvents (QEventLoop::AllEvents, 50);
	    QThread::msleep (50);
	}

	return false;
    }

    bool checkManagerHandoffs (EditorWindow& window, const fs::path& root) {
	const fs::path note = root / "manager-args.txt";
	const fs::path standIn = root / "fake-we-manager-2.sh";
	const QByteArray before = qgetenv ("LWE_WE_MANAGER");

	std::ofstream (standIn) << "#!/bin/sh\nprintf '%s' \"$*\" > '" << note.string () << "'\n";
	fs::permissions (standIn, fs::perms::owner_all);
	qputenv ("LWE_WE_MANAGER", QByteArray::fromStdString (standIn.string ()));

	std::error_code ignored;

	fs::remove (note, ignored);

	const bool browsed = window.browseWorkshopAssets ("script") && startedWith (note, "--browse-assets script");

	fs::remove (note, ignored);

	const bool deleted = window.deleteWorkshopUploads () && startedWith (note, "--delete-uploads");

	fs::remove (note, ignored);

	const bool chosen = window.chooseUploadedWallpaper () && startedWith (note, "--choose-upload");

	if (before.isEmpty ()) {
	    qunsetenv ("LWE_WE_MANAGER");
	} else {
	    qputenv ("LWE_WE_MANAGER", before);
	}

	if (!browsed || !deleted || !chosen) {
	    return smokeFail (
		"we_manager was not started with --browse-assets script / --delete-uploads / --choose-upload"
	    );
	}

	return true;
    }

    double redCentre (const QImage& picture) {
	const QImage plain = picture.convertToFormat (QImage::Format_RGB32);
	double sum = 0.0;
	int count = 0;

	for (int y = 0; y < plain.height (); y += 2) {
	    for (int x = 0; x < plain.width (); x += 2) {
		const QRgb pixel = plain.pixel (x, y);

		if (qRed (pixel) > 150 && qGreen (pixel) < 90 && qBlue (pixel) < 90) {
		    sum += static_cast<double> (x) / plain.width ();
		    count++;
		}
	    }
	}

	return count > 0 ? sum / count : -1.0;
    }

    bool checkCameraView (EditorWindow& window, const fs::path& root, int& camera) {
	QString error;
	const int square = window.addImageFile (QString::fromStdString ((root / "red.png").string ()), &error);

	if (square < 0 || window.addCamera () < 0) {
	    return smokeFail ("no square or camera");
	}

	camera = window.selectedObject ();

	const json* object = window.project ()->scene ().object (camera);
	auto origin = PropertyEditors::parseVector (stringField (*object, "origin"));

	if (!origin) {
	    return smokeFail ("the camera has no origin");
	}

	(*origin)[0] += 200.0;
	window.editProperty ("origin", QString::fromStdString (json (PropertyEditors::formatVector (*origin)).dump ()));

	QImage free;
	QImage seen;

	window.setCameraPreview (false);

	if (!window.renderPreviewNow (&free, &error)) {
	    return smokeFail ("no picture: " + error.toStdString ());
	}

	window.setCameraPreview (true);

	if (!window.renderPreviewNow (&seen, &error)) {
	    return smokeFail ("no picture through the camera: " + error.toStdString ());
	}

	const double before = redCentre (free);
	const double after = redCentre (seen);

	if (before < 0.4 || before > 0.6 || after < 0.0 || after > before - 0.1) {
	    std::ostringstream what;

	    what << "the square is at " << before << " free and " << after << " through the camera";

	    return smokeFail (what.str ());
	}

	window.setCameraPreview (false);

	return true;
    }

    bool checkPointOfView (EditorWindow& window, int camera) {
	window.setPointOfView (camera);

	if (!window.previewThroughCamera () || !window.viewport ()->pointOfView ()) {
	    return smokeFail ("Edit Camera POV does not preview through the camera");
	}

	window.setPointOfView (-1);

	if (window.previewThroughCamera ()) {
	    return smokeFail ("leaving Edit Camera POV did not bring the free view back");
	}

	window.setPointOfView (camera);
	window.selectObject (camera);
	window.removeSelected ();

	const bool left = window.pointOfView () < 0 && !window.viewport ()->pointOfView ();

	window.undo ();

	return left || smokeFail ("Edit Camera POV goes on without its camera");
    }

    bool checkVideoExport (EditorWindow& window, const fs::path& root) {
	const QString ffmpeg = ExportVideoDialog::findFfmpeg ();

	if (ffmpeg.isEmpty ()) {
	    std::cout << "export (video) skipped: no ffmpeg" << std::endl;

	    return true;
	}

	WallpaperEngine::Editor::VideoExport::Settings settings;

	settings.width = 160;
	settings.height = 90;
	settings.fps = 10;
	settings.duration = 1.0;
	settings.blend = 0.3;
	settings.bitrate = 500000;

	const QString file = QString::fromStdString ((root / "export.mp4").string ());
	QString message;

	if (!window.exportVideoTo (settings, file, &message) || QFileInfo (file).size () < 200) {
	    return smokeFail ("the video was not exported: " + message.toStdString ());
	}

	QProcess count;

	count.start (ffmpeg, { "-hide_banner", "-i", file, "-f", "null", "-" });
	count.waitForFinished (20000);

	const QString text = QString::fromUtf8 (count.readAllStandardError ());

	if (!text.contains ("160x90") || (!text.contains ("frame=   10") && !text.contains ("frame=10"))) {
	    return smokeFail ("the exported video is not 10 pictures of 160x90: " + text.right (300).toStdString ());
	}

	settings.format = "png";

	const QString folder = QString::fromStdString ((root / "frames").string ());

	if (!window.exportVideoTo (settings, folder, &message)
	    || QDir (folder).entryList ({ "frame_*.png" }).size () != 10) {
	    return smokeFail ("the PNG sequence was not written: " + message.toStdString ());
	}

	std::cout << "export (video): 10 pictures of 160x90 through ffmpeg, the same as a PNG sequence" << std::endl;

	return true;
    }

    bool checkClosedWhileExporting (EditorWindow& window, const fs::path& root) {
	QString error;
	QImage picture;

	if (!window.newWallpaper ("Shop Room", 320, 180, &error, true) || !window.renderPreviewNow (&picture, &error)) {
	    return smokeFail ("no 3D preview: " + error.toStdString ());
	}

	QTimer::singleShot (50, &window, [&window] { window.closeProject (); });

	return !window.exportWallpaperFolder (root / "gone", &error) && window.project () == nullptr
	    ? true
	    : smokeFail ("a project that was closed is exported");
    }

    bool checkEngineParts (EditorWindow& window, const fs::path& root) {
	QString error;
	int camera = -1;

	if (!checkClosedWhileExporting (window, root)) {
	    return false;
	}

	if (!window.newWallpaper ("Shop View", 640, 360, &error)) {
	    return smokeFail ("no project for the view");
	}

	if (!checkCameraView (window, root, camera) || !checkPointOfView (window, camera)
	    || !checkVideoExport (window, root)) {
	    return false;
	}

	std::cout << "camera preview: the free view keeps the layers, the camera layer moves the view" << std::endl;

	return true;
    }

    bool setUpProject (EditorWindow& window, const fs::path& root, int& parent) {
	QString error;

	window.setWorkspace (root / "workspace");

	if (!window.newWallpaper ("Shop Test", 640, 360, &error)) {
	    return smokeFail ("no project: " + error.toStdString ());
	}

	QImage red (64, 64, QImage::Format_RGBA8888);

	red.fill (QColor (230, 20, 20));
	std::filesystem::create_directories (root);

	if (!red.save (QString::fromStdString ((root / "red.png").string ()))) {
	    return smokeFail ("cannot write the test picture");
	}

	parent = window.addImageFile (QString::fromStdString ((root / "red.png").string ()), &error);

	if (parent < 0) {
	    return smokeFail ("cannot add the image: " + error.toStdString ());
	}

	window.addObject (
	    { { "name", "Child" }, { "origin", "320 180 0" }, { "size", "40 40" }, { "parent", parent } }
	);

	return true;
    }

    bool runWorkshopSteps (EditorWindow& window, const fs::path& root) {
	int parent = -1;

	if (!setUpProject (window, root, parent) || !checkAssetCreation (window) || !checkCameraPreviewOption (window)
	    || !checkLocalStorage (window) || !checkAssetItems (window, parent)
	    || !checkManagerHandoffs (window, root)) {
	    return false;
	}

	return window.previewProblem ().isEmpty () ? checkEngineParts (window, root) : true;
    }
}

bool runWorkshopCheck (EditorWindow& window, const fs::path& root) {
    const bool hadAssetCreation = Editor::EditorWindow::assetCreationOn ();
    const bool passed = runWorkshopSteps (window, root);

    window.setAssetCreation (hadAssetCreation);

    if (passed) {
	std::cout << "workshop: we_manager hand-offs, asset creation setting, camera preview, local storage, asset "
		     "items (write, find, add, one undo), script item"
		  << std::endl;
    }

    return passed;
}
}
