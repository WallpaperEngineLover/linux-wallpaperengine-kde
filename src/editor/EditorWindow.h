#pragma once

#include "ImportModelDialog.h"
#include "ViewportWidget.h"
#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"
#include <filesystem>
#include <functional>
#include <memory>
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

#include "AddAssetDialog.h"
#include "ImportImageDialog.h"
#include "NewWallpaperDialog.h"
#include "PreviewRenderer.h"
#include "PuppetWarpDialog.h"
#include "TexturePickerDialog.h"
#include "WallpaperEngine/Editor/AssetPack.h"
#include "WallpaperEngine/Editor/ProjectBuilder.h"
#include "WallpaperEngine/Editor/PropertyCondition.h"
#include "WallpaperEngine/Editor/PublishFolder.h"
#include "WallpaperEngine/Editor/VideoExport.h"
#include "WallpaperEngine/Editor/VideoWallpaper.h"
#include "WallpaperEngine/Editor/WallpaperSource.h"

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
struct LayerPose {
    double x = 0.0, y = 0.0, z = 0.0;
    double rz = 0.0;
    double sx = 1.0, sy = 1.0, sz = 1.0;
};

class PropertyForm;
class MaskPaintDialog;
class MaterialPanel;
class TexturePanel;
class PresetThumbnails;
class VideoOptimizer;
class VideoPanel;
class ViewportWidget;
class PreviewGlWidget;

class EditorWindow : public QMainWindow {
    Q_OBJECT

public:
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
    void reportFailure (const QString& what);
    [[nodiscard]] QString previewProblem () const;
    [[nodiscard]] QString previewEngine () const;
    // the toolbar's Low FPS Simulation (the live preview runs at 15 frames a second) and the limit the preview is under
    // (0: none)
    void setLowFpsSimulation (bool on);
    [[nodiscard]] int previewFpsLimit () const;
    bool renderPreviewNow (QImage* image, QString* error);
    [[nodiscard]] PreviewRenderer::EngineStats previewStats () const { return m_preview->engineStats (); }

