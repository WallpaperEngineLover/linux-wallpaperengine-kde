#pragma once

#include "ImportModelDialog.h"
#include "TimelineView.h"
#include "ViewShift.h"
#include "ViewportWidget.h"
#include "WallpaperEngine/Editor/SceneView.h"
#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include <QElapsedTimer>
#include <QMap>
#include <optional>

#include <QImage>
#include <QMainWindow>
#include <QPixmap>
#include <QPointF>
#include <QSizeF>
#include <QVector3D>

#include <glm/mat4x4.hpp>

#include "AddAssetDialog.h"
#include "ImportImageDialog.h"
#include "NewWallpaperDialog.h"
#include "PreviewRenderer.h"
#include "PuppetFacts.h"
#include "PuppetSheetDialog.h"
#include "PuppetWarpDialog.h"
#include "TexturePickerDialog.h"
#include "WallpaperEngine/Editor/AssetPack.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/PathEdit.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Editor/PropertyBinding.h"
#include "WallpaperEngine/Editor/PropertyCondition.h"
#include "WallpaperEngine/Editor/PublishFolder.h"
#include "WallpaperEngine/Editor/SheetPuppet.h"
#include "WallpaperEngine/Editor/TimelineEdit.h"
#include "WallpaperEngine/Editor/VideoExport.h"
#include "WallpaperEngine/Editor/VideoWallpaper.h"
#include "WallpaperEngine/Editor/WallpaperSource.h"

#include "PropertyForm.h"

class QAction;
class QHBoxLayout;
class QVBoxLayout;
class QLabel;
class QDragEnterEvent;
class QDropEvent;
class QListWidget;
class QMenu;
class QSpinBox;
class QCloseEvent;
class QDockWidget;
class QSplitter;
class QTemporaryDir;
class QStackedWidget;
class QStackedLayout;
class QTabWidget;
class QPlainTextEdit;
class QPushButton;
class QFileSystemWatcher;
class QToolBar;
class QResizeEvent;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

namespace Editor {
class PathSpace {
public:
    explicit PathSpace (const glm::dmat4& view) : m_view (view) { }

    [[nodiscard]] bool shows (const glm::vec3& point) const;
    [[nodiscard]] QPointF toScene (const glm::vec3& point) const;
    // the point of the plane at that z under a place of the viewport
    [[nodiscard]] std::optional<glm::vec3> toPath (QPointF point, float z = 0.0f) const;

private:
    glm::dmat4 m_view;
};

struct LayerPose {
    double x = 0.0, y = 0.0, z = 0.0;
    double rz = 0.0;
    double sx = 1.0, sy = 1.0, sz = 1.0;

    // a mirrored layer turns what hangs on it the other way
    [[nodiscard]] double turn () const { return sx * sy < 0.0 ? -1.0 : 1.0; }
};

struct PathPlace {
    int path = -1;
    glm::dvec3 position { 0.0 };
    double angle = 0.0;
};

std::optional<PathPlace>
pathPlaceOf (const WallpaperEngine::Editor::SceneDocument& scene, const nlohmann::json& object);

/** from the place of a layer to the middle of its picture, before the layer's scale and turn: an aligned one lies
 * beside it */
glm::dvec2 alignedMiddle (const nlohmann::json& object);

/** the path a layer is bent along, which stands in for its parent where the layer is drawn; -1 without one */
int bentPathOf (const WallpaperEngine::Editor::SceneDocument& scene, const nlohmann::json& object);

class MaskPaintDialog;
class MaterialPanel;
class TexturePanel;
class PresetThumbnails;
class VideoOptimizer;
class VideoPanel;
class ViewportWidget;
class PreviewGlWidget;

struct LayerSpace;

class EditorWindow : public QMainWindow {
    Q_OBJECT

public:
    using BindingTarget = WallpaperEngine::Editor::PropertyBinding::Target;

    EditorWindow ();
    ~EditorWindow () override;

    void setEngine (const QString& path);
    void setAssets (const QString& path);
    // a folder that is Wallpaper Engine's assets folder (what the editor reads its icons, effects, presets and shaders
    // from)
    static bool assetsUsable (const QString& path);
    void checkFirstRun ();
    // the window of the original's first start: create from a file, a template, the recent wallpapers, all projects
    void showWelcome ();
    [[nodiscard]] static QStringList savedLayouts ();
    void saveNamedLayout (const QString& name);
    bool applyNamedLayout (const QString& name);
    static void deleteNamedLayout (const QString& name);
    void setBottomTabVisible (int index, bool visible);
    [[nodiscard]] bool bottomTabVisible (int index) const;
    void setSplitterSizes (const QList<int>& main, const QList<int>& centre);
    [[nodiscard]] QList<int> mainSplitterSizes () const;
    bool closeProject ();
    void reportFailure (const QString& what) const;
    [[nodiscard]] QString previewProblem () const;
    [[nodiscard]] QString previewEngine () const;
    // the toolbar's Low FPS Simulation (the live preview runs at 15 frames a second) and the limit the preview is under
    // (0: none)
    void setLowFpsSimulation (bool on);
    [[nodiscard]] int previewFpsLimit () const;
    bool renderPreviewNow (QImage* image, QString* error);
    // the picture of the preview without what only the editor shows: the floor, what scripts draw with editorDraw
    QImage wallpaperPicture ();
    void useLocalStorage (PreviewRenderer& renderer) const;
    [[nodiscard]] PreviewRenderer::EngineStats previewStats () const { return m_preview->engineStats (); }

    // where new wallpapers and working copies of library items are made (default: the user's data folder /
    // linux-wallpaperengine / editor / projects)
    void setWorkspace (const std::filesystem::path& path);
    [[nodiscard]] const std::filesystem::path& workspace () const { return m_workspace; }
    void addLibraryRoot (const std::filesystem::path& root);
    [[nodiscard]] std::vector<std::filesystem::path> libraryRoots () const;

    bool newQuickEffects (
	const QString& picture, const std::vector<std::string>& effects, const QString& depth, const QString& water,
	QString* error = nullptr
    );
    void chooseQuickEffects ();
    bool newWallpaper (const QString& name, int width, int height, QString* error = nullptr, bool scene3d = false);
    bool openFolder (const std::filesystem::path& folder, QString* error = nullptr);
    // a project folder, or a Wallpaper Engine item folder (project.json + scene.pkg): that one is copied into the
    // workspace and the copy opened
    bool openPath (const std::filesystem::path& path, QString* error = nullptr);
    // an item of a library or backup: its working copy is opened, made first when there is none (or again, discarding
    // it, with startOver)
    bool
    openItem (const WallpaperEngine::Editor::WallpaperSource::Item& item, bool startOver, QString* error = nullptr);
    // the project goes to a new folder (which must not exist) and stays open there
    bool saveAs (const std::filesystem::path& folder, QString* error = nullptr);
    // saves, then writes project.json, scene.pkg and a preview picture into the folder: a wallpaper folder like the
    // library's
    bool exportWallpaperFolder (const std::filesystem::path& folder, QString* error = nullptr);
    static std::vector<std::filesystem::path> recentProjects ();
    static void rememberProject (const std::filesystem::path& folder);
    [[nodiscard]] bool isVideoProject () const { return m_video.has_value (); }
    [[nodiscard]] nlohmann::json publishedProject () const;
    bool exportForPublishing (std::filesystem::path* folder, QString* error = nullptr, bool asNewItem = false);
    // we_manager's executable: LWE_WE_MANAGER, else we-manager / we_manager on the PATH, empty when there is none
    static QString weManagerProgram ();
    bool newVideoWallpaper (const QString& videoPath, const QString& title, QString* error = nullptr);
    bool openVideoFolder (const std::filesystem::path& folder, QString* error = nullptr);
    bool openPictureFolder (
	const std::filesystem::path& folder, const WallpaperEngine::Editor::VideoWallpaper::Settings& settings,
	QString* error
    );
    [[nodiscard]] WallpaperEngine::Editor::VideoWallpaper::Settings videoSettings () const;
    bool setVideoSettings (const WallpaperEngine::Editor::VideoWallpaper::Settings& settings);
    bool setVideoPreviewFraction (double fraction);
    bool useVideoFrameAsPreview ();
    // ---- web wallpapers: the video mode with a page (project.json type web) instead of a video
    [[nodiscard]] bool isWebProject () const {
	return m_video.has_value () && m_video->type == WallpaperEngine::Editor::VideoWallpaper::ProjectType::Web;
    }
    [[nodiscard]] bool isPictureProject () const {
	return m_video.has_value () && m_video->type == WallpaperEngine::Editor::VideoWallpaper::ProjectType::Image;
    }
    [[nodiscard]] bool isPlainVideoProject () const {
	return m_video.has_value () && m_video->type == WallpaperEngine::Editor::VideoWallpaper::ProjectType::Video;
    }
    bool newWebWallpaper (const QString& pagePath, const QString& title, QString* error = nullptr);
    bool useWebPreview (const QString& imagePath, QString* error = nullptr);
    [[nodiscard]] nlohmann::json webProperties () const;
    bool setWebProperties (const nlohmann::json& properties, QString* error = nullptr);
    bool replaceVideo (const QString& path, QString* error = nullptr);
    bool reloadVideo (QString* error = nullptr);
    [[nodiscard]] const WallpaperEngine::Editor::VideoWallpaper::Info& videoInfo () const { return m_videoInfo; }
    VideoOptimizer* videoOptimizer () { return m_optimizer; }
    bool optimizeVideoQuick (QString* error = nullptr, bool* skipped = nullptr);
    [[nodiscard]] QString projectTitle () const;
    bool setProjectTitle (const QString& title);
    [[nodiscard]] QColor schemeColor () const;
    bool setSchemeColor (const QColor& colour);
    bool setPreviewImage (const QImage& picture);
    bool setSceneResolution (int width, int height);
    struct Details {
	QString description;
	QStringList tags;
	QString rating = "Everyone";
	QString violence;
	QString sexualContent;
    };
    [[nodiscard]] Details projectDetails () const;
    bool setProjectDetails (const Details& details);
    [[nodiscard]] bool hasUnsavedChanges () const;
    bool maybeSave ();
    // refused while scene.json or project.json is not the one this window read or wrote last (another program or a
    // second editor changed it), until `takeOverDisk` was asked for
    QStringList cleanFiles (const QStringList& files, const std::function<bool (const QString&)>& away);
    bool save (QString* error = nullptr);
    [[nodiscard]] QStringList changedOnDisk () const;
    void takeOverDisk ();
    bool exportPackage (const std::filesystem::path& file, QString* error = nullptr);
    void newProject (int width, int height);