    // where new wallpapers and working copies of library items are made (default: the user's data folder /
    // linux-wallpaperengine / editor / projects)
    void setWorkspace (const std::filesystem::path& path);
    [[nodiscard]] const std::filesystem::path& workspace () const { return m_workspace; }
    void addLibraryRoot (const std::filesystem::path& root);
    [[nodiscard]] std::vector<std::filesystem::path> libraryRoots () const;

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
    };
    [[nodiscard]] Details projectDetails () const;
    bool setProjectDetails (const Details& details);
    [[nodiscard]] bool hasUnsavedChanges () const;
    bool maybeSave ();
    bool save (QString* error = nullptr);
    bool exportPackage (const std::filesystem::path& file, QString* error = nullptr);
    void newProject (int width, int height);

    WallpaperEngine::Editor::ProjectBuilder* project () { return m_project.get (); }
    ViewportWidget* viewport () { return m_viewport; }
    [[nodiscard]] int selectedObject () const { return m_selected; }
    [[nodiscard]] QString workshopUrl () const;
    [[nodiscard]] QString uploadedItemId () const;
    [[nodiscard]] std::optional<WallpaperEngine::Editor::PublishFolder::ItemId> itemToUpdate () const;
    // the folder that holds the wallpapers made to be applied (we_manager lists it as a library) and the export of the
    // open project into it
    static std::filesystem::path applyLibrary ();
    bool exportForApplying (std::filesystem::path* folder, QString* error);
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
	const WallpaperEngine::Editor::TextureOptions& options,
	const std::pair<std::string, std::vector<uint8_t>>& settings
    );
    void addNormalMap (const std::string& material, const WallpaperEngine::Editor::TextureImage& normal);
    int importImage (
	const QString& path, const QString& name, const WallpaperEngine::Editor::TextureOptions& options, bool crop,
	QString* error, const QString& normalMap = {}, int cropPadding = 0
    );
    [[nodiscard]] std::optional<ImportImageDialog::Previous> previousImport (const QString& name) const;
    // Align with Background: the layer of a cropped import goes where its picture lay in the original (the middle of
    // the scene plus the model's `cropoffset`, angles and scale reset like Center does), false for a layer without it
    bool alignWithBackground (int id);
    [[nodiscard]] bool hasCropOffset (int id) const;
    int addImageFile (const QString& path, QString* error = nullptr);
    int addModelFile (const QString& path, QString* error = nullptr, const ImportModelDialog::Result* chosen = nullptr);
    std::optional<ImportModelDialog::Result> askModelOptions (const QString& path);
    int addPuppetFile (const QString& path, int subdivision, double swayDegrees, QString* error = nullptr);
    int addSolid (const QString& name, int width, int height);
    [[nodiscard]] bool scenePerspective () const;
    [[nodiscard]] QVector3D flyOffset () const { return m_flyOffset; }
    void flyView (QVector3D distance);
    [[nodiscard]] QVector3D viewFocus () const;
    int addLight (const QString& type);
    // Add Asset > Utilities: "composelayer", "projectlayer" or "fullscreenlayer" (named like the original's window),
    // and an empty Transform
    int addComposition (const QString& kind);
    int addTransform ();
    int addCamera ();
    int addText (const QString& text);
    int addParticles (const QString& name);
    std::vector<std::pair<std::string, size_t>> availablePresets (std::vector<std::string>* labels = nullptr) const;
    std::vector<int> addPreset (const std::string& name, size_t variant, QString* error = nullptr);
    bool addFileToSelectedSound (const QString& path, QString* error = nullptr);
    bool removeFileFromSelectedSound (int index);
    int addSoundFile (const QString& path, QString* error = nullptr);
    void removeSelected ();
    [[nodiscard]] std::vector<int> selectedLayerIds () const;
    void selectLayers (const std::vector<int>& ids);
    [[nodiscard]] std::vector<std::string> availableEffects () const;
    int addEffect (const QString& name, QString* error = nullptr);
    void removeEffect (int effectId);
    bool setEffectConstant (int effectId, int pass, const QString& key, nlohmann::json value);
    [[nodiscard]] int pickObject (double x, double y) const;
    [[nodiscard]] QSize sceneSize () const;
    QVector3D m_flyOffset;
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
    void joinNewFiles (const std::vector<std::string>& known);
    void addCompanionFile (const std::string& path, std::vector<uint8_t> bytes);
    void
    recordCompanion (const std::string& path, std::optional<std::vector<uint8_t>> before, std::vector<uint8_t> bytes);
    [[nodiscard]] std::optional<std::vector<uint8_t>> diskFile (const std::string& path) const;
    [[nodiscard]] std::optional<std::vector<uint8_t>> currentFile (const std::string& path) const;
    [[nodiscard]] bool hasFile (const std::string& path) const;
    [[nodiscard]] std::optional<std::string> currentText (const std::string& path) const;
    void hookFiles ();
    void refreshFilePanes ();
    bool setEmitterConnection (int index, int layerId);
    bool setCollisionConnection (int index, int layerId);
    bool setLayerConnection (const std::string& type, int index, int layerId);
    nlohmann::json cameraPaths (bool add);
    bool setCameraPaths (const nlohmann::json& file);
    void editCameraPaths (bool add);
    [[nodiscard]] QString layerTextureName (int id) const;
    [[nodiscard]] QStringList parentAttachments (int id) const;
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
    bool applyPuppetWarp (int id, const PuppetWarpDialog::Settings& settings, QString* error = nullptr);
    void configureModel (int id);
    bool applyModelEditor (
	const std::string& modelPath, const nlohmann::json& editor, QString* error = nullptr, bool joinPrevious = false
    );
    void applyModelLayers (int id, const nlohmann::json& layers, const nlohmann::json& before);
    void setWarpAnimationLayer (int id, const PuppetWarpDialog::Settings& settings);
    void ensureChannelEffect (int id);
    nlohmann::json applyTextureChannels (
	int id, const std::string& base, const WallpaperEngine::Editor::TextureImage& picture,
	const PuppetWarpDialog::Settings& settings, nlohmann::json& source
    );
    [[nodiscard]] bool textureShared (const QString& name) const;
    void foregroundSeparation ();
    bool applyForegroundSeparation (
	int id, const WallpaperEngine::Editor::TextureImage& foreground,
	const WallpaperEngine::Editor::TextureImage& background, QString* error
    );
    void characterSheetCreation ();
    int applyCharacterSheet (int id, const WallpaperEngine::Editor::TextureImage& sheet, QString* error = nullptr);
    std::optional<WallpaperEngine::Editor::TextureImage> layerTexture (int id);
    [[nodiscard]] QString layerTextureNameOf (int id) const { return layerTextureName (id); }
    [[nodiscard]] std::string projectFileText (const std::string& path) const { return projectText (path); }
    std::optional<WallpaperEngine::Editor::TextureImage> layerTextureOf (int id) { return layerTexture (id); }
    void editLayerExternally ();
    // the Paint button of an emitter's Opacity mask: the connected layer's picture and the current mask (or a black
    // one) go into `MaskPaintDialog`, the result is written as the original's 256 x 256 R8 texture (`saveEmitterMask`)
    // and set as the connection's mask
    // the selected light as another kind (the Type of its properties): the keys of the old kind go, the new one's come,
    // one Undo step; false when nothing was changed
    bool setLightType (const QString& type);
    void formValue (const QString& key, const nlohmann::json& value);
    bool paintEmitterMask (int index);
    // Paint over the preview like the original: the brush panel replaces the left tabs, the viewport shows the mask
    // over `layerId`'s box and its left drags are the strokes; OK hands the mask to `save`, Cancel drops it. False
    // (nothing happened) when there is no preview or the layer has no box, the caller then asks in a window
    bool
    paintOverPreview (std::unique_ptr<MaskPaintDialog> painter, int layerId, std::function<void (const QImage&)> save);
    [[nodiscard]] bool paintingOverPreview () const { return m_painter != nullptr; }
    void endPaintOverPreview (bool accepted);
    bool paintEffectMask (int effectId, int pass, size_t slot, const QString& mode);
    bool saveEffectMask (int effectId, int pass, size_t slot, const QString& mode, const QImage& mask);
    bool setEffectTexture (int effectId, int pass, size_t slot, const QString& texture);
    bool saveEmitterMask (int index, const QImage& mask);
    bool setEmitterMask (int index, const QString& texture);
    void fillAssets ();
    void enterAssets (const QString& dir);
    bool showMaterial (const QString& path);
    bool showTexture (const QString& path);
    bool retargetTexture (const QString& path, const WallpaperEngine::Editor::TextureOptions& options);
    bool exportTexturePicture (const QString& path, const QString& png);
    bool replaceTexturePicture (
	const QString& path, const QString& picture, const WallpaperEngine::Editor::TextureOptions& options,
	QString* error = nullptr
    );
    QString newMaterial (const QString& name);
    void browseMaterialTexture (int slot, const QString& combo);
    // the texture of a name (materials/<name>.tex of the project, else of the assets) as a picture; null when it cannot
    // be read or decoded
    QPixmap texturePixmap (const QString& name);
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
    [[nodiscard]] nlohmann::json modelOf (const nlohmann::json& object) const;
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
    // moves an object by an offset in scene units: one undoable edit of its origin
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
    bool browseWorkshopAssets (const QString& kind = "asset");
    bool deleteWorkshopUploads ();
    bool chooseUploadedWallpaper ();
    bool setUploadTarget (const QString& itemId, QString* error = nullptr);
    [[nodiscard]] std::vector<WallpaperEngine::Editor::AssetPack::Pack> assetPacks () const;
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
    bool writePose (int id, const LayerPose& pose);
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
    bool setUserProperty (const std::string& name, nlohmann::json entry);
    bool removeUserProperty (const std::string& name);
    bool setPropertyScript (int id, const QString& key, const QString& source);
    bool setPropertyAnimation (int id, const QString& key, const nlohmann::json& animation);
    static QString scriptTemplate (const QString& key, const nlohmann::json& value);

    bool removeProperty (const QString& key);
    bool setLightCookie (const QString& name);
    static std::vector<std::pair<std::string, nlohmann::json>> commonProperties ();
    bool setSceneValue (const QString& section, const QString& key, nlohmann::json value);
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
    void chooseEffect ();
    void choosePreset ();
    void chooseEffectToRemove ();
    void updateSelectionOutline ();
    [[nodiscard]] std::vector<QRectF> hitboxes () const;
    [[nodiscard]] std::vector<std::pair<QPointF, int>> controlPointMarks () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> collisionOperatorShapes () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> capsuleShapes () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> puppetOutlineShapes () const;
    [[nodiscard]] std::vector<ViewportWidget::CollisionShape> lightConeShapes () const;
    void applyStatsMode ();
    // the rows of the viewport's stats overlay: the live preview's pictures per second, the textures the project holds
    // (MB, estimated from the texture headers), how many dynamic lights the scene has
    void updateStatsRows ();
    int addProjectStatsRows (const std::function<void (const QString&, const QString&, bool)>& add);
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
    void viewportPressed (QPointF point);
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
    void bindUserProperty (const QString& key);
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
    void bindScript (const QString& key);
    void editParticleFile (const QString& file);
    void bindAnimation (const QString& key);
    void askProjectSettings ();
    bool showWorkshopRules ();
    // the original shows a scene with its toolbar and layers, a video or web page with only its files and the preview
    void setSimpleLayout (bool simple);
    void log (const QString& line);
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
    void dropEvent (QDropEvent* event) override;
    void saveClicked ();
    void chooseExport ();

    std::unique_ptr<WallpaperEngine::Editor::ProjectBuilder> m_project;
    std::optional<std::filesystem::path> m_folder;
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
    QString m_materialPath;
    std::string m_lastFilePath;
    QElapsedTimer m_lastFileClock;
    std::unique_ptr<QTemporaryDir> m_externalDir;
    QFileSystemWatcher* m_externalWatcher = nullptr;
    std::map<QString, int> m_externalLayers;
    std::map<QString, QPixmap> m_texturePictures;
    QString m_assetsDir;
    QListWidget* m_assetsList = nullptr;
    PropertyForm* m_sceneForm = nullptr;
    QTreeWidget* m_files = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QWidget* m_userPropertiesPane = nullptr;
    QListWidget* m_userList = nullptr;
    QMap<QString, QString> m_previewValues;
    VideoPanel* m_videoPanel = nullptr;
    VideoOptimizer* m_optimizer = nullptr;
    std::optional<WallpaperEngine::Editor::VideoWallpaper::Settings> m_video;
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
    double m_framesPerSecond = 0.0;
    bool m_autosave = true;
    QString m_imageEditor;
    QTimer* m_autosaveTimer = nullptr;
    int m_pointOfView = -1;
    int m_resizeId = -1;
    int m_rotateId = -1;
    int m_dragAxis = -1;
    bool m_logClearOnRun = false;
    bool m_logAutoScroll = true;
    nlohmann::json m_copiedLayer;
    nlohmann::json m_copiedProperties;
    const void* m_copiedFrom = nullptr;
    nlohmann::json m_copiedTransform;
    nlohmann::json m_copiedEffect;
    nlohmann::json m_copiedEffects;
    double m_rotateAngle = 0.0;
    QPointF m_rotateCentre;
    QPointF m_resizeCentre;
    QSizeF m_resizeHalf;
    double m_resizeFactor = 1.0;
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
bool runWorkshopCheck (EditorWindow& window, const std::filesystem::path& root);
bool runStressCheck (EditorWindow& window, unsigned seed, int steps);
}