    WallpaperEngine::Editor::ProjectBuilder* project () { return m_project.get (); }
    ViewportWidget* viewport () { return m_viewport; }
    [[nodiscard]] int selectedObject () const { return m_selected; }
    [[nodiscard]] QString workshopUrl () const;
    [[nodiscard]] QString uploadedItemId () const;
    [[nodiscard]] std::optional<WallpaperEngine::Editor::PublishFolder::ItemId> itemToUpdate () const;
    [[nodiscard]] std::optional<WallpaperEngine::Editor::PublishFolder::ItemId> itemOfOtherTitle () const;
    [[nodiscard]] std::filesystem::path exportPlace (const std::filesystem::path& wanted) const;
    void ownExport (const std::filesystem::path& place) const;
    // the folder that holds the wallpapers made to be applied (we_manager lists it as a library) and the export of the
    // open project into it
    static std::filesystem::path applyLibrary ();
    bool exportForApplying (std::filesystem::path* folder, QString* error);
    bool exportOver (
	const std::filesystem::path& target, QString* error,
	const std::function<QString (const std::filesystem::path& made)>& finish
    );
    bool importFont (const QString& file, QString* error);
    // the window's place, the panes' sizes and the bottom tabs that were closed, kept in the editor's settings (the
    // original saves its layouts too); calling this also makes closing the window save them
    void restoreLayout ();
    void setSelectedLocked (bool locked);
    // why the last attachToParent refused, empty when it was not the hierarchy's rules (the original names its own
    // window for it)
    [[nodiscard]] QString hierarchyError () const { return m_hierarchyError; }
    bool newFromTemplate (const QString& name, const QString& templateFolder, QSize resolution, QString* error);
    bool
    replaceTemplateTexture (const QString& destination, const QString& picture, bool adjustProjection, QString* error);
    void runTemplateWizard ();
    bool applyTemplateImport (
	const nlohmann::json& option, const QString& picture, const std::map<std::string, nlohmann::json>& values
    );
    bool startFromPicture (const QString& path, const NewWallpaperDialog::Result& chosen, QString* error);
    void setPreviewValue (const QString& name, const QString& value);
    [[nodiscard]] const QMap<QString, QString>& previewValues () const { return m_previewValues; }
    [[nodiscard]] QSize sceneSizeNow () const { return sceneSize (); }
    // the original's "Enable autosaving": every minute a changed project that has a folder is saved (what Save does);
    // `autosaveNow` is one such tick
    void setAutosave (bool on) { m_autosave = on; }
    bool autosaveNow ();
    [[nodiscard]] const QString& assetsFolder () const { return m_assets; }
    [[nodiscard]] const std::optional<std::filesystem::path>& folder () const { return m_folder; }
    int addObject (nlohmann::json object);
    int reimportImage (
	const std::string& wanted, const std::vector<int>& users, const WallpaperEngine::Editor::TextureImage& image,
	const WallpaperEngine::Editor::TextureOptions& options
    );
    void addNormalMap (
	const std::string& material, const WallpaperEngine::Editor::TextureImage& normal, std::vector<uint8_t> file
    );
    // how materials/<name>.tex is made: its .tex-json, else what the texture itself tells
    [[nodiscard]] WallpaperEngine::Editor::TextureOptions textureOptionsOf (const std::string& name) const;
    // a new picture for materials/<name>.tex; a texture with a .tex-json gets a new source picture and settings too,
    // the one it was imported from goes with `dropOld` when the new one is another kind of file
    void editTexture (
	const std::string& name, const WallpaperEngine::Editor::TextureImage& image,
	const WallpaperEngine::Editor::TextureOptions& options, bool dropOld = true
    );
    int importImage (
	const QString& path, const QString& name, const WallpaperEngine::Editor::TextureOptions& options, bool crop,
	QString* error, const QString& normalMap = {}, int cropPadding = 0
    );
    [[nodiscard]] std::optional<ImportImageDialog::Previous> previousImport (const QString& name) const;
    // Align with Background: the layer of a cropped import goes where its picture lay in the original (the middle of
    // the scene plus the model's `cropoffset`, angles and scale reset like Center does), false for a layer without it
    bool alignWithBackground (int id);
    [[nodiscard]] bool hasCropOffset (int id) const;
    // `cover`: the texture is compiled to that size, the picture itself stays as it is
    int addImageFile (const QString& path, QString* error = nullptr, QSize cover = {});
    int addModelFile (const QString& path, QString* error = nullptr, const ImportModelDialog::Result* chosen = nullptr);
    std::optional<ImportModelDialog::Result> askModelOptions (const QString& path, bool newScene = false);
    int addPuppetFile (const QString& path, int subdivision, double swayDegrees, QString* error = nullptr);
    int addSolid (const QString& name, int width, int height);
    [[nodiscard]] bool scenePerspective () const;
    [[nodiscard]] bool sceneFlag (const char* key) const;
    [[nodiscard]] const nlohmann::json* selectedLayer () const;
    [[nodiscard]] std::set<std::string> rowsLeftOut (const nlohmann::json& object) const;
    [[nodiscard]] QVector3D flyOffset () const { return m_flyShift.eye; }
    void flyView (QVector3D distance);
    void turnView (QPointF pixels, bool roll);
    [[nodiscard]] QVector3D viewFocus () const;
    [[nodiscard]] WallpaperEngine::Editor::ModelPlacement
    modelPlacement (const ImportModelDialog::Result* chosen) const;
    int addLight (const QString& type);
    // Add Asset > Utilities: "composelayer", "projectlayer" or "fullscreenlayer" (named like the original's window),
    // and an empty Transform
    int addComposition (const QString& kind);
    int addTransform ();
    // a path object (WE 2.9): in a 2D scene it starts without points and the clicks into the viewport set them
    int addPath ();
    [[nodiscard]] bool pathEditing () const;
    bool editPath (PropertyForm::PathAction action, int point);
    bool setPathVector (int point, int part, const QString& text);
    bool setPathConnection (int layerId);
    // what the original does when the path of a layer is chosen or switched on: a follower stays where it is in the
    // scene, a bent layer starts over at the path. False when the path cannot be used
    bool setPathUse (const std::string& key, const nlohmann::json& value);
    // a press into the viewport while a path is edited: takes a point or a handle, adds a point on the curve or at the
    // end that is selected, closes the path from one end to the other
    bool pressOnPath (QPointF point);
    [[nodiscard]] std::optional<PathSpace> pathSpace () const;
    /** bent: where a layer bent along a path is drawn, else its place below its parent */
    [[nodiscard]] glm::dmat4 worldMatrix (int id, bool scaled = true, bool bent = true) const;
    // from a 3D scene to the units of the viewport, w is the distance along the view; none without a camera or while a
    // camera layer looks at it
    [[nodiscard]] std::optional<glm::dmat4> cameraMatrix () const;
    [[nodiscard]] std::optional<glm::dvec3> placeUnder (QPointF viewportPoint) const;
    // a file of the project as a new layer under a place of the viewport (particle systems, materials as sprites,
    // models, pictures by their model file, sounds), -1 for others
    int dropAsset (const std::string& path, QPointF viewportPoint);
    [[nodiscard]] nlohmann::json assetLayer (const std::string& path) const;
    [[nodiscard]] QSize modelPictureSize (const std::string& file) const;
    [[nodiscard]] std::string modelTexture (const nlohmann::json& model) const;
    [[nodiscard]] bool sceneIsStill () const;
    [[nodiscard]] bool pathUsable (int pathId, int layerId) const;
    [[nodiscard]] bool dependsOn (int start, int layerId) const;
    void placeInScene (int id, const glm::dmat4& world);
    // a layer hung below a path follows it from its start, any other one keeps its place in the scene
    bool changeParent (int id, int parentId);
    [[nodiscard]] std::optional<std::array<QVector3D, 3>> cameraView () const;
    [[nodiscard]] std::optional<QPointF> sceneSpot (const glm::dvec3& place) const;
    void dragPath (QPointF point, bool finished);
    int addCamera ();
    // WE 2.9 Add Sprite; an empty path takes WE's default sprite texture
    int addSprite (const QString& picture, QString* error = nullptr);
    int addText (const QString& text);
    int addParticles (const QString& name);
    std::string withOwnMaterial (const std::string& particle, const std::string& name);
    // a copy of the source, or of the original's example without one; the path of the new file, empty without either
    QString createParticleFile (const QString& wanted, const QString& source);
    std::vector<std::pair<std::string, size_t>> availablePresets (std::vector<std::string>* labels = nullptr) const;
    std::vector<int> addPreset (const std::string& name, size_t variant, QString* error = nullptr);
    bool addFileToSelectedSound (const QString& path, QString* error = nullptr);
    bool removeFileFromSelectedSound (int index);
    int addSoundFile (const QString& path, QString* error = nullptr);
    void removeSelected ();
    [[nodiscard]] std::vector<int> selectedLayerIds () const;
    void selectLayers (const std::vector<int>& ids);
    [[nodiscard]] std::vector<std::string> availableEffects () const;
    // the name of one of the installation's effects, or the effect.json of the wallpaper's own
    // ("effects/<name>/effect.json"). `keepFiles` leaves the files the project has already
    int addEffect (const QString& name, QString* error = nullptr, bool keepFiles = false);
    // a copy of an effect (named as for addEffect) in the project, its effect.json or nothing
    QString createEffect (const QString& source, const QString& name, QString* error = nullptr);
    bool deleteCustomEffect (const QString& file, QString* error = nullptr);
    [[nodiscard]] std::vector<std::string> customEffects () const;
    void editShaders (const std::string& effect);
    void writeShader (const std::string& path, const std::string& text);
    [[nodiscard]] WallpaperEngine::Editor::EffectPackager::Reader effectReader (const std::string& file) const;
    void removeEffect (int effectId);
    bool setEffectConstant (int effectId, int pass, const QString& key, nlohmann::json value);
    bool setEffectCombo (int effectId, int pass, const std::string& key, std::optional<int> value);
    // a user property, an album cover ("$mediaThumbnail") or nothing
    bool setEffectUserTexture (int effectId, int pass, size_t slot, const QString& name);
    bool setEffectShown (int effectId, bool shown);
    bool addClip (int animation, const std::string& name);
    bool changeClip (int clip, PropertyForm::ClipAction action);
    [[nodiscard]] QTreeWidget* effectTree () const { return m_effectSettings; }
    bool storeBound (const WallpaperEngine::Editor::PropertyBinding::Target& target, nlohmann::json value);
    bool unbind (const WallpaperEngine::Editor::PropertyBinding::Target& target, const std::string& part);
    void fillBindingMenu (QMenu* menu, const WallpaperEngine::Editor::PropertyBinding::Target& target);
    [[nodiscard]] int pickObject (double x, double y) const;
    [[nodiscard]] std::vector<int> layersUnder (QPointF point) const;
    void useGizmo (ViewportWidget::Gizmo gizmo);
    void stepThroughLayers ();
    [[nodiscard]] QSize sceneSize () const;
    ViewShift m_flyShift;
    void setFlyShift (const ViewShift& shift);
    const void* m_flyProject = nullptr;
    void setPreviewFrame (int frame);
    [[nodiscard]] int previewFrame () const;
    void setLivePreview (bool live);
    [[nodiscard]] bool livePreview () const;
    // starts the live preview and waits for that many pictures (smoke checks); the number received
    int collectLiveFrames (int count, int timeoutMs);
    // starts the live preview, asks the running engine for a picture of another size and waits for one of that size;
    // true when it came from the same engine process (a restart does not count)
    bool collectResizedFrame (QSize size, int timeoutMs);
    [[nodiscard]] double liveFramesPerSecond () const { return m_liveFramesPerSecond; }
    void setPreviewPointer (QPointF fraction, bool leftDown);
    void showTabs (int left, int bottom = -1);
    QPixmap addAssetPicture (bool gallery = false, bool effects = false);
    void setStatsMode (int mode);
    void editProjectFile (const std::string& path, std::vector<uint8_t> bytes, bool coalesce = false);
    // written the way the original's editor writes JSON
    void deleteProjectFile (const std::string& path);
    void editProjectJson (const std::string& path, const nlohmann::json& value, bool coalesce = false);
    void joinNewFiles (const std::vector<std::string>& known);
    // the last step of an import: the files that are not in `known` join the layer's step
    int selectAdded (int id, const std::vector<std::string>& known);
    [[nodiscard]] std::string freeTextureName (const std::string& wanted) const;
    // where a file of the user's goes: `wanted`, or the next free name when the project has another file there
    [[nodiscard]] std::string freeFileName (const std::string& wanted, const std::vector<uint8_t>& bytes) const;
    [[nodiscard]] nlohmann::json puppetModelOf (int id) const;
    [[nodiscard]] const PuppetFacts& puppetFacts (const nlohmann::json& model) const;
    [[nodiscard]] QVariantMap layoutState () const;
    void addCompanionFile (const std::string& path, std::vector<uint8_t> bytes);
    void recordCompanion (
	const std::string& path, std::optional<WallpaperEngine::Editor::SharedBytes> before,
	WallpaperEngine::Editor::SharedBytes bytes
    );
    // where the open folder has a file of the project, nothing for one deleted since the last save
    [[nodiscard]] std::optional<std::filesystem::path> onDisk (const std::string& path) const;
    [[nodiscard]] std::optional<std::vector<uint8_t>> diskFile (const std::string& path) const;
    // the project's own bytes for the undo list, else a copy of the folder's
    [[nodiscard]] std::optional<WallpaperEngine::Editor::SharedBytes> sharedFile (const std::string& path) const;
    [[nodiscard]] std::optional<std::vector<uint8_t>> currentFile (const std::string& path) const;
    [[nodiscard]] bool hasFile (const std::string& path) const;
    [[nodiscard]] std::optional<std::string> currentText (const std::string& path) const;
    void replaceProject (std::unique_ptr<WallpaperEngine::Editor::ProjectBuilder> project);
    void takeProject (WallpaperEngine::Editor::ProjectBuilder project);
    // what a failed action left since `undoDepth`, without a Redo
    void rollBackTo (size_t undoDepth);
    // `change` as one step of the undo list, or nothing of it: when it throws, everything it did goes and `error` says
    // why
    bool changeOrNothing (QString* error, const std::function<void ()>& change);
    // the same for a new layer: its id, or -1
    int addedOrNothing (QString* error, const std::function<int ()>& add);
    void stepHistory (const std::function<void (WallpaperEngine::Editor::SceneDocument& scene)>& step);
    void refreshFilePanes ();
    bool setEmitterConnection (int index, int layerId);
    bool setCollisionConnection (int index, int layerId);
    bool setLayerConnection (const std::string& type, int index, int layerId);
    nlohmann::json cameraPaths (bool add);
    bool setCameraPaths (const nlohmann::json& file);
    void editCameraPaths (bool add);
    [[nodiscard]] QString layerTextureName (int id) const;
    [[nodiscard]] QStringList parentAttachments (int id) const;
    [[nodiscard]] std::vector<uint8_t> puppetOf (int id) const;
    [[nodiscard]] std::optional<glm::dmat4> attachmentPlaceOf (const nlohmann::json& object) const;
    bool setAttachment (int id, const QString& name);
    bool exportLayerPicture (int id, const QString& png);
    bool importLayerPicture (int id, const QString& png, QString* error);
    bool duplicateLayerTexture (int id, QString* error = nullptr);
    void editTextureVariants (const QString& path);
    bool writeTextureVariants (
	const QString& path, const std::vector<std::vector<WallpaperEngine::Editor::TextureVariant>>& variants,
	QString* error = nullptr
    );
    void editPuppetWarp (int id);
    bool applyPuppetWarp (int id, const PuppetWarpDialog::Settings& wanted, QString* error = nullptr);
    // a puppet of the original's editor is read from its file; `left` names what there is no counterpart for
    [[nodiscard]] std::optional<PuppetWarpDialog::Settings>
    puppetWarpSettings (int id, QStringList* left = nullptr) const;

    // a puppet drawn in Photoshop (Editor/PsdPuppet.h) as a new layer, its id or -1. `ask` shows what is in it and may
    // say no
    using PsdQuestion = std::function<bool (const QString&)>;
    int importPsdPuppet (const QString& path, QString* error = nullptr, const PsdQuestion& ask = {});
    // the changed drawing into its layer, what was set for the bones stays
    bool reimportPsdPuppet (int id, const QString& path, QString* error = nullptr, const PsdQuestion& ask = {});
    [[nodiscard]] bool isPsdPuppet (int id) const;
    void choosePsdPuppet (bool again);
    [[nodiscard]] bool castsPuppetShadow (
	const std::string& modelPath, const nlohmann::json& model, const PuppetWarpDialog::Settings& settings
    ) const;
    void refreshPuppetShadow (int id);
    void configureModel (int id);
    struct ModelSource;
    [[nodiscard]] std::optional<ModelSource> modelSource (const std::string& stem) const;
    void setVertexColorCombo (const std::vector<std::string>& materials, bool on);
    bool applyModelEditor (
	const std::string& modelPath, const nlohmann::json& editor, QString* error = nullptr,
	std::optional<bool> separatedTrs = std::nullopt, std::optional<bool> vertexColors = std::nullopt
    );
    void applyModelLayers (int id, const nlohmann::json& layers, const nlohmann::json& before);
    bool useMorphShader (const std::string& materialPath);
    void setWarpAnimationLayer (
	int id, const PuppetWarpDialog::Settings& settings, const std::vector<std::pair<int, std::string>>& before,
	const std::vector<std::pair<int, std::string>>& now
    );
    void ensureChannelEffect (int id);
    nlohmann::json applyTextureChannels (
	int id, const std::string& base, const WallpaperEngine::Editor::TextureImage& picture,
	const PuppetWarpDialog::Settings& settings, nlohmann::json& source
    );
    [[nodiscard]] int layersWithTexture (const QString& name) const;
    [[nodiscard]] bool textureShared (const QString& name) const { return layersWithTexture (name) > 1; }
    void foregroundSeparation ();
    bool applyForegroundSeparation (
	int id, const WallpaperEngine::Editor::TextureImage& foreground,
	const WallpaperEngine::Editor::TextureImage& background, QString* error
    );
    void characterSheetCreation ();
    // WE 2.9's Puppet Sheet Creation: packs the limbs, makes the puppet (a bone per limb pivot), writes the depth maps
    // and the sheet's metadata, and puts the puppet in the layer's place. The new layer, -1 with the reason
    int applyPuppetSheet (int id, const PuppetSheetJob& job, QString* error = nullptr);
    [[nodiscard]] std::optional<nlohmann::json> puppetSheetOf (int id) const;
    std::optional<PuppetSheetJob> puppetSheetToUpdate (int id);
    void giveTexture (int id, const std::string& name, const WallpaperEngine::Editor::TextureImage& image);
    std::optional<WallpaperEngine::Editor::TextureImage> layerTexture (int id);
    std::optional<WallpaperEngine::Editor::TextureImage> puppetPicture (int id);
    [[nodiscard]] std::vector<uint8_t> textureBytes (const QString& name) const;
    [[nodiscard]] QString layerTextureNameOf (int id) const { return layerTextureName (id); }
    [[nodiscard]] std::string projectFileText (const std::string& path) const { return projectText (path); }
    std::optional<WallpaperEngine::Editor::TextureImage> layerTextureOf (int id) { return layerTexture (id); }
    std::optional<WallpaperEngine::Editor::TextureImage> puppetPictureOf (int id) { return puppetPicture (id); }
    void editLayerExternally ();
    [[nodiscard]] QString externalPicture (int id) const;
    // the selected light as another kind (the Type of its properties): the keys of the old kind go, the new one's come,
    // one Undo step; false when nothing was changed
    bool setLightType (const QString& type);
    void forSelectedLayers (const std::function<void ()>& change);
    void toggleLayerLock (int id);
    void showSharedProperties ();
    bool m_changingSeveral = false;
    bool m_severalShown = false;
    void formValue (const QString& key, const nlohmann::json& value);
    // the Paint button of an emitter's Opacity mask: the connected layer's picture and the current mask (or a black
    // one) go into `MaskPaintDialog`, the result is written as the original's 256 x 256 R8 texture (`saveEmitterMask`)
    // and set as the connection's mask
    bool paintEmitterMask (int index);
    // Paint over the preview like the original: the brush panel replaces the left tabs, the viewport shows the mask
    // over `layerId`'s box and its left drags are the strokes; OK hands the mask to `save`, Cancel drops it. False
    // (nothing happened) when there is no preview or the layer has no box, the caller then asks in a window
    bool
    paintOverPreview (std::unique_ptr<MaskPaintDialog> painter, int layerId, std::function<void (const QImage&)> save);
    [[nodiscard]] bool paintingOverPreview () const { return m_painter != nullptr; }
    void endPaintOverPreview (bool accepted);
    bool paintEffectMask (int effectId, int pass, size_t slot, const QString& mode);
    [[nodiscard]] QSize paintedSize (int id) const;
    bool saveEffectMask (int effectId, int pass, size_t slot, const QString& mode, const QImage& mask);
    bool setEffectTexture (int effectId, int pass, size_t slot, const QString& texture);
    bool saveEmitterMask (int index, const QImage& mask);
    bool setEmitterMask (int index, const QString& texture);
    void fillAssets ();
    void enterAssets (const QString& dir);
    bool showMaterial (const QString& path);
    bool showTexture (const QString& path);
    // compiles a texture again with its own settings after `change`
    bool
    retargetTexture (const QString& path, const std::function<void (WallpaperEngine::Editor::TextureOptions&)>& change);
    [[nodiscard]] std::optional<std::string> importedPictureFile (const std::string& name) const;
    bool exportTexturePicture (const QString& path, const QString& png);
    bool replaceTexturePicture (
	const QString& path, const QString& picture, const WallpaperEngine::Editor::TextureOptions& options,
	QString* error = nullptr
    );
    QString newMaterial (const QString& name);
    void writeMaterial (const QString& path, const nlohmann::json& material);
    QWidget* spriteMaterial (const QString& path);
    void refreshSpriteMaterial ();
    void browseMaterialTexture (int slot, const QString& combo);
    // the texture of a name (materials/<name>.tex of the project, else of the assets) as a picture; null when it cannot
    // be read or decoded
    QPixmap texturePixmap (const QString& name);
    // the same with the colours of see-through pixels, which a pixmap loses, and both `channels` of a texture that has
    // two
    [[nodiscard]] QImage texturePicture (const QString& name, bool channels = true) const;
    [[nodiscard]] std::vector<TexturePickerDialog::Entry> textureChoices () const;
    bool setMaterialTextureName (int slot, const QString& combo, const QString& name);
    QString importTexture (const QString& picture, QString* error);
    QPixmap texturePickerPicture ();
    // the Project Settings window as it opens, shown and grabbed instead of run
    QImage projectSettingsPicture ();
    bool setMaterialTexture (int slot, const QString& combo, const QString& picture, QString* error);
    [[nodiscard]] MaterialPanel* materialPanel () const { return m_materialPanel; }
    [[nodiscard]] QString assetsDir () const { return m_assetsDir; }
    [[nodiscard]] std::string projectText (const std::string& path) const;
    [[nodiscard]] std::string installedText (const std::string& path) const;
    // discarded when the file is missing or broken
    [[nodiscard]] nlohmann::json projectJson (const std::string& path) const;
    [[nodiscard]] const nlohmann::json& sceneRoot () const;
    [[nodiscard]] nlohmann::json modelOf (const nlohmann::json& object) const;
    [[nodiscard]] nlohmann::json puppetFileOf (const nlohmann::json& model) const;
    [[nodiscard]] nlohmann::json ownPuppetSettings (const nlohmann::json& model) const;
    void refitPuppets (const std::string& texture);
    std::string modelFile (const nlohmann::json& model, const char* key) const;
    void setShowHitboxes (bool on);
    void setShowControlPoints (bool on);
    void setShowParticleCollision (bool on);
    void setShowCapsules (bool on);
    void setShowPuppetOutline (bool on);
    void setShowLightCones (bool on);
    std::vector<AddAssetDialog::Group> assetGroups ();
    void addAssetById (const QString& id);
    bool waitForPicture (const std::function<bool (const QImage&)>& accept, int timeoutMs);
    // Edit Camera POV: while it is on for a camera layer a left drag in the viewport moves that layer's origin instead
    // of picking (the original's 1.2 scene units per pixel, against the drag); -1 = off
    void setPointOfView (int cameraId);
    [[nodiscard]] int pointOfView () const { return m_pointOfView; }
    bool movePointOfView (double pixelsX, double pixelsY);
    [[nodiscard]] bool cameraPreviewOn () const;
    bool setCameraPreview (bool on);
    [[nodiscard]] bool previewThroughCamera () const { return cameraPreviewOn () || m_pointOfView >= 0; }
    [[nodiscard]] QString localStorageFolder () const;
    [[nodiscard]] bool hasLocalStorage () const;
    int cleanLocalStorage ();
    void exportVideo ();
    bool exportVideoTo (
	const WallpaperEngine::Editor::VideoExport::Settings& settings, const QString& output, QString* message
    );
    [[nodiscard]] static bool assetCreationOn ();
    void setAssetCreation (bool on);
    bool writeAssetPack (
	const WallpaperEngine::Editor::AssetPack::Request& wanted, std::filesystem::path* folder, QString* error
    );
    void shareAssets ();
    void shareScript (const QString& source, const QString& type);
    void handOverPack (WallpaperEngine::Editor::AssetPack::Request request, const QString& title, const QString& ready);
    bool browseWorkshopAssets (const QString& kind = "asset");
    bool deleteWorkshopUploads ();
    bool chooseUploadedWallpaper ();
    bool setUploadTarget (const QString& itemId, QString* error = nullptr);
    [[nodiscard]] std::vector<WallpaperEngine::Editor::AssetPack::Pack> assetPacks () const;
    [[nodiscard]] std::set<std::string> ownEffects () const;
    void linkToTimeline (const std::vector<int>& ids);
    std::vector<int>
    addAssetPack (const WallpaperEngine::Editor::AssetPack::Pack& pack, const std::vector<int>& roots, QString* error);
    bool translateObject (int id, double dx, double dy);
    bool resizeObject (int id, double factor);
    bool rotateObject (int id, double radians);
    void moveSelected (int delta);
    bool reorderLayer (int from, int to);
    bool attachToParent (int id, int parentId);
    bool detachFromParent (int id);
    bool moveLayerTo (int id, int position);
    void dropLayer (int dragged, int target, bool below);
    [[nodiscard]] int positionOf (int id) const;
    int duplicateSelected ();
    void nudgeSelected (double dx, double dy);
    void detachChildrenOf (int id);
    // what a layer hangs on (its parent or the point of the parent's puppet, or its path) as it stands in the scene,
    // the layer there, and an object with its own place as if it had no parent
    [[nodiscard]] LayerPose parentPose (int id, int depth = 0) const;
    [[nodiscard]] LayerPose worldPose (int id, int depth = 0) const;
    [[nodiscard]] nlohmann::json inScene (const nlohmann::json& object) const;
    bool copyProperties ();
    bool pasteProperties ();
    bool copyLayer ();
    int pasteLayer ();
    void showLayerMenu (const QPoint& where);
    void fillLayerMenu (QMenu& menu);
    QPixmap layerMenuPicture ();
    [[nodiscard]] bool layerPassesThrough (int id) const;
    bool centerSelected ();
    bool centerSelectedAt (double offsetX, double offsetY);
    [[nodiscard]] std::optional<std::pair<double, double>> cropOffsetOf (int id) const;
    bool copyTransforms ();
    bool pasteTransforms ();
    bool copyEffectAt (int row);
    bool pasteEffect ();
    bool pasteEffectSettings (int row);
    bool duplicateEffectAt (int row);
    bool copyEffects ();
    bool pasteEffects ();
    bool renameSelected (const QString& name);
    bool setVisible (int id, bool visible);
    void selectObject (int id);
    bool editProperty (const QString& key, const QString& text);
    bool setPropertyValue (const QString& key, nlohmann::json value);
    [[nodiscard]] nlohmann::json userProperties () const;
    [[nodiscard]] nlohmann::json projectLocalization () const;
    void storeUserProperties (const nlohmann::json& properties, const nlohmann::json& localization);
    void editTranslations ();
    bool setUserProperty (const std::string& name, nlohmann::json entry);
    bool removeUserProperty (const std::string& name);
    bool setPropertyScript (int id, const QString& key, const QString& source);
    bool animatePathProgress (int id, const QString& key, const WallpaperEngine::Editor::PathEdit::Travel& travel);
    int ensureGlobalTimeline ();
    bool setGlobalTimelineOptions (const nlohmann::json& options);
    bool setTrackAnimation (
	int id, const std::string& pointer, const nlohmann::json& animation, const nlohmann::json& fallback = {}
    );
    bool animateGlobally (const WallpaperEngine::Editor::PropertyBinding::Target& target);
    void fillAnimateMenu (QMenu* menu);
    [[nodiscard]] QString effectTitle (const nlohmann::json& effect) const;
    [[nodiscard]] QString settingLabel (const std::string& label) const;
    void nameEffectTrack (WallpaperEngine::Editor::TimelineEdit::Track& track) const;
    // a row of the global timeline: every number or vector that can be animated, with or without keys
    struct TimelineRow {
	WallpaperEngine::Editor::TimelineEdit::Track track;
	std::vector<TimelineView::Track::Folder> folders;
    };
    [[nodiscard]] std::vector<TimelineRow> timelineRows () const;
    [[nodiscard]] const std::vector<WallpaperEngine::Editor::EffectPackager::Constant>&
    settingsOf (const std::string& file) const;
    [[nodiscard]] TimelineView* globalTimeline () const { return m_globalTimeline; }
    void refreshGlobalTimeline ();
    void refreshGlobalTimelineNow ();
    // the preview at the playhead of the global timeline, nothing lets the scene play as it does on its own
    void previewTimeline (std::optional<int> frame, bool playing);
    void releaseTimeline ();
    // `--timeline` of the engine for a frame of the global timeline
    [[nodiscard]] QString timelineAt (int frame, bool playing) const;
    // where the preview is held or plays from, empty while the scene plays on its own
    [[nodiscard]] QString previewedTimeline () const { return m_preview->timeline (); }
    // an undo changes values too, they are no new keys
    void forgetAutoKeys () { m_autoKeysFrom.reset (); }
    void addAutoKeys ();
    [[nodiscard]] std::vector<WallpaperEngine::Editor::TimelineEdit::Track> allTracks () const;
    bool setCameraTrack (const WallpaperEngine::Editor::TimelineEdit::Track& track);
    void setCameraPathScope (const WallpaperEngine::Editor::TimelineEdit::Track& track, bool global);
    bool animatePath (int id);

    bool setPropertyAnimation (int id, const QString& key, nlohmann::json animation);
    static QString scriptTemplate (const QString& key, const nlohmann::json& value);

    bool removeProperty (const QString& key);
    bool setLightCookie (const QString& name);
    static std::vector<std::pair<std::string, nlohmann::json>> commonProperties ();
    bool setSceneValue (const QString& section, const QString& key, nlohmann::json value);
    void changeSelected (const glm::dmat4& change);
    void undo ();
    void redo ();

private:
    void rebuildObjects ();
    void rebuildObjectsNow ();
    bool m_rebuildFailed = false;
    void schedulePreview ();
    void refreshPreview ();
    void showPreview ();
    // a live picture as a dma-buf (PreviewRenderer::dmabufFrame): drawn by the GPU, nothing read back; when this window
    // cannot import it the live preview restarts without dma-buf and the CPU pictures are used
    void showDmabufFrame (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& incoming);

public:
    QImage previewPicture ();
    // whether the live preview's pictures are drawn by the GPU now (for the checks)
    [[nodiscard]] bool previewOnGpu () const;
    void disableGpuPreview ();
    bool collectGpuFrames (int count, int timeoutMs);
    // the width the live preview is drawn at for a picture shown `shownWidth` device pixels wide (before the scene's
    // own width caps it)
    static int previewWidthFor (double shownWidth) {
	return shownWidth > 2100 ? 2560 : shownWidth > 1400 ? 1920 : 1280;
    }

private:
    [[nodiscard]] QSize previewSize () const;
    void chooseImage ();
    void askSolid ();
    void askText ();
    void chooseSound ();
    void choosePuppet ();
    void askRename ();
    void showPropertyMenu (const QPoint& where);
    [[nodiscard]] nlohmann::json effectDefinition (const std::string& file) const;
    [[nodiscard]] WallpaperEngine::Editor::EffectPackager::Effect effectFor (const std::string& name) const;
    [[nodiscard]] std::string effectFileAt (int row) const;
    [[nodiscard]] bool effectVersionDiffers (const std::string& name) const;
    void addCreationButtons (class AddAssetDialog& dialog);
    void chooseEffect ();
    void choosePreset ();
    void chooseEffectToRemove ();
    void updateSelectionOutline ();
    void updateSpaceGizmo ();
    [[nodiscard]] std::optional<std::pair<glm::dvec3, glm::dvec3>> modelBox (const std::string& path) const;
    [[nodiscard]] std::vector<QRectF> hitboxes () const;
    [[nodiscard]] std::vector<std::pair<QPointF, int>> controlPointMarks () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> collisionOperatorShapes () const;
    void eachShownLayer (
	const char* key, const std::function<void (const nlohmann::json& object, const LayerSpace& space)>& visit
    ) const;
    void eachShownPuppet (const std::function<void (const PuppetFacts& facts, const LayerSpace& space)>& visit) const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> capsuleShapes () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> puppetOutlineShapes () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> lightConeShapes () const;
    void applyStatsMode ();
    // the rows of the viewport's stats overlay: the live preview's pictures per second, the textures the project holds
    // (MB, estimated from the texture headers), how many dynamic lights the scene has
    void countFrame ();
    // the names of the project's files in a folder of it, unsaved ones included
    [[nodiscard]] std::set<std::string> projectFilesIn (const std::string& top) const;
    void updateStatsRows ();
    int addProjectStatsRows (
	const PreviewRenderer::EngineStats& engine,
	const std::function<void (const QString&, const QString&, bool)>& add
    );
    bool dragObject (int id, double dx, double dy, bool commit);
    [[nodiscard]] std::pair<double, double> dragDelta (QPointF point) const;
    void rebuildProperties ();
    void rebuildPropertiesNow ();
    void rebuildSceneSettings ();
    void rebuildEffectSettings ();
    void updateActions ();
    void chooseFolder ();
    void chooseProject ();
    void chooseNewWallpaper ();
    void chooseNewVideo ();
    void newVideoFrom (const QString& path);
    void newWebFrom (const QString& path);
    void chooseNewWeb ();
    void chooseWebPreview ();
    void editWebProperties ();
    void showWebPreview ();
    void connectViewportDrag ();
    void viewportPressed (QPointF point, Qt::KeyboardModifiers modifiers);
    void viewportMoved (QPointF point);
    void viewportReleased (QPointF point);
    [[nodiscard]] bool holdsSelected (QPointF point, const std::vector<int>& layers) const;
    void clickLayer (QPointF point, Qt::KeyboardModifiers modifiers);
    [[nodiscard]] std::optional<WallpaperEngine::Editor::SceneView::Ray> rayUnder (QPointF scenePoint) const;
    [[nodiscard]] std::vector<WallpaperEngine::Editor::SceneView::Box>
    layerBoxes (const std::vector<int>* only = nullptr) const;
    struct SpaceDrag {
	int id = -1;
	int axis = 0;
	ViewportWidget::SpacePart kind = ViewportWidget::SpacePart::Move;
	glm::dvec3 origin;
	glm::dvec3 along;
	double from = 0.0;
	double now = 0.0;
    };
    std::optional<SpaceDrag> m_spaceDrag;
    [[nodiscard]] std::optional<ViewportWidget::SpaceGizmo> spaceGizmo () const;
    [[nodiscard]] glm::dmat4 draggedPlace (int id) const;
    void keepSelected (std::vector<int> layers);
    // the selected layers that hang below no other selected one: what the gizmo changes, about the middle of their
    // places
    [[nodiscard]] std::vector<int> movedLayers () const;
    [[nodiscard]] glm::dvec3 movedMiddle () const;
    [[nodiscard]] std::vector<WallpaperEngine::Editor::SceneView::Hit> pathsUnder (QPointF point) const;
    bool pressOnSpaceGizmo (QPointF point);
    void dragSpace (QPointF point, bool commit);
    WallpaperEngine::Editor::SceneView::Steps m_steps;
    QTimer m_stepTimer;
    QPointF m_pressedAt;
    Qt::KeyboardModifiers m_pressedWith;
    bool m_pressMoved = false;
    bool m_pressedPath = false;
    int m_steppedTo = -1;
    bool pressOnSelection (QPointF point, ViewportWidget::Gizmo gizmo, bool locked);
    void createPreview ();
    void createObjectTrees ();
    void createVideoPanel ();
    void connectTreeSignals ();
    void connectEffectSettingsSignals ();
    void connectSceneSettingsSignals ();
    void connectObjectTreeSignals ();
    void connectPropertyTreeSignals ();
    void buildPanes ();
    void buildLeftTabs ();
    void buildAssetsPane ();
    void buildLogPane ();
    void buildUserPropertiesPane ();
    void buildPropertyPanels ();
    void connectPropertyForm ();
    void buildToolbar ();
    void buildMenus ();
    void buildFileMenu ();
    void buildEditMenu ();
    void buildViewMenu ();
    void buildWorkshopMenu ();
    void buildHelpMenu ();
    // the picker of the original's Add Asset window (presets, renderables, utilities) and what it does with the pick
    void showAddAsset ();
    PresetThumbnails* presetThumbnails ();
    void fillThumbnails (AddAssetDialog& dialog);
    [[nodiscard]] std::vector<AddAssetDialog::Group> effectGroups () const;
    void startFrom (const QString& path);
    void askSettings ();
    void cleanProject ();
    void deleteProject ();
    void openProjectFolder ();
    struct Attachment {
	int layer = -1;
	std::string name;
	std::string label;
    };

    void bindUserProperty (const BindingTarget& target);
    [[nodiscard]] const nlohmann::json* boundValue (const BindingTarget& target) const;
    // as it is stored, or the default of an effect's setting that is not stored yet
    [[nodiscard]] nlohmann::json bindableValue (const BindingTarget& target) const;
    [[nodiscard]] std::vector<std::string> bindableTypes (const BindingTarget& target) const;
    [[nodiscard]] std::optional<WallpaperEngine::Editor::EffectPackager::Constant>
    effectConstant (const BindingTarget& target) const;
    std::optional<nlohmann::json> askUserLink (const std::vector<std::string>& types, const nlohmann::json& current);
    [[nodiscard]] std::vector<Attachment> sceneAttachments () const;
    [[nodiscard]] QString attachmentScript (const Attachment& attachment, const std::string& angle) const;
    void bindAttachment (const BindingTarget& target, const std::string& angle);
    void fillRowMenu (const QString& row, QMenu* menu, const nlohmann::json& shown);
    void fillEffectSettingMenu (QMenu* menu, const QTreeWidgetItem* item);
    void
    fillTextureMenu (QMenu* menu, const nlohmann::json& current, const std::function<void (const QString& name)>& set);
    void chooseEffectTexture (int effectId, int pass, size_t slot);
    bool changeEffectPass (
	int effectId, int pass, const std::function<void (const nlohmann::json& effect, nlohmann::json& pass)>& change
    );
    void showGlobalTimeline ();
    void refreshUserProperties ();
    void refreshUserPropertiesNow ();
    void updateUserPropertyVisibility ();
    [[nodiscard]] std::optional<WallpaperEngine::Editor::PropertyCondition::Value>
    conditionValue (const std::string& name) const;
    QWidget* userPropertyRow (const std::string& name, const nlohmann::json& entry);
    void
    addUserSlider (QHBoxLayout* line, const QString& key, const nlohmann::json& entry, const nlohmann::json& value);
    void addUserBool (QHBoxLayout* line, const QString& key, const nlohmann::json& entry, const nlohmann::json& value);
    void addUserColor (QHBoxLayout* line, const QString& key, const nlohmann::json& entry, const nlohmann::json& value);
    void addUserCombo (QHBoxLayout* line, const QString& key, const nlohmann::json& entry, const nlohmann::json& value);
    void addUserPath (QHBoxLayout* line, const QString& key, const nlohmann::json& entry, const nlohmann::json& value);
    void addUserText (QHBoxLayout* line, const QString& key, const nlohmann::json& entry, const nlohmann::json& value);
    void editUserProperty (const QString& name);
    void addUserProperty ();
    void askUserProperty (const std::string& name, const nlohmann::json& existing);
    void bindScript (const BindingTarget& target);
    void editParticleFile (const QString& file);
    void bindAnimation (const BindingTarget& target);
    bool setBoundAnimation (const BindingTarget& target, nlohmann::json animation);
    void askPathAnimation (const QString& key);
    [[nodiscard]] bool followsClosedPath (int id, const QString& key) const;
    void askProjectSettings ();
    bool showWorkshopRules ();
    // the original shows a scene with its toolbar and layers, a video or web page with only its files and the preview
    void setSimpleLayout (bool simple);
    void log (const QString& line) const;
    void fillFiles ();
    void fillSceneFiles ();
    void watchPage ();
    void unwatchPage ();
    void chooseReplaceVideo ();
    void optimizeVideo ();
    void enterVideoMode ();
    void leaveVideoMode ();
    void showVideoFrame (double fraction);
    void chooseFromLibrary ();
    void chooseFromBackup ();
    void
    chooseLibraryItem (const QString& title, const std::vector<WallpaperEngine::Editor::WallpaperSource::Item>& items);
    void saveAsClicked ();
    void chooseExportWallpaper ();
    void publishToWorkshop ();
    void updateOnWorkshop ();
    void handToWeManager (bool asNewItem);
    // hands the given arguments to we_manager; a message tells what to do by hand when it cannot be started
    bool startManager (const QStringList& arguments, const QString& title, const QString& fallback);
    void applyPreviewMode ();
    void showLivePreview ();
    void updateViewportMode ();
    bool stageProject (const std::filesystem::path& folder, QString* error);
    void showAssetCreationEntries ();
    [[nodiscard]] std::vector<AddAssetDialog::Group> assetPackGroups () const;
    void addAssetPackById (const QString& id);
    // File > Apply Wallpaper: the wallpaper is exported into the editor's library folder and we_manager is asked to
    // show it (`--apply <folder>`)
    void applyWallpaper ();
    void finishMediaOpen (const std::filesystem::path& folder, const QString& info, const QString& kind);
    // with grabInstead the window is only shown and grabbed into it
    void askProjectDetails (QImage* grabInstead = nullptr);
    void fillRecentMenu ();
    void refreshRowIcons (QTreeWidgetItem* hovered);
    void ensurePreviewFile ();
    void closeEvent (QCloseEvent* event) override;
    bool eventFilter (QObject* watched, QEvent* event) override;
    void dragEnterEvent (QDragEnterEvent* event) override;
    void dragMoveEvent (QDragMoveEvent* event) override;
    void dragLeaveEvent (QDragLeaveEvent* event) override;
    void dropEvent (QDropEvent* event) override;
    void takeTyped ();
    void saveClicked ();
    void chooseExport ();

    std::unique_ptr<WallpaperEngine::Editor::ProjectBuilder> m_project;
    std::optional<std::filesystem::path> m_folder;
    std::map<std::string, QByteArray> m_known;
    [[nodiscard]] bool mayOverwrite ();
    int m_selected = -1;
    bool m_rebuilding = false;
    QTreeWidget* m_objects = nullptr;
    QTreeWidget* m_properties = nullptr;
    QTreeWidget* m_sceneSettings = nullptr;
    QTreeWidget* m_effectSettings = nullptr;
    QAction* m_undo = nullptr;
    QAction* m_redo = nullptr;
    QAction* m_save = nullptr;
    QMenu* m_recent = nullptr;
    std::vector<QAction*> m_sceneOnly;
    QAction* m_gizmoActions[4] = { nullptr, nullptr, nullptr, nullptr };
    QAction* m_gridAction = nullptr;
    QAction* m_closeAction = nullptr;
    QAction* m_selectionBoxAction = nullptr;
    QAction* m_statsAction = nullptr;
    QAction* m_runAction = nullptr;
    QAction* m_liveAction = nullptr;
    // View > Show Stats: 0 never, 1 automatically (while the live preview runs), 2 always
    int m_statsMode = 0;
    QList<QAction*> m_statsChoices;
    bool m_showHitboxes = false;
    bool m_showControlPoints = false;
    bool m_showCollision = false;
    bool m_showCapsules = false;
    bool m_showPuppetOutline = false;
    bool m_showLightCones = false;
    QAction* m_desktopAction = nullptr;
    QAction* m_phoneAction = nullptr;
    QMenu* m_viewMenu = nullptr;
    QAction* m_templateAction = nullptr;
    QAction* m_applyAction = nullptr;
    QAction* m_lowFpsAction = nullptr;
    QAction* m_cameraPreviewAction = nullptr;
    QAction* m_assetCreationAction = nullptr;
    QAction* m_shareAssetsAction = nullptr;
    QAction* m_cleanStorageAction = nullptr;
    QAction* m_exportVideoAction = nullptr;
    QString m_hierarchyError;
    bool m_saveLayout = false;
    QAction* m_detailsAction = nullptr;
    QToolBar* m_toolbar = nullptr;
    QToolBar* m_railBar = nullptr;
    QToolBar* m_viewBar = nullptr;
    QHBoxLayout* m_stageRow = nullptr;
    QVBoxLayout* m_stageColumn = nullptr;
    QAction* m_bottomPanelAction = nullptr;
    // the original's layout: [left tabs | [preview over bottom tabs] | right tabs]
    QSplitter* m_mainSplit = nullptr;
    // of the panes of a scene, while a video or page has fewer
    QList<int> m_sceneSizes;
    QSplitter* m_centerSplit = nullptr;
    QTabWidget* m_leftTabs = nullptr;
    std::unique_ptr<MaskPaintDialog> m_painter;
    std::function<void (const QImage&)> m_paintSave;
    int m_brushTab = -1;
    int m_tabBeforePaint = 0;
    std::vector<bool> m_tabsBeforePaint;
    QTabWidget* m_centerTabs = nullptr;
    QTabWidget* m_bottomTabs = nullptr;
    QTabWidget* m_rightTabs = nullptr;
    int m_layersTab = -1;
    int m_sceneOptionsTab = -1;
    int m_filesTab = -1;
    int m_projectTab = -1;
    QPushButton* m_addAssetButton = nullptr;
    PropertyForm* m_form = nullptr;
    QStackedWidget* m_propertiesStack = nullptr;
    TexturePanel* m_texturePanel = nullptr;
    QString m_texturePath;
    MaterialPanel* m_materialPanel = nullptr;
    QPointer<MaterialPanel> m_spriteMaterial;
    QString m_materialPath;
    std::string m_lastFilePath;
    QElapsedTimer m_lastFileClock;
    std::unique_ptr<QTemporaryDir> m_externalDir;
    std::unique_ptr<QTemporaryDir> m_embeddedPreviews;
    QFileSystemWatcher* m_externalWatcher = nullptr;
    std::map<QString, int> m_externalLayers;
    static constexpr int EXTERNAL_PAUSE_MS = 250;
    std::map<QString, QElapsedTimer> m_externalChanged;
    // saved while a window is open, taken over when it is closed
    std::set<QString> m_externalHeld;
    void takeExternal (const QString& path);
    std::map<QString, QPixmap> m_texturePictures;
    QString m_assetsDir;
    std::string m_ghostPath;
    QSizeF m_ghostSize;
    QPixmap m_ghostPicture;
    QListWidget* m_assetsList = nullptr;
    std::vector<std::string> m_assetsShown;
    PropertyForm* m_sceneForm = nullptr;
    QTreeWidget* m_files = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QWidget* m_userPropertiesPane = nullptr;
    void buildGlobalTimelinePane ();
    void globalTrackMenu (int index, QPoint at);
    void globalTracksEdited (const std::vector<int>& tracks);

    QWidget* m_globalTimelinePane = nullptr;
    TimelineView* m_globalTimeline = nullptr;
    class QLabel* m_globalTimelineState = nullptr;
    std::vector<WallpaperEngine::Editor::TimelineEdit::Track> m_globalTracks;
    struct EffectFacts {
	std::map<std::string, std::optional<std::string>> read;
	std::vector<WallpaperEngine::Editor::EffectPackager::Constant> constants;
	std::vector<WallpaperEngine::Editor::EffectPackager::Combo> combos;
	std::vector<WallpaperEngine::Editor::EffectPackager::MaskSlot> pictures;
    };

    [[nodiscard]] const EffectFacts& effectFacts (const std::string& file) const;

    mutable std::map<std::string, EffectFacts> m_effectFacts;
    // which text of a file a cache was made from; the file sink forgets what an edit replaces
    struct FileStamp {
	const void* data = nullptr;
	uintmax_t size = 0;
	std::filesystem::file_time_type written;
	bool operator== (const FileStamp&) const = default;
    };

    [[nodiscard]] FileStamp stampOf (const std::string& path) const;
    mutable std::map<std::string, std::pair<FileStamp, PuppetFacts>> m_puppetFacts;

    struct ModelBox {
	FileStamp stamp;
	std::optional<std::pair<glm::dvec3, glm::dvec3>> box;
    };

    mutable std::map<std::string, ModelBox> m_modelBoxes;
    bool m_filesStale = false;
    bool m_globalEditing = false;
    std::optional<std::vector<WallpaperEngine::Editor::TimelineEdit::Track>> m_autoKeysFrom;
    QListWidget* m_userList = nullptr;
    QMap<QString, QString> m_previewValues;
    VideoPanel* m_videoPanel = nullptr;
    VideoOptimizer* m_optimizer = nullptr;
    std::optional<WallpaperEngine::Editor::VideoWallpaper::Settings> m_video;
    // as project.json was read or written the last time
    WallpaperEngine::Editor::VideoWallpaper::Settings m_videoSaved;
    void takeForeignSettings ();
    WallpaperEngine::Editor::VideoWallpaper::Info m_videoInfo;
    bool m_videoDirty = false;
    double m_videoFraction = 0.1;
    // a video wallpaper drawn by the engine (View > Live preview) instead of a decoded frame
    bool m_videoLive = false;
    double m_liveFramesPerSecond = 0.0;
    ViewportWidget* m_viewport = nullptr;
    QWidget* m_viewportHost = nullptr;
    QStackedLayout* m_viewportStack = nullptr;
    PreviewGlWidget* m_viewportGl = nullptr;
    bool m_glDisabled = false;
    int m_dragId = -1;
    QElapsedTimer m_frameClock;
    QElapsedTimer m_statsClock;
    double m_framesPerSecond = 0.0;
    bool m_autosave = true;
    // the changes were given up, no edit came after that
    bool m_discarded = false;
    QString m_imageEditor;
    QTimer* m_autosaveTimer = nullptr;
    int m_pointOfView = -1;
    int m_resizeId = -1;
    int m_rotateId = -1;
    int m_dragAxis = -1;
    struct PathDrag {
	int point = 0;
	int part = 0;
	bool moved = false;
    };
    [[nodiscard]] const nlohmann::json* selectedPath () const;
    void showPaths ();
    int m_pathObject = -1;
    int m_pathShown = -1;
    int m_pathPoint = -1;
    std::optional<PathDrag> m_pathDrag;
    nlohmann::json m_pathDraft;
    bool m_logClearOnRun = false;
    bool m_logAutoScroll = true;
    nlohmann::json m_copiedLayer;
    nlohmann::json m_copiedProperties;
    const void* m_copiedFrom = nullptr;
    nlohmann::json m_copiedTransform;
    nlohmann::json m_copiedEffect;
    nlohmann::json m_copiedEffects;
    using Files = std::map<std::string, WallpaperEngine::Editor::SharedBytes>;
    // what the copied effects have from their wallpaper, which another one may not have
    Files m_copiedEffectFiles;
    Files m_copiedEffectsFiles;
    [[nodiscard]] Files effectFiles (const nlohmann::json& effects) const;
    void bringFiles (const Files& files);
    double m_rotateAngle = 0.0;
    double m_rotateFrom = 0.0;
    QPointF m_rotateCentre;
    QPointF m_resizeCentre;
    QSizeF m_resizeHalf;
    double m_resizeFactor = 1.0;
    // the undo list as it was when a slider of the form was taken: a drag is one step
    size_t m_sliderDepth = 0;
    double m_dragX = 0.0;
    double m_dragY = 0.0;
    QTimer* m_previewTimer = nullptr;
    QTimer* m_shownSizeTimer = nullptr;
    QSize m_previewLaunchSize;
    PreviewRenderer* m_preview = nullptr;
    std::unique_ptr<PresetThumbnails> m_thumbnails;
    QMap<QString, QString> m_presetTiles;
    QFileSystemWatcher* m_pageWatcher = nullptr;
    QImage m_image;
    QImage m_picture;
    QString m_assets;
    std::filesystem::path m_workspace;
    std::vector<std::filesystem::path> m_extraLibraryRoots;
    QSpinBox* m_frameBox = nullptr;
};

bool runSmokeCheck (EditorWindow& window);
bool runMenuCheck (EditorWindow& window);
bool runWorkshopCheck (EditorWindow& window, const std::filesystem::path& root);
bool runStressCheck (EditorWindow& window, unsigned seed, int steps);
bool runSheetCase (EditorWindow& window, const std::filesystem::path& folder);
bool runPsdCase (EditorWindow& window, const std::filesystem::path& folder);
bool runPuppetCase (EditorWindow& window, const std::filesystem::path& folder);
bool runPathCase (EditorWindow& window, const std::filesystem::path& folder);
}
