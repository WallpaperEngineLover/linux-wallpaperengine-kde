#include "EditorWindow.h"
#include "DmabufImporter.h"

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
#include "WallpaperEngine/Editor/SkeletalIkPreview.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/TextureChannels.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"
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
#include "WallpaperEngine/Data/Utils/LowerCase.h"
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
using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::numberField;
using WallpaperEngine::Editor::ProjectBuilder;
using WallpaperEngine::Editor::readText;
using WallpaperEngine::Editor::stringField;
using WallpaperEngine::Editor::tryReadBytes;
using WallpaperEngine::Editor::tryReadText;

namespace Editor {
namespace {
    class LayerTree : public QTreeWidget {
    public:
	std::function<void (int, int, bool)> dropped;

    protected:
	// the original's "L" from a parent down to each of its children, and the line that carries on past a child that
	// has later siblings
	void drawBranches (QPainter* painter, const QRect& rect, const QModelIndex& index) const override {
	    QTreeWidget::drawBranches (painter, rect, index);

	    QTreeWidgetItem* item = itemFromIndex (index);

	    if (item == nullptr || item->parent () == nullptr) {
		return;
	    }

	    const int step = indentation ();
	    int depth = 0;

	    for (const QTreeWidgetItem* up = item->parent (); up != nullptr; up = up->parent ()) {
		depth++;
	    }

	    painter->save ();
	    painter->setPen (QPen (QColor (96, 96, 96), 1));

	    const auto last = [] (QTreeWidgetItem* node) {
		const QTreeWidgetItem* parent = node->parent ();

		return parent != nullptr && parent->indexOfChild (node) == parent->childCount () - 1;
	    };
	    QTreeWidgetItem* node = itemFromIndex (index);

	    for (int level = depth; level >= 1; level--) {
		const int x = rect.left () + (level - 1) * step + step / 2;

		if (node == item) {
		    const int middle = rect.top () + rect.height () / 2;
		    const int reach = rect.left () + depth * step + (item->childCount () > 0 ? step / 2 - 7 : step - 3);

		    painter->drawLine (x, rect.top (), x, last (node) ? middle : rect.bottom ());
		    painter->drawLine (x, middle, reach, middle);
		} else if (!last (node)) {
		    painter->drawLine (x, rect.top (), x, rect.bottom ());
		}

		node = node->parent ();
	    }

	    painter->restore ();
	}

	void dropEvent (QDropEvent* event) override {
	    QTreeWidgetItem* dragged = currentItem ();
	    QTreeWidgetItem* over = itemAt (event->position ().toPoint ());

	    event->ignore ();

	    if (dragged == nullptr || !dropped) {
		return;
	    }

	    bool below = over == nullptr || dropIndicatorPosition () != QAbstractItemView::AboveItem;

	    if (over == nullptr && topLevelItemCount () > 0) {
		over = topLevelItem (topLevelItemCount () - 1);
		below = true;
	    }

	    if (over != nullptr && over != dragged) {
		dropped (
		    dragged->data (0, Qt::UserRole + 1).toInt (), over->data (0, Qt::UserRole + 1).toInt (), below
		);
	    }
	}
    };
    constexpr int ID_ROLE = Qt::UserRole + 1;
    constexpr int KEY_ROLE = Qt::UserRole + 2;
    constexpr int SECTION_ROLE = Qt::UserRole + 3;
    constexpr int EFFECT_ROLE = Qt::UserRole + 4;
    constexpr int PASS_ROLE = Qt::UserRole + 5;
    constexpr int MASK_SLOT_ROLE = Qt::UserRole + 6;
    constexpr int MASK_MODE_ROLE = Qt::UserRole + 7;

    double angleOf (const json& object) {
	if (const auto angles = PropertyEditors::vectorField (object, "angles"); angles && angles->size () >= 3) {
	    return (*angles)[2];
	}

	return 0.0;
    }

    QPointF turnedAbout (QPointF point, QPointF centre, double radians) {
	const double c = std::cos (radians);
	const double s = std::sin (radians);
	const QPointF d = point - centre;

	return { centre.x () + d.x () * c - d.y () * s, centre.y () + d.x () * s + d.y () * c };
    }

    std::optional<QRectF> boundsOf (const json& object) {
	const auto origin = PropertyEditors::vectorField (object, "origin");

	if (!origin) {
	    return std::nullopt;
	}

	double width = 64.0;
	double height = 64.0;

	if (const auto size = PropertyEditors::vectorField (object, "size")) {
	    width = (*size)[0];
	    height = (*size)[1];
	}

	if (const auto scale = PropertyEditors::vectorField (object, "scale")) {
	    width *= std::abs ((*scale)[0]);
	    height *= std::abs ((*scale)[1]);
	}

	return QRectF ((*origin)[0] - width / 2.0, (*origin)[1] - height / 2.0, width, height);
    }

    // the icon of a layer in the list: the original's star for a particle system, a picture for an image, a rectangle
    // for a solid, and so on
    QIcon layerIcon (const json& object, bool) {
	const QColor colour = Colours::text;

	if (!Icons::available ()) {
	    return {};
	}

	if (object.contains ("camera")) {
	    return Icons::icon ("camera-movie", colour, 14);
	}

	if (object.contains ("particle")) {
	    return Icons::icon ("star", colour, 14, true);
	}

	if (object.contains ("sound")) {
	    return Icons::icon ("volume-up", colour, 14);
	}

	if (object.contains ("text")) {
	    return Icons::icon ("font", colour, 14);
	}

	if (object.contains ("light")) {
	    return Icons::icon ("lightbulb", colour, 14, true);
	}

	if (object.contains ("model")) {
	    return Icons::icon ("cube", colour, 14);
	}

	if (hasString (object, "image")
	    && object["image"].get<std::string> ().find ("solidlayer") != std::string::npos) {
	    return Icons::icon ("square", colour, 14);
	}

	return Icons::icon ("image", colour, 14, true);
    }

    QString kindOf (const json& object) {
	for (const char* key : { "image", "particle", "sound", "text", "light", "model", "camera" }) {
	    if (object.contains (key)) {
		return key;
	    }
	}

	return "object";
    }

    // a wait cursor and a message while a big file is copied (the window does not repaint during the copy itself)
    struct BusyCopy {
	explicit BusyCopy (QStatusBar* bar, const QString& what) {
	    bar->showMessage (what);
	    QApplication::setOverrideCursor (Qt::WaitCursor);
	    QApplication::processEvents ();
	}

	~BusyCopy () { QApplication::restoreOverrideCursor (); }
    };

    std::string readFile (const std::filesystem::path& path) { return readText (path); }

    // written aside and renamed over the old file: a full disk leaves the old one, and a file that is somebody else's
    // link is replaced, not written through (it would change both names)
    bool writeFile (const std::filesystem::path& path, const void* data, size_t size) {
	std::error_code error;

	std::filesystem::create_directories (path.parent_path (), error);

	return WallpaperEngine::Data::Utils::writeFileAtomic (
	    path, std::string_view (static_cast<const char*> (data), size)
	);
    }
}

void EditorWindow::viewportPressed (QPointF point) {
    m_dragId = -1;
    m_resizeId = -1;
    m_rotateId = -1;
    m_dragAxis = -1;

    const auto gizmo = m_viewport->gizmo ();
    const bool locked = m_form != nullptr && m_form->locked ();

    if (pressOnSelection (point, gizmo, locked)) {
	return;
    }

    m_dragId = pickObject (point.x (), point.y ());
    m_dragX = point.x ();
    m_dragY = point.y ();

    if (m_dragId >= 0) {
	selectObject (m_dragId);
    }

    if (gizmo == ViewportWidget::Gizmo::Rotate || gizmo == ViewportWidget::Gizmo::Scale
	|| (m_form != nullptr && m_form->locked ())) {
	m_dragId = -1;
    }
}

bool EditorWindow::pressOnSelection (QPointF point, ViewportWidget::Gizmo gizmo, bool locked) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    if (const json* object = m_project->scene ().object (m_selected)) {
	if (const auto bounds = boundsOf (*object)) {
	    const QPointF at = m_viewport->toWidget (point);
	    const double angle = angleOf (*object);

	    for (int axis = 0; axis < 2 && !locked; axis++) {
		if (const auto tip = m_viewport->translateHandle (axis);
		    tip && std::abs (tip->x () - at.x ()) <= 12.0 && std::abs (tip->y () - at.y ()) <= 12.0) {
		    m_dragId = m_selected;
		    m_dragAxis = axis;
		    m_dragX = point.x ();
		    m_dragY = point.y ();

		    return true;
		}
	    }

	    if (locked) {
		m_dragId = pickObject (point.x (), point.y ());

		if (m_dragId >= 0) {
		    selectObject (m_dragId);
		}

		m_dragId = -1;

		return true;
	    }

	    if (const auto handle = m_viewport->rotationHandle ();
		handle && std::abs (handle->x () - at.x ()) <= 10.0 && std::abs (handle->y () - at.y ()) <= 10.0) {
		m_rotateId = m_selected;
		m_rotateCentre = bounds->center ();
		m_rotateAngle = angle;

		return true;
	    }

	    for (const QPointF corner :
		 { bounds->topLeft (), bounds->topRight (), bounds->bottomLeft (), bounds->bottomRight () }) {
		const QPointF c = m_viewport->toWidget (turnedAbout (corner, bounds->center (), angle));

		if ((gizmo == ViewportWidget::Gizmo::Multi || gizmo == ViewportWidget::Gizmo::Scale)
		    && std::abs (c.x () - at.x ()) <= 9.0 && std::abs (c.y () - at.y ()) <= 9.0) {
		    m_resizeId = m_selected;
		    m_resizeCentre = bounds->center ();
		    m_resizeHalf = { bounds->width () / 2.0, bounds->height () / 2.0 };
		    m_resizeFactor = 1.0;
		    m_rotateAngle = angle;

		    return true;
		}
	    }
	}
    }

    return false;
}

void EditorWindow::connectViewportDrag () {
    connect (m_viewport, &ViewportWidget::pressed, this, &EditorWindow::viewportPressed);
    connect (m_viewport, &ViewportWidget::moved, this, [this] (QPointF point) {
	if (m_rotateId >= 0) {
	    m_rotateAngle
		= std::atan2 (point.y () - m_rotateCentre.y (), point.x () - m_rotateCentre.x ()) - M_PI / 2.0;
	    m_viewport->setSelectionAngle (m_rotateAngle);
	} else if (m_resizeId >= 0) {
	    const QPointF local = turnedAbout (point, m_resizeCentre, -m_rotateAngle);
	    const double fx = std::abs (local.x () - m_resizeCentre.x ()) / std::max (1e-6, m_resizeHalf.width ());
	    const double fy = std::abs (local.y () - m_resizeCentre.y ()) / std::max (1e-6, m_resizeHalf.height ());

	    m_resizeFactor = std::max (0.05, std::max (fx, fy));
	    m_viewport->setSelection (QRectF (
		m_resizeCentre.x () - m_resizeHalf.width () * m_resizeFactor,
		m_resizeCentre.y () - m_resizeHalf.height () * m_resizeFactor,
		m_resizeHalf.width () * 2.0 * m_resizeFactor, m_resizeHalf.height () * 2.0 * m_resizeFactor
	    ));
	} else if (m_dragId >= 0) {
	    const auto [dx, dy] = dragDelta (point);

	    dragObject (m_dragId, dx, dy, false);
	}
    });
    connect (m_viewport, &ViewportWidget::released, this, [this] (QPointF point) {
	if (m_rotateId >= 0) {
	    const int id = m_rotateId;

	    m_rotateId = -1;

	    if (!rotateObject (id, m_rotateAngle)) {
		updateSelectionOutline ();
	    }

	    return;
	}

	if (m_resizeId >= 0) {
	    const int id = m_resizeId;

	    m_resizeId = -1;

	    if (std::abs (m_resizeFactor - 1.0) > 1e-3) {
		resizeObject (id, m_resizeFactor);
	    } else {
		updateSelectionOutline ();
	    }

	    return;
	}

	if (m_dragId >= 0) {
	    const auto [dx, dy] = dragDelta (point);

	    dragObject (m_dragId, dx, dy, true);
	}

	m_dragId = -1;
	m_dragAxis = -1;
    });
}

void EditorWindow::createPreview () {
    m_preview = new PreviewRenderer (this);

    m_frameBox = new QSpinBox;
    auto* frames = m_frameBox;

    frames->setRange (1, 5000);
    frames->setValue (m_preview->delayFrames ());
    frames->setPrefix ("frame ");
    frames->setToolTip ("The preview shows the scene after this many frames");

    connect (frames, &QSpinBox::valueChanged, this, &EditorWindow::setPreviewFrame);
    m_previewTimer = new QTimer (this);
    m_previewTimer->setSingleShot (true);
    m_previewTimer->setInterval (400);
    connect (m_previewTimer, &QTimer::timeout, this, &EditorWindow::refreshPreview);

    {
	QSettings settings = editorSettings ();

	m_autosave = settings.value ("autosave", true).toBool ();
	m_imageEditor = settings.value ("imageEditor").toString ();
    }

    m_autosaveTimer = new QTimer (this);
    m_autosaveTimer->setInterval (60000);
    connect (m_autosaveTimer, &QTimer::timeout, this, [this] { autosaveNow (); });
    m_autosaveTimer->start ();
    m_preview->setDmabuf (
	qEnvironmentVariableIsEmpty ("LWE_EDITOR_NO_DMABUF")
	&& (QGuiApplication::platformName () == "wayland" || QGuiApplication::platformName () == "xcb"
	    || QGuiApplication::platformName () == "wayland-egl")
    );

    if (m_preview->dmabuf ()) {
	if (const auto node = DmabufImporter::sharingNode ()) {
	    m_preview->setRenderNode (*node);
	} else {
	    m_preview->setDmabuf (false);
	}
    }

    connect (m_preview, &PreviewRenderer::dmabufFrame, this, &EditorWindow::showDmabufFrame);
    connect (m_preview, &PreviewRenderer::rendered, this, [this] (const QImage& image) {
	if (m_viewport->glBacked ()) {
	    m_viewport->setGlBacked (false);
	}

	m_image = image;

	if (m_frameClock.isValid () && m_frameClock.elapsed () > 0) {
	    const double now = 1000.0 / static_cast<double> (m_frameClock.elapsed ());

	    m_framesPerSecond = m_framesPerSecond == 0.0 ? now : m_framesPerSecond * 0.8 + now * 0.2;
	}

	m_frameClock.restart ();

	if (m_viewport->showsStats ()) {
	    updateStatsRows ();
	}

	if (isWebProject () || (m_video && m_videoLive)) {
	    m_viewport->setSceneSize ({ image.width (), image.height () });
	    m_viewport->setImage (m_image);

	    return;
	}

	showPreview ();

	if (!m_preview->live ()) {
	    statusBar ()->showMessage ("preview drawn", 3000);
	}
    });
    connect (m_viewport, &ViewportWidget::pointer, this, [this] (QPointF fraction, bool down) {
	m_preview->setCursor (fraction, down && (isWebProject () || m_videoLive));
    });
    connect (m_preview, &PreviewRenderer::failed, this, [this] (const QString& reason) {
	statusBar ()->showMessage ("preview: " + reason.section ('\n', 0, 0));
    });
}

void EditorWindow::createObjectTrees () {
    auto* layers = new LayerTree;

    m_objects = layers;
    m_objects->setDragDropMode (QAbstractItemView::InternalMove);
    m_objects->setDropIndicatorShown (true);
    layers->dropped = [this] (int dragged, int target, bool below) { dropLayer (dragged, target, below); };
    m_objects->setHeaderLabels ({ "Objects", "Id", "Shown", "" });
    m_objects->header ()->setStretchLastSection (false);
    m_objects->header ()->setSectionResizeMode (0, QHeaderView::Stretch);
    m_objects->header ()->setSectionResizeMode (1, QHeaderView::ResizeToContents);
    m_objects->header ()->setSectionResizeMode (2, QHeaderView::Fixed);
    m_objects->header ()->setSectionResizeMode (3, QHeaderView::Fixed);
    m_objects->header ()->resizeSection (2, 26);
    m_objects->header ()->resizeSection (3, 26);
    m_objects->setSelectionMode (QAbstractItemView::ExtendedSelection);

    m_properties = new QTreeWidget;
    m_properties->setHeaderLabels ({ "Property", "Value" });
    m_properties->setRootIsDecorated (false);
    m_properties->setEditTriggers (QAbstractItemView::NoEditTriggers);

    m_sceneSettings = new QTreeWidget;
    m_sceneSettings->setHeaderLabels ({ "Scene setting", "Value" });
    m_sceneSettings->setRootIsDecorated (false);
    m_sceneSettings->setEditTriggers (QAbstractItemView::NoEditTriggers);

    m_effectSettings = new QTreeWidget;
    m_effectSettings->setHeaderLabels ({ "Effect", "Value" });
    m_effectSettings->setEditTriggers (QAbstractItemView::NoEditTriggers);
    m_effectSettings->setContextMenuPolicy (Qt::CustomContextMenu);
}

void EditorWindow::createVideoPanel () {
    m_optimizer = new VideoOptimizer (this);
    m_videoPanel = new VideoPanel;
    connect (m_videoPanel, &VideoPanel::changed, this, [this] { setVideoSettings (m_videoPanel->settings ()); });
    connect (m_videoPanel, &VideoPanel::previewFractionChanged, this, [this] (double fraction) {
	setVideoPreviewFraction (fraction);
    });
    connect (m_videoPanel, &VideoPanel::usePreviewRequested, this, [this] { useVideoFrameAsPreview (); });
    connect (m_videoPanel, &VideoPanel::replaceVideoRequested, this, &EditorWindow::chooseReplaceVideo);
    connect (m_videoPanel, &VideoPanel::optimizeRequested, this, &EditorWindow::optimizeVideo);
    connect (m_videoPanel, &VideoPanel::choosePreviewRequested, this, &EditorWindow::chooseWebPreview);
    connect (m_videoPanel, &VideoPanel::propertiesRequested, this, &EditorWindow::editWebProperties);
}

void EditorWindow::connectTreeSignals () {
    connectEffectSettingsSignals ();
    connectSceneSettingsSignals ();
    connectObjectTreeSignals ();
    connectPropertyTreeSignals ();
}

void EditorWindow::connectEffectSettingsSignals () {
    connect (m_effectSettings, &QTreeWidget::itemDoubleClicked, this, [this] (QTreeWidgetItem* item, int column) {
	if (item->data (0, MASK_SLOT_ROLE).isValid ()) {
	    paintEffectMask (
		item->data (0, EFFECT_ROLE).toInt (), item->data (0, PASS_ROLE).toInt (),
		static_cast<size_t> (item->data (0, MASK_SLOT_ROLE).toInt ()),
		item->data (0, MASK_MODE_ROLE).toString ()
	    );

	    return;
	}

	if (column != 1 || !item->data (0, EFFECT_ROLE).isValid () || !item->data (0, KEY_ROLE).isValid ()) {
	    return;
	}

	const QString key = item->data (0, KEY_ROLE).toString ();
	const json shown = json::parse (item->data (1, Qt::UserRole).toString ().toStdString (), nullptr, false);

	if (shown.is_discarded () || shown.is_null ()) {
	    return;
	}

	if (auto value = PropertyEditors::edit (this, key, shown)) {
	    setEffectConstant (
		item->data (0, EFFECT_ROLE).toInt (), item->data (0, PASS_ROLE).toInt (), key, std::move (*value)
	    );
	}
    });
    connect (m_effectSettings, &QTreeWidget::customContextMenuRequested, this, [this] (const QPoint& where) {
	auto* item = m_effectSettings->itemAt (where);

	if (item != nullptr && item->data (0, MASK_SLOT_ROLE).isValid ()) {
	    QMenu maskMenu (this);
	    const int effectId = item->data (0, EFFECT_ROLE).toInt ();
	    const int pass = item->data (0, PASS_ROLE).toInt ();
	    const size_t slot = static_cast<size_t> (item->data (0, MASK_SLOT_ROLE).toInt ());
	    const QString mode = item->data (0, MASK_MODE_ROLE).toString ();

	    maskMenu.addAction ("Paint...", this, [this, effectId, pass, slot, mode] {
		paintEffectMask (effectId, pass, slot, mode);
	    });
	    maskMenu.addAction ("Back to the default", this, [this, effectId, pass, slot] {
		setEffectTexture (effectId, pass, slot, QString ());
	    });
	    maskMenu.exec (m_effectSettings->viewport ()->mapToGlobal (where));

	    return;
	}

	if (item == nullptr || !item->data (0, KEY_ROLE).isValid ()) {
	    return;
	}

	QMenu menu (this);

	menu.addAction ("Back to the default", this, [this, item] {
	    setEffectConstant (
		item->data (0, EFFECT_ROLE).toInt (), item->data (0, PASS_ROLE).toInt (),
		item->data (0, KEY_ROLE).toString (), json ()
	    );
	});
	menu.exec (m_effectSettings->viewport ()->mapToGlobal (where));
    });
}

void EditorWindow::connectSceneSettingsSignals () {
    connect (m_sceneSettings, &QTreeWidget::itemDoubleClicked, this, [this] (QTreeWidgetItem* item, int column) {
	if (column != 1 || m_project == nullptr) {
	    return;
	}

	const QString section = item->data (0, SECTION_ROLE).toString ();
	const QString key = item->data (0, KEY_ROLE).toString ();
	const json& root = m_project->scene ().root ();

	if (const auto value = PropertyEditors::edit (this, key, root[section.toStdString ()][key.toStdString ()])) {
	    setSceneValue (section, key, *value);
	}
    });
}

void EditorWindow::connectObjectTreeSignals () {
    connect (m_objects, &QTreeWidget::currentItemChanged, this, [this] (QTreeWidgetItem* item) {
	if (m_rebuilding) {
	    return;
	}

	m_selected = item != nullptr ? item->data (0, ID_ROLE).toInt () : -1;

	refreshRowIcons (nullptr);

	m_propertiesStack->setCurrentWidget (m_form);
	rebuildProperties ();
    });

    connect (m_objects, &QTreeWidget::itemClicked, this, [this] (QTreeWidgetItem* item, int column) {
	if (m_rebuilding) {
	    return;
	}

	if (column == 3 && item == m_objects->currentItem ()) {
	    removeSelected ();

	    return;
	}

	if (column != 2 || !item->data (2, Qt::UserRole).isValid () || item->icon (2).isNull ()) {
	    return;
	}

	setVisible (item->data (0, ID_ROLE).toInt (), !item->data (2, Qt::UserRole).toBool ());
    });
    m_objects->setMouseTracking (true);
    connect (m_objects, &QTreeWidget::itemEntered, this, [this] (QTreeWidgetItem* item) { refreshRowIcons (item); });
    m_objects->viewport ()->installEventFilter (this);
    m_objects->setContextMenuPolicy (Qt::CustomContextMenu);
    connect (m_objects, &QTreeWidget::customContextMenuRequested, this, [this] (const QPoint& where) {
	showLayerMenu (m_objects->viewport ()->mapToGlobal (where));
    });
    connect (m_objects, &QTreeWidget::itemDoubleClicked, this, [this] (QTreeWidgetItem*, int column) {
	if (column == 0) {
	    askRename ();
	}
    });

    m_properties->setContextMenuPolicy (Qt::CustomContextMenu);
}

void EditorWindow::connectPropertyTreeSignals () {
    connect (m_properties, &QTreeWidget::customContextMenuRequested, this, &EditorWindow::showPropertyMenu);
    connect (m_properties, &QTreeWidget::itemDoubleClicked, this, [this] (QTreeWidgetItem* item, int column) {
	if (column != 1 || m_project == nullptr || m_selected < 0) {
	    return;
	}

	const QString key = item->data (0, KEY_ROLE).toString ();
	const json* object = m_project->scene ().object (m_selected);

	if (object == nullptr || !object->contains (key.toStdString ())) {
	    return;
	}

	if (const auto value = PropertyEditors::edit (this, key, (*object)[key.toStdString ()])) {
	    setPropertyValue (key, *value);
	}
    });
}

EditorWindow::EditorWindow () {
    setWindowTitle ("linux-wallpaperengine editor");
    resize (1280, 800);
    setAcceptDrops (true);

    m_viewportHost = new QWidget;
    m_viewportStack = new QStackedLayout (m_viewportHost);
    m_viewportStack->setStackingMode (QStackedLayout::StackAll);
    m_viewportStack->setContentsMargins (0, 0, 0, 0);
    m_viewport = new ViewportWidget (m_viewportHost);
    m_viewportStack->addWidget (m_viewport);

    connectViewportDrag ();

    // the preview is drawn at the size the picture is shown at (1280, 1920 or 2560 wide): a bigger window or a zoom
    // resizes the engine's window once the view has been still for a moment (a restart when no live engine runs)
    m_shownSizeTimer = new QTimer (this);
    m_shownSizeTimer->setSingleShot (true);
    m_shownSizeTimer->setInterval (1200);
    connect (m_shownSizeTimer, &QTimer::timeout, this, [this] {
	if (m_project != nullptr && !m_video && !isWebProject () && m_previewLaunchSize.isValid ()
	    && previewSize () != m_previewLaunchSize) {
	    if (m_preview->resizeLive (previewSize ())) {
		m_previewLaunchSize = previewSize ();
	    } else {
		schedulePreview ();
	    }
	}
    });
    connect (m_viewport, &ViewportWidget::shownSizeChanged, m_shownSizeTimer, qOverload<> (&QTimer::start));

    createPreview ();
    createObjectTrees ();
    createVideoPanel ();
    connectTreeSignals ();

    buildPanes ();
    buildMenus ();
    buildToolbar ();

    {
	const QString fromEnvironment = qEnvironmentVariable ("LWE_EDITOR_WORKSPACE");

	m_workspace = (fromEnvironment.isEmpty () ? dataRoot () + "/editor/projects" : fromEnvironment).toStdString ();
    }

    statusBar ()->showMessage ("no project");
    updateActions ();
}

void EditorWindow::log (const QString& line) {
    if (m_log == nullptr) {
	return;
    }

    QScrollBar* bar = m_log->verticalScrollBar ();
    const int kept = bar->value ();

    m_log->appendPlainText (QTime::currentTime ().toString ("HH:mm:ss") + "  " + line);

    if (!m_logAutoScroll) {
	bar->setValue (kept);
    }
}

namespace {
    QTabWidget* makeTabs () {
	auto* widget = new QTabWidget;

	widget->setDocumentMode (false);
	widget->setMovable (false);
	widget->setUsesScrollButtons (true);

	return widget;
    }
}

void EditorWindow::buildLeftTabs () {
    using namespace Colours;

    m_leftTabs = makeTabs ();

    auto* layers = new QWidget;
    auto* layersLayout = new QVBoxLayout (layers);

    layersLayout->setContentsMargins (4, 4, 4, 4);
    layersLayout->setSpacing (4);
    m_addAssetButton = new QPushButton (Icons::icon ("plus", Qt::white, 14), " Add Asset");
    m_addAssetButton->setProperty ("primary", true);
    m_addAssetButton->setMinimumHeight (26);
    connect (m_addAssetButton, &QPushButton::clicked, this, &EditorWindow::showAddAsset);
    layersLayout->addWidget (m_addAssetButton);
    m_objects->setHeaderHidden (true);
    m_objects->setColumnHidden (1, true);
    m_objects->setIconSize (QSize (14, 14));
    layersLayout->addWidget (m_objects, 1);
    m_layersTab = m_leftTabs->addTab (layers, "Layers");
    m_sceneForm = new PropertyForm;
    m_sceneOptionsTab = m_leftTabs->addTab (m_sceneForm, "Scene options");
    connect (m_sceneForm, &PropertyForm::valueChanged, this, [this] (const QString& full, const json& value) {
	const int dot = full.indexOf ('.');

	if (dot > 0) {
	    setSceneValue (full.left (dot), full.mid (dot + 1), value);
	}
    });

    m_files = new QTreeWidget;
    m_files->setHeaderHidden (true);
    m_files->setIconSize (QSize (14, 14));
    m_filesTab = m_leftTabs->addTab (m_files, "Imported Files");
    connect (m_files, &QTreeWidget::itemClicked, this, [this] (QTreeWidgetItem* item) {
	const QString path = item->data (0, Qt::UserRole).toString ();

	if (m_video || path.isEmpty ()) {
	    return;
	}

	if (path.endsWith (".tex") && path.startsWith ("materials/")) {
	    showTexture (path);
	} else if (path.endsWith (".json") && path.startsWith ("materials/")) {
	    showMaterial (path);
	}
    });
    connect (m_files, &QTreeWidget::itemDoubleClicked, this, [this] (QTreeWidgetItem* item) {
	const QString path = item->data (0, Qt::UserRole).toString ();

	if (!m_video && path.startsWith ("particles/") && path.endsWith (".json")) {
	    editParticleFile (path);
	}
    });
    m_projectTab = m_leftTabs->addTab (m_videoPanel, "Wallpaper");

    for (const int hidden : { m_projectTab }) {
	m_leftTabs->tabBar ()->setTabData (hidden, m_leftTabs->tabIcon (hidden));
	m_leftTabs->setTabIcon (hidden, QIcon ());
	m_leftTabs->setTabVisible (hidden, false);
    }
}

void EditorWindow::buildAssetsPane () {
    using namespace Colours;

    auto* assets = new QListWidget;

    assets->setViewMode (QListView::IconMode);
    assets->setIconSize (QSize (34, 34));
    assets->setGridSize (QSize (100, 76));
    assets->setMovement (QListView::Static);
    assets->setResizeMode (QListView::Adjust);
    assets->setWordWrap (true);
    assets->setObjectName ("assets");
    assets->setContextMenuPolicy (Qt::CustomContextMenu);
    m_assetsList = assets;
    m_bottomTabs->addTab (assets, "Assets");
    connect (assets, &QListWidget::itemDoubleClicked, this, [this] (QListWidgetItem* item) {
	if (item->data (Qt::UserRole + 2).toString () == "dir") {
	    enterAssets (item->data (Qt::UserRole + 1).toString ());
	} else if (item->data (Qt::UserRole + 2).toString () == "particle") {
	    editParticleFile (item->data (Qt::UserRole + 1).toString ());
	}
    });
    connect (assets, &QListWidget::itemClicked, this, [this] (QListWidgetItem* item) {
	if (item->data (Qt::UserRole + 2).toString () == "material") {
	    showMaterial (item->data (Qt::UserRole + 1).toString ());
	} else if (item->data (Qt::UserRole + 2).toString () == "texture") {
	    showTexture (item->data (Qt::UserRole + 1).toString ());
	}
    });
    connect (assets, &QWidget::customContextMenuRequested, this, [this] (const QPoint& where) {
	if (m_project == nullptr || m_video) {
	    return;
	}

	QMenu menu;
	QAction* create = menu.addAction (Icons::icon ("file-plus", Colours::text, 14), "New Material");

	if (menu.exec (m_assetsList->viewport ()->mapToGlobal (where)) == create) {
	    bool ok = false;
	    const QString name = QInputDialog::getText (
		this, "New Material", "Enter filename for the new material:", QLineEdit::Normal, QString (), &ok
	    );

	    if (ok && !name.trimmed ().isEmpty () && newMaterial (name.trimmed ()).isEmpty ()) {
		QMessageBox::warning (this, "New Material", "That name is taken or is not a file name.");
	    }
	}
    });
}

void EditorWindow::buildLogPane () {
    using namespace Colours;

    auto* logPane = new QWidget;
    auto* logLayout = new QVBoxLayout (logPane);
    auto* logButtons = new QHBoxLayout;

    logLayout->setContentsMargins (4, 4, 4, 4);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly (true);
    m_log->setMaximumBlockCount (2000);
    m_log->setStyleSheet ("QPlainTextEdit { border: none; font-family: monospace; font-size: 12px; }");

    // the original's three log buttons: clear, clear on run (here: when the preview restarts) and auto scroll
    const auto logButton = [this, logButtons] (const char* glyph, const char* tip, bool toggle, bool on) {
	auto* button = new QToolButton;

	button->setIcon (Icons::icon (glyph, text, 14));
	button->setToolTip (tip);
	button->setCheckable (toggle);
	button->setChecked (on);
	button->setStyleSheet (
	    "QToolButton { background-color: #2e323b; border: 1px solid #3a3f4a; padding: 4px 6px; } QToolButton:hover "
	    "{ background-color: #373c47; }"
	    " QToolButton:checked { background-color: #7567f0; border-color: #7567f0; }"
	);
	logButtons->addWidget (button);

	return button;
    };

    logButtons->addStretch (1);
    connect (logButton ("trash", "Clear log", false, false), &QToolButton::clicked, m_log, &QPlainTextEdit::clear);
    connect (logButton ("recycle", "Clear log on run", true, false), &QToolButton::toggled, this, [this] (bool on) {
	m_logClearOnRun = on;
    });
    connect (logButton ("sort-amount-down", "Auto scroll", true, true), &QToolButton::toggled, this, [this] (bool on) {
	m_logAutoScroll = on;
    });
    logLayout->addLayout (logButtons);
    logLayout->addWidget (m_log, 1);
    m_bottomTabs->addTab (logPane, "Log");
}

void EditorWindow::buildUserPropertiesPane () {
    using namespace Colours;

    m_userPropertiesPane = new QWidget;

    auto* userLayout = new QVBoxLayout (m_userPropertiesPane);
    auto* addProperty = new QPushButton (Icons::icon ("plus", text, 12), " Add Property");
    auto* userList = new QListWidget;

    userLayout->setContentsMargins (4, 4, 4, 4);
    userList->setObjectName ("userProperties");
    userList->setStyleSheet ("QListWidget { border: none; }");
    userList->setContextMenuPolicy (Qt::CustomContextMenu);
    m_userList = userList;
    connect (userList, &QListWidget::itemDoubleClicked, this, [this] (QListWidgetItem* item) {
	editUserProperty (item->data (Qt::UserRole).toString ());
    });
    connect (userList, &QListWidget::customContextMenuRequested, this, [this, userList] (const QPoint& where) {
	QListWidgetItem* item = userList->itemAt (where);

	if (item == nullptr || m_video) {
	    return;
	}

	QMenu menu;
	const QString name = item->data (Qt::UserRole).toString ();

	menu.addAction ("Edit...", this, [this, name] { editUserProperty (name); });
	menu.addAction ("Remove", this, [this, name] { removeUserProperty (name.toStdString ()); });
	menu.exec (userList->viewport ()->mapToGlobal (where));
    });
    userLayout->addWidget (addProperty, 0, Qt::AlignLeft);
    userLayout->addWidget (userList, 1);
    m_bottomTabs->addTab (m_userPropertiesPane, "User Properties");
}

void EditorWindow::buildPropertyPanels () {
    using namespace Colours;

    m_form = new PropertyForm;
    m_materialPanel = new MaterialPanel;
    m_materialPanel->setPictureProvider ([this] (const QString& name) { return texturePixmap (name); });
    m_propertiesStack = new QStackedWidget;
    m_propertiesStack->addWidget (m_form);
    m_propertiesStack->addWidget (m_materialPanel);
    m_texturePanel = new TexturePanel;
    m_propertiesStack->addWidget (m_texturePanel);
    connect (m_texturePanel, &TexturePanel::optionsChanged, this, [this] {
	retargetTexture (m_texturePath, m_texturePanel->options ());
    });
    connect (m_texturePanel, &TexturePanel::exportRequested, this, [this] {
	const QString file = QFileDialog::getSaveFileName (
	    this, "Export Texture File", QFileInfo (m_texturePath).completeBaseName () + ".png", "PNG (*.png)"
	);

	if (!file.isEmpty () && !exportTexturePicture (m_texturePath, file)) {
	    QMessageBox::warning (this, "Export Texture File", "The picture of this texture could not be read.");
	}
    });
    connect (m_texturePanel, &TexturePanel::variantsRequested, this, [this] { editTextureVariants (m_texturePath); });
    connect (m_texturePanel, &TexturePanel::noiseRequested, this, [this] {
	QDialog dialog (this);
	auto* form = new QFormLayout (&dialog);
	auto* kernel = intSpin (2, 31, 5);
	auto* strength = intSpin (1, 255, 20);
	auto* buttons = okCancelBox (&dialog);

	dialog.setWindowTitle ("Reduce Noise");
	strength->setToolTip ("A smaller value smooths more, a larger one keeps more of the picture");
	form->addRow ("Kernel size", kernel);
	form->addRow ("Strength", strength);
	form->addRow (buttons);

	if (dialog.exec () == QDialog::Accepted) {
	    auto options = m_texturePanel->options ();

	    options.bilateralKernel = kernel->value ();
	    options.bilateralStrength = static_cast<float> (strength->value ());
	    retargetTexture (m_texturePath, options);
	}
    });
    connect (m_texturePanel, &TexturePanel::duplicateRequested, this, [this] {
	QString error;

	if (!duplicateLayerTexture (m_selected, &error)) {
	    QMessageBox::warning (this, "Duplicate Texture", error);
	}
    });
    connect (m_texturePanel, &TexturePanel::replaceRequested, this, [this] {
	const QString file = QFileDialog::getOpenFileName (this, "Replace Texture", {}, PICTURES_FILTER);
	QString error;

	if (!file.isEmpty () && !replaceTexturePicture (m_texturePath, file, m_texturePanel->options (), &error)) {
	    QMessageBox::warning (this, "Replace Texture", error);
	}
    });
    m_rightTabs->addTab (m_propertiesStack, "Properties");
    connect (m_materialPanel, &MaterialPanel::changed, this, [this] (const json& material) {
	if (m_project == nullptr || m_materialPath.isEmpty ()) {
	    return;
	}

	json written = material;

	if (written.contains ("passes") && written["passes"].is_array () && !written["passes"].empty ()
	    && written["passes"][0].is_object ()) {
	    for (const auto& [key, fallback] : { std::pair<const char*, const char*> { "alphawriting", "default" },
						 { "blending", "normal" },
						 { "cullmode", "normal" },
						 { "depthtest", "disabled" },
						 { "depthwrite", "disabled" } }) {
		if (!written["passes"][0].contains (key)) {
		    written["passes"][0][key] = fallback;
		}
	    }
	}

	const std::string out = WallpaperEngine::Editor::writeStyled (written);

	editProjectFile (m_materialPath.toStdString (), std::vector<uint8_t> (out.begin (), out.end ()), true);
	updateActions ();
	schedulePreview ();
    });
    connect (m_materialPanel, &MaterialPanel::browseTextureRequested, this, [this] (int slot, const QString& combo) {
	browseMaterialTexture (slot, combo);
    });
}

void EditorWindow::connectPropertyForm () {
    connect (m_form, &PropertyForm::valueChanged, this, [this] (const QString& key, const json& value) {
	formValue (key, value);
    });
    connect (m_form, &PropertyForm::visibleToggled, this, [this] (bool shown) {
	if (m_selected >= 0 && !m_rebuilding) {
	    setVisible (m_selected, shown);
	}
    });
    connect (m_form, &PropertyForm::bindAnimationRequested, this, [this] (const QString& key) { bindAnimation (key); });
    connect (m_form, &PropertyForm::addSoundRequested, this, [this] {
	const QString path
	    = QFileDialog::getOpenFileName (this, "Add a sound file", {}, "Audio (*.wav *.mp3 *.ogg *.flac)");
	QString error;

	if (!path.isEmpty () && !addFileToSelectedSound (path, &error)) {
	    QMessageBox::warning (this, "Add sound", error);
	}
    });
    connect (m_form, &PropertyForm::removeSoundRequested, this, [this] (int index) {
	removeFileFromSelectedSound (index);
    });
    connect (m_form, &PropertyForm::copyPropertiesRequested, this, [this] { copyProperties (); });
    connect (m_form, &PropertyForm::pastePropertiesRequested, this, [this] { pasteProperties (); });
    connect (m_form, &PropertyForm::bindScriptRequested, this, [this] (const QString& key) { bindScript (key); });
    connect (m_form, &PropertyForm::bindUserPropertyRequested, this, [this] (const QString& key) {
	bindUserProperty (key);
    });
    connect (m_form, &PropertyForm::collisionConnectionRequested, this, [this] (int index, int layerId) {
	setCollisionConnection (index, layerId);
    });
    connect (m_form, &PropertyForm::emitterConnectionRequested, this, [this] (int index, int layerId) {
	setEmitterConnection (index, layerId);
    });
    connect (m_form, &PropertyForm::importFontRequested, this, [this] {
	const QString file = QFileDialog::getOpenFileName (this, "Import Font File", {}, "Fonts (*.ttf *.otf)");
	QString error;

	if (!file.isEmpty () && !importFont (file, &error)) {
	    QMessageBox::warning (this, "Import Font File", error);
	}
    });
    connect (m_form, &PropertyForm::emitterMaskPaintRequested, this, [this] (int index) { paintEmitterMask (index); });
    connect (m_form, &PropertyForm::emitterMaskCleared, this, [this] (int index) {
	setEmitterMask (index, QString ());
    });
    connect (m_form, &PropertyForm::emitterMaskRequested, this, [this] (int index) {
	TexturePickerDialog dialog (
	    textureChoices (), [this] (const QString& name) { return texturePixmap (name); }, this
	);

	if (dialog.exec () == QDialog::Accepted && dialog.picked ()) {
	    setEmitterMask (index, *dialog.picked ());
	} else if (dialog.fileRequested ()) {
	    const QString picture = QFileDialog::getOpenFileName (this, "Choose a texture", {}, PICTURES_FILTER);
	    QString error;

	    if (!picture.isEmpty ()) {
		const QString name = importTexture (picture, &error);

		if (name.isEmpty ()) {
		    QMessageBox::warning (this, "Texture", error);
		} else {
		    setEmitterMask (index, name);
		}
	    }
	}
    });
    connect (m_form, &PropertyForm::cookieRequested, this, [this] {
	std::vector<TexturePickerDialog::Entry> cookies;

	for (const auto& entry : textureChoices ()) {
	    if (entry.name.startsWith ("cookie/")) {
		cookies.push_back (entry);
	    }
	}

	TexturePickerDialog dialog (cookies, [this] (const QString& name) { return texturePixmap (name); }, this);

	if (dialog.exec () == QDialog::Accepted && dialog.picked ()) {
	    setLightCookie (*dialog.picked ());
	}
    });
    connect (m_form, &PropertyForm::pointOfViewToggled, this, [this] (bool on) {
	setPointOfView (on ? m_selected : -1);
    });
    connect (m_viewport, &ViewportWidget::pointOfViewDragged, this, [this] (QPointF pixels, bool finished) {
	if (finished) {
	    movePointOfView (pixels.x (), pixels.y ());
	}
    });
    connect (m_viewport, &ViewportWidget::flyMoved, this, [this] (QVector3D distance) { flyView (distance); });
    connect (m_viewport, &ViewportWidget::viewReset, this, [this] {
	if (!m_flyOffset.isNull ()) {
	    m_flyOffset = {};
	    m_preview->setViewOffset ({});
	    schedulePreview ();
	}
    });
    connect (m_form, &PropertyForm::cameraPathsRequested, this, [this] (bool add) { editCameraPaths (add); });
    connect (m_form, &PropertyForm::resetInstanceRequested, this, [this] { removeProperty ("instanceoverride"); });
    connect (m_form, &PropertyForm::editPuppetWarpRequested, this, [this] (int id) { editPuppetWarp (id); });
    connect (m_form, &PropertyForm::configureModelRequested, this, [this] (int id) { configureModel (id); });
    connect (m_form, &PropertyForm::editParticleRequested, this, [this] (const QString& file) {
	editParticleFile (file);
    });
    connect (m_form, &PropertyForm::addEffectRequested, this, &EditorWindow::chooseEffect);
    connect (m_form, &PropertyForm::effectMenuRequested, this, [this] (int row, QPoint where) {
	QMenu menu (this);

	menu.addAction ("Copy Effect", this, [this, row] { copyEffectAt (row); });
	menu.addAction (
		"Paste Effect", this, [this] { pasteEffect (); }
	)->setEnabled (m_copiedEffect.is_object () && !m_copiedEffect.empty ());
	menu.addAction (
		"Paste Effect Settings", this, [this, row] { pasteEffectSettings (row); }
	)->setEnabled (m_copiedEffect.is_object () && !m_copiedEffect.empty ());
	menu.addAction ("Duplicate Effect", this, [this, row] { duplicateEffectAt (row); });
	menu.exec (where);
    });
    connect (m_form, &PropertyForm::editEffectsRequested, this, [this] { m_rightTabs->setCurrentIndex (1); });
}

void EditorWindow::buildPanes () {
    using namespace Colours;

    buildLeftTabs ();

    auto* stage = new QWidget;
    auto* stageColumn = new QVBoxLayout (stage);

    stageColumn->setContentsMargins (0, 0, 0, 0);
    stageColumn->setSpacing (0);
    m_stageRow = new QHBoxLayout;
    m_stageRow->setContentsMargins (0, 0, 0, 0);
    m_stageRow->setSpacing (0);
    m_stageRow->addWidget (m_viewportHost, 1);
    stageColumn->addLayout (m_stageRow, 1);
    m_stageColumn = stageColumn;
    m_centerTabs = makeTabs ();
    m_centerTabs->addTab (stage, "Preview");
    m_centerTabs->tabBar ()->hide ();
    m_bottomTabs = makeTabs ();

    buildAssetsPane ();
    buildLogPane ();
    buildUserPropertiesPane ();

    m_centerSplit = new QSplitter (Qt::Vertical);
    m_centerSplit->addWidget (m_centerTabs);
    m_centerSplit->addWidget (m_bottomTabs);
    m_centerSplit->setCollapsible (0, false);
    m_centerSplit->setStretchFactor (0, 1);
    m_centerSplit->setStretchFactor (1, 0);
    m_centerSplit->setSizes ({ 600, 165 });

    m_rightTabs = makeTabs ();
    buildPropertyPanels ();
    connectPropertyForm ();
    m_rightTabs->addTab (m_effectSettings, "Effects");

    m_mainSplit = new QSplitter (Qt::Horizontal);
    m_mainSplit->addWidget (m_leftTabs);
    m_mainSplit->addWidget (m_centerSplit);
    m_mainSplit->addWidget (m_rightTabs);
    m_mainSplit->setCollapsible (1, false);
    m_mainSplit->setStretchFactor (0, 0);
    m_mainSplit->setStretchFactor (1, 1);
    m_mainSplit->setStretchFactor (2, 0);
    m_mainSplit->setSizes ({ 250, 700, 300 });
    setCentralWidget (m_mainSplit);

    connect (statusBar (), &QStatusBar::messageChanged, this, [this] (const QString& message) {
	if (!message.isEmpty ()) {
	    log (message);
	}
    });
    connect (m_preview, &PreviewRenderer::failed, this, [this] (const QString& reason) { log ("preview: " + reason); });
}

void EditorWindow::setSimpleLayout (bool simple) {
    m_toolbar->setVisible (!simple);
    m_railBar->setVisible (!simple);
    m_viewBar->setVisible (!simple);
    m_rightTabs->setVisible (!simple);
    m_bottomTabs->setVisible (!simple && m_bottomPanelAction->isChecked ());
    const auto showTab = [this] (int tab, bool shown) {
	QTabBar* bar = m_leftTabs->tabBar ();

	if (!shown && !m_leftTabs->tabIcon (tab).isNull ()) {
	    bar->setTabData (tab, m_leftTabs->tabIcon (tab));
	    m_leftTabs->setTabIcon (tab, QIcon ());
	} else if (shown && m_leftTabs->tabIcon (tab).isNull () && bar->tabData (tab).canConvert<QIcon> ()) {
	    m_leftTabs->setTabIcon (tab, bar->tabData (tab).value<QIcon> ());
	}

	m_leftTabs->setTabVisible (tab, shown);
    };

    showTab (m_layersTab, !simple);
    showTab (m_sceneOptionsTab, !simple);
    showTab (m_filesTab, true);
    showTab (m_projectTab, simple);

    if (simple) {
	m_leftTabs->setCurrentIndex (m_filesTab);
	m_mainSplit->setSizes ({ 300, 800, 0 });
	fillFiles ();
    } else {
	m_leftTabs->setCurrentIndex (m_layersTab);
	m_mainSplit->setSizes ({ 250, 700, 300 });
	fillFiles ();
    }
}

void EditorWindow::fillFiles () {
    m_files->clear ();
    m_propertiesStack->setCurrentWidget (m_form);

    if (!m_folder) {
	return;
    }

    std::error_code ignored;

    m_assetsDir.clear ();
    fillAssets ();

    if (!m_video) {
	fillSceneFiles ();

	return;
    }

    const std::function<void (const std::filesystem::path&, QTreeWidgetItem*, int)> add
	= [&] (const std::filesystem::path& folder, QTreeWidgetItem* parent, int depth) {
	      std::vector<std::filesystem::directory_entry> entries;

	      for (const auto& entry : std::filesystem::directory_iterator (folder, ignored)) {
		  if (!entry.path ().filename ().string ().empty () && entry.path ().filename ().string ()[0] != '.') {
		      entries.push_back (entry);
		  }
	      }

	      std::sort (entries.begin (), entries.end (), [&] (const auto& a, const auto& b) {
		  return std::pair { !a.is_directory (ignored), a.path ().filename () }
		  < std::pair { !b.is_directory (ignored), b.path ().filename () };
	      });

	      for (const auto& entry : entries) {
		  auto* item = parent != nullptr ? new QTreeWidgetItem (parent) : new QTreeWidgetItem (m_files);

		  item->setText (0, QString::fromStdString (entry.path ().filename ().string ()));
		  item->setIcon (
		      0,
		      entry.is_directory (ignored) ? Icons::icon ("folder", Colours::text, 14)
						   : Icons::icon ("file", Colours::text, 14)
		  );

		  if (entry.is_directory (ignored) && depth < 3) {
		      add (entry.path (), item, depth + 1);
		  }
	      }
	  };

    add (*m_folder, nullptr, 0);
}

void EditorWindow::fillSceneFiles () {
    constexpr size_t LIMIT = 6000;
    std::set<std::string> paths;
    std::error_code ignored;

    if (m_folder) {
	for (std::filesystem::recursive_directory_iterator it (*m_folder, ignored), end;
	     it != end && paths.size () < LIMIT; it.increment (ignored)) {
	    const std::string name = it->path ().filename ().string ();

	    if (!name.empty () && name[0] == '.') {
		it.disable_recursion_pending ();

		continue;
	    }

	    paths.insert (std::filesystem::relative (it->path (), *m_folder, ignored).generic_string ());
	}
    }

    if (m_project != nullptr) {
	for (const std::string& path : m_project->filePaths ()) {
	    if (paths.size () >= LIMIT) {
		break;
	    }

	    paths.insert (path);

	    for (size_t slash = path.find ('/'); slash != std::string::npos; slash = path.find ('/', slash + 1)) {
		paths.insert (path.substr (0, slash));
	    }
	}
    }

    std::map<std::string, QTreeWidgetItem*> made;

    for (const std::string& path : paths) {
	const size_t slash = path.rfind ('/');
	const std::string parent = slash == std::string::npos ? std::string () : path.substr (0, slash);
	const std::string name = slash == std::string::npos ? path : path.substr (slash + 1);
	const auto above = made.find (parent);
	const std::string inside = path + "/";
	const auto next = paths.lower_bound (inside);
	const bool folder = next != paths.end () && next->compare (0, inside.size (), inside) == 0;
	auto* item = above != made.end () ? new QTreeWidgetItem (above->second) : new QTreeWidgetItem (m_files);

	item->setText (0, QString::fromStdString (name));
	item->setData (0, Qt::UserRole, QString::fromStdString (path));
	item->setIcon (0, Icons::icon (folder ? "folder" : "file", Colours::text, 14));
	made[path] = item;
    }
}

void EditorWindow::buildToolbar () {
    using namespace Colours;

    m_toolbar = new QToolBar ("Tools", this);
    m_toolbar->setObjectName ("tools");
    m_toolbar->setToolButtonStyle (Qt::ToolButtonIconOnly);
    m_toolbar->setIconSize (QSize (18, 18));
    menuBar ()->setCornerWidget (m_toolbar, Qt::TopRightCorner);
    m_toolbar->show ();

    m_railBar = new QToolBar ("Tool rail", this);
    m_railBar->setObjectName ("rail");
    m_railBar->setOrientation (Qt::Vertical);
    m_railBar->setToolButtonStyle (Qt::ToolButtonIconOnly);
    m_railBar->setIconSize (QSize (18, 18));
    m_stageRow->insertWidget (0, m_railBar);

    m_viewBar = new QToolBar ("View bar", this);
    m_viewBar->setObjectName ("viewbar");
    m_viewBar->setToolButtonStyle (Qt::ToolButtonIconOnly);
    m_viewBar->setIconSize (QSize (16, 16));
    m_stageColumn->addWidget (m_viewBar);

    const auto button = [this] (const QString& glyph, const QString& tip, bool regular = false) {
	auto* action = new QAction (
	    Icons::toggleIcon (glyph, field, accent, 18, regular), glyph == "circle" ? QString () : tip, this
	);

	action->setToolTip (tip);
	action->setCheckable (true);

	if (!Icons::available () && !Icons::hasBuiltin (glyph)) {
	    action->setText (tip.left (1));
	}

	return action;
    };

    const struct {
	const char* glyph;
	const char* tip;
	ViewportWidget::Gizmo gizmo;
    } tools[] = { { "arrows-alt", "Multi", ViewportWidget::Gizmo::Multi },
		  { "arrows-alt", "Translate (V)", ViewportWidget::Gizmo::Translate },
		  { "sync-alt", "Rotate (C)", ViewportWidget::Gizmo::Rotate },
		  { "expand-arrows-alt", "Scale (X)", ViewportWidget::Gizmo::Scale } };
    auto* toolGroup = new QActionGroup (this);

    for (int i = 0; i < 4; i++) {
	QAction* action = button (tools[i].glyph, tools[i].tip, i == 0);

	if (i > 0) {
	    action->setShortcut (QKeySequence (i == 1 ? Qt::Key_V : i == 2 ? Qt::Key_C : Qt::Key_X));
	}

	if (i == 0) {
	    QIcon multi;
	    QPixmap normal (36, 36);
	    QPixmap on (36, 36);

	    for (auto* pixmap : { &normal, &on }) {
		pixmap->setDevicePixelRatio (2.0);
		pixmap->fill (Qt::transparent);

		QPainter painter (pixmap);
		const QColor colour = pixmap == &on ? accent : field;

		painter.setRenderHint (QPainter::Antialiasing);
		painter.setPen (QPen (colour, 1.6));
		painter.drawEllipse (QRectF (1, 1, 16, 16));
		painter.drawPixmap (QRect (4, 4, 10, 10), Icons::icon ("arrows-alt", colour, 10).pixmap (10, 10));
	    }

	    multi.addPixmap (normal, QIcon::Normal, QIcon::Off);
	    multi.addPixmap (on, QIcon::Normal, QIcon::On);
	    action->setIcon (multi);
	}

	m_gizmoActions[i] = action;
	toolGroup->addAction (action);
	m_railBar->addAction (action);
	connect (action, &QAction::triggered, this, [this, gizmo = tools[i].gizmo] { m_viewport->setGizmo (gizmo); });
    }

    m_gizmoActions[0]->setChecked (true);
    m_railBar->addSeparator ();

    auto* spaceGroup = new QActionGroup (this);
    QAction* world = button ("globe", "World space (N)");
    QAction* local = button ("house", "Local space (M)");

    spaceGroup->addAction (world);
    spaceGroup->addAction (local);
    local->setChecked (true);
    // the 2D scene's tools are always local, the choice only matters for a model: the buttons are shown as the original
    // shows them
    world->setEnabled (false);
    local->setEnabled (false);
    m_railBar->addAction (world);
    m_railBar->addAction (local);

    m_toolbar->addAction (m_undo);
    m_toolbar->addAction (m_redo);
    m_toolbar->addSeparator ();

    m_gridAction = button ("th", "Show Grid");
    m_selectionBoxAction = button ("square", "Show Selection Box", true);
    m_statsAction = button ("chart-line", "Show Stats");
    m_selectionBoxAction->setChecked (true);
    connect (m_gridAction, &QAction::toggled, m_viewport, &ViewportWidget::setShowGrid);
    connect (m_selectionBoxAction, &QAction::toggled, m_viewport, &ViewportWidget::setShowSelectionBox);
    connect (m_statsAction, &QAction::toggled, this, [this] (bool on) { setStatsMode (on ? 2 : 0); });
    m_viewBar->addAction (m_gridAction);
    m_viewBar->addAction (m_selectionBoxAction);
    m_viewBar->addAction (m_statsAction);
    m_viewBar->addSeparator ();

    m_desktopAction = button ("desktop", "Show Desktop Preview");
    m_phoneAction = button ("mobile", "Show Phone Preview");

    auto* lowFps = button ("gauge-circle-minus", "Low FPS Simulation");

    // only while the live preview runs, like the original's (it is enabled while scripts run): the engine is held to
    // 22 frames a second (the original sets its preview frame limit to 22 for previewfpslock)
    lowFps->setEnabled (false);
    m_lowFpsAction = lowFps;
    connect (lowFps, &QAction::toggled, this, [this] (bool on) {
	m_preview->setFpsLimit (on ? 22 : 0);
	m_framesPerSecond = 0.0;

	if (m_preview->live ()) {
	    refreshPreview ();
	}

	updateStatsRows ();
    });

    const auto frames
	= [this] { m_viewport->setPreviewFrames (m_desktopAction->isChecked (), m_phoneAction->isChecked ()); };

    connect (m_desktopAction, &QAction::toggled, this, frames);
    connect (m_phoneAction, &QAction::toggled, this, frames);
    m_viewBar->addAction (m_desktopAction);
    m_viewBar->addAction (m_phoneAction);
    m_viewBar->addAction (lowFps);

    // the original's green Run Preview: the live preview (the engine keeps running and the picture follows)
    m_runAction = m_toolbar->addAction (Icons::icon ("play", QColor ("#3fb97f"), 12), "Run Preview");
    m_runAction->setCheckable (true);

    if (auto* runButton = qobject_cast<QToolButton*> (m_toolbar->widgetForAction (m_runAction))) {
	runButton->setToolButtonStyle (Qt::ToolButtonTextBesideIcon);
	runButton->setObjectName ("runButton");
    }

    connect (m_runAction, &QAction::toggled, this, &EditorWindow::setLivePreview);

    if (m_liveAction != nullptr) {
	connect (m_liveAction, &QAction::toggled, m_runAction, &QAction::setChecked);
	connect (m_runAction, &QAction::toggled, m_liveAction, &QAction::setChecked);
    }

    auto* spacer = new QWidget;

    spacer->setSizePolicy (QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_viewBar->addWidget (spacer);
    m_viewBar->addWidget (m_frameBox);

    m_bottomPanelAction
	= new QAction (Icons::toggleIcon ("panel-bottom", field, accent, 18), "Show Bottom Panel", this);
    m_bottomPanelAction->setToolTip ("Show or hide the Assets, Log and User Properties panel");
    m_bottomPanelAction->setCheckable (true);
    m_bottomPanelAction->setChecked (true);
    connect (m_bottomPanelAction, &QAction::toggled, this, [this] (bool on) { m_bottomTabs->setVisible (on); });
    m_viewBar->addAction (m_bottomPanelAction);

    m_viewMenu->addSeparator ();

    auto* aspect = m_viewMenu->addMenu ("Preview Aspect Ratio");
    auto* aspects = new QActionGroup (aspect);

    for (const auto& [label, ratio] : { std::pair<const char*, double> { "4 : 3", 4.0 / 3.0 },
					{ "16 : 10", 16.0 / 10.0 },
					{ "16 : 9", 16.0 / 9.0 },
					{ "21 : 9", 21.0 / 9.0 } }) {
	QAction* choice = aspect->addAction (label);

	choice->setCheckable (true);
	choice->setChecked (ratio == 16.0 / 9.0);
	aspects->addAction (choice);
	connect (choice, &QAction::triggered, m_viewport, [this, ratio = ratio] {
	    m_viewport->setDesktopAspect (ratio);
	});
    }

    const auto mirror = [this] (const QString& label, QAction* toolbarAction) {
	QAction* shown = m_viewMenu->addAction (label);

	shown->setCheckable (true);
	shown->setChecked (toolbarAction->isChecked ());
	QObject::connect (shown, &QAction::triggered, toolbarAction, &QAction::setChecked);
	QObject::connect (toolbarAction, &QAction::toggled, shown, &QAction::setChecked);
    };

    mirror ("Show Grid", m_gridAction);
    mirror ("Show Selection Box", m_selectionBoxAction);

    QAction* axis = m_viewMenu->addAction ("Show Axis");

    axis->setCheckable (true);
    connect (axis, &QAction::toggled, m_viewport, &ViewportWidget::setShowAxis);

    auto* stats = m_viewMenu->addMenu ("Show Stats");
    auto* statsGroup = new QActionGroup (stats);

    for (const char* label : { "Never", "Automatically", "Always" }) {
	QAction* choice = stats->addAction (label);

	choice->setCheckable (true);
	statsGroup->addAction (choice);
	m_statsChoices << choice;
	connect (choice, &QAction::triggered, this, [this, index = static_cast<int> (m_statsChoices.size ()) - 1] {
	    setStatsMode (index);
	});
    }

    m_statsChoices[0]->setChecked (true);

    // what the viewport can draw of the original's debug overlays: the boxes; the others need the engine's own debug
    // drawing
    auto* debug = m_viewMenu->addMenu ("Show Debug");

    QAction* controlPoints = debug->addAction ("Particle Control Points");

    controlPoints->setCheckable (true);
    connect (controlPoints, &QAction::toggled, this, &EditorWindow::setShowControlPoints);

    QAction* collision = debug->addAction ("Particle Collision");

    collision->setCheckable (true);
    connect (collision, &QAction::toggled, this, &EditorWindow::setShowParticleCollision);
    QAction* capsules = debug->addAction ("Collision Capsules");

    capsules->setCheckable (true);
    connect (capsules, &QAction::toggled, this, &EditorWindow::setShowCapsules);

    QAction* puppetOutline = debug->addAction ("Puppet Mesh and Bones");

    puppetOutline->setCheckable (true);
    connect (puppetOutline, &QAction::toggled, this, &EditorWindow::setShowPuppetOutline);

    QAction* lightCones = debug->addAction ("Light Cones");

    lightCones->setCheckable (true);
    connect (lightCones, &QAction::toggled, this, &EditorWindow::setShowLightCones);

    QAction* hitboxes = debug->addAction ("Hitboxes");

    hitboxes->setCheckable (true);
    connect (hitboxes, &QAction::toggled, this, &EditorWindow::setShowHitboxes);

    mirror ("Show Desktop Preview", m_desktopAction);
    mirror ("Show Phone Preview", m_phoneAction);
}

namespace {
    QIcon menuGlyph (const char* name, bool regular = false) { return Icons::icon (name, Colours::text, 16, regular); }
}

void EditorWindow::buildFileMenu () {
    using namespace Colours;

    auto* file = menuBar ()->addMenu ("File");
    auto* created = file->addMenu (menuGlyph ("file"), "New");

    created->addAction ("Wallpaper (scene)...", QKeySequence::New, this, &EditorWindow::chooseNewWallpaper);
    created->addAction ("Video wallpaper...", this, &EditorWindow::chooseNewVideo);
    created->addAction ("Web wallpaper...", this, &EditorWindow::chooseNewWeb);

    auto* opened = file->addMenu (menuGlyph ("folder-open"), "Open");

    opened->addAction ("Projects...", QKeySequence::Open, this, &EditorWindow::chooseProject);
    opened->addAction ("Folder...", this, &EditorWindow::chooseFolder);
    opened->addAction ("From Workshop library...", this, &EditorWindow::chooseFromLibrary);
    opened->addAction ("From backup folder...", this, &EditorWindow::chooseFromBackup);
    m_recent = file->addMenu ("Open Recent");
    connect (m_recent, &QMenu::aboutToShow, this, &EditorWindow::fillRecentMenu);
    file->addSeparator ();
    m_save = file->addAction (menuGlyph ("save"), "Save", QKeySequence::Save, this, &EditorWindow::saveClicked);
    file->addAction (menuGlyph ("save"), "Save As", QKeySequence::SaveAs, this, &EditorWindow::saveAsClicked);
    m_closeAction = file->addAction (menuGlyph ("times"), "Close Project", this, &EditorWindow::closeProject);
    file->addSeparator ();

    auto* exported = file->addMenu (menuGlyph ("file-export"), "Export");

    exported->addAction ("Wallpaper Folder...", this, &EditorWindow::chooseExportWallpaper);
    exported->addAction ("Scene Package (scene.pkg)...", this, &EditorWindow::chooseExport);
    m_exportVideoAction = exported->addAction (menuGlyph ("file-video"), "Video...", this, &EditorWindow::exportVideo);
    m_sceneOnly.push_back (m_exportVideoAction);
    file->addSeparator ();
    file->addAction (menuGlyph ("trash"), "Delete", this, &EditorWindow::deleteProject);
    m_applyAction = file->addAction (menuGlyph ("image", true), "Apply Wallpaper", this, &EditorWindow::applyWallpaper);
    file->addSeparator ();
    file->addAction (menuGlyph ("cogs"), "Editor Settings", this, &EditorWindow::askSettings);
    file->addAction (menuGlyph ("power-off"), "Quit", QKeySequence::Quit, this, &QWidget::close);
}

void EditorWindow::buildEditMenu () {
    using namespace Colours;

    auto* edit = menuBar ()->addMenu ("Edit");

    m_undo = edit->addAction (menuGlyph ("undo"), "Undo", QKeySequence::Undo, this, &EditorWindow::undo);
    m_redo = edit->addAction (menuGlyph ("redo"), "Redo", QKeySequence::Redo, this, &EditorWindow::redo);
    edit->addSeparator ();
    m_sceneOnly.push_back (
	edit->addAction (menuGlyph ("image", true), "Import Image", this, &EditorWindow::chooseImage)
    );
    m_sceneOnly.push_back (
	edit->addAction (menuGlyph ("cube"), "Import Puppet from Image", this, &EditorWindow::choosePuppet)
    );
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("volume-up"), "Import Sound", this, &EditorWindow::chooseSound));
    edit->addAction (menuGlyph ("cube"), "Import Model", this, [this] {
	const QString path = QFileDialog::getOpenFileName (this, "Import Model", {}, "3D models (*.obj *.fbx)");
	QString error;

	if (path.isEmpty ()) {
	    return;
	}

	// a 3D scene asks for the texture settings first (the original's Import Model window)
	std::optional<ImportModelDialog::Result> chosen;

	if (scenePerspective ()) {
	    chosen = askModelOptions (path);

	    if (!chosen) {
		return;
	    }
	}

	if (addModelFile (path, &error, chosen ? &*chosen : nullptr) < 0) {
	    QMessageBox::warning (this, "Import Model", error);
	}
    });

    auto* lights = edit->addMenu (menuGlyph ("lightbulb", true), "Add Light");

    m_sceneOnly.push_back (lights->menuAction ());
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("camera-movie"), "Add Camera", this, &EditorWindow::addCamera));
    lights->addAction ("Point Light", this, [this] { addLight ("lpoint"); });
    lights->addAction ("Spot Light", this, [this] { addLight ("lspot"); });
    lights->addAction ("Tube Light", this, [this] { addLight ("ltube"); });
    lights->addAction ("Directional Light", this, [this] { addLight ("ldirectional"); });

    auto* layer = edit->addMenu ("Layer");

    m_sceneOnly.push_back (layer->menuAction ());
    layer->addAction ("Rename...", QKeySequence (Qt::Key_F2), this, &EditorWindow::askRename);
    layer->addAction ("Duplicate", QKeySequence (Qt::CTRL | Qt::Key_D), this, [this] { duplicateSelected (); });
    layer->addAction ("Copy", QKeySequence::Copy, this, [this] { copyLayer (); });
    layer->addAction ("Paste", QKeySequence::Paste, this, [this] { pasteLayer (); });
    layer->addAction ("Delete", QKeySequence::Delete, this, &EditorWindow::removeSelected);
    layer->addSeparator ();
    layer->addAction ("Bring Forward", QKeySequence (Qt::CTRL | Qt::Key_Up), this, [this] { moveSelected (1); });
    layer->addAction ("Send Backward", QKeySequence (Qt::CTRL | Qt::Key_Down), this, [this] { moveSelected (-1); });
    layer->addAction ("Remove Effect...", this, &EditorWindow::chooseEffectToRemove);
    layer->addSeparator ();

    auto* nudge = layer->addMenu ("Nudge");

    nudge->addAction ("Left", QKeySequence (Qt::ALT | Qt::Key_Left), this, [this] { nudgeSelected (-1.0, 0.0); });
    nudge->addAction ("Right", QKeySequence (Qt::ALT | Qt::Key_Right), this, [this] { nudgeSelected (1.0, 0.0); });
    nudge->addAction ("Up", QKeySequence (Qt::ALT | Qt::Key_Up), this, [this] { nudgeSelected (0.0, 1.0); });
    nudge->addAction ("Down", QKeySequence (Qt::ALT | Qt::Key_Down), this, [this] { nudgeSelected (0.0, -1.0); });
    nudge->addAction ("Left by 10", QKeySequence (Qt::ALT | Qt::SHIFT | Qt::Key_Left), this, [this] {
	nudgeSelected (-10.0, 0.0);
    });
    nudge->addAction ("Right by 10", QKeySequence (Qt::ALT | Qt::SHIFT | Qt::Key_Right), this, [this] {
	nudgeSelected (10.0, 0.0);
    });
    nudge->addAction ("Up by 10", QKeySequence (Qt::ALT | Qt::SHIFT | Qt::Key_Up), this, [this] {
	nudgeSelected (0.0, 10.0);
    });
    nudge->addAction ("Down by 10", QKeySequence (Qt::ALT | Qt::SHIFT | Qt::Key_Down), this, [this] {
	nudgeSelected (0.0, -10.0);
    });
    edit->addSeparator ();
    m_detailsAction
	= edit->addAction (menuGlyph ("cog"), "Change Project Settings", this, &EditorWindow::askProjectSettings);
    m_templateAction = edit->addAction (menuGlyph ("magic"), "Template Wizard", this, &EditorWindow::runTemplateWizard);
    m_templateAction->setVisible (false);
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("broom"), "Clean Project", this, &EditorWindow::cleanProject));
    m_cleanStorageAction = edit->addAction (menuGlyph ("database"), "Clean Local Storage", this, [this] {
	const int removed = cleanLocalStorage ();

	statusBar ()->showMessage (
	    removed > 0 ? QString ("removed the script storage of this project (%1 files)").arg (removed)
			: QString ("the scripts of this project stored nothing"),
	    6000
	);
    });
    m_sceneOnly.push_back (m_cleanStorageAction);
    // greyed out while the scripts have stored nothing, like the original's
    connect (edit, &QMenu::aboutToShow, this, [this] { m_cleanStorageAction->setEnabled (hasLocalStorage ()); });
    m_cleanStorageAction->setEnabled (false);
    edit->addSeparator ();
    edit->addAction (menuGlyph ("folder-open"), "Open in Explorer", this, &EditorWindow::openProjectFolder);
}

void EditorWindow::buildViewMenu () {
    using namespace Colours;

    auto* view = menuBar ()->addMenu ("View");

    view->addAction (menuGlyph ("undo"), "Reset Camera", this, [this] { m_viewport->resetView (); });
    view->addAction (
	menuGlyph ("sync-alt"), "Restart Preview", QKeySequence (Qt::Key_F5), this, &EditorWindow::refreshPreview
    );

    auto* live = view->addAction ("Live Preview");

    live->setCheckable (true);
    live->setShortcut (QKeySequence (Qt::Key_F6));
    m_liveAction = live;
    view->addAction (menuGlyph ("table"), "Reset Layout", this, [this] {
	m_mainSplit->setSizes ({ 250, 700, 300 });
	m_centerSplit->setSizes ({ 600, 165 });

	for (int i = 0; i < m_bottomTabs->count (); i++) {
	    m_bottomTabs->setTabVisible (i, true);
	}

	editorSettings ().remove ("layout");
    });

    auto* layouts = view->addMenu (menuGlyph ("table"), "Layouts");

    connect (layouts, &QMenu::aboutToShow, this, [this, layouts] {
	layouts->clear ();
	layouts->addAction ("Save Layout As...", this, [this] {
	    bool ok = false;
	    const QString name
		= QInputDialog::getText (this, "Save Layout", "Name", QLineEdit::Normal, QString (), &ok);

	    if (ok && !name.trimmed ().isEmpty ()) {
		saveNamedLayout (name.trimmed ());
	    }
	});

	const QStringList names = savedLayouts ();

	if (!names.isEmpty ()) {
	    layouts->addSeparator ();
	}

	for (const QString& name : names) {
	    layouts->addAction (name, this, [this, name] { applyNamedLayout (name); });
	}

	if (!names.isEmpty ()) {
	    auto* removal = layouts->addMenu ("Delete Layout");

	    for (const QString& name : names) {
		removal->addAction (name, this, [this, name] { deleteNamedLayout (name); });
	    }
	}
    });

    auto* windows = view->addMenu ("Windows");

    for (int i = 0; i < 3; i++) {
	const char* const names[] = { "Assets", "Log", "User Properties" };
	const char* const glyphs[] = { "copy", "terminal", "user" };

	windows->addAction (menuGlyph (glyphs[i]), names[i], this, [this, i] {
	    m_bottomPanelAction->setChecked (true);
	    m_bottomTabs->setTabVisible (i, true);
	    m_bottomTabs->setCurrentIndex (i);
	});
    }

    view->addSeparator ();
    m_cameraPreviewAction = view->addAction ("Camera Preview", this, [this] (bool on) { setCameraPreview (on); });
    m_cameraPreviewAction->setCheckable (true);
    m_cameraPreviewAction->setToolTip (
	"Preview through the scene's camera layers, with the camera's shake and parallax (Scene options > Camera "
	"preview)"
    );
    m_sceneOnly.push_back (m_cameraPreviewAction);
    m_assetCreationAction = view->addAction ("Enable Asset Creation", this, [this] (bool on) {
	// the original warns once: asset creation is for people who have published a few scene wallpapers
	QSettings settings = editorSettings ();

	if (on && !settings.value ("workshop/assetCreationWarned", false).toBool ()) {
	    const auto answer = QMessageBox::question (
		this, "Enable Asset Creation",
		"This option should only be used by advanced users who are familiar with the editor and have published "
		"a few Scene wallpapers before.\n\n"
		"Enabling this will add buttons to the editor that allow you to create new single assets to be shared "
		"on the Workshop for others to re-use in their own wallpapers.",
		QMessageBox::Ok | QMessageBox::Cancel
	    );

	    if (answer != QMessageBox::Ok) {
		m_assetCreationAction->setChecked (false);

		return;
	    }

	    settings.setValue ("workshop/assetCreationWarned", true);
	}

	setAssetCreation (on);
    });
    m_assetCreationAction->setCheckable (true);
    m_assetCreationAction->setChecked (assetCreationOn ());

    // the language the editor starts in: the texts it shares with the original come from the install's locale files
    auto* languages = view->addMenu ("Language");

    connect (languages, &QMenu::aboutToShow, this, [this, languages] {
	languages->clear ();

	auto* group = new QActionGroup (languages);
	const QString current = UiTranslation::saved ();
	QStringList codes = UiTranslation::languages (m_assets);

	codes.prepend ("en-us");

	for (const QString& code : codes) {
	    QAction* choice = languages->addAction (
		QString::fromStdString (WallpaperEngine::Editor::Translator::nameOf (code.toStdString ()))
	    );

	    choice->setCheckable (true);
	    choice->setChecked (code == current);
	    choice->setData (code);
	    choice->setActionGroup (group);
	}

	connect (group, &QActionGroup::triggered, this, [this] (QAction* choice) {
	    UiTranslation::save (choice->data ().toString ());
	    QMessageBox::information (this, "Language", "The editor changes its language the next time it starts.");
	});
    });

    connect (view, &QMenu::aboutToShow, this, [this] {
	m_cameraPreviewAction->setChecked (cameraPreviewOn ());
	m_assetCreationAction->setChecked (assetCreationOn ());
    });

    m_viewMenu = view;
}

void EditorWindow::buildWorkshopMenu () {
    using namespace Colours;

    auto* workshop = menuBar ()->addMenu ("Workshop");

    workshop->addAction (menuGlyph ("upload"), "Share Wallpaper on Workshop", this, &EditorWindow::publishToWorkshop);
    QAction* updateOnWorkshop = workshop->addAction (
	menuGlyph ("upload"), "Update Wallpaper on Workshop", this, &EditorWindow::updateOnWorkshop
    );
    workshop->addAction (menuGlyph ("globe"), "Browse Assets on Workshop", this, [this] { browseWorkshopAssets (); });
    m_shareAssetsAction
	= workshop->addAction (menuGlyph ("upload"), "Share Assets on Workshop", this, &EditorWindow::shareAssets);
    m_sceneOnly.push_back (m_shareAssetsAction);
    workshop->addAction (menuGlyph ("globe"), "Choose From My Uploaded Wallpapers...", this, [this] {
	chooseUploadedWallpaper ();
    });
    workshop->addAction (menuGlyph ("trash"), "Delete Workshop Uploads", this, [this] { deleteWorkshopUploads (); });
    workshop->addSeparator ();
    workshop->addAction (menuGlyph ("books"), "Workshop Rules", this, [this] { showWorkshopRules (); });

    QAction* showInWorkshop = workshop->addAction (menuGlyph ("globe"), "Show in Workshop", this, [this] {
	QDesktopServices::openUrl (QUrl (workshopUrl ()));
    });
    QAction* copyWorkshopUrl = workshop->addAction (menuGlyph ("link"), "Copy Workshop URL", this, [this] {
	QGuiApplication::clipboard ()->setText (workshopUrl ());
    });

    connect (workshop, &QMenu::aboutToShow, this, [this, showInWorkshop, copyWorkshopUrl, updateOnWorkshop] {
	const bool uploaded = !workshopUrl ().isEmpty ();

	updateOnWorkshop->setEnabled (!uploadedItemId ().isEmpty ());
	showInWorkshop->setEnabled (uploaded);
	copyWorkshopUrl->setEnabled (uploaded);
	m_shareAssetsAction->setVisible (assetCreationOn ());
    });
    m_shareAssetsAction->setVisible (assetCreationOn ());
    showInWorkshop->setEnabled (false);
    copyWorkshopUrl->setEnabled (false);
    updateOnWorkshop->setEnabled (false);
}

void EditorWindow::buildHelpMenu () {
    using namespace Colours;

    auto* help = menuBar ()->addMenu ("Help");
    const struct {
	const char* label;
	const char* url;
    } pages[] = { { "Scene Designer Documentation", "https://docs.wallpaperengine.io/scene/overview.html" },
		  { nullptr, nullptr },
		  { "Image Effects", "https://docs.wallpaperengine.io/scene/effects/introduction.html" },
		  { "Particle Effects", "https://docs.wallpaperengine.io/scene/particles/introduction.html" },
		  { "Timeline Animations", "https://docs.wallpaperengine.io/scene/timeline/introduction.html" },
		  { "User Properties", "https://docs.wallpaperengine.io/scene/userproperties/overview.html" },
		  { "SceneScript Programming", "https://docs.wallpaperengine.io/scene/scenescript/introduction.html" },
		  { "Effect Shader Programming", "https://docs.wallpaperengine.io/scene/shader/overview.html" },
		  { "Puppet Warp", "https://docs.wallpaperengine.io/scene/puppet-warp/introduction.html" },
		  { "Foreground Separation",
		    "https://docs.wallpaperengine.io/scene/image-preparation/foreground-separation.html" },
		  { "Lighting & Reflections", "https://docs.wallpaperengine.io/scene/lighting/introduction.html" },
		  { "Texture Optimization", "https://docs.wallpaperengine.io/scene/performance/texture.html" },
		  { nullptr, nullptr },
		  { "Web Designer Documentation", "https://docs.wallpaperengine.io/web/overview.html" } };

    for (const auto& page : pages) {
	if (page.label == nullptr) {
	    help->addSeparator ();

	    continue;
	}

	help->addAction (menuGlyph ("books"), page.label, this, [url = QString (page.url)] {
	    QDesktopServices::openUrl (QUrl (url));
	});
    }
}

void EditorWindow::buildMenus () {
    buildFileMenu ();
    buildEditMenu ();
    buildViewMenu ();
    buildWorkshopMenu ();
    buildHelpMenu ();
}

// the original's "Editor Settings": where projects are kept, Wallpaper Engine's assets and the engine that draws the
// preview; saved for the next start
void EditorWindow::askSettings () {
    QSettings settings = editorSettings ();
    QDialog dialog (this);
    auto* layout = new QVBoxLayout (&dialog);
    auto* form = new QFormLayout;

    dialog.setWindowTitle ("Editor Settings");
    dialog.setMinimumWidth (620);

    const auto row = [&dialog, form] (const QString& label, const QString& value, bool folder) {
	auto* edit = new QLineEdit (value);
	auto* browse = new QPushButton ("Browse...");
	auto* line = new QHBoxLayout;

	line->addWidget (edit, 1);
	line->addWidget (browse);
	form->addRow (label, line);
	QObject::connect (browse, &QPushButton::clicked, &dialog, [&dialog, edit, folder] {
	    const QString chosen = folder
		? QFileDialog::getExistingDirectory (&dialog, "Choose a folder", edit->text ())
		: QFileDialog::getOpenFileName (&dialog, "Choose the program", edit->text ());

	    if (!chosen.isEmpty ()) {
		edit->setText (chosen);
	    }
	});

	return edit;
    };

    QLineEdit* workspace = row ("Projects folder", QString::fromStdString (m_workspace.string ()), true);
    QLineEdit* assets = row ("Wallpaper Engine assets", m_assets, true);
    QLineEdit* engine = row ("Engine (preview)", m_preview->engine (), false);
    QLineEdit* imageEditor = row ("Custom image editor path", m_imageEditor, false);
    auto* autosave = new QCheckBox ("Enable autosaving");
    auto* resizeNew = new QCheckBox ("Resize new wallpapers by default");

    resizeNew->setChecked (settings.value ("resizeNewWallpapers", true).toBool ());
    form->addRow (QString (), resizeNew);

    autosave->setChecked (m_autosave);
    autosave->setToolTip (
	"The project is saved every minute while it has changes. General project settings and certain assets like "
	"textures are saved when they change."
    );
    form->addRow (QString (), autosave);
    auto* buttons = okCancelBox (&dialog);

    layout->addLayout (form);
    layout->addWidget (buttons);

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    settings.setValue ("workspace", workspace->text ().trimmed ());
    settings.setValue ("assets", assets->text ().trimmed ());
    settings.setValue ("engine", engine->text ().trimmed ());
    settings.setValue ("imageEditor", imageEditor->text ().trimmed ());
    settings.setValue ("autosave", autosave->isChecked ());
    settings.setValue ("resizeNewWallpapers", resizeNew->isChecked ());
    m_imageEditor = imageEditor->text ().trimmed ();
    m_autosave = autosave->isChecked ();

    if (!workspace->text ().trimmed ().isEmpty ()) {
	setWorkspace (workspace->text ().trimmed ().toStdString ());
    }

    setAssets (assets->text ().trimmed ());

    if (!engine->text ().trimmed ().isEmpty ()) {
	setEngine (engine->text ().trimmed ());
    }

    statusBar ()->showMessage ("settings saved");
}

// the original's File > Delete: the project's folder goes, but only a folder the editor keeps in its own workspace
void EditorWindow::deleteProject () {
    if (!m_folder) {
	QMessageBox::information (this, "Delete", "This wallpaper has not been saved, there is nothing to delete.");

	return;
    }

    std::error_code ignored;
    const auto folder = std::filesystem::weakly_canonical (*m_folder, ignored);
    const auto workspace = std::filesystem::weakly_canonical (m_workspace, ignored);
    const auto relative = folder.lexically_relative (workspace);

    if (relative.empty () || relative == "." || *relative.begin () == "..") {
	QMessageBox::information (
	    this, "Delete",
	    "Only wallpapers in the editor's projects folder can be deleted here:\n"
		+ QString::fromStdString (workspace.string ())
	);

	return;
    }

    if (QMessageBox::question (
	    this, "Confirm Deletion",
	    QString (
		"Are you sure that you want to permanently delete the project:\n\n%1 ?\n\nYou will not be able to "
		"update or use this project after deleting it."
	    )
		.arg (QString::fromStdString (folder.filename ().string ()))
	)
	!= QMessageBox::Yes) {
	return;
    }

    std::filesystem::remove_all (folder, ignored);

    if (ignored) {
	QMessageBox::warning (
	    this, "Delete", "The folder could not be removed: " + QString::fromStdString (ignored.message ())
	);

	return;
    }

    const int width = sceneSize ().width ();
    const int height = sceneSize ().height ();

    newProject (width, height);
    statusBar ()->showMessage ("wallpaper deleted");
}

// the original's Clean Project: the files of the project folder that nothing uses, listed to tick off and move to the
// trash
void EditorWindow::cleanProject () {
    if (m_project == nullptr || !m_folder) {
	QMessageBox::information (
	    this, "Clean Project", "Save the wallpaper first: only the files of a saved project folder can be cleaned."
	);

	return;
    }

    if (hasUnsavedChanges ()
	&& QMessageBox::question (
	       this, "Clean Project",
	       "The wallpaper has unsaved changes, and files they use may not be on disk yet. Save it first?"
	   ) == QMessageBox::Yes) {
	saveClicked ();
    }

    const auto unused = WallpaperEngine::Editor::unusedAssets (*m_folder);
    QDialog dialog (this);
    auto* layout = new QVBoxLayout (&dialog);
    auto* list = new QListWidget;
    auto* buttons = new QDialogButtonBox;
    auto* remove = buttons->addButton ("Delete Files", QDialogButtonBox::AcceptRole);
    auto* all = buttons->addButton ("Select all", QDialogButtonBox::ActionRole);
    auto* none = buttons->addButton ("Deselect all", QDialogButtonBox::ActionRole);

    buttons->addButton (QDialogButtonBox::Cancel);
    dialog.setWindowTitle ("Clean Project");
    dialog.resize (640, 460);
    layout->addWidget (new QLabel (
	"The following assets appear to be unused by your project and may be deleted to reduce disk space. Please "
	"double check the list of files to be deleted below before continuing. A script that loads a file by a name it "
	"builds up is not seen: check those too."
    ));
    qobject_cast<QLabel*> (layout->itemAt (0)->widget ())->setWordWrap (true);
    layout->addWidget (
	new QLabel ("The files will be moved into the trash and can be restored from there if necessary.")
    );

    for (const std::string& file : unused) {
	auto* item = new QListWidgetItem (QString::fromStdString (file), list);

	item->setFlags (item->flags () | Qt::ItemIsUserCheckable);
	item->setCheckState (Qt::Checked);
    }

    if (unused.empty ()) {
	layout->addWidget (new QLabel ("No unused files found."));
	remove->setEnabled (false);
    } else {
	layout->addWidget (list, 1);
    }

    layout->addWidget (buttons);
    connect (all, &QPushButton::clicked, &dialog, [list] {
	for (int i = 0; i < list->count (); i++) {
	    list->item (i)->setCheckState (Qt::Checked);
	}
    });
    connect (none, &QPushButton::clicked, &dialog, [list] {
	for (int i = 0; i < list->count (); i++) {
	    list->item (i)->setCheckState (Qt::Unchecked);
	}
    });
    connect (buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect (buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    int moved = 0;

    for (int i = 0; i < list->count (); i++) {
	if (list->item (i)->checkState () != Qt::Checked) {
	    continue;
	}

	const QString path = QString::fromStdString ((*m_folder / list->item (i)->text ().toStdString ()).string ());

	if (QFile::moveToTrash (path) || QFile::remove (path)) {
	    moved++;
	}
    }

    statusBar ()->showMessage (QString ("%1 files removed").arg (moved));
    fillFiles ();
}

void EditorWindow::openProjectFolder () {
    if (m_folder) {
	QDesktopServices::openUrl (QUrl::fromLocalFile (QString::fromStdString (m_folder->string ())));
    }
}

// the original's "Change Project Settings": title, description, tags and rating of the open wallpaper; a video or a
// page has them in its panel
void EditorWindow::askProjectSettings () {
    if (m_video) {
	m_leftTabs->setCurrentIndex (m_projectTab);

	return;
    }

    askProjectDetails ();
}

json EditorWindow::userProperties () const {
    if (m_project == nullptr) {
	return json::object ();
    }

    const json& project = m_project->project ();

    if (project.contains ("general") && project["general"].is_object () && project["general"].contains ("properties")
	&& project["general"]["properties"].is_object ()) {
	return project["general"]["properties"];
    }

    return json::object ();
}

bool EditorWindow::setUserProperty (const std::string& name, json entry) {
    if (m_project == nullptr || name.empty () || !entry.is_object ()) {
	return false;
    }

    json properties = userProperties ();

    if (properties.contains (name) && properties[name].contains ("order")) {
	entry["order"] = properties[name]["order"];
    } else {
	int next = 0;

	for (const auto& [other, value] : properties.items ()) {
	    if (hasNumber (value, "order")) {
		next = std::max (next, value["order"].get<int> () + 1);
	    }
	}

	entry["order"] = next;
    }

    properties[name] = std::move (entry);

    json general = m_project->project ().contains ("general") && m_project->project ()["general"].is_object ()
	? m_project->project ()["general"]
	: json::object ();

    general["properties"] = properties;
    hookFiles ();
    m_project->scene ().recordProjectValue (
	"general", m_project->project ().value ("general", json::object ()), general
    );
    m_project->setProjectValue ("general", general);
    refreshUserProperties ();
    updateActions ();

    return true;
}

bool EditorWindow::removeUserProperty (const std::string& name) {
    json properties = userProperties ();

    if (m_project == nullptr || !properties.contains (name)) {
	return false;
    }

    properties.erase (name);

    json general = m_project->project ()["general"];

    general["properties"] = properties;
    hookFiles ();
    m_project->scene ().recordProjectValue ("general", m_project->project ()["general"], general);
    m_project->setProjectValue ("general", general);
    refreshUserProperties ();
    updateActions ();

    return true;
}

void EditorWindow::editUserProperty (const QString& name) {
    const json properties = userProperties ();
    const std::string key = name.toStdString ();

    if (m_project == nullptr || !properties.contains (key)) {
	return;
    }

    if (const auto made = UserPropertyDialog::ask (this, key, properties[key], {})) {
	setUserProperty (made->first, made->second);
    }
}

// a key of the wrong kind in a project makes the JSON library throw: an exception cannot cross the Qt frames between a
// signal and this slot (the process ends), so it stops here
void EditorWindow::refreshUserProperties () {
    try {
	refreshUserPropertiesNow ();
    } catch (const std::exception& failure) {
	m_rebuildFailed = true;
	reportFailure (failure.what ());
    }
}

void EditorWindow::refreshUserPropertiesNow () {
    if (m_userList == nullptr) {
	return;
    }

    m_userList->clear ();

    if (m_project == nullptr || m_video) {
	return;
    }

    std::vector<std::pair<int, std::string>> ordered;
    const json properties = userProperties ();

    for (const auto& [name, entry] : properties.items ()) {
	ordered.emplace_back (entry.is_object () ? entry.value ("order", 0) : 0, name);
    }

    std::sort (ordered.begin (), ordered.end ());

    for (const auto& [order, name] : ordered) {
	const json& entry = properties[name];
	auto* item = new QListWidgetItem;

	item->setData (Qt::UserRole, QString::fromStdString (name));
	m_userList->addItem (item);

	QWidget* row = userPropertyRow (name, entry);

	item->setSizeHint (row->sizeHint () + QSize (0, 6));
	m_userList->setItemWidget (item, row);
    }

    updateUserPropertyVisibility ();
}

// what a `condition` sees of the property `name`: the value being previewed, else the default of its definition, in the
// JavaScript type the wallpaper's own list would give it
std::optional<WallpaperEngine::Editor::PropertyCondition::Value>
EditorWindow::conditionValue (const std::string& name) const {
    using WallpaperEngine::Editor::PropertyCondition::Value;

    const json properties = userProperties ();

    if (!properties.contains (name) || !properties[name].is_object ()) {
	return std::nullopt;
    }

    const json& entry = properties[name];
    const std::string type = entry.value ("type", std::string ());
    const auto remembered = m_previewValues.constFind (QString::fromStdString (name));
    const json fallback = entry.contains ("value") ? entry["value"] : json ();

    if (remembered != m_previewValues.constEnd ()) {
	const QString& text = remembered.value ();

	if (type == "bool") {
	    return Value (text == "1");
	}

	if (type == "slider") {
	    return Value (text.toDouble ());
	}

	if (type == "combo") {
	    for (const auto& option : entry.value ("options", json::array ())) {
		if (!option.is_object () || !option.contains ("value")) {
		    continue;
		}

		const json& optionValue = option["value"];
		const QString shown = QString::fromStdString (
		    optionValue.is_string () ? optionValue.get<std::string> () : optionValue.dump ()
		);

		if (shown == text) {
		    return optionValue.is_number () ? Value (optionValue.get<double> ())
			: optionValue.is_boolean () ? Value (optionValue.get<bool> ())
						    : Value (text.toStdString ());
		}
	    }
	}

	return Value (text.toStdString ());
    }

    if (fallback.is_boolean ()) {
	return Value (fallback.get<bool> ());
    }

    if (fallback.is_number ()) {
	return Value (fallback.get<double> ());
    }

    if (fallback.is_string ()) {
	return Value (fallback.get<std::string> ());
    }

    return Value ();
}

// a row whose `condition` does not hold is not shown, like in the wallpaper's property list
void EditorWindow::updateUserPropertyVisibility () {
    if (m_userList == nullptr || m_project == nullptr) {
	return;
    }

    const json properties = userProperties ();

    for (int i = 0; i < m_userList->count (); i++) {
	QListWidgetItem* item = m_userList->item (i);
	const std::string name = item->data (Qt::UserRole).toString ().toStdString ();
	bool shown = true;

	if (properties.contains (name) && properties[name].is_object () && properties[name].contains ("condition")
	    && properties[name]["condition"].is_string ()) {
	    shown = WallpaperEngine::Editor::PropertyCondition::holds (
		properties[name]["condition"].get<std::string> (),
		[this] (const std::string& other) { return conditionValue (other); }
	    );
	}

	item->setHidden (!shown);
    }
}

namespace {
    json assetLocale (const QString& assets);
    QString localised (const json& locale, const std::string& key, const QString& fallback);
}

void EditorWindow::addUserSlider (QHBoxLayout* line, const QString& key, const json& entry, const json& value) {
    const auto remembered = m_previewValues.constFind (key);

    const double low = entry.value ("min", 0.0);
    const double high = std::max (low + 1e-9, entry.value ("max", 100.0));
    const double step = std::max (1e-6, entry.value ("step", 1.0));
    const int steps = std::clamp (static_cast<int> (std::lround ((high - low) / step)), 1, 100000);
    auto* bar = new QSlider (Qt::Horizontal);
    auto* shown = new QLabel;
    const double start = remembered != m_previewValues.constEnd () ? remembered.value ().toDouble ()
								   : (value.is_number () ? value.get<double> () : low);

    bar->setRange (0, steps);
    bar->setValue (static_cast<int> (std::lround ((start - low) / step)));
    shown->setMinimumWidth (48);
    shown->setText (QString::number (start, 'g', 6));
    connect (bar, &QSlider::valueChanged, this, [this, key, low, step, shown] (int position) {
	const double now = low + position * step;

	shown->setText (QString::number (now, 'g', 6));
	setPreviewValue (key, QString::number (now, 'g', 8));
    });
    line->addWidget (bar, 1);
    line->addWidget (shown);
}

void EditorWindow::addUserBool (QHBoxLayout* line, const QString& key, const json& entry, const json& value) {
    const auto remembered = m_previewValues.constFind (key);

    auto* box = new QCheckBox;

    box->setChecked (
	remembered != m_previewValues.constEnd () ? remembered.value () == "1"
						  : value.is_boolean () && value.get<bool> ()
    );
    connect (box, &QCheckBox::toggled, this, [this, key] (bool on) { setPreviewValue (key, on ? "1" : "0"); });
    line->addWidget (box);
    line->addStretch (1);
}

void EditorWindow::addUserColor (QHBoxLayout* line, const QString& key, const json& entry, const json& value) {
    const auto remembered = m_previewValues.constFind (key);

    auto* swatch = new QPushButton;
    QString current = remembered != m_previewValues.constEnd ()
	? remembered.value ()
	: (value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ("1 1 1"));
    const auto paint = [swatch] (const QString& text) {
	const QColor colour = PropertyEditors::colourFromText (text.toStdString (), Qt::white);

	swatch->setStyleSheet (QString (
				   "QPushButton { background-color: %1; min-width: 60px; min-height: 20px; border: "
				   "1px solid #3a3f4a; }"
	)
				   .arg (colour.name ()));
    };

    paint (current);
    connect (swatch, &QPushButton::clicked, this, [this, key, swatch, paint] {
	const QColor chosen = QColorDialog::getColor (swatch->palette ().window ().color (), this, "Color");

	if (chosen.isValid ()) {
	    const QString text = QString::fromStdString (PropertyEditors::formatColour (chosen));

	    paint (text);
	    setPreviewValue (key, text);
	}
    });
    line->addWidget (swatch);
    line->addStretch (1);
}

void EditorWindow::addUserCombo (QHBoxLayout* line, const QString& key, const json& entry, const json& value) {
    const auto remembered = m_previewValues.constFind (key);

    auto* box = new QComboBox;

    for (const auto& option : entry.value ("options", json::array ())) {
	const std::string optionValue = option.is_object () && option.contains ("value")
	    ? (option["value"].is_string () ? option["value"].get<std::string> () : option["value"].dump ())
	    : std::string ();

	box->addItem (
	    QString::fromStdString (option.value ("label", optionValue)), QString::fromStdString (optionValue)
	);
    }

    const QString wanted = remembered != m_previewValues.constEnd ()
	? remembered.value ()
	: (value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ());

    box->setCurrentIndex (std::max (0, box->findData (wanted)));
    connect (box, &QComboBox::activated, this, [this, key, box] (int index) {
	setPreviewValue (key, box->itemData (index).toString ());
    });
    line->addWidget (box, 1);
}

void EditorWindow::addUserPath (QHBoxLayout* line, const QString& key, const json& entry, const json& value) {
    const std::string type = stringField (entry, "type", "?");
    const auto remembered = m_previewValues.constFind (key);

    auto* edit = new QLineEdit (
	remembered != m_previewValues.constEnd ()
	    ? remembered.value ()
	    : (value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ())
    );
    auto* browse = new QPushButton ("...");

    connect (edit, &QLineEdit::textEdited, this, [this, key] (const QString& text) { setPreviewValue (key, text); });
    connect (browse, &QPushButton::clicked, this, [this, key, edit, type] {
	const QString chosen = type == "directory" ? QFileDialog::getExistingDirectory (this, "Choose a folder")
						   : QFileDialog::getOpenFileName (this, "Choose a file");

	if (!chosen.isEmpty ()) {
	    edit->setText (chosen);
	    setPreviewValue (key, chosen);
	}
    });
    line->addWidget (edit, 1);
    line->addWidget (browse);
}

void EditorWindow::addUserText (QHBoxLayout* line, const QString& key, const json& entry, const json& value) {
    const auto remembered = m_previewValues.constFind (key);

    auto* edit = new QLineEdit (
	remembered != m_previewValues.constEnd ()
	    ? remembered.value ()
	    : (value.is_string () ? QString::fromStdString (value.get<std::string> ()) : QString ())
    );

    connect (edit, &QLineEdit::textEdited, this, [this, key] (const QString& text) { setPreviewValue (key, text); });
    line->addWidget (edit, 1);
}

QWidget* EditorWindow::userPropertyRow (const std::string& name, const json& entry) {
    auto* row = new QWidget;
    auto* line = new QHBoxLayout (row);
    const QString key = QString::fromStdString (name);
    const std::string type = stringField (entry, "type", "?");
    const std::string label = stringField (entry, "text", "");
    const json value = entry.is_object () && entry.contains ("value") ? entry["value"] : json ();
    QString shownTitle = label.empty () ? key : QString::fromStdString (label);

    if (label.starts_with ("ui_") && !m_assets.isEmpty ()) {
	shownTitle = localised (assetLocale (m_assets), label, shownTitle);
    }

    auto* title = new QLabel (shownTitle);

    line->setContentsMargins (4, 2, 4, 2);
    title->setMinimumWidth (140);
    line->addWidget (title);

    if (type == "slider") {
	addUserSlider (line, key, entry, value);
    } else if (type == "bool") {
	addUserBool (line, key, entry, value);
    } else if (type == "color") {
	addUserColor (line, key, entry, value);
    } else if (type == "combo") {
	addUserCombo (line, key, entry, value);
    } else if (type == "file" || type == "directory" || type == "scenetexture") {
	addUserPath (line, key, entry, value);
    } else if (type == "textinput") {
	addUserText (line, key, entry, value);
    } else {
	line->addStretch (1);
    }

    auto* edit = new QToolButton;
    auto* remove = new QToolButton;

    edit->setIcon (Icons::icon ("pencil-alt", Colours::text, 11));
    edit->setAutoRaise (true);
    edit->setToolTip ("Edit...");
    remove->setIcon (Icons::icon ("times", Colours::text, 11));
    remove->setAutoRaise (true);
    remove->setToolTip ("Remove");
    connect (edit, &QToolButton::clicked, this, [this, key] { editUserProperty (key); });
    connect (remove, &QToolButton::clicked, this, [this, name] { removeUserProperty (name); });
    line->addWidget (edit);
    line->addWidget (remove);

    return row;
}

void EditorWindow::setPreviewValue (const QString& name, const QString& value) {
    m_previewValues[name] = value;
    updateUserPropertyVisibility ();
    m_preview->setProperties (m_previewValues);
    schedulePreview ();
}

namespace {
    json assetLocale (const QString& assets) {
	QFile file (QDir (assets).filePath ("../locale/ui_en-us.json"));

	if (file.open (QIODevice::ReadOnly)) {
	    json locale = json::parse (file.readAll ().toStdString (), nullptr, false);

	    if (locale.is_object ()) {
		return locale;
	    }
	}

	return json::object ();
    }

    QString localised (const json& locale, const std::string& key, const QString& fallback) {
	return locale.contains (key) && locale[key].is_string ()
	    ? QString::fromStdString (locale[key].get<std::string> ())
	    : fallback;
    }
}

PresetThumbnails* EditorWindow::presetThumbnails () {
    if (m_thumbnails == nullptr && !m_assets.isEmpty () && m_preview->problem ().isEmpty ()) {
	m_thumbnails = std::make_unique<PresetThumbnails> (m_preview->engine (), m_assets);
    }

    return m_thumbnails.get ();
}

std::vector<AddAssetDialog::Group> EditorWindow::assetGroups () {
    using Group = AddAssetDialog::Group;

    std::vector<Group> groups;

    m_presetTiles.clear ();

    if (!m_assets.isEmpty ()) {
	const json locale = assetLocale (m_assets);
	const PresetThumbnails* thumbnails = presetThumbnails ();
	std::map<std::string, size_t> position;

	// the original's gallery has a heading per preset (Abstract, Bubbles, Clock ...) over a tile per variant
	for (const auto& variant :
	     WallpaperEngine::Editor::EffectPackager::listPresetVariants (m_assets.toStdString ())) {
	    auto [at, added] = position.emplace (variant.preset, groups.size ());

	    if (added) {
		QString fallback = QString::fromStdString (variant.preset);

		fallback[0] = fallback[0].toUpper ();
		groups.push_back ({ localised (locale, variant.titleKey, fallback), {} });
	    }

	    const QString id
		= QString ("preset:%1:%2").arg (QString::fromStdString (variant.preset)).arg (variant.variant);
	    QString picture;

	    if (thumbnails != nullptr && !variant.previewFolder.empty ()) {
		picture = thumbnails->pathOf (QString::fromStdString (variant.previewFolder));
		m_presetTiles.insert (QString::fromStdString (variant.previewFolder), id);
	    }

	    QString hint = localised (locale, variant.descriptionKey, QString ());

	    hint.remove (QRegularExpression ("<[^>]*>"));
	    groups[at->second].entries.push_back (
		{ localised (
		      locale, variant.labelKey,
		      QString::fromStdString (variant.labelKey.empty () ? variant.label : variant.labelKey)
		  ),
		  id, hint, picture }
	    );
	}
    }

    groups.push_back (
	{ "Renderables",
	  { { "Image Layer", "image", {} },
	    { "Puppet from Image", "puppet", {} },
	    { "Text Layer", "text", {} },
	    { "Particle System", "particles", {} },
	    { "Sound", "sound", {} },
	    { "Point Light", "lpoint", {} },
	    { "Spot Light", "lspot", {} },
	    { "Tube Light", "ltube", {} },
	    { "Directional Light", "ldirectional", {} } } }
    );
    groups.push_back (
	{ "Utilities",
	  { { "Solid Layer", "solid", {} },
	    { "Transform", "transform", {} },
	    { "Post-processing Layer", "fullscreenlayer", {} },
	    { "Full Composition Layer", "projectlayer", {} },
	    { "Adjustable Composition Layer", "composelayer", {} },
	    { "Effect on the Selected Layer", "effect", {} } } }
    );

    for (auto& group : assetPackGroups ()) {
	groups.push_back (std::move (group));
    }

    return groups;
}

void EditorWindow::showAddAsset () {
    if (m_project == nullptr) {
	return;
    }

    AddAssetDialog dialog ("Add Asset", assetGroups (), this);

    dialog.setBrowseHandler ([this] { browseWorkshopAssets (); });
    fillThumbnails (dialog);

    const bool taken = dialog.exec () == QDialog::Accepted;

    if (m_thumbnails != nullptr) {
	m_thumbnails->cancel ();
    }

    if (taken && dialog.picked ()) {
	addAssetById (*dialog.picked ());
    }
}

QPixmap EditorWindow::addAssetPicture (bool gallery, bool effects) {
    AddAssetDialog dialog (effects ? "Add Effect" : "Add Asset", effects ? effectGroups () : assetGroups (), this);

    if (gallery) {
	dialog.showGallery ();
    }

    if (gallery && !effects) {
	fillThumbnails (dialog);

	if (m_thumbnails != nullptr && m_thumbnails->busy ()) {
	    QEventLoop wait;
	    QTimer limit;

	    limit.setSingleShot (true);
	    connect (&limit, &QTimer::timeout, &wait, &QEventLoop::quit);
	    connect (m_thumbnails.get (), &PresetThumbnails::finished, &wait, &QEventLoop::quit);
	    limit.start (600000);
	    wait.exec ();
	}
    }

    if (gallery) {
	for (const auto& group : effects ? effectGroups () : assetGroups ()) {
	    if (!group.entries.empty ()) {
		dialog.select (group.entries[group.entries.size () > 1 ? 1 : 0].id);

		break;
	    }
	}
    }

    dialog.show ();

    return dialog.grab ();
}

void EditorWindow::addAssetById (const QString& id) {
    if (id == "image") {
	chooseImage ();
    } else if (id == "puppet") {
	choosePuppet ();
    } else if (id == "text") {
	askText ();
    } else if (id == "particles") {
	addParticles ("Particles");
    } else if (id == "sound") {
	chooseSound ();
    } else if (id == "lpoint" || id == "lspot" || id == "ltube" || id == "ldirectional") {
	addLight (id);
    } else if (id == "solid") {
	askSolid ();
    } else if (id == "transform") {
	addTransform ();
    } else if (id == "composelayer" || id == "projectlayer" || id == "fullscreenlayer") {
	addComposition (id);
    } else if (id == "effect") {
	chooseEffect ();
    } else if (id.startsWith ("pack:")) {
	addAssetPackById (id);
    } else if (id.startsWith ("preset:")) {
	const QStringList parts = id.split (':');
	QString error;

	if (parts.size () == 3 && addPreset (parts[1].toStdString (), parts[2].toULongLong (), &error).empty ()) {
	    QMessageBox::warning (this, "Add Asset", error);
	}
    }
}

void EditorWindow::fillThumbnails (AddAssetDialog& dialog) {
    PresetThumbnails* thumbnails = presetThumbnails ();

    if (thumbnails == nullptr) {
	return;
    }

    connect (
	thumbnails, &PresetThumbnails::ready, &dialog, [this, &dialog] (const QString& folder, const QString& path) {
	    dialog.setPicture (m_presetTiles.value (folder), path);
	}
    );
    thumbnails->request (m_presetTiles.keys ());
}

EditorWindow::~EditorWindow () = default;

void EditorWindow::setEngine (const QString& path) {
    m_preview->setEngine (path);

    if (isWebProject ()) {
	schedulePreview ();
    }
}

void EditorWindow::setAssets (const QString& path) {
    m_assets = path;
    m_preview->setAssets (path);
    PropertyForm::loadLabels (path.isEmpty () ? QString () : QDir (path).filePath ("../locale/ui_en-us.json"));

    if (isWebProject ()) {
	schedulePreview ();
    }
}

bool EditorWindow::assetsUsable (const QString& path) {
    if (path.isEmpty ()) {
	return false;
    }

    const QDir dir (path);

    return dir.exists ("particles/example.json") && dir.exists ("shaders") && dir.exists ("materials");
}

void EditorWindow::checkFirstRun () {
    if (!assetsUsable (m_assets)) {
	QMessageBox ask (this);

	ask.setIcon (QMessageBox::Question);
	ask.setWindowTitle ("Wallpaper Engine assets");
	ask.setText (
	    "The editor needs the assets folder of Wallpaper Engine: its icons, effects, presets and shaders."
	);
	ask.setInformativeText (
	    "It is the \"assets\" folder inside the Wallpaper Engine installation of your Steam library "
	    "(steamapps/common/wallpaper_engine/assets). Install Wallpaper Engine in Steam once, or choose a copy of "
	    "the folder."
	);

	QPushButton* choose = ask.addButton ("Choose folder...", QMessageBox::AcceptRole);

	ask.addButton ("Later", QMessageBox::RejectRole);
	ask.exec ();

	if (ask.clickedButton () == choose) {
	    const QString chosen
		= QFileDialog::getExistingDirectory (this, "Choose the assets folder of Wallpaper Engine", m_assets);

	    if (!chosen.isEmpty () && !assetsUsable (chosen)) {
		QMessageBox::warning (
		    this, "Wallpaper Engine assets",
		    "That folder does not look like Wallpaper Engine's assets folder (it has no particles, shaders and "
		    "materials)."
		);
	    } else if (!chosen.isEmpty ()) {
		editorSettings ().setValue ("assets", chosen);
		setAssets (chosen);
		statusBar ()->showMessage ("assets folder set to " + chosen, 8000);
	    }
	}
    }

    if (const QString problem = previewProblem (); !problem.isEmpty ()) {
	statusBar ()->showMessage (problem, 15000);
    }
}

void EditorWindow::setPreviewFrame (int frame) {
    {
	const QSignalBlocker blocker (m_frameBox);

	m_frameBox->setValue (frame);
    }

    m_preview->setDelayFrames (m_frameBox->value ());
    schedulePreview ();
}

void EditorWindow::setLivePreview (bool live) {
    // a video is played by the engine on its folder, a page always is, a scene has the renderer's own live mode
    if (m_video && !isWebProject ()) {
	m_videoLive = live;
	applyStatsMode ();

	if (live) {
	    refreshPreview ();
	} else {
	    m_preview->stop ();
	    showVideoFrame (m_videoFraction);
	}

	return;
    }

    m_preview->setLive (live);

    if (m_lowFpsAction != nullptr) {
	m_lowFpsAction->setEnabled (live);
    }

    applyStatsMode ();

    if (live) {
	refreshPreview ();
    }
}

bool EditorWindow::livePreview () const { return m_video && !isWebProject () ? m_videoLive : m_preview->live (); }

void EditorWindow::setSelectedLocked (bool locked) { m_form->setLocked (locked); }

void EditorWindow::setLowFpsSimulation (bool on) { m_lowFpsAction->setChecked (on); }

int EditorWindow::previewFpsLimit () const { return m_preview->fpsLimit (); }

QString EditorWindow::previewEngine () const { return m_preview->engine (); }

int EditorWindow::collectLiveFrames (int count, int timeoutMs) {
    if (m_project == nullptr) {
	return 0;
    }

    QEventLoop loop;
    QTimer timeout;
    QElapsedTimer sinceFirst;
    int received = 0;
    const auto counted = [&] {
	if (received == 0) {
	    sinceFirst.start ();
	}

	if (++received >= count) {
	    m_liveFramesPerSecond
		= received > 1 ? (received - 1) * 1000.0 / std::max<qint64> (1, sinceFirst.elapsed ()) : 0.0;
	    loop.quit ();
	}
    };
    const auto link = connect (m_preview, &PreviewRenderer::rendered, &loop, [&] (const QImage&) { counted (); });
    const auto gpuLink = connect (m_preview, &PreviewRenderer::dmabufFrame, &loop, [&] { counted (); });
    const auto bad = connect (m_preview, &PreviewRenderer::failed, &loop, [&] (const QString& reason) {
	std::cerr << "smoke: the preview failed: " << reason.toStdString () << std::endl;
	loop.quit ();
    });

    timeout.setSingleShot (true);
    connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start (timeoutMs);
    m_previewTimer->stop ();
    setLivePreview (true);
    loop.exec ();
    disconnect (link);
    disconnect (gpuLink);
    disconnect (bad);
    setLivePreview (false);

    return received;
}

bool EditorWindow::collectResizedFrame (const QSize size, const int timeoutMs) {
    if (m_project == nullptr || collectLiveFrames (1, timeoutMs) < 1) {
	return false;
    }

    // collectLiveFrames stops the live preview again: start it and wait for its first picture
    QEventLoop loop;
    QTimer timeout;
    bool resized = false;
    qint64 process = 0;
    const auto onFrame = [&] (const QSize shown) {
	if (process == 0) {
	    process = m_preview->processId ();

	    if (process == 0 || !m_preview->resizeLive (size)) {
		loop.quit ();
	    }

	    return;
	}

	if (shown == size) {
	    resized = process == m_preview->processId ();
	    loop.quit ();
	}
    };
    const auto link = connect (m_preview, &PreviewRenderer::rendered, &loop, [&] (const QImage& image) {
	onFrame (image.size ());
    });
    const auto gpuLink = connect (
	m_preview, &PreviewRenderer::dmabufFrame, &loop,
	[&] (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame) {
	    onFrame (QSize (static_cast<int> (frame.width), static_cast<int> (frame.height)));
	}
    );

    timeout.setSingleShot (true);
    connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start (timeoutMs);
    m_previewTimer->stop ();
    setLivePreview (true);
    loop.exec ();
    disconnect (link);
    disconnect (gpuLink);
    setLivePreview (false);

    return resized;
}

void EditorWindow::showTabs (int left, int bottom) {
    // the tabs of the layout in use only: a video or a page has Imported Files instead of Layers
    if (left >= 0 && !m_video) {
	m_leftTabs->setCurrentIndex (left == 0 ? m_layersTab : left == 2 ? m_filesTab : m_sceneOptionsTab);
    }

    if (bottom >= 0) {
	m_bottomTabs->setCurrentIndex (bottom);
    }
}

void EditorWindow::setPreviewPointer (QPointF fraction, bool leftDown) { m_preview->setCursor (fraction, leftDown); }

bool EditorWindow::waitForPicture (const std::function<bool (const QImage&)>& accept, int timeoutMs) {
    QEventLoop loop;
    QTimer timeout;
    bool accepted = false;
    const auto link = connect (m_preview, &PreviewRenderer::rendered, &loop, [&] (const QImage& image) {
	if (accept (image)) {
	    accepted = true;
	    loop.quit ();
	}
    });
    const auto bad = connect (m_preview, &PreviewRenderer::failed, &loop, [&] (const QString&) { loop.quit (); });

    timeout.setSingleShot (true);
    connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start (timeoutMs);
    loop.exec ();
    disconnect (link);
    disconnect (bad);

    return accepted;
}

int EditorWindow::previewFrame () const { return m_preview->delayFrames (); }

QString EditorWindow::previewProblem () const { return m_preview->problem (); }

bool EditorWindow::renderPreviewNow (QImage* image, QString* error) {
    if (isWebProject () && m_folder) {
	QImage last;

	m_previewTimer->stop ();
	refreshPreview ();

	const bool shown = waitForPicture (
	    [&last] (const QImage& picture) {
		last = picture;
		const QImage plain = picture.convertToFormat (QImage::Format_RGB32);

		for (int y = 0; y < plain.height (); y += std::max (1, plain.height () / 16)) {
		    for (int x = 0; x < plain.width (); x += std::max (1, plain.width () / 16)) {
			if (qRed (plain.pixel (x, y)) + qGreen (plain.pixel (x, y)) + qBlue (plain.pixel (x, y)) > 30) {
			    return true;
			}
		    }
		}

		return false;
	    },
	    40000
	);

	*image = last;

	if (!shown && last.isNull ()) {
	    *error = "the page was not drawn";

	    return false;
	}

	return true;
    }

    if (m_project == nullptr) {
	*error = "no project";

	return false;
    }

    QEventLoop loop;
    QTimer timeout;
    QString failure;
    bool done = false;

    const auto ok = connect (m_preview, &PreviewRenderer::rendered, &loop, [&] (const QImage& picture) {
	*image = picture;
	done = true;
	loop.quit ();
    });
    const auto bad = connect (m_preview, &PreviewRenderer::failed, &loop, [&] (const QString& reason) {
	failure = reason;
	loop.quit ();
    });

    timeout.setSingleShot (true);
    connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start (90000);
    m_previewTimer->stop ();

    while (m_preview->busy ()) {
	QEventLoop idle;
	QTimer patience;

	patience.setSingleShot (true);
	connect (&patience, &QTimer::timeout, &idle, &QEventLoop::quit);
	connect (m_preview, &PreviewRenderer::rendered, &idle, &QEventLoop::quit);
	connect (m_preview, &PreviewRenderer::failed, &idle, &QEventLoop::quit);
	patience.start (90000);
	idle.exec ();

	if (!patience.isActive ()) {
	    break;
	}

	QCoreApplication::processEvents ();
    }

    m_previewTimer->stop ();
    applyPreviewMode ();
    m_preview->render (*m_project, m_folder, previewSize ());

    // a render that cannot start (no assets folder) fails inside render (), before the loop could see the quit; a
    // picture handed over inside render () is the running engine's last one, the loop waits for the new one
    if (failure.isEmpty ()) {
	loop.exec ();
    }

    disconnect (ok);
    disconnect (bad);

    if (!done) {
	*error = failure.isEmpty () ? QString ("the preview timed out") : failure;
    }

    return done;
}

QSize EditorWindow::sceneSize () const {
    int width = 1920;
    int height = 1080;

    // scenes in the library have `orthogonalprojection` null (a perspective camera), or missing: keep the default then
    if (m_project != nullptr) {
	const json& root = m_project->scene ().root ();

	if (root.contains ("general") && root["general"].is_object ()
	    && root["general"].contains ("orthogonalprojection")
	    && root["general"]["orthogonalprojection"].is_object ()) {
	    const json& projection = root["general"]["orthogonalprojection"];

	    if (hasNumber (projection, "width")) {
		width = projection["width"].get<int> ();
	    }

	    if (hasNumber (projection, "height")) {
		height = projection["height"].get<int> ();
	    }
	}
    }

    return { std::max (1, width), std::max (1, height) };
}

QSize EditorWindow::previewSize () const {
    const QSize scene = sceneSize ();
    int target = 1280;

    if (m_viewport != nullptr) {
	const double shown = m_viewport->sceneRect ().width () * m_viewport->devicePixelRatioF ();

	target = previewWidthFor (shown);
    }

    const double scale = std::min (1.0, static_cast<double> (target) / scene.width ());

    return { std::max (64, static_cast<int> (scene.width () * scale)),
	     std::max (64, static_cast<int> (scene.height () * scale)) };
}

void EditorWindow::schedulePreview () {
    if ((m_project != nullptr || isWebProject ()) && m_preview->problem ().isEmpty ()) {
	m_previewTimer->start ();
    }
}

void EditorWindow::refreshPreview () {
    if (m_logClearOnRun && m_log != nullptr) {
	m_log->clear ();
    }

    if (m_video && !isWebProject () && m_folder) {
	if (!m_videoLive) {
	    return;
	}

	if (const QString missing = m_preview->problem (); !missing.isEmpty ()) {
	    statusBar ()->showMessage ("preview off: " + missing);

	    return;
	}

	const double ratio
	    = m_videoInfo.height > 0 ? static_cast<double> (m_videoInfo.width) / m_videoInfo.height : 16.0 / 9.0;
	const int width = 1280;

	m_preview->renderFolder (*m_folder, { width, std::max (64, static_cast<int> (width / ratio)) });

	return;
    }

    if (isWebProject () && m_folder) {
	if (const QString missing = m_preview->problem (); !missing.isEmpty ()) {
	    statusBar ()->showMessage ("preview off: " + missing);

	    return;
	}

	m_preview->renderFolder (*m_folder, { 1280, 720 });

	return;
    }

    if (m_project == nullptr) {
	return;
    }

    if (const QString missing = m_preview->problem (); !missing.isEmpty ()) {
	statusBar ()->showMessage ("preview off: " + missing);

	return;
    }

    applyPreviewMode ();
    m_previewLaunchSize = previewSize ();
    m_preview->render (*m_project, m_folder, m_previewLaunchSize);
}

void EditorWindow::showDmabufFrame (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& incoming) {
    WallpaperEngine::WebBrowser::IPC::DmabufFrame frame = incoming;

    if (m_glDisabled || m_viewportStack == nullptr) {
	frame.closeAll ();
	m_preview->holding (0);

	return;
    }

    if (m_viewportGl == nullptr) {
	m_viewportGl = new PreviewGlWidget (m_viewport, m_viewportHost);
	m_viewportStack->insertWidget (0, m_viewportGl);
	m_viewportStack->setCurrentWidget (m_viewport);
	connect (m_viewportGl, &PreviewGlWidget::holding, m_preview, &PreviewRenderer::holding);
	m_viewportGl->show ();
    }

    const auto result = m_viewportGl->present (frame);

    frame.closeAll ();

    if (result == PreviewGlWidget::Result::NotReady) {
	return;
    }

    if (result == PreviewGlWidget::Result::Unavailable) {
	// this context cannot take them: the live preview starts again with the pictures through the CPU mailbox
	m_glDisabled = true;
	m_preview->setDmabuf (false);
	m_viewport->setGlBacked (false);
	m_viewportStack->removeWidget (m_viewportGl);
	m_viewportGl->deleteLater ();
	m_viewportGl = nullptr;
	statusBar ()->showMessage ("the GPU cannot share the preview here, drawing it through the CPU", 5000);

	if (m_preview->live ()) {
	    refreshPreview ();
	}

	return;
    }

    if (m_frameClock.isValid () && m_frameClock.elapsed () > 0) {
	const double now = 1000.0 / static_cast<double> (m_frameClock.elapsed ());

	m_framesPerSecond = m_framesPerSecond == 0.0 ? now : m_framesPerSecond * 0.8 + now * 0.2;
    }

    m_frameClock.restart ();

    if (m_viewport->showsStats ()) {
	updateStatsRows ();
    }

    m_image = QImage ();
    m_viewport->setSceneSize (sceneSize ());
    m_viewport->setGlBacked (true);
    updateSelectionOutline ();
}

QImage EditorWindow::previewPicture () {
    if (m_viewport->glBacked () && m_viewportGl != nullptr) {
	return m_viewportGl->picture ();
    }

    return m_image;
}

void EditorWindow::disableGpuPreview () {
    m_glDisabled = true;
    m_preview->setDmabuf (false);
    m_viewport->setGlBacked (false);

    if (m_viewportGl != nullptr) {
	m_viewportStack->removeWidget (m_viewportGl);
	delete m_viewportGl;
	m_viewportGl = nullptr;
    }
}

bool EditorWindow::previewOnGpu () const { return m_viewport->glBacked () && m_viewportGl != nullptr; }

bool EditorWindow::collectGpuFrames (int count, int timeoutMs) {
    if (m_project == nullptr || m_glDisabled) {
	return false;
    }

    QEventLoop loop;
    QTimer timeout;
    int received = 0;
    const auto link = connect (m_preview, &PreviewRenderer::dmabufFrame, &loop, [&] {
	if (++received >= count) {
	    loop.quit ();
	}
    });

    timeout.setSingleShot (true);
    connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start (timeoutMs);
    m_previewTimer->stop ();
    setLivePreview (true);
    loop.exec ();
    disconnect (link);

    const bool shown = received >= count && previewOnGpu ();

    setLivePreview (false);

    return shown;
}

void EditorWindow::showPreview () {
    m_viewport->setSceneSize (sceneSize ());
    m_viewport->setImage (m_image);
    updateSelectionOutline ();
}

void EditorWindow::newProject (int width, int height) {
    leaveVideoMode ();
    m_project = std::make_unique<ProjectBuilder> (ProjectBuilder::create2D ("Untitled", width, height));
    m_copiedFrom = nullptr;
    m_folder.reset ();
    m_selected = -1;
    rebuildObjects ();
    statusBar ()->showMessage (QString ("new %1 x %2 wallpaper").arg (width).arg (height));
}

bool EditorWindow::openFolder (const std::filesystem::path& folder, QString* error) {
    const auto scenePath = folder / "scene.json";

    if (!std::filesystem::exists (scenePath) && WallpaperEngine::Editor::VideoWallpaper::readSettings (folder)) {
	return openVideoFolder (folder, error);
    }

    if (!std::filesystem::exists (scenePath)) {
	if (error != nullptr) {
	    *error = "there is no scene.json in " + QString::fromStdString (folder.string ());
	}

	return false;
    }

    try {
	const std::string projectText = std::filesystem::exists (folder / "project.json")
	    ? readFile (folder / "project.json")
	    : json { { "file", "scene.json" },   { "general", { { "properties", json::object () } } },
		     { "tags", json::array () }, { "title", folder.filename ().string () },
		     { "type", "scene" },        { "version", 1 } }
		  .dump ();

	m_project = std::make_unique<ProjectBuilder> (ProjectBuilder::open (readFile (scenePath), projectText));
	m_copiedFrom = nullptr;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    leaveVideoMode ();
    m_folder = folder;
    m_selected = -1;
    m_previewValues.clear ();
    m_preview->setProperties ({});

    m_rebuildFailed = false;
    rebuildObjects ();

    if (m_rebuildFailed) {
	m_project.reset ();
	m_folder.reset ();
	m_selected = -1;
	m_rebuildFailed = false;
	rebuildObjects ();

	if (error != nullptr) {
	    *error = "the project could not be shown: a file has a value of the wrong kind";
	}

	return false;
    }

    rememberProject (folder);
    statusBar ()->showMessage ("opened " + QString::fromStdString (folder.string ()));

    return true;
}

bool EditorWindow::save (QString* error) {
    if (m_video && m_folder) {
	try {
	    // an untouched project.json stays as it is (the library's files carry keys and a layout of their own)
	    if (m_videoDirty || !std::filesystem::exists (*m_folder / "project.json")) {
		WallpaperEngine::Editor::VideoWallpaper::writeSettings (*m_folder, *m_video);
	    }
	} catch (const std::exception& failure) {
	    if (error != nullptr) {
		*error = failure.what ();
	    }

	    return false;
	}

	m_videoDirty = false;
	updateActions ();
	statusBar ()->showMessage ("saved");

	return true;
    }

    if (m_project == nullptr || !m_folder) {
	if (error != nullptr) {
	    *error = "nothing to save to, open a folder first";
	}

	return false;
    }

    const std::string scene = m_project->scene ().text ();

    if (!writeFile (*m_folder / "scene.json", scene.data (), scene.size ())) {
	if (error != nullptr) {
	    *error = "scene.json could not be written";
	}

	return false;
    }

    const bool written = m_project->forEachFile ([&] (const std::string& name, const std::vector<uint8_t>& bytes) {
	// project.json is only written for a folder that has none or when a project value (the title, the preview) was
	// set; an opened one is otherwise left as it is
	if (name == "scene.json"
	    || (name == "project.json" && std::filesystem::exists (*m_folder / name)
		&& !m_project->projectChanged ())) {
	    return true;
	}

	if (!writeFile (*m_folder / name, bytes.data (), bytes.size ())) {
	    if (error != nullptr) {
		*error = QString::fromStdString (name) + " could not be written";
	    }

	    return false;
	}

	return true;
    });

    if (!written) {
	return false;
    }

    m_project->scene ().markSaved ();
    m_project->markProjectSaved ();
    updateActions ();
    statusBar ()->showMessage ("saved");

    return true;
}

int EditorWindow::addObject (json object) {
    if (m_project == nullptr) {
	return -1;
    }

    const int id = m_project->scene ().addObject (std::move (object));

    m_selected = id;
    rebuildObjects ();

    return id;
}

namespace {
    std::optional<WallpaperEngine::Editor::TextureImage> textureImageOf (const QString& path, QString* error) {
	QImage picture (path);

	if (picture.isNull ()) {
	    if (error != nullptr) {
		*error = "cannot decode " + path;
	    }

	    return std::nullopt;
	}

	picture = picture.convertToFormat (QImage::Format_RGBA8888);

	WallpaperEngine::Editor::TextureImage image;

	image.width = picture.width ();
	image.height = picture.height ();
	image.rgba.resize (static_cast<size_t> (image.width) * image.height * 4);

	for (int y = 0; y < image.height; y++) {
	    std::copy_n (
		picture.constScanLine (y), static_cast<size_t> (image.width) * 4,
		image.rgba.begin () + static_cast<std::ptrdiff_t> (y) * image.width * 4
	    );
	}

	return image;
    }

    struct Frames {
	std::vector<WallpaperEngine::Editor::TextureImage> images;
	float seconds = 0.1f;
    };

    std::optional<Frames> animatedFramesOf (const QString& path) {
	if (!path.endsWith (".gif", Qt::CaseInsensitive)) {
	    return std::nullopt;
	}

	QImageReader reader (path);

	if (!reader.supportsAnimation () || reader.imageCount () < 2) {
	    return std::nullopt;
	}

	Frames frames;
	double totalMs = 0.0;

	while (frames.images.size () < 4096) {
	    const int delay = reader.nextImageDelay ();
	    QImage picture = reader.read ();

	    if (picture.isNull ()) {
		break;
	    }

	    picture = picture.convertToFormat (QImage::Format_RGBA8888);

	    WallpaperEngine::Editor::TextureImage image;

	    image.width = picture.width ();
	    image.height = picture.height ();
	    image.rgba.resize (static_cast<size_t> (image.width) * image.height * 4);

	    for (int y = 0; y < image.height; y++) {
		std::copy_n (
		    picture.constScanLine (y), static_cast<size_t> (image.width) * 4,
		    image.rgba.begin () + static_cast<std::ptrdiff_t> (y) * image.width * 4
		);
	    }

	    if (!frames.images.empty ()
		&& (image.width != frames.images[0].width || image.height != frames.images[0].height)) {
		break;
	    }

	    totalMs += std::max (delay, 10);
	    frames.images.push_back (std::move (image));
	}

	if (frames.images.size () < 2) {
	    return std::nullopt;
	}

	frames.seconds = static_cast<float> (totalMs / 1000.0 / static_cast<double> (frames.images.size ()));

	return frames;
    }

    // the name of a new image and its material: no separators in it, and no texture of the project has it yet (a second
    // picture of the same name would replace the first one's)
    std::string freeImageName (const std::string& wanted, const std::function<bool (const std::string&)>& taken) {
	std::string base = WallpaperEngine::Editor::fileNameChars (wanted);

	if (base.empty ()) {
	    base = "image";
	}

	std::string name = base;

	for (int n = 2; taken ("materials/" + name + ".tex"); n++) {
	    name = base + "_" + std::to_string (n);
	}

	return name;
    }
}

std::optional<ImportImageDialog::Previous> EditorWindow::previousImport (const QString& name) const {
    if (m_project == nullptr || name.isEmpty () || !hasFile ("materials/" + name.toStdString () + ".tex")) {
	return std::nullopt;
    }

    const json stored
	= json::parse (projectText ("materials/" + name.toStdString () + ".tex-json"), nullptr, false, true);

    if (!stored.is_object () || !stored.contains ("cropx0") || !stored.contains ("cropx1")
	|| !stored.contains ("cropy0") || !stored.contains ("cropy1")) {
	return std::nullopt;
    }

    ImportImageDialog::Previous previous;
    const int x0 = stored.value ("cropx0", 0);
    const int x1 = stored.value ("cropx1", 0);
    const int y0 = stored.value ("cropy0", 0);
    const int y1 = stored.value ("cropy1", 0);

    previous.bounds = QRect (x0, y0, x1 - x0, y1 - y0);
    previous.padding = stored.value ("croppadding", 0);
    previous.crop = stored.value ("croptransparent", true);

    return previous;
}

namespace {
    struct CropPlan {
	QRect kept;
	std::optional<std::pair<float, float>> origin;
	std::optional<std::pair<float, float>> cropOffset;
    };

    CropPlan planCrop (QImage& picture, const QRect& opaque, bool crop, int cropPadding, const QSize& scene) {
	CropPlan plan;

	plan.kept = picture.rect ();

	if (crop && !opaque.isNull ()) {
	    plan.kept = ImportImageDialog::paddedBounds (opaque, std::max (0, cropPadding), picture.size ());
	}

	if (crop && plan.kept != picture.rect ()) {
	    const double offsetX = plan.kept.x () + plan.kept.width () * 0.5 - picture.width () * 0.5;
	    const double offsetY = -(plan.kept.y () + plan.kept.height () * 0.5 - picture.height () * 0.5);

	    plan.cropOffset = std::pair<float, float> { static_cast<float> (offsetX), static_cast<float> (offsetY) };
	    plan.origin = std::pair<float, float> { static_cast<float> (scene.width () / 2.0 + offsetX),
						    static_cast<float> (scene.height () / 2.0 + offsetY) };
	    picture = picture.copy (plan.kept);
	}

	return plan;
    }

    std::pair<std::string, std::vector<uint8_t>> cropSettingsOf (
	const std::string& material, const std::string& storedText, bool crop, const QRect& opaque, int cropPadding
    ) {
	const std::string file = "materials/" + material + ".tex-json";
	json stored = json::parse (storedText, nullptr, false, true);

	if (!stored.is_object ()) {
	    stored = json::object ();
	}

	if (crop && !opaque.isNull ()) {
	    stored["croptransparent"] = true;
	    stored["croppadding"] = std::max (0, cropPadding);
	    stored["cropx0"] = opaque.left ();
	    stored["cropx1"] = opaque.right () + 1;
	    stored["cropy0"] = opaque.top ();
	    stored["cropy1"] = opaque.bottom () + 1;
	} else {
	    for (const char* key : { "croptransparent", "croppadding", "cropx0", "cropx1", "cropy0", "cropy1" }) {
		stored.erase (key);
	    }
	}

	const std::string text = WallpaperEngine::Editor::writeStyled (stored);

	return { file, std::vector<uint8_t> (text.begin (), text.end ()) };
    }
}

int EditorWindow::reimportImage (
    const std::string& wanted, const std::vector<int>& users, const WallpaperEngine::Editor::TextureImage& image,
    const WallpaperEngine::Editor::TextureOptions& options, const std::pair<std::string, std::vector<uint8_t>>& settings
) {
    hookFiles ();

    const auto before = currentFile ("materials/" + wanted + ".tex");
    const auto oldInfo = before ? WallpaperEngine::Editor::describeTexture (*before) : std::nullopt;

    recordCompanion (
	"materials/" + wanted + ".tex", currentFile ("materials/" + wanted + ".tex"),
	WallpaperEngine::Editor::compileTexture (image, options)
    );

    if (const auto replaced = currentFile (settings.first); !replaced || *replaced != settings.second) {
	recordCompanion (settings.first, replaced, settings.second);
    }

    for (const int id : users) {
	const json* object = m_project->scene ().object (id);
	const auto size
	    = object != nullptr ? PropertyEditors::parseVector (stringField (*object, "size", "")) : std::nullopt;

	if (oldInfo && size && size->size () >= 2 && std::lround ((*size)[0]) == oldInfo->width
	    && std::lround ((*size)[1]) == oldInfo->height
	    && (oldInfo->width != image.width || oldInfo->height != image.height)) {
	    m_project->scene ().setProperty (
		id, "size",
		PropertyEditors::formatVector (
		    { static_cast<double> (image.width), static_cast<double> (image.height) }
		)
	    );
	    m_project->scene ().joinLast ();
	}
    }

    m_selected = users.front ();
    rebuildObjects ();

    return users.front ();
}

void EditorWindow::addNormalMap (const std::string& material, const WallpaperEngine::Editor::TextureImage& normal) {
    WallpaperEngine::Editor::TextureOptions mapOptions;

    mapOptions.encoding = WallpaperEngine::Editor::TextureEncoding::Rg88;

    const std::string mapName = material + "_normal";
    const std::string materialPath = "materials/" + material + ".json";
    json materialJson = json::parse (projectText (materialPath), nullptr, false, true);

    if (materialJson.is_object () && materialJson.contains ("passes") && materialJson["passes"].is_array ()
	&& !materialJson["passes"].empty ()) {
	// genericimage4 is the generic image shader whose lighting our engine draws (genericimage2 showed none,
	// see TODO.md); LIGHTING stays off until the material turns it on, the normal map waits for it
	materialJson["passes"][0]["shader"] = "genericimage4";
	materialJson["passes"][0]["combos"]["NORMALMAP"] = 1;
	materialJson["passes"][0]["textures"] = json::array ({ material, mapName });

	const std::string text = WallpaperEngine::Editor::writeStyled (materialJson);

	m_project->addFile (materialPath, std::vector<uint8_t> (text.begin (), text.end ()));
	m_project->addFile (
	    "materials/" + mapName + ".tex", WallpaperEngine::Editor::compileTexture (normal, mapOptions)
	);
    }
}

int EditorWindow::importImage (
    const QString& path, const QString& name, const WallpaperEngine::Editor::TextureOptions& options, bool crop,
    QString* error, const QString& normalMap, int cropPadding
) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    QImage picture (path);

    if (picture.isNull ()) {
	if (error != nullptr) {
	    *error = "cannot decode " + path;
	}

	return -1;
    }

    picture = picture.convertToFormat (QImage::Format_RGBA8888);

    const std::string wanted = name.toStdString ();
    const std::string modelPath = "models/" + wanted + ".json";
    const auto previous = previousImport (name);
    std::vector<int> users;

    if (previous) {
	for (const auto& entry : m_project->scene ().root ()["objects"]) {
	    if (entry.is_object () && entry.value ("image", std::string ()) == modelPath && entry.contains ("id")) {
		users.push_back (entry["id"].get<int> ());
	    }
	}
    }

    const bool reimport = !users.empty ();
    const QRect opaque = reimport && previous->crop ? previous->bounds : ImportImageDialog::opaqueBounds (picture);
    const CropPlan plan = planCrop (picture, opaque, crop, cropPadding, sceneSize ());
    const auto& origin = plan.origin;
    const auto& cropOffset = plan.cropOffset;

    WallpaperEngine::Editor::TextureImage image;

    image.width = picture.width ();
    image.height = picture.height ();
    image.rgba.assign (picture.constBits (), picture.constBits () + static_cast<size_t> (picture.sizeInBytes ()));

    const auto cropSettings = [&] (const std::string& material) {
	return cropSettingsOf (
	    material, projectText ("materials/" + material + ".tex-json"), crop, opaque, cropPadding
	);
    };

    if (reimport) {
	return reimportImage (wanted, users, image, options, cropSettings (wanted));
    }

    // the normal map is read first: a picture that cannot be read must not leave the layer behind
    std::optional<WallpaperEngine::Editor::TextureImage> normal;

    if (!normalMap.isEmpty ()) {
	normal = textureImageOf (normalMap, error);

	if (!normal) {
	    return -1;
	}
    }

    try {
	const std::string material
	    = freeImageName (wanted, [this] (const std::string& path) { return hasFile (path); });
	const auto known = m_project->filePaths ();
	const int id = m_project->addImage (material, image, options, origin, cropOffset);

	if (normal) {
	    addNormalMap (material, *normal);
	}

	if (crop && !opaque.isNull ()) {
	    const auto settings = cropSettings (material);

	    m_project->addFile (settings.first, settings.second);
	}

	joinNewFiles (known);
	m_selected = id;
	rebuildObjects ();

	return id;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

int EditorWindow::addImageFile (const QString& path, QString* error) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    const auto animated = animatedFramesOf (path);
    const auto image = animated ? std::optional<WallpaperEngine::Editor::TextureImage> (animated->images[0])
				: textureImageOf (path, error);

    if (!image) {
	return -1;
    }

    try {
	const auto known = m_project->filePaths ();
	const std::string name
	    = freeImageName (QFileInfo (path).completeBaseName ().toStdString (), [this] (const std::string& file) {
		  return hasFile (file);
	      });
	WallpaperEngine::Editor::TextureOptions sheetOptions;

	sheetOptions.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
	sheetOptions.mipmaps = false;
	sheetOptions.clampUvs = true;

	const int id = animated ? m_project->addAnimatedImage (name, animated->images, animated->seconds, sheetOptions)
				: m_project->addImage (name, *image);

	joinNewFiles (known);
	m_selected = id;
	rebuildObjects ();

	return id;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

namespace {
    // the text of a model file for the OBJ pipeline and its material library: an .obj with the .mtl next to it, an .fbx
    // converted (its texture paths found next to the file, a Windows path by its file name)
    void
    readModelSource (const QString& path, std::string& text, std::string& library, std::string* original = nullptr) {
	QFile file (path);

	if (!file.open (QIODevice::ReadOnly)) {
	    throw std::runtime_error ("cannot read " + path.toStdString ());
	}

	const QByteArray bytes = file.readAll ();
	const QDir folder = QFileInfo (path).absoluteDir ();

	library.clear ();

	if (QFileInfo (path).suffix ().toLower () == "fbx") {
	    if (original != nullptr) {
		*original = bytes.toStdString ();
	    }

	    text = WallpaperEngine::Editor::fbxToObj (bytes.toStdString (), library);

	    std::istringstream lines (library);
	    std::string line, fixed;

	    while (std::getline (lines, line)) {
		if (line.starts_with ("map_Kd ")) {
		    QString name = QString::fromStdString (line.substr (7)).trimmed ();

		    name.replace ('\\', '/');

		    if (!QFileInfo::exists (folder.filePath (name))) {
			name = QFileInfo (name).fileName ();
		    }

		    line = "map_Kd " + name.toStdString ();
		}

		fixed += line + "\n";
	    }

	    library = fixed;

	    return;
	}

	text = bytes.toStdString ();

	for (const std::string& name : WallpaperEngine::Editor::objMaterialLibraries (text)) {
	    QFile mtl (folder.filePath (QString::fromStdString (name)));

	    if (mtl.open (QIODevice::ReadOnly)) {
		library += mtl.readAll ().toStdString () + "\n";
	    }
	}
    }
}

std::optional<ImportModelDialog::Result> EditorWindow::askModelOptions (const QString& path) {
    std::vector<ImportModelDialog::Material> materials;

    try {
	std::string text, library;

	readModelSource (path, text, library);

	const QDir folder = QFileInfo (path).absoluteDir ();
	const auto model
	    = WallpaperEngine::Editor::parseObj (text, library, WallpaperEngine::Editor::ObjMode::Compiler);

	for (const auto& mesh : model.meshes) {
	    const auto picture = model.textureOfMaterial.find (mesh.material);
	    const QString file3D = picture != model.textureOfMaterial.end ()
		? folder.filePath (QString::fromStdString (picture->second))
		: QString ();

	    materials.push_back ({ mesh.material, QFileInfo::exists (file3D) ? file3D : QString () });
	}
    } catch (const std::exception&) { }

    return ImportModelDialog::ask (this, path, materials);
}

int EditorWindow::addModelFile (const QString& path, QString* error, const ImportModelDialog::Result* chosen) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    try {
	std::string text, library, original;

	readModelSource (path, text, library, &original);

	const QDir folder = QFileInfo (path).absoluteDir ();

	// a 3D scene gets what the editor makes of a model there: the files as they are, an mdl from the real
	// compiler's rules, `generic4` materials, a layer without a transform and no light of its own
	if (scenePerspective ()) {
	    const auto known3D = m_project->filePaths ();
	    const std::string name3D
		= freeImageName (QFileInfo (path).completeBaseName ().toStdString (), [this] (const std::string& file) {
		      return hasFile (file) || hasFile ("models/" + file + "/" + file + ".mdl");
		  });
	    std::map<std::string, WallpaperEngine::Editor::ProjectBuilder::ModelTexture> pictures;
	    std::map<std::string, WallpaperEngine::Editor::ProjectBuilder::ModelMaterialPick> picks;
	    const auto load = [&pictures] (const QString& file, const std::string& key) {
		QFile pictureFile (file);
		QImage picture (file);

		if (key.empty () || pictures.count (key) || picture.isNull ()
		    || !pictureFile.open (QIODevice::ReadOnly)) {
		    return;
		}

		const QByteArray bytes = pictureFile.readAll ();

		pictures[key] = { std::vector<uint8_t> (bytes.begin (), bytes.end ()), textureFromImage (picture) };
	    };

	    for (const auto& [material, info] : WallpaperEngine::Editor::parseObj (text, library).materials) {
		load (folder.filePath (QString::fromStdString (info.texture)), info.texture);
	    }

	    if (chosen != nullptr) {
		for (const auto& [material, pair] : chosen->picks) {
		    load (pair.first, pair.first.toStdString ());
		    load (pair.second, pair.second.toStdString ());
		    picks[material] = { pair.first.toStdString (), pair.second.toStdString () };
		}
	    }

	    const int id = m_project->addModel3D (
		name3D, text, library, pictures,
		chosen != nullptr ? chosen->options : WallpaperEngine::Editor::TextureOptions {}, picks, original
	    );

	    joinNewFiles (known3D);
	    m_selected = id;
	    rebuildObjects ();

	    return id;
	}

	const WallpaperEngine::Editor::ObjModel model = WallpaperEngine::Editor::parseObj (text, library);
	std::map<std::string, WallpaperEngine::Editor::TextureImage> textures;

	for (const auto& [material, info] : model.materials) {
	    if (info.texture.empty () || textures.count (info.texture)) {
		continue;
	    }

	    QImage picture (folder.filePath (QString::fromStdString (info.texture)));

	    if (!picture.isNull ()) {
		textures[info.texture] = textureFromImage (picture);
	    }
	}

	const auto known = m_project->filePaths ();
	const std::string name
	    = freeImageName (QFileInfo (path).completeBaseName ().toStdString (), [this] (const std::string& file) {
		  return hasFile (file) || hasFile ("models/" + file + "/" + file + ".mdl");
	      });
	const QSize scene = sceneSize ();
	const int id = m_project->addModel (
	    name, model, textures, 0.6f * static_cast<float> (std::min (scene.width (), scene.height ()))
	);

	joinNewFiles (known);

	// a model is lit by the scene's legacy `point` lights, which are what its material (`generic2`) reads, and by
	// the ambient colour: a scene that has no such light gets one in front of the model, like the library's 3D
	// scenes
	bool lit = false;

	for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	    lit = lit || (object.contains ("light") && object["light"] == "point");
	}

	if (!lit) {
	    m_project->scene ().addObject (
		{ { "angles", "0.00000 0.00000 0.00000" },
		  { "color", "1.00000 1.00000 1.00000" },
		  { "intensity", 1.0 },
		  { "light", "point" },
		  { "name", "" },
		  { "origin",
		    WallpaperEngine::Editor::ObjectTemplates::vector3 (
			static_cast<float> (scene.width ()) / 2.0f, static_cast<float> (scene.height ()) / 2.0f, 892.0f
		    ) },
		  { "radius", 2048.0 },
		  { "scale", "1.00000 1.00000 1.00000" },
		  { "visible", true } }
	    );
	    m_project->scene ().joinLast ();
	}

	m_selected = id;
	rebuildObjects ();

	return id;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

int EditorWindow::addPuppetFile (const QString& path, int subdivision, double swayDegrees, QString* error) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    const auto image = textureImageOf (path, error);

    if (!image) {
	return -1;
    }

    try {
	const double radians = swayDegrees * 3.14159265358979323846 / 180.0;
	const auto known = m_project->filePaths ();
	const int id = m_project->addPuppet (
	    QFileInfo (path).completeBaseName ().toStdString (), *image,
	    WallpaperEngine::Editor::ObjectTemplates::swayPuppet (image->height, subdivision, radians)
	);

	joinNewFiles (known);
	m_selected = id;
	rebuildObjects ();

	return id;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

void EditorWindow::choosePuppet () {
    const QString path = QFileDialog::getOpenFileName (this, "Add a picture as a puppet", {}, "Images (*.png *.webp)");

    if (path.isEmpty ()) {
	return;
    }

    QDialog dialog (this);
    auto* form = new QFormLayout (&dialog);
    auto* subdivision = intSpin (0, 4, 1);
    auto* sway = new QCheckBox ("sway animation");
    auto* amplitude = doubleSpin (0.5, 45.0, 2, 8.0);
    auto* buttons = okCancelBox (&dialog);

    dialog.setWindowTitle ("Puppet");
    sway->setChecked (true);
    amplitude->setSuffix (" degrees");
    form->addRow ("Mesh subdivision", subdivision);
    form->addRow (sway);
    form->addRow ("Sway amplitude", amplitude);
    form->addRow (buttons);

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    QString error;

    if (addPuppetFile (path, subdivision->value (), sway->isChecked () ? amplitude->value () : 0.0, &error) < 0) {
	QMessageBox::warning (this, "Add puppet", error);
    }
}

int EditorWindow::addSolid (const QString& name, int width, int height) {
    const QSize scene = sceneSize ();

    return addObject (
	WallpaperEngine::Editor::ObjectTemplates::solidLayer (
	    name.toStdString (), static_cast<float> (width), static_cast<float> (height), scene.width () / 2.0f,
	    scene.height () / 2.0f
	)
    );
}

int EditorWindow::addComposition (const QString& kind) {
    const QSize scene = sceneSize ();
    const QString name = kind == "composelayer" ? "Adjustable Composition Layer"
	: kind == "projectlayer"                ? "Full Composition Layer"
						: "Post-processing Layer";
    const bool whole = kind != "composelayer";

    return addObject (
	WallpaperEngine::Editor::ObjectTemplates::compositionLayer (
	    kind.toStdString (), name.toStdString (), whole ? scene.width () : 512.0f, whole ? scene.height () : 512.0f,
	    scene.width () / 2.0f, scene.height () / 2.0f
	)
    );
}

// Edit > Add Camera: a camera layer like the original's (a path file of its own, none in it yet). Its origin is read as
// an offset from the middle of the scene by live WE and by this engine alike (`probes/camera_origin.py`: a camera at 0
// 0 shows the scene as it is, one at the middle moves it to a corner). The 2.8.42 editor writes the middle of the scene
// at z 500 for a new camera (captured on the Windows VM 2026-11-26: 256 256 500 in a 512 x 512 scene
// adds the editor view's offset to the middle like it does for lights), which therefore displaces the view of a fresh
// camera in the running wallpaper. This one starts at 0 0 500, the neutral position, on purpose
int EditorWindow::addCamera () {
    const int id = addObject (
	{ { "camera", "default" },
	  { "disablepropagation", false },
	  { "fov", 50.0 },
	  { "name", "" },
	  { "origin", WallpaperEngine::Editor::ObjectTemplates::vector3 (0.0f, 0.0f, 500.0f) },
	  { "queuemode", "random" },
	  { "solid", true },
	  { "zoom", 1.0 } }
    );

    if (id >= 0) {
	const std::string path = "scripts/camera_paths_" + std::to_string (id) + ".json";
	const std::string text = "{\n\t\"paths\" : []\n}";

	addCompanionFile (path, std::vector<uint8_t> (text.begin (), text.end ()));
	m_project->scene ().setProperty (id, "path", path);
	m_project->scene ().joinLast ();
	rebuildObjects ();
    }

    return id;
}

int EditorWindow::addTransform () {
    const QSize scene = sceneSize ();

    return addObject (
	WallpaperEngine::Editor::ObjectTemplates::transformLayer (
	    "Transform", scene.width () / 2.0f, scene.height () / 2.0f
	)
    );
}

bool EditorWindow::scenePerspective () const {
    if (m_project == nullptr) {
	return false;
    }

    const json& root = m_project->scene ().root ();

    return !(
	root.contains ("general") && root["general"].is_object () && root["general"].contains ("orthogonalprojection")
	&& root["general"]["orthogonalprojection"].is_object ()
    );
}

namespace {
    bool sceneCamera (const json& root, const QVector3D& offset, QVector3D& eye, QVector3D& centre, QVector3D& up) {
	if (!root.contains ("camera") || !root["camera"].is_object ()) {
	    return false;
	}

	const auto read = [&root] (const char* key) -> std::optional<QVector3D> {
	    const auto& camera = root["camera"];

	    if (!camera.contains (key) || !camera[key].is_string ()) {
		return std::nullopt;
	    }

	    const auto numbers = PropertyEditors::parseVector (camera[key].get<std::string> ());

	    if (!numbers || numbers->size () != 3) {
		return std::nullopt;
	    }

	    return QVector3D (
		static_cast<float> ((*numbers)[0]), static_cast<float> ((*numbers)[1]),
		static_cast<float> ((*numbers)[2])
	    );
	};
	const auto e = read ("eye");
	const auto c = read ("center");
	const auto u = read ("up");

	if (!e || !c || !u) {
	    return false;
	}

	eye = *e + offset;
	centre = *c + offset;
	up = *u;

	return true;
    }
}

// the 3D view keys: right, up and forward distances along the camera as it is now (the original's:
// forward is centre - eye, right is forward x up, up is right x forward), added to eye and centre
void EditorWindow::flyView (QVector3D distance) {
    QVector3D eye;
    QVector3D centre;
    QVector3D up;

    if (m_project == nullptr || !sceneCamera (m_project->scene ().root (), m_flyOffset, eye, centre, up)) {
	return;
    }

    const QVector3D forward = (centre - eye).normalized ();
    const QVector3D right = QVector3D::crossProduct (forward, up).normalized ();
    const QVector3D above = QVector3D::crossProduct (right, forward);

    m_flyOffset += right * distance.x () + above * distance.y () + forward * distance.z ();
    m_preview->setViewOffset (m_flyOffset);
    schedulePreview ();
}

// where the original puts a new light in a 3D scene: the point the view looks at (a light added after the view keys
// moved the view sat at the camera centre plus that movement, 0 0 0 in a fresh 3D template)
QVector3D EditorWindow::viewFocus () const {
    QVector3D eye;
    QVector3D centre;
    QVector3D up;

    if (m_project == nullptr || !sceneCamera (m_project->scene ().root (), m_flyOffset, eye, centre, up)) {
	return {};
    }

    return centre;
}

int EditorWindow::addLight (const QString& type) {
    const QSize scene = sceneSize ();

    if (type == "ltube" && !scenePerspective ()) {
	return -1;
    }

    if (scenePerspective ()) {
	const QVector3D focus = viewFocus ();

	return addObject (
	    WallpaperEngine::Editor::ObjectTemplates::light (
		type.toStdString (), focus.x (), focus.y (), focus.z (), scene.width (), true
	    )
	);
    }

    const QPointF eye = m_viewport->eye ();

    return addObject (
	WallpaperEngine::Editor::ObjectTemplates::light (
	    type.toStdString (), scene.width () / 2.0f + static_cast<float> (eye.x ()),
	    scene.height () / 2.0f + static_cast<float> (eye.y ()), 250.0f, scene.width ()
	)
    );
}

int EditorWindow::addText (const QString& text) {
    const QSize scene = sceneSize ();

    return addObject (
	WallpaperEngine::Editor::ObjectTemplates::text (
	    text.toStdString (), scene.width () / 2.0f, scene.height () / 2.0f
	)
    );
}

int EditorWindow::addParticles (const QString& name) {
    const QSize scene = sceneSize ();

    // every particle layer has a file of its own: one with the same name would be replaced by the example, and two
    // layers would share it
    std::string unique = WallpaperEngine::Editor::fileNameChars (name.toStdString ());

    if (m_project != nullptr) {
	const std::string wanted = unique;

	for (int n = 2; currentFile ("particles/" + unique + ".json"); n++) {
	    unique = wanted + "_" + std::to_string (n);
	}
    }

    const int id = addObject (
	WallpaperEngine::Editor::ObjectTemplates::particleSystem (unique, scene.width () / 2.0f, scene.height () / 2.0f)
    );

    // a particle file to point at: Wallpaper Engine's own example (its halo material is in the assets), else the object
    // stays without one
    if (id >= 0 && m_project != nullptr && !m_assets.isEmpty ()) {
	QFile example (m_assets + "/particles/example.json");

	if (example.open (QIODevice::ReadOnly)) {
	    const QByteArray bytes = example.readAll ();

	    addCompanionFile ("particles/" + unique + ".json", std::vector<uint8_t> (bytes.begin (), bytes.end ()));
	}
    }

    return id;
}

std::vector<std::pair<std::string, size_t>> EditorWindow::availablePresets (std::vector<std::string>* labels) const {
    std::vector<std::pair<std::string, size_t>> out;

    if (m_assets.isEmpty ()) {
	return out;
    }

    for (const auto& variant : WallpaperEngine::Editor::EffectPackager::listPresetVariants (m_assets.toStdString ())) {
	out.emplace_back (variant.preset, variant.variant);

	if (labels != nullptr) {
	    labels->push_back (variant.preset + ": " + variant.label);
	}
    }

    return out;
}

std::vector<int> EditorWindow::addPreset (const std::string& name, size_t variant, QString* error) {
    std::vector<int> ids;

    if (m_project == nullptr || m_assets.isEmpty ()) {
	if (error != nullptr) {
	    *error = m_project == nullptr
		? "no project"
		: "Wallpaper Engine's assets folder is not set (--assets <folder> or LWE_ASSETS_DIR)";
	}

	return ids;
    }

    try {
	auto preset = WallpaperEngine::Editor::EffectPackager::makePreset (m_assets.toStdString (), name, variant);
	const QSize scene = sceneSize ();

	for (json object : preset.objects) {
	    if (auto origin = PropertyEditors::vectorField (object, "origin")) {
		origin->resize (3, 0.0);
		(*origin)[0] += scene.width () / 2.0;
		(*origin)[1] += scene.height () / 2.0;
		object["origin"] = PropertyEditors::formatVector (*origin);
	    }

	    ids.push_back (m_project->scene ().addObject (std::move (object)));

	    if (ids.size () > 1) {
		m_project->scene ().joinLast ();
	    }
	}

	if (!ids.empty ()) {
	    for (const auto& [path, bytes] : preset.files) {
		addCompanionFile (path, bytes);
	    }
	}

	m_selected = ids.empty () ? m_selected : ids.back ();
	rebuildObjects ();
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	ids.clear ();
    }

    return ids;
}

void EditorWindow::choosePreset () {
    std::vector<std::string> labels;
    const auto presets = availablePresets (&labels);

    if (presets.empty ()) {
	QMessageBox::information (
	    this, "Add preset", "Wallpaper Engine's assets folder is not set (--assets <folder> or LWE_ASSETS_DIR)."
	);

	return;
    }

    QStringList items;

    for (const auto& label : labels) {
	items << QString::fromStdString (label);
    }

    bool ok = false;
    const QString chosen = QInputDialog::getItem (this, "Add preset", "Preset", items, 0, false, &ok);

    if (!ok) {
	return;
    }

    QString error;
    const auto& [name, variant] = presets[static_cast<size_t> (items.indexOf (chosen))];

    if (addPreset (name, variant, &error).empty ()) {
	QMessageBox::warning (this, "Add preset", error);
    }
}

namespace {
    std::vector<double> vectorOr (const json& object, const char* key, std::vector<double> fallback) {
	if (object.contains (key) && object[key].is_string ()) {
	    if (const auto parsed = PropertyEditors::parseVector (object[key].get<std::string> ());
		parsed && parsed->size () >= 3) {
		return *parsed;
	    }
	}

	return fallback;
    }

    LayerPose localPoseOf (const json& object) {
	const auto origin = vectorOr (object, "origin", { 0.0, 0.0, 0.0 });
	const auto angles = vectorOr (object, "angles", { 0.0, 0.0, 0.0 });
	const auto scale = vectorOr (object, "scale", { 1.0, 1.0, 1.0 });

	return { origin[0], origin[1], origin[2], angles[2], scale[0], scale[1], scale[2] };
    }
}

static LayerPose worldPoseOf (const WallpaperEngine::Editor::SceneDocument& scene, int id, int depth = 0) {
    const json* object = scene.object (id);

    if (object == nullptr) {
	return {};
    }

    LayerPose local = localPoseOf (*object);
    const int parent = intField (*object, "parent", -1);

    if (parent < 0 || parent == id || depth > 32 || scene.object (parent) == nullptr) {
	return local;
    }

    const LayerPose up = worldPoseOf (scene, parent, depth + 1);
    const double c = std::cos (up.rz);
    const double s = std::sin (up.rz);
    const double lx = local.x * up.sx;
    const double ly = local.y * up.sy;

    return { up.x + lx * c - ly * s, up.y + lx * s + ly * c, up.z + local.z * up.sz, up.rz + local.rz,
	     up.sx * local.sx,       up.sy * local.sy,       up.sz * local.sz };
}

bool EditorWindow::writePose (int id, const LayerPose& pose) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr) {
	return false;
    }

    const LayerPose old = localPoseOf (*object);
    auto angles = vectorOr (*object, "angles", { 0.0, 0.0, 0.0 });
    auto scale = vectorOr (*object, "scale", { 1.0, 1.0, 1.0 });
    const auto clean = [] (double value) { return std::abs (value) < 1e-9 ? 0.0 : value; };

    if (std::abs (old.x - pose.x) > 1e-9 || std::abs (old.y - pose.y) > 1e-9 || std::abs (old.z - pose.z) > 1e-9) {
	m_project->scene ().setProperty (
	    id, "origin", PropertyEditors::formatVector ({ clean (pose.x), clean (pose.y), clean (pose.z) })
	);
    }

    if (std::abs (old.rz - pose.rz) > 1e-9) {
	angles[2] = clean (std::remainder (pose.rz, 2.0 * M_PI));
	m_project->scene ().setProperty (id, "angles", PropertyEditors::formatVector (angles));
    }

    if (std::abs (old.sx - pose.sx) > 1e-9 || std::abs (old.sy - pose.sy) > 1e-9
	|| std::abs (old.sz - pose.sz) > 1e-9) {
	scale = { pose.sx, pose.sy, pose.sz };
	m_project->scene ().setProperty (id, "scale", PropertyEditors::formatVector (scale));
    }

    return true;
}

bool EditorWindow::layerPassesThrough (int id) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return false;
    }

    const std::string path = (*object)["image"].get<std::string> ();
    std::string text = projectText (path);

    if (text.empty () && !m_assets.isEmpty ()) {
	text = readText (m_assets.toStdString () + "/" + path);
    }

    const json model = json::parse (text, nullptr, false, true);

    if (model.is_object ()) {
	return boolField (model, "passthrough");
    }

    return path.find ("util/composelayer") != std::string::npos || path.find ("util/projectlayer") != std::string::npos
	|| path.find ("util/fullscreenlayer") != std::string::npos;
}

bool EditorWindow::attachToParent (int id, int parentId) {
    if (m_project == nullptr || id == parentId || m_project->scene ().object (id) == nullptr
	|| m_project->scene ().object (parentId) == nullptr) {
	return false;
    }

    // a layer cannot hang under one of its own descendants
    for (int up = parentId, steps = 0; up >= 0 && steps < 64; steps++) {
	if (up == id) {
	    return false;
	}

	const json* above = m_project->scene ().object (up);

	up = above != nullptr ? intField (*above, "parent", -1) : -1;
    }

    // the original's `callbackValidateParent` (the editor UI script): a layer whose model passes through (a composition
    // layer, the tree's `supportsprerendering`) renders what hangs below it into its own picture, in a 3D scene it
    // takes no children at all, a 3D model layer (`preventprerendering`) cannot hang below one, and no more than 3 of
    // them nest on one path
    {
	const auto supports = [this] (int layer) { return layerPassesThrough (layer); };
	const auto parentOf = [this] (int layer) {
	    const json* object = m_project->scene ().object (layer);

	    return object != nullptr ? intField (*object, "parent", -1) : -1;
	};
	int above = 0;

	m_hierarchyError.clear ();

	if (supports (parentId) && scenePerspective ()) {
	    return false;
	}

	for (int up = parentId, steps = 0; up >= 0 && steps < 64; steps++) {
	    above += supports (up) ? 1 : 0;
	    up = parentOf (up);
	}

	if (above > 0) {
	    const json* dragged = m_project->scene ().object (id);

	    if (dragged != nullptr && dragged->contains ("model")) {
		return false;
	    }

	    const std::function<int (int)> below = [&] (int layer) {
		int deepest = 0;

		for (const auto& other : m_project->scene ().root ()["objects"]) {
		    if (hasInteger (other, "id") && intField (other, "parent", -1) == layer) {
			deepest = std::max (deepest, below (other["id"].get<int> ()));
		    }
		}

		return deepest + (supports (layer) ? 1 : 0);
	    };

	    if (above + below (id) > 3) {
		m_hierarchyError = "You cannot nest more than 3 composition layers consecutively as children.";

		return false;
	    }
	}
    }

    const LayerPose world = worldPoseOf (m_project->scene (), id);
    const LayerPose up = worldPoseOf (m_project->scene (), parentId);
    const double c = std::cos (up.rz);
    const double s = std::sin (up.rz);
    const double dx = world.x - up.x;
    const double dy = world.y - up.y;
    const auto safe = [] (double value) { return std::abs (value) < 1e-12 ? 1.0 : value; };
    LayerPose local;

    local.x = (dx * c + dy * s) / safe (up.sx);
    local.y = (-dx * s + dy * c) / safe (up.sy);
    local.z = (world.z - up.z) / safe (up.sz);
    local.rz = world.rz - up.rz;
    local.sx = world.sx / safe (up.sx);
    local.sy = world.sy / safe (up.sy);
    local.sz = world.sz / safe (up.sz);
    writePose (id, local);
    m_project->scene ().setProperty (id, "parent", parentId);
    m_selected = id;
    rebuildObjects ();

    return true;
}

bool EditorWindow::detachFromParent (int id) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !object->contains ("parent")) {
	return false;
    }

    const LayerPose world = worldPoseOf (m_project->scene (), id);

    m_project->scene ().eraseProperty (id, "parent");
    writePose (id, world);
    m_selected = id;
    rebuildObjects ();

    return true;
}

void EditorWindow::detachChildrenOf (int id) {
    std::vector<int> children;

    for (const auto& object : m_project->scene ().root ()["objects"]) {
	if (intField (object, "parent", -1) == id) {
	    children.push_back (intField (object, "id", -1));
	}
    }

    for (const int child : children) {
	detachFromParent (child);
    }
}

int EditorWindow::positionOf (int id) const {
    const json& objects = m_project->scene ().root ().at ("objects");

    for (size_t i = 0; i < objects.size (); i++) {
	if (intField (objects[i], "id", -1) == id) {
	    return static_cast<int> (i);
	}
    }

    return -1;
}

bool EditorWindow::moveLayerTo (int id, int position) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || object->contains ("parent")) {
	return false;
    }

    return reorderLayer (positionOf (id), position);
}

void EditorWindow::dropLayer (int dragged, int target, bool below) {
    if (m_project == nullptr || m_video) {
	return;
    }

    const json* object = m_project->scene ().object (dragged);

    if (object == nullptr || object->contains ("parent")) {
	return;
    }

    int root = target;

    for (int steps = 0; steps < 64; steps++) {
	const json* above = m_project->scene ().object (root);

	if (above == nullptr || !above->contains ("parent")
	    || m_project->scene ().object (intField (*above, "parent", -1)) == nullptr) {
	    break;
	}

	root = intField (*above, "parent", -1);
    }

    const int from = positionOf (dragged);
    int to = positionOf (root);

    if (from < 0 || to < 0 || root == dragged) {
	return;
    }

    if (from < to) {
	to--;
    }

    if (below) {
	to++;
    }

    reorderLayer (from, std::clamp (to, 0, static_cast<int> (m_project->scene ().root ()["objects"].size ()) - 1));
}

bool EditorWindow::reorderLayer (int from, int to) {
    if (m_project == nullptr || m_video) {
	return false;
    }

    const auto& objects = m_project->scene ().root ().at ("objects");

    if (from < 0 || from >= static_cast<int> (objects.size ()) || to < 0 || to >= static_cast<int> (objects.size ())
	|| from == to) {
	return false;
    }

    const int id = intField (objects[static_cast<size_t> (from)], "id", -1);

    m_project->scene ().moveObject (id, static_cast<size_t> (to));
    m_selected = id;
    rebuildObjects ();

    return true;
}

void EditorWindow::moveSelected (int delta) {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const auto& objects = m_project->scene ().root ().at ("objects");

    for (size_t i = 0; i < objects.size (); i++) {
	if (intField (objects[i], "id", -1) == m_selected) {
	    const long target = std::clamp (static_cast<long> (i) + delta, 0L, static_cast<long> (objects.size ()) - 1);

	    if (static_cast<size_t> (target) != i) {
		m_project->scene ().moveObject (m_selected, static_cast<size_t> (target));
		rebuildObjects ();
	    }

	    return;
	}
    }
}

namespace {
    json withoutIds (json object) {
	object.erase ("id");

	if (object.contains ("effects") && object["effects"].is_array ()) {
	    for (auto& effect : object["effects"]) {
		effect.erase ("id");

		if (effect.contains ("passes") && effect["passes"].is_array ()) {
		    for (auto& pass : effect["passes"]) {
			pass.erase ("id");
		    }
		}
	    }
	}

	return object;
    }
}

int EditorWindow::duplicateSelected () {
    if (m_project == nullptr || m_selected < 0) {
	return -1;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr) {
	return -1;
    }

    // the original's Duplicate keeps the name, and a layer comes with the layers hanging under it (their parent is the
    // copy), as one Undo step
    const int source = m_selected;
    std::vector<std::pair<int, json>> subtree;
    std::function<void (int)> collect = [&] (int id) {
	for (const auto& other : m_project->scene ().root ()["objects"]) {
	    if (hasInteger (other, "id") && intField (other, "parent", -1) == id) {
		subtree.emplace_back (id, other);
		collect (other["id"].get<int> ());
	    }
	}
    };

    collect (source);

    const int copy = addObject (withoutIds (*object));
    std::map<int, int> made { { source, copy } };

    for (const auto& [parent, child] : subtree) {
	json copied = withoutIds (child);
	const int old = intField (child, "id", -1);

	copied["parent"] = made.count (parent) > 0 ? made[parent] : copy;
	made[old] = m_project->scene ().addObject (std::move (copied));
	m_project->scene ().joinLast ();
    }

    m_selected = copy;
    rebuildObjects ();

    return copy;
}

void EditorWindow::nudgeSelected (double dx, double dy) {
    std::vector<int> ids = selectedLayerIds ();

    if (ids.empty () && m_selected >= 0) {
	ids.push_back (m_selected);
    }

    for (const int id : ids) {
	translateObject (id, dx, dy);
    }

    if (ids.size () > 1) {
	selectLayers (ids);
    }
}

bool EditorWindow::copyProperties () {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr) {
	return false;
    }

    m_copiedProperties = *object;
    m_copiedProperties.erase ("id");
    m_copiedProperties.erase ("parent");
    m_copiedProperties.erase ("effects");

    return true;
}

bool EditorWindow::pasteProperties () {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !m_copiedProperties.is_object () || kindOf (m_copiedProperties) != kindOf (*object)) {
	statusBar ()->showMessage ("copy the properties of a layer of the same kind first");

	return false;
    }

    for (const auto& [key, value] : m_copiedProperties.items ()) {
	if ((*object).contains (key) && (*object)[key] == value) {
	    continue;
	}

	m_project->scene ().setProperty (m_selected, key, value);
	object = m_project->scene ().object (m_selected);
    }

    rebuildObjects ();
    updateActions ();

    return true;
}

bool EditorWindow::copyLayer () {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr) {
	return false;
    }

    m_copiedLayer = *object;
    m_copiedFrom = m_project.get ();

    return true;
}

int EditorWindow::pasteLayer () {
    if (m_project == nullptr || !m_copiedLayer.is_object ()) {
	return -1;
    }

    if (m_copiedFrom != m_project.get ()) {
	statusBar ()->showMessage ("a copied layer can only be pasted into the wallpaper it was copied from");

	return -1;
    }

    return addObject (withoutIds (m_copiedLayer));
}

// the original's `centerRenderable`: the origin goes to the middle of the scene plus an offset (a
// layer with a parent goes to its parent's origin), the scale back to 1; Align with Background gives the offset of a
// cropped picture
bool EditorWindow::centerSelectedAt (double offsetX, double offsetY) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr) {
	return false;
    }

    const QSize scene = sceneSize ();
    const bool child = intField (*object, "parent", -1) >= 0;
    const std::vector<double> origin = child
	? std::vector<double> { 0.0, 0.0, 0.0 }
	: std::vector<double> { scene.width () / 2.0 + offsetX, scene.height () / 2.0 + offsetY, 0.0 };
    const bool scaled = object->contains ("scale")
	&& PropertyEditors::parseVector (stringField (*object, "scale", "1 1 1"))
	    != std::optional<std::vector<double>> (std::vector<double> { 1.0, 1.0, 1.0 });

    if (!setPropertyValue ("origin", PropertyEditors::formatVector (origin))) {
	return false;
    }

    if (scaled) {
	m_project->scene ().setProperty (m_selected, "scale", "1.0 1.0 1.0");
	m_project->scene ().joinLast ();
	rebuildObjects ();
	updateActions ();
    }

    return true;
}

bool EditorWindow::centerSelected () { return centerSelectedAt (0.0, 0.0); }

json EditorWindow::modelOf (const json& object) const {
    return json::parse (projectText (object["image"].get<std::string> ()), nullptr, false, true);
}

std::string EditorWindow::modelFile (const json& model, const char* key) const {
    return projectText (model[key].get<std::string> ());
}

std::optional<std::pair<double, double>> EditorWindow::cropOffsetOf (int id) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return std::nullopt;
    }

    const json model = modelOf (*object);

    if (!hasString (model, "cropoffset")) {
	return std::nullopt;
    }

    const auto parsed = PropertyEditors::parseVector (model["cropoffset"].get<std::string> ());

    if (!parsed || parsed->size () < 2) {
	return std::nullopt;
    }

    return std::pair<double, double> { (*parsed)[0], (*parsed)[1] };
}

bool EditorWindow::hasCropOffset (int id) const { return cropOffsetOf (id).has_value (); }

bool EditorWindow::alignWithBackground (int id) {
    const auto offset = cropOffsetOf (id);

    if (!offset || m_project == nullptr || m_project->scene ().object (id) == nullptr) {
	return false;
    }

    m_selected = id;

    return centerSelectedAt (offset->first, offset->second);
}

bool EditorWindow::copyTransforms () {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr) {
	return false;
    }

    m_copiedTransform = json::object ();

    // a key the object does not have means its default, which a paste has to bring back
    const std::pair<const char*, const char*> defaults[]
	= { { "origin", "0.0 0.0 0.0" }, { "angles", "0.0 0.0 0.0" }, { "scale", "1.0 1.0 1.0" } };

    for (const auto& [key, fallback] : defaults) {
	m_copiedTransform[key] = object->contains (key) ? (*object)[key] : json (fallback);
    }

    return true;
}

bool EditorWindow::pasteTransforms () {
    if (m_project == nullptr || m_selected < 0 || !m_copiedTransform.is_object () || m_copiedTransform.empty ()) {
	return false;
    }

    for (const auto& [key, value] : m_copiedTransform.items ()) {
	m_project->scene ().setProperty (m_selected, key, value);
    }

    rebuildObjects ();
    updateActions ();

    return true;
}

bool EditorWindow::copyEffectAt (int row) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("effects") || !(*object)["effects"].is_array () || row < 0
	|| static_cast<size_t> (row) >= (*object)["effects"].size ()) {
	return false;
    }

    m_copiedEffect = (*object)["effects"][static_cast<size_t> (row)];

    return true;
}

namespace {
    json withoutEffectIds (json effect) {
	effect.erase ("id");

	if (effect.contains ("passes") && effect["passes"].is_array ()) {
	    for (auto& pass : effect["passes"]) {
		pass.erase ("id");
	    }
	}

	return effect;
    }
}

bool EditorWindow::pasteEffect () {
    if (m_project == nullptr || m_selected < 0 || !m_copiedEffect.is_object () || m_copiedEffect.empty ()) {
	return false;
    }

    m_project->scene ().addEffect (m_selected, withoutEffectIds (m_copiedEffect));
    rebuildObjects ();
    updateActions ();

    return true;
}

bool EditorWindow::pasteEffectSettings (int row) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !m_copiedEffect.is_object () || !object->contains ("effects")
	|| !(*object)["effects"].is_array () || row < 0 || static_cast<size_t> (row) >= (*object)["effects"].size ()) {
	return false;
    }

    json effects = (*object)["effects"];
    json& target = effects[static_cast<size_t> (row)];

    if (target.value ("file", std::string ()) != m_copiedEffect.value ("file", std::string ())
	|| !target.contains ("passes") || !m_copiedEffect.contains ("passes")) {
	return false;
    }

    for (size_t i = 0; i < target["passes"].size () && i < m_copiedEffect["passes"].size (); i++) {
	for (const auto& [key, value] : m_copiedEffect["passes"][i].items ()) {
	    if (key != "id") {
		target["passes"][i][key] = value;
	    }
	}
    }

    m_project->scene ().setProperty (m_selected, "effects", effects);
    rebuildObjects ();
    updateActions ();
    schedulePreview ();

    return true;
}

bool EditorWindow::duplicateEffectAt (int row) {
    if (!copyEffectAt (row)) {
	return false;
    }

    const json saved = m_copiedEffect;

    if (!pasteEffect ()) {
	return false;
    }

    const json* object = m_project->scene ().object (m_selected);
    json effects = (*object)["effects"];

    if (effects.size () >= 2 && static_cast<size_t> (row) + 1 < effects.size ()) {
	json made = effects.back ();

	effects.erase (effects.size () - 1);
	effects.insert (effects.begin () + row + 1, made);
	m_project->scene ().setProperty (m_selected, "effects", effects);
	m_project->scene ().joinLast ();
    }

    m_copiedEffect = saved;
    rebuildObjects ();

    return true;
}

bool EditorWindow::copyEffects () {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("effects") || !(*object)["effects"].is_array ()
	|| (*object)["effects"].empty ()) {
	return false;
    }

    m_copiedEffects = (*object)["effects"];

    return true;
}

bool EditorWindow::pasteEffects () {
    if (m_project == nullptr || m_selected < 0 || !m_copiedEffects.is_array () || m_copiedEffects.empty ()) {
	return false;
    }

    for (json effect : m_copiedEffects) {
	effect.erase ("id");

	if (effect.contains ("passes") && effect["passes"].is_array ()) {
	    for (auto& pass : effect["passes"]) {
		pass.erase ("id");
	    }
	}

	m_project->scene ().addEffect (m_selected, std::move (effect));
    }

    rebuildObjects ();
    updateActions ();

    return true;
}

void EditorWindow::showLayerMenu (const QPoint& where) {
    if (m_project == nullptr || m_video) {
	return;
    }

    // a right click picks the row under it first, as in the original
    const QPoint local = m_objects->viewport ()->mapFromGlobal (where);

    if (auto* item = m_objects->itemAt (local)) {
	m_objects->setCurrentItem (item);
    }

    if (m_selected < 0) {
	return;
    }

    QMenu menu (this);

    fillLayerMenu (menu);
    menu.exec (where);
}

QPixmap EditorWindow::layerMenuPicture () {
    QMenu menu (this);

    fillLayerMenu (menu);
    menu.ensurePolished ();
    menu.resize (menu.sizeHint ());

    return menu.grab ();
}

void EditorWindow::fillLayerMenu (QMenu& menu) {
    using namespace Colours;

    const auto glyph = [] (const char* name) { return Icons::icon (name, text, 14); };
    const json* object = m_project->scene ().object (m_selected);
    const bool hasEffects = object != nullptr && object->contains ("effects") && (*object)["effects"].is_array ()
	&& !(*object)["effects"].empty ();
    const bool locked = m_form != nullptr && m_form->locked ();

    menu.addAction (glyph ("align-center"), "Center", this, [this] { centerSelected (); });

    if (hasCropOffset (m_selected)) {
	menu.addAction (glyph ("align-justify"), "Align with Background", this, [this] {
	    alignWithBackground (m_selected);
	});
    }

    menu.addAction (glyph ("redo"), "Rotate CW", this, [this] {
	if (const json* current = m_project->scene ().object (m_selected)) {
	    rotateObject (m_selected, angleOf (*current) - M_PI / 2.0);
	}
    });
    menu.addAction (glyph ("undo"), "Rotate CCW", this, [this] {
	if (const json* current = m_project->scene ().object (m_selected)) {
	    rotateObject (m_selected, angleOf (*current) + M_PI / 2.0);
	}
    });
    menu.addSeparator ();
    menu.addAction (glyph ("copy"), "Copy Transforms", this, [this] { copyTransforms (); });
    menu.addAction (
	    glyph ("paste"), "Paste Transforms", this, [this] { pasteTransforms (); }
    )->setEnabled (m_copiedTransform.is_object () && !m_copiedTransform.empty ());
    menu.addAction (glyph (locked ? "unlock" : "lock"), locked ? "Unlock" : "Lock", this, [this, locked] {
	if (m_form != nullptr) {
	    m_form->setLocked (!locked);
	}
    });
    menu.addSeparator ();

    {
	QMenu* hierarchy = menu.addMenu ("Hierarchy");
	const int id = m_selected;
	const bool hasParent = object != nullptr && object->contains ("parent")
	    && m_project->scene ().object (intField (*object, "parent", -1)) != nullptr;
	const int position = positionOf (id);
	const int last = static_cast<int> (m_project->scene ().root ()["objects"].size ()) - 1;
	QString above;
	int aboveId = -1;

	for (QTreeWidgetItemIterator it (m_objects), previous (m_objects); *it != nullptr; ++it) {
	    if ((*it)->data (0, ID_ROLE).toInt () == id) {
		break;
	    }

	    aboveId = (*it)->data (0, ID_ROLE).toInt ();
	    above = (*it)->text (0);
	}

	hierarchy->addAction (
		     glyph ("arrow-to-top"), "Move to Top", this, [this, id] { moveLayerTo (id, 0); }
	)->setEnabled (!hasParent && position > 0);
	hierarchy
	    ->addAction (
		glyph ("arrow-to-bottom"), "Move to Bottom", this, [this, id, last] { moveLayerTo (id, last); }
	    )
	    ->setEnabled (!hasParent && position >= 0 && position < last);
	hierarchy->addSeparator ();
	hierarchy
	    ->addAction (
		glyph ("list-ol"), "Move to Custom Position", this,
		[this, id, last] {
		    bool ok = false;
		    const int number = QInputDialog::getInt (
			this, "Enter Layer Position",
			QString (
			    "Move this layer to a new position between the top (1) or the bottom (%1) of the list."
			)
			    .arg (last + 1),
			positionOf (id) + 1, 1, last + 1, 1, &ok
		    );

		    if (ok) {
			moveLayerTo (id, number - 1);
		    }
		}
	    )
	    ->setEnabled (!hasParent && last > 0);
	hierarchy->addSeparator ();

	if (hasParent) {
	    const json* parent = m_project->scene ().object (intField (*object, "parent", -1));

	    hierarchy->addAction (
		glyph ("link-slash"),
		"Detach from Parent '" + QString::fromStdString (stringField (*parent, "name", "")) + "'", this,
		[this, id] { detachFromParent (id); }
	    );
	} else {
	    hierarchy
		->addAction (
		    glyph ("link"), "Attach to Parent '" + above + "'", this,
		    [this, id, aboveId] {
			if (!attachToParent (id, aboveId) && !m_hierarchyError.isEmpty ()) {
			    QMessageBox::warning (this, "Invalid Hierarchy", m_hierarchyError);
			}
		    }
		)
		->setEnabled (aboveId >= 0);
	}

	// the attachment points of the parent's puppet: the layer follows one of them instead of the parent's origin
	QMenu* attachments = hierarchy->addMenu (glyph ("bullseye"), "Set Parent Attachment");
	const QStringList points = hasParent ? parentAttachments (intField (*object, "parent", -1)) : QStringList ();

	attachments->setEnabled (!points.isEmpty ());

	if (!points.isEmpty ()) {
	    const QString current = QString::fromStdString (stringField (*object, "attachment", ""));

	    attachments->addAction ("None", this, [this, id] { setAttachment (id, QString ()); })->setCheckable (true);
	    attachments->actions ().last ()->setChecked (current.isEmpty ());
	    attachments->addSeparator ();

	    for (const QString& point : points) {
		QAction* choice
		    = attachments->addAction (point, this, [this, id, point] { setAttachment (id, point); });

		choice->setCheckable (true);
		choice->setChecked (point == current);
	    }
	}
    }

    menu.addSeparator ();
    menu.addAction (glyph ("copy"), "Copy all Effects", this, [this] { copyEffects (); })->setEnabled (hasEffects);
    menu.addAction (
	    glyph ("paste"), "Paste all Effects", this, [this] { pasteEffects (); }
    )->setEnabled (m_copiedEffects.is_array () && !m_copiedEffects.empty ());
    menu.addSeparator ();

    // Image Editing: the two that need Wallpaper Engine's own image tools are listed and off, the outside editor works
    // from the layer's texture
    {
	QMenu* editing = menu.addMenu ("Image Editing");

	editing->addAction (
		   glyph ("cut"), "Foreground Separation", this, [this] { foregroundSeparation (); }
	)->setEnabled (!layerTextureName (m_selected).isEmpty ());
	editing->addAction (
		   glyph ("th"), "Character Sheet Creation", this, [this] { characterSheetCreation (); }
	)->setEnabled (!layerTextureName (m_selected).isEmpty ());
	editing
	    ->addAction (
		glyph ("pencil-alt"), "Edit with External Image Editor", this, [this] { editLayerExternally (); }
	    )
	    ->setEnabled (!layerTextureName (m_selected).isEmpty ());
    }

    menu.addSeparator ();
    menu.addAction (glyph ("clone"), "Duplicate", this, [this] { duplicateSelected (); });
}

QStringList EditorWindow::parentAttachments (int id) const {
    QStringList names;
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return names;
    }

    const json model = modelOf (*object);

    if (!hasString (model, "puppet")) {
	return names;
    }

    const std::string bytes = modelFile (model, "puppet");

    for (const std::string& name :
	 WallpaperEngine::Editor::attachmentNames (std::vector<uint8_t> (bytes.begin (), bytes.end ()))) {
	names << QString::fromStdString (name);
    }

    return names;
}

bool EditorWindow::setAttachment (int id, const QString& name) {
    if (m_project == nullptr || m_project->scene ().object (id) == nullptr) {
	return false;
    }

    if (name.isEmpty ()) {
	if (m_project->scene ().object (id)->contains ("attachment")) {
	    m_project->scene ().eraseProperty (id, "attachment");
	}
    } else {
	m_project->scene ().setProperty (id, "attachment", name.toStdString ());
    }

    rebuildObjects ();
    schedulePreview ();

    return true;
}

QString EditorWindow::layerTextureName (int id) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return {};
    }

    const json model = modelOf (*object);

    if (!hasString (model, "material")) {
	return {};
    }

    const json material = json::parse (modelFile (model, "material"), nullptr, false, true);

    if (!material.is_object () || !material.contains ("passes") || !material["passes"].is_array ()
	|| material["passes"].empty ()) {
	return {};
    }

    const json& pass = material["passes"][0];

    return pass.is_object () && pass.contains ("textures") && pass["textures"].is_array () && !pass["textures"].empty ()
	    && pass["textures"][0].is_string ()
	? QString::fromStdString (pass["textures"][0].get<std::string> ())
	: QString ();
}

bool EditorWindow::exportLayerPicture (int id, const QString& png) {
    const QString name = layerTextureName (id);

    if (name.isEmpty ()) {
	return false;
    }

    m_texturePictures.erase (name);

    const QPixmap picture = texturePixmap (name);

    return !picture.isNull () && picture.save (png, "PNG");
}

std::optional<WallpaperEngine::Editor::TextureImage> EditorWindow::layerTexture (int id) {
    const QString name = layerTextureName (id);

    if (name.isEmpty ()) {
	return std::nullopt;
    }

    const QPixmap picture = texturePixmap (name);

    if (picture.isNull ()) {
	return std::nullopt;
    }

    return textureFromImage (picture.toImage ());
}

void EditorWindow::foregroundSeparation () {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const auto image = layerTexture (m_selected);

    if (!image) {
	QMessageBox::warning (this, "Foreground Separation", "The picture of this layer could not be read.");

	return;
    }

    ForegroundSeparationDialog dialog (*image, this);

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    const auto result = dialog.result ();
    QString error;

    if (!result) {
	QMessageBox::information (this, "Foreground Separation", "Nothing was marked as foreground.");

	return;
    }

    if (!applyForegroundSeparation (m_selected, result->foreground, result->background, &error)) {
	QMessageBox::warning (this, "Foreground Separation", error);
    }
}

void EditorWindow::characterSheetCreation () {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);

    // the original refuses a layer with effects: they would be lost with the layer
    if (object != nullptr && object->contains ("effects") && (*object)["effects"].is_array ()
	&& !(*object)["effects"].empty ()) {
	QMessageBox::information (
	    this, "Image Layer has Effects",
	    "This functionality is not available on image layers with existing effects.\n\nPlease either remove all "
	    "image effects from this layer or re-import a copy of this image with a different name, then try again."
	);

	return;
    }

    const auto image = layerTexture (m_selected);

    if (!image) {
	QMessageBox::warning (this, "Puppet Sheet Creation", "The picture of this layer could not be read.");

	return;
    }

    PuppetSheetDialog dialog (*image, this);

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    if (QMessageBox::question (
	    this, "Confirm Puppet Sheet Creation",
	    "The existing layer will be removed along with any effects or settings and a new texture with the "
	    "character "
	    "sheet for puppet warp will be imported.\n\nThis cannot be undone.\n\nDo you want to continue?"
	)
	!= QMessageBox::Yes) {
	return;
    }

    const auto sheet = WallpaperEngine::Editor::makeCharacterSheet (dialog.limbs ());
    QString error;

    if (!sheet || applyCharacterSheet (m_selected, sheet->image, &error) < 0) {
	QMessageBox::warning (
	    this, "Puppet Sheet Creation", error.isEmpty () ? "Failed to pack texture sheet." : error
	);
    }
}

int EditorWindow::applyCharacterSheet (int id, const WallpaperEngine::Editor::TextureImage& sheet, QString* error) {
    const QString name = layerTextureName (id);
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || name.isEmpty ()) {
	if (error != nullptr) {
	    *error = "the layer has no texture";
	}

	return -1;
    }

    const std::string layerName = stringField (*object, "name", name.toStdString ());

    try {
	const auto known = m_project->filePaths ();
	const std::string fresh = freeImageName (name.toStdString () + "_sheet", [this] (const std::string& file) {
	    return hasFile (file);
	});
	const int added = m_project->addImage (fresh, sheet);

	joinNewFiles (known);
	m_project->scene ().setProperty (added, "name", layerName + " sheet");
	m_project->scene ().joinLast ();
	detachChildrenOf (id);
	m_project->scene ().removeObject (id);
	m_project->scene ().joinLast ();
	m_texturePictures.clear ();
	m_selected = added;
	rebuildObjects ();
	schedulePreview ();

	return added;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

bool EditorWindow::applyForegroundSeparation (
    int id, const WallpaperEngine::Editor::TextureImage& foreground,
    const WallpaperEngine::Editor::TextureImage& background, QString* error
) {
    const QString name = layerTextureName (id);
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || name.isEmpty ()) {
	if (error != nullptr) {
	    *error = "the layer has no texture";
	}

	return false;
    }

    const json original = *object;
    const std::string texturePath = "materials/" + name.toStdString () + ".tex";
    WallpaperEngine::Editor::TextureOptions options;

    if (const auto current = currentFile (texturePath)) {
	if (const auto info = WallpaperEngine::Editor::describeTexture (*current); info && info->writable) {
	    options.encoding = info->encoding;
	    options.mipmaps = info->mipmaps > 1;
	    options.clampUvs = info->clampUvs;
	    options.pointFilter = info->pointFilter;
	}
    }

    try {
	editProjectFile (texturePath, WallpaperEngine::Editor::compileTexture (background, options));

	const auto known = m_project->filePaths ();
	const std::string fresh = freeImageName (name.toStdString () + "_foreground", [this] (const std::string& file) {
	    return hasFile (file);
	});
	const int added = m_project->addImage (fresh, foreground, options);

	m_project->scene ().joinLast ();
	joinNewFiles (known);

	for (const char* key :
	     { "origin", "scale", "angles", "size", "alignment", "parallaxDepth", "parent", "visible" }) {
	    if (original.contains (key)) {
		m_project->scene ().setProperty (added, key, original[key]);
		m_project->scene ().joinLast ();
	    }
	}

	m_project->scene ().setProperty (
	    added, "name", stringField (original, "name", name.toStdString ()) + " foreground"
	);
	m_project->scene ().joinLast ();

	const auto& objects = m_project->scene ().root ().at ("objects");
	size_t at = 0;

	for (size_t i = 0; i < objects.size (); i++) {
	    if (objects[i].contains ("id") && objects[i]["id"] == id) {
		at = i;
	    }
	}

	m_project->scene ().moveObject (added, at + 1);
	m_project->scene ().joinLast ();
	m_texturePictures.clear ();
	m_selected = added;
	rebuildObjects ();
	schedulePreview ();
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return true;
}

// Configure Model: the original's Model Editor of a 3D model that was imported from an animated .fbx
void EditorWindow::configureModel (int id) {
    if (m_project == nullptr) {
	return;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr || !hasString (*object, "model")) {
	return;
    }

    const std::string modelPath = (*object)["model"].get<std::string> ();
    const std::string stem = modelPath.substr (0, modelPath.find_last_of ('.'));
    const auto fbx = currentFile (stem + ".fbx");

    if (!fbx) {
	QMessageBox::information (
	    this, "Configure Model",
	    "The Model Editor needs the animated .fbx the model was imported from, next to the model."
	);

	return;
    }

    json editor = json::object ();
    const json sidecar = json::parse (projectText (stem + ".json"), nullptr, false, true);

    if (sidecar.is_object () && sidecar.contains ("editor") && sidecar["editor"].is_object ()) {
	editor = sidecar["editor"];
    }

    try {
	// shared: the dialog's callbacks each hold a copy of compileWith
	const auto text = std::make_shared<const std::string> (fbx->begin (), fbx->end ());
	const auto readProject = [this] (const std::string& path) { return currentText (path); };
	const auto compileWith = [text, readProject] (const json& keys) {
	    return WallpaperEngine::Editor::compileSkeletalFbx (
		*text, json { { "editor", keys } }.dump (), true, [] (const std::string&) { return std::string (); },
		readProject
	    );
	};
	ModelEditorDialog::Input input = ModelEditorDialog::inputFrom (compileWith (editor));

	if (input.animations.empty ()) {
	    QMessageBox::information (this, "Configure Model", "This model has no animations.");

	    return;
	}

	const std::string textureFolder = stem.substr (0, stem.find_last_of ('/') + 1);
	input.texture = [this, textureFolder] (const std::string& label) {
	    return texturePixmap (QString::fromStdString (textureFolder + label)).toImage ();
	};

	input.editor = editor;
	input.animationsWith = [compileWith, editor] (const std::vector<std::string>& files) {
	    json keys = editor;

	    keys.erase ("clips");
	    keys["additionalfiles"] = files;

	    return ModelEditorDialog::inputFrom (compileWith (keys)).animations;
	};
	input.inProject = [this] (const std::string& file) { return hasFile (file); };
	input.ikPoses
	    = [compileWith] (const json& keys) { return WallpaperEngine::Editor::ikPoses (compileWith (keys)); };
	input.layers = object->contains ("animationlayers") && (*object)["animationlayers"].is_array ()
	    ? (*object)["animationlayers"]
	    : json::array ();
	input.firstLayerId = m_project->scene ().nextId ();
	bool addedFbx = false;
	input.addFbx = [this, stem, &addedFbx] () -> std::string {
	    const QString file = QFileDialog::getOpenFileName (this, "Add FBX File", {}, "FBX files (*.fbx)");
	    const auto read = file.isEmpty () ? std::nullopt : tryReadBytes (file.toStdString ());

	    if (!read) {
		return {};
	    }

	    const std::vector<uint8_t>& content = *read;
	    const std::string folder = stem.substr (0, stem.find_last_of ('/') + 1);
	    const QFileInfo info (file);
	    std::string target = folder + info.fileName ().toStdString ();

	    // the compiler reads further files from the project only: copied next to the model, under a free name when
	    // another file (the model's own .fbx) already has this one
	    for (int n = 2;; n++) {
		if (!hasFile (target) || currentFile (target) == content) {
		    break;
		}

		target = folder + info.completeBaseName ().toStdString () + "_" + std::to_string (n) + "."
		    + info.suffix ().toStdString ();
	    }

	    editProjectFile (target, content);

	    // every file added in one session of the dialog is one step, separate from what came before it
	    if (addedFbx) {
		m_project->scene ().joinLast ();
	    }

	    addedFbx = true;

	    return target;
	};

	const json layersBefore = input.layers;
	ModelEditorDialog dialog (std::move (input), this);
	QString error;

	if (dialog.exec () != QDialog::Accepted) {
	    return;
	}

	if (!applyModelEditor (modelPath, dialog.editor (), &error, addedFbx)) {
	    QMessageBox::warning (this, "Configure Model", error);

	    return;
	}

	applyModelLayers (id, dialog.animationLayers (), layersBefore);
    } catch (const std::exception& failure) {
	QMessageBox::warning (this, "Configure Model", failure.what ());
    }
}

void EditorWindow::applyModelLayers (int id, const json& layers, const json& before) {
    if (layers == before) {
	return;
    }

    if (layers.empty ()) {
	m_project->scene ().eraseProperty (id, "animationlayers");
    } else {
	m_project->scene ().setProperty (id, "animationlayers", layers);
    }

    m_project->scene ().joinLast ();
    rebuildObjects ();
    schedulePreview ();
}

bool EditorWindow::applyModelEditor (
    const std::string& modelPath, const json& editor, QString* error, bool joinPrevious
) {
    try {
	const std::string stem = modelPath.substr (0, modelPath.find_last_of ('.'));
	const auto fbx = currentFile (stem + ".fbx");

	if (!fbx) {
	    throw std::runtime_error ("the model's .fbx is not in the project");
	}

	json sidecar = json::parse (projectText (stem + ".json"), nullptr, false, true);

	if (!sidecar.is_object ()) {
	    sidecar = json::object ();
	}

	if (editor.empty ()) {
	    sidecar.erase ("editor");
	} else {
	    sidecar["editor"] = editor;
	}

	const std::string text (fbx->begin (), fbx->end ());
	const std::string name = stem.substr (stem.find_last_of ('/') + 1);
	const auto compiled = WallpaperEngine::Editor::compileSkeletalFbx (
	    text, sidecar.dump (), sidecar.value ("skinning", true),
	    [name] (const std::string& material) {
		return WallpaperEngine::Editor::defaultMaterialPath ("materials/models/" + name, material);
	    },
	    [this] (const std::string& path) { return currentText (path); }
	);
	const std::string sidecarText = WallpaperEngine::Editor::writeStyled (sidecar);

	editProjectFile (stem + ".json", std::vector<uint8_t> (sidecarText.begin (), sidecarText.end ()));

	if (joinPrevious) {
	    m_project->scene ().joinLast ();
	}

	editProjectFile (modelPath, compiled.mdl);
	m_project->scene ().joinLast ();
	m_texturePictures.clear ();
	schedulePreview ();
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return true;
}

namespace {
    using WarpSettings = PuppetWarpDialog::Settings;
    using ProjectReader = std::function<std::string (const std::string&)>;

    void restoreSkeleton (const json& saved, WarpSettings& start) {
	start.joints.clear ();

	for (const auto& joint : saved.value ("joints", json::array ())) {
	    if (joint.is_array () && joint.size () == 2 && joint[0].is_number () && joint[1].is_number ()) {
		start.joints.emplace_back (joint[0].get<float> (), joint[1].get<float> ());
	    }
	}

	start.parents.clear ();

	for (const auto& parent : saved.value ("parents", json::array ())) {
	    if (parent.is_number_integer ()) {
		start.parents.push_back (parent.get<int> ());
	    }
	}

	if (start.parents.size () != start.joints.size ()) {
	    start.parents.clear ();
	}

	start.weights = saved.value ("weights", json ());

	for (const auto& preset : saved.value ("physics", json::array ())) {
	    start.physics.push_back (preset.is_string () ? preset.get<std::string> () : std::string ());
	}

	for (const auto& response : saved.value ("responsiveness", json::array ())) {
	    start.responsiveness.push_back (response.is_number_integer () ? response.get<int> () : 50);
	}

	for (const auto& rules : saved.value ("blendrules", json::array ())) {
	    start.blendRules.push_back (rules.is_array () ? rules : json::array ());
	}

	for (const auto& name : saved.value ("names", json::array ())) {
	    start.names.push_back (name.is_string () ? name.get<std::string> () : std::string ());
	}

	for (const auto& turn : saved.value ("angles", json::array ())) {
	    std::array<double, 3> degrees { 0.0, 0.0, 0.0 };

	    if (turn.is_array () && turn.size () == 3) {
		for (size_t axis = 0; axis < 3; axis++) {
		    degrees[axis] = turn[axis].is_number () ? turn[axis].get<double> () : 0.0;
		}
	    }

	    start.angles.push_back (degrees);
	}

	for (const auto& keys : saved.value ("constraintkeys", json::array ())) {
	    start.constraintKeys.push_back (keys.is_object () ? keys : json::object ());
	}
    }

    void restoreChannels (const json& saved, WarpSettings& start, const ProjectReader& read) {
	start.alphaWriting = saved.value ("alphaWriting", true);

	for (const auto& channel : saved.value ("channels", json::array ())) {
	    if (!hasString (channel, "file") || !hasInteger (channel, "id")) {
		continue;
	    }

	    const std::string bytes = read (channel["file"].get<std::string> ());
	    const QImage picture
		= QImage::fromData (reinterpret_cast<const uchar*> (bytes.data ()), static_cast<int> (bytes.size ()));

	    if (picture.isNull ()) {
		continue;
	    }

	    start.channels.push_back (
		{ channel["id"].get<int> (), channel.value ("weight", 1.0), textureFromImage (picture) }
	    );
	}
    }

    void restoreClipping (const json& saved, WarpSettings& start, const ProjectReader& read) {
	if (!saved.contains ("clipping") || !saved["clipping"].is_object ()) {
	    return;
	}

	for (const auto& mask : saved["clipping"].value ("masks", json::array ())) {
	    if (!hasString (mask, "file")) {
		continue;
	    }

	    const std::string bytes = read (mask["file"].get<std::string> ());
	    WarpSettings::ClipMask restored;

	    restored.name = mask.value ("name", std::string ("Clipping Mask"));
	    restored.invert = mask.value ("invert", false);
	    restored.hideGeometry = mask.value ("hidemaskgeometry", false);
	    restored.picture
		= QImage::fromData (reinterpret_cast<const uchar*> (bytes.data ()), static_cast<int> (bytes.size ()));
	    start.clipMasks.push_back (restored);
	}

	for (const auto& island : saved["clipping"].value ("islands", json::array ())) {
	    start.islands.push_back (
		{ island.is_object () ? island.value ("mask", -1) : -1,
		  island.is_object () && island.value ("additive", false) }
	    );
	}
    }

    void restoreExtrusion (const json& saved, WarpSettings& start) {
	start.extrusion = saved.value ("extrusion", false);
	start.extrusionScale = saved.value ("extrusionscale", 1.0);
	start.depthSubdivision = saved.value ("depthsubdivision", -1);

	for (const auto& value : saved.value ("depth", json::array ())) {
	    start.depth.push_back (value.is_number () ? value.get<float> () : 0.0f);
	}

	for (const auto& value : saved.value ("depthpositions", json::array ())) {
	    if (value.is_array () && value.size () == 2 && value[0].is_number () && value[1].is_number ()) {
		start.depthPositions.push_back ({ value[0].get<float> (), value[1].get<float> () });
	    }
	}
    }

    void restoreWarpSettings (const json& saved, WarpSettings& start, const ProjectReader& read) {
	restoreSkeleton (saved, start);
	restoreChannels (saved, start, read);
	restoreClipping (saved, start, read);
	restoreExtrusion (saved, start);
	start.subdivision = saved.value ("subdivision", 1);
	start.sway = saved.value ("sway", 0.0) > 0.0;
	start.swayDegrees = saved.value ("sway", 8.0) > 0.0 ? saved.value ("sway", 8.0) : 8.0;
	start.delayFrames = saved.value ("delay", 3);
    }
}

void EditorWindow::editPuppetWarp (int id) {
    if (m_project == nullptr) {
	return;
    }

    const json* object = m_project->scene ().object (id);
    const auto image = layerTexture (id);

    if (object == nullptr || !image || !hasString (*object, "image")) {
	QMessageBox::warning (this, "Edit Puppet Warp", "The picture of this layer could not be read.");

	return;
    }

    PuppetWarpDialog::Settings start = PuppetWarpDialog::defaultSettings (image->width, image->height);
    const json model = modelOf (*object);

    if (model.is_object () && model.contains ("lwepuppet") && model["lwepuppet"].is_object ()) {
	restoreWarpSettings (model["lwepuppet"], start, [this] (const std::string& path) {
	    return projectText (path);
	});
    }

    PuppetWarpDialog dialog (*image, start, this);
    QString error;

    if (dialog.exec () == QDialog::Accepted && !applyPuppetWarp (id, dialog.settings (), &error)) {
	QMessageBox::warning (this, "Edit Puppet Warp", error);
    }
}

json EditorWindow::applyTextureChannels (
    int id, const std::string& base, const WallpaperEngine::Editor::TextureImage& picture,
    const PuppetWarpDialog::Settings& settings, json& source
) {
    std::vector<WallpaperEngine::Editor::TextureImage> pictures;

    pictures.reserve (settings.channels.size ());
    for (const auto& channel : settings.channels) {
	pictures.push_back (channel.picture);
    }

    std::string problem;
    const auto atlas = WallpaperEngine::Editor::buildChannelAtlas (picture, pictures, settings.alphaWriting, &problem);

    if (!atlas) {
	throw std::runtime_error (problem);
    }

    const bool anyElement = std::any_of (atlas->elements.begin (), atlas->elements.end (), [] (const auto& list) {
	return !list.empty ();
    });

    if (!anyElement) {
	throw std::runtime_error ("the texture channels do not differ from the layer's picture");
    }

    const QString baseTexture = layerTextureName (id);
    bool first = true;
    const auto write = [&] (const std::string& path, std::vector<uint8_t> bytes) {
	editProjectFile (path, std::move (bytes));

	if (!first) {
	    m_project->scene ().joinLast ();
	}

	first = false;
    };

    // the engine draws the channel mesh through a buffer the size of the texture, which is only right for a texture
    // without padding (the one library puppet with channels has one): the layer's picture is stored as it is
    {
	WallpaperEngine::Editor::TextureOptions exact;

	exact.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
	exact.mipmaps = false;
	exact.clampUvs = true;
	write (
	    "materials/" + baseTexture.toStdString () + ".tex", WallpaperEngine::Editor::compileTexture (picture, exact)
	);
    }

    json remembered = json::array ();
    json channels = json::array ();

    for (size_t i = 0; i < settings.channels.size (); i++) {
	const auto& channel = settings.channels[i];
	const std::string file = "materials/" + base + "_channel_" + std::to_string (channel.id) + ".png";
	QImage image (channel.picture.width, channel.picture.height, QImage::Format_RGBA8888);

	for (int y = 0; y < channel.picture.height; y++) {
	    std::copy_n (
		channel.picture.rgba.begin () + static_cast<std::ptrdiff_t> (y) * channel.picture.width * 4,
		static_cast<size_t> (channel.picture.width) * 4, image.scanLine (y)
	    );
	}

	QByteArray png;
	QBuffer buffer (&png);

	buffer.open (QIODevice::WriteOnly);
	image.save (&buffer, "PNG");
	write (file, std::vector<uint8_t> (png.begin (), png.end ()));
	remembered.push_back ({ { "id", channel.id }, { "weight", channel.weight }, { "file", file } });

	json elements = json::array ();

	for (const auto& element : atlas->elements[i]) {
	    elements.push_back (
		{ { "flipped", element.flipped },
		  { "posx0", element.posX0 },
		  { "posy0", element.posY0 },
		  { "posx1", element.posX1 },
		  { "posy1", element.posY1 },
		  { "uvx0", element.uvX0 },
		  { "uvy0", element.uvY0 },
		  { "uvx1", element.uvX1 },
		  { "uvy1", element.uvY1 } }
	    );
	}

	channels.push_back ({ { "id", channel.id }, { "elements", elements } });
    }

    WallpaperEngine::Editor::TextureOptions options;

    options.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
    options.mipmaps = false;
    options.clampUvs = true;
    write ("materials/" + base + "_channelmap.tex", WallpaperEngine::Editor::compileTexture (atlas->image, options));

    json pass = { { "blending", "normal" },
		  { "combos", { { "BLENDROWCOUNT", static_cast<int> ((settings.channels.size () + 3) / 4) } } },
		  { "cullmode", "nocull" },
		  { "depthtest", "disabled" },
		  { "depthwrite", "disabled" },
		  { "shader", "puppettexturechannels" },
		  { "textures", json::array ({ base + "_channelmap", baseTexture.toStdString () }) } };

    if (!settings.alphaWriting) {
	pass["alphawriting"] = "disabled";
    }

    const std::string materialText
	= WallpaperEngine::Editor::writeStyled (json { { "passes", json::array ({ pass }) } });

    write ("materials/" + base + "_channelmap.json", std::vector<uint8_t> (materialText.begin (), materialText.end ()));

    source["texturechannels"] = { { "material", base + "_channelmap" }, { "channels", channels } };

    if (!source.contains ("animations")) {
	source["animations"] = json::array (
	    { { { "id", 1 },
		{ "name", "Channels" },
		{ "mode", "loop" },
		{ "fps", 30 },
		{ "length", 30 },
		{ "wraploop", true },
		{ "bones", json::array () } } }
	);
    }

    for (auto& clip : source["animations"]) {
	const int length = clip.value ("length", 30);
	json tracks = json::array ();

	for (const auto& channel : settings.channels) {
	    const auto key = [] (int frame, double value) {
		return json { { "frame", frame },
			      { "value", value },
			      { "back", { { "enabled", false }, { "x", 0 }, { "y", 0 } } },
			      { "front", { { "enabled", false }, { "x", 0 }, { "y", 0 } } },
			      { "step", false } };
	    };

	    tracks.push_back (
		{ { "id", channel.id },
		  { "animation", json::array ({ key (0, channel.weight), key (length, channel.weight) }) } }
	    );
	}

	clip["texturechannels"] = tracks;
    }

    return remembered;
}

namespace {
    using WarpSettings = PuppetWarpDialog::Settings;
    namespace ObjectTemplates = WallpaperEngine::Editor::ObjectTemplates;

    std::vector<int> jointParents (const WarpSettings& settings) {
	std::vector<int> parents = settings.parents;

	if (parents.size () != settings.joints.size ()) {
	    parents.assign (settings.joints.size (), -1);

	    for (size_t i = 1; i < parents.size (); i++) {
		parents[i] = static_cast<int> (i) - 1;
	    }
	}

	return parents;
    }

    std::vector<json> blendRulesOf (const WarpSettings& settings) {
	std::vector<json> blendRules;

	for (size_t i = 0; i < settings.blendRules.size () && i < settings.joints.size (); i++) {
	    std::vector<std::pair<int, std::string>> targets;

	    if (settings.blendRules[i].is_array ()) {
		for (const auto& rule : settings.blendRules[i]) {
		    const int target = rule.value ("target", -1);

		    if (target >= 0 && static_cast<size_t> (target) < settings.joints.size ()) {
			targets.emplace_back (target, rule.value ("mode", std::string ()));
		    }
		}
	    }

	    blendRules.push_back (ObjectTemplates::blendRulesOf (targets));
	}

	return blendRules;
    }

    std::vector<json> boneConstraintsOf (const WarpSettings& settings) {
	std::vector<json> constraints;

	for (size_t i = 0; i < settings.physics.size () && i < settings.joints.size (); i++) {
	    json bone = ObjectTemplates::physicsConstraints (
		settings.physics[i], i < settings.responsiveness.size () ? settings.responsiveness[i] : 67
	    );

	    if (bone.is_object () && i < settings.constraintKeys.size () && settings.constraintKeys[i].is_object ()) {
		for (const auto& [key, value] : settings.constraintKeys[i].items ()) {
		    bone[key] = value;
		}
	    }

	    constraints.push_back (std::move (bone));
	}

	return constraints;
    }

    json skeletonSource (
	const WarpSettings& settings, const std::vector<int>& parents,
	const WallpaperEngine::Editor::PuppetPicture& picture, const std::string& materialPath
    ) {
	json source = ObjectTemplates::skeletonPuppet (
	    settings.joints, parents, settings.subdivision,
	    settings.sway ? settings.swayDegrees * 3.14159265358979323846 / 180.0 : 0.0, settings.delayFrames,
	    boneConstraintsOf (settings), blendRulesOf (settings), settings.names, settings.angles
	);

	source["puppet"]["weights"] = settings.weights.is_array () && !settings.weights.empty ()
	    ? settings.weights
	    : WallpaperEngine::Editor::automaticPuppetWeights (source, picture);
	source["puppet"]["material"] = materialPath.substr (10, materialPath.size () - 15);
	source["materialbasedirectory"] = "materials/";

	return source;
    }

    struct ExtrusionDepth {
	std::vector<std::array<float, 2>> points;
	std::vector<float> values;
    };

    ExtrusionDepth
    addExtrusion (json& source, const WarpSettings& settings, const WallpaperEngine::Editor::PuppetPicture& picture) {
	ExtrusionDepth depth;

	if (!settings.extrusion) {
	    return depth;
	}

	const WallpaperEngine::Editor::PuppetWeightEditor mesh (source, picture);

	depth.points = mesh.points ();
	depth.values = settings.depth;
	depth.values.resize (depth.points.size (), 0.0f);
	source["puppet"]["extrusion"] = true;
	source["puppet"]["extrusionscale"] = settings.extrusionScale;
	source["puppet"]["depth"] = WallpaperEngine::Editor::depthSamples (
	    settings.depthPositions.size () == depth.values.size () ? settings.depthPositions : depth.points,
	    depth.values, settings.extrusionScale
	);

	return depth;
    }

    struct ClippingParts {
	json saved = json::object ();
	WallpaperEngine::Editor::PuppetMasks pictures;
	std::vector<WallpaperEngine::Editor::ClippingMaskSpec> specs;
	std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
    };

    ClippingParts clippingParts (const WarpSettings& settings, const std::string& base) {
	ClippingParts parts;
	json maskEntries = json::array ();

	for (size_t k = 0; k < settings.clipMasks.size (); k++) {
	    const auto& mask = settings.clipMasks[k];
	    const std::string texture = base + "_clip_" + std::to_string (k + 1);
	    QImage grey = mask.picture.isNull () ? QImage (512, 512, QImage::Format_RGBA8888)
						 : mask.picture.convertToFormat (QImage::Format_RGBA8888);

	    if (mask.picture.isNull ()) {
		grey.fill (Qt::black);
	    }

	    QByteArray png;
	    QBuffer buffer (&png);

	    buffer.open (QIODevice::WriteOnly);
	    grey.save (&buffer, "PNG");
	    parts.files.emplace_back ("materials/" + texture + ".png", std::vector<uint8_t> (png.begin (), png.end ()));

	    WallpaperEngine::Editor::MaskPicture picturePixels { grey.width (), grey.height (), {} };

	    picturePixels.rgba.resize (static_cast<size_t> (grey.width ()) * grey.height () * 4);

	    for (int y = 0; y < grey.height (); y++) {
		std::copy_n (
		    grey.constScanLine (y), static_cast<size_t> (grey.width ()) * 4,
		    picturePixels.rgba.begin () + static_cast<std::ptrdiff_t> (y) * grey.width () * 4
		);
	    }

	    parts.pictures[texture] = std::move (picturePixels);
	    parts.specs.push_back ({ texture, mask.invert, mask.hideGeometry });
	    maskEntries.push_back (
		{ { "name", mask.name },
		  { "file", "materials/" + texture + ".png" },
		  { "invert", mask.invert },
		  { "hidemaskgeometry", mask.hideGeometry } }
	    );
	}

	json islandEntries = json::array ();

	for (const auto& island : settings.islands) {
	    islandEntries.push_back ({ { "mask", island.mask }, { "additive", island.additive } });
	}

	parts.saved = { { "masks", maskEntries }, { "islands", islandEntries } };

	return parts;
    }

    void lockWithMasks (
	json& source, const WarpSettings& settings, const WallpaperEngine::Editor::PuppetPicture& picture,
	const std::vector<WallpaperEngine::Editor::ClippingMaskSpec>& specs, const ExtrusionDepth& depth
    ) {
	const bool anyAssigned
	    = std::any_of (settings.islands.begin (), settings.islands.end (), [] (const auto& island) {
		  return island.mask >= 0;
	      });

	if (!anyAssigned) {
	    return;
	}

	const json locked = WallpaperEngine::Editor::lockedPuppetSource (source, picture);

	if (WallpaperEngine::Editor::vertexIslandCount (locked) != settings.islands.size ()) {
	    throw std::runtime_error (
		"the mesh has another number of vertex islands than the masks were assigned for: use Find Islands again"
	    );
	}

	source = WallpaperEngine::Editor::clippingMaskedSource (
	    settings.extrusion
		? WallpaperEngine::Editor::lockedWithDepth (
		      locked, depth.points, depth.values,
		      settings.depthPositions.size () == depth.values.size () ? settings.depthPositions
									      : std::vector<std::array<float, 2>> {}
		  )
		: locked,
	    specs, settings.islands
	);
    }

    json lwePuppetNode (
	const WarpSettings& settings, const std::vector<int>& parents, const json& channelFiles,
	const json& clippingSaved
    ) {
	json chain = json::array ();

	for (const auto& [x, y] : settings.joints) {
	    chain.push_back ({ x, y });
	}

	return { { "joints", chain },
		 { "parents", parents },
		 { "weights", settings.weights.is_array () ? settings.weights : json () },
		 { "subdivision", settings.subdivision },
		 { "sway", settings.sway ? settings.swayDegrees : 0.0 },
		 { "delay", settings.delayFrames },
		 { "physics", settings.physics },
		 { "responsiveness", settings.responsiveness },
		 { "constraintkeys", settings.constraintKeys },
		 { "blendrules", settings.blendRules },
		 { "names", settings.names },
		 { "angles", settings.angles },
		 { "channels", channelFiles },
		 { "alphaWriting", settings.alphaWriting },
		 { "clipping", clippingSaved },
		 { "extrusion", settings.extrusion },
		 { "extrusionscale", settings.extrusionScale },
		 { "depthsubdivision", settings.depthSubdivision },
		 { "depth", settings.depth },
		 { "depthpositions", settings.depthPositions } };
    }
}

void EditorWindow::setWarpAnimationLayer (int id, const PuppetWarpDialog::Settings& settings) {
    if (settings.sway || !settings.channels.empty ()) {
	const json layer = WallpaperEngine::Editor::ObjectTemplates::animationLayer (
	    m_project->scene ().nextId (), 1, settings.sway ? "Sway" : "Channels"
	);

	m_project->scene ().setProperty (id, "animationlayers", json::array ({ layer }));
    } else if (
	const json* object = m_project->scene ().object (id); object != nullptr && object->contains ("animationlayers")
    ) {
	m_project->scene ().eraseProperty (id, "animationlayers");
    }

    m_project->scene ().joinLast ();
}

// like Wallpaper Engine, the engine only draws the channel mesh of a layer that is rendered through a buffer: one
// with an effect. A layer without one gets the empty effect of the assets, which changes nothing
void EditorWindow::ensureChannelEffect (int id) {
    const json& layer = *m_project->scene ().object (id);
    const bool hasEffect = layer.contains ("effects") && layer["effects"].is_array () && !layer["effects"].empty ();

    if (hasEffect) {
	return;
    }

    const auto effect = WallpaperEngine::Editor::EffectPackager::makeEffect (m_assets.toStdString (), "_empty");

    m_project->scene ().addEffect (id, effect.entry);
    m_project->scene ().joinLast ();

    for (const auto& [path, bytes] : effect.files) {
	addCompanionFile (path, bytes);
    }
}

bool EditorWindow::applyPuppetWarp (int id, const PuppetWarpDialog::Settings& settings, QString* error) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;
    const auto image = layerTexture (id);

    if (object == nullptr || !image || !hasString (*object, "image")) {
	if (error != nullptr) {
	    *error = "the layer has no picture";
	}

	return false;
    }

    const std::string modelPath = (*object)["image"].get<std::string> ();
    json model = json::parse (projectText (modelPath), nullptr, false, true);
    const std::string materialPath = stringField (model, "material");

    if (!materialPath.starts_with ("materials/") || materialPath.size () < 16) {
	if (error != nullptr) {
	    *error = "the layer's material is not one of the project's";
	}

	return false;
    }

    try {
	std::vector<uint8_t> alpha (static_cast<size_t> (image->width) * image->height);

	for (size_t i = 0; i < alpha.size (); i++) {
	    alpha[i] = image->rgba[i * 4 + 3];
	}

	const WallpaperEngine::Editor::PuppetPicture picture { image->width, image->height, alpha.data () };
	const std::vector<int> parents = jointParents (settings);
	json source = skeletonSource (settings, parents, picture, materialPath);
	const ExtrusionDepth depth = addExtrusion (source, settings, picture);
	const std::string base = std::filesystem::path (modelPath).stem ().string ();
	json channelFiles = json::array ();

	if (!settings.channels.empty ()) {
	    channelFiles = applyTextureChannels (id, base, *image, settings, source);
	}

	bool stepStarted = !channelFiles.empty ();
	ClippingParts clipping;

	if (!settings.clipMasks.empty ()) {
	    clipping = clippingParts (settings, base);

	    for (auto& [path, bytes] : clipping.files) {
		editProjectFile (path, std::move (bytes));

		if (stepStarted) {
		    m_project->scene ().joinLast ();
		}

		stepStarted = true;
	    }

	    lockWithMasks (source, settings, picture, clipping.specs, depth);
	}

	const auto mdl = WallpaperEngine::Editor::compilePuppet (
	    source, &picture, clipping.pictures.empty () ? nullptr : &clipping.pictures
	);
	const std::string puppetPath
	    = hasString (model, "puppet") ? model["puppet"].get<std::string> () : "models/" + base + "_puppet.mdl";

	model["puppet"] = puppetPath;
	model["lwepuppet"] = lwePuppetNode (settings, parents, channelFiles, clipping.saved);
	editProjectFile (puppetPath, mdl);

	if (stepStarted) {
	    m_project->scene ().joinLast ();
	}

	const std::string modelText = WallpaperEngine::Editor::writeStyled (model);

	editProjectFile (modelPath, std::vector<uint8_t> (modelText.begin (), modelText.end ()));
	m_project->scene ().joinLast ();
	setWarpAnimationLayer (id, settings);

	if (!settings.channels.empty () && !m_assets.isEmpty ()) {
	    ensureChannelEffect (id);
	}

	m_texturePictures.clear ();
	rebuildObjects ();
	schedulePreview ();
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return true;
}

bool EditorWindow::textureShared (const QString& name) const {
    int users = 0;

    if (m_project == nullptr) {
	return false;
    }

    for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	if (hasInteger (object, "id") && layerTextureName (object["id"].get<int> ()) == name) {
	    users++;
	}
    }

    return users > 1;
}

// Duplicate Texture: the layer gets a texture, a material and a model of its own, copies of the shared ones, so that
// changing one of them no longer changes the other layers; one Undo step
bool EditorWindow::duplicateLayerTexture (int id, QString* error) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;
    const QString name = layerTextureName (id);

    if (object == nullptr || name.isEmpty () || !hasString (*object, "image")) {
	if (error != nullptr) {
	    *error = "the layer has no texture";
	}

	return false;
    }

    const std::string modelPath = (*object)["image"].get<std::string> ();
    json model = json::parse (projectText (modelPath), nullptr, false, true);
    const std::string materialPath = stringField (model, "material");
    json material = json::parse (projectText (materialPath), nullptr, false, true);
    std::string textureBytes = projectText ("materials/" + name.toStdString () + ".tex");

    if (!material.is_object () || textureBytes.empty ()) {
	if (error != nullptr) {
	    *error = "the texture is not part of the project (it comes from the assets)";
	}

	return false;
    }

    const std::string fresh
	= freeImageName (QFileInfo (name).fileName ().toStdString () + "_copy", [this] (const std::string& file) {
	      return hasFile ("materials/" + file + ".tex") || hasFile ("materials/" + file + ".json")
		  || hasFile ("models/" + file + ".json");
	  });

    material["passes"][0]["textures"][0] = fresh;
    model["material"] = "materials/" + fresh + ".json";

    const auto put = [this] (const std::string& path, const std::string& text) {
	editProjectFile (path, std::vector<uint8_t> (text.begin (), text.end ()));
	m_project->scene ().joinLast ();
    };

    editProjectFile ("materials/" + fresh + ".tex", std::vector<uint8_t> (textureBytes.begin (), textureBytes.end ()));
    put ("materials/" + fresh + ".json", WallpaperEngine::Editor::writeStyled (material));
    put ("models/" + fresh + ".json", WallpaperEngine::Editor::writeStyled (model));
    m_project->scene ().setProperty (id, "image", "models/" + fresh + ".json");
    m_project->scene ().joinLast ();

    m_texturePictures.clear ();
    rebuildObjects ();
    schedulePreview ();

    return true;
}

bool EditorWindow::importLayerPicture (int id, const QString& png, QString* error) {
    const QString name = layerTextureName (id);

    if (name.isEmpty ()) {
	if (error != nullptr) {
	    *error = "the layer has no texture";
	}

	return false;
    }

    const auto image = textureImageOf (png, error);

    if (!image) {
	return false;
    }

    editProjectFile ("materials/" + name.toStdString () + ".tex", WallpaperEngine::Editor::compileTexture (*image));
    m_texturePictures.erase (name);
    updateActions ();
    schedulePreview ();

    return true;
}

void EditorWindow::editLayerExternally () {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    if (m_externalDir == nullptr) {
	m_externalDir = std::make_unique<QTemporaryDir> ();
	m_externalWatcher = new QFileSystemWatcher (this);
	connect (m_externalWatcher, &QFileSystemWatcher::fileChanged, this, [this] (const QString& path) {
	    const auto layer = m_externalLayers.find (path);

	    if (layer == m_externalLayers.end ()) {
		return;
	    }

	    QString error;

	    if (QFileInfo::exists (path)) {
		m_externalWatcher->addPath (path);
	    }

	    if (!importLayerPicture (layer->second, path, &error)) {
		log ("external editor: " + error);
	    }
	});
    }

    const QString path = m_externalDir->filePath (layerTextureName (m_selected).replace ('/', '_') + ".png");

    if (!exportLayerPicture (m_selected, path)) {
	QMessageBox::warning (this, "Edit with External Image Editor", "The picture of this layer could not be read.");

	return;
    }

    m_externalLayers[path] = m_selected;
    m_externalWatcher->addPath (path);

    if (m_imageEditor.isEmpty () || !QProcess::startDetached (m_imageEditor, { path })) {
	QDesktopServices::openUrl (QUrl::fromLocalFile (path));
    }
}

bool EditorWindow::renameSelected (const QString& name) { return setPropertyValue ("name", name.toStdString ()); }

bool EditorWindow::setVisible (int id, bool visible) {
    if (m_project == nullptr || m_project->scene ().object (id) == nullptr) {
	return false;
    }

    m_project->scene ().setProperty (id, "visible", visible);
    rebuildObjects ();

    return true;
}

void EditorWindow::askRename () {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);
    bool ok = false;
    const QString name = QInputDialog::getText (
	this, "Rename", "Name", QLineEdit::Normal,
	QString::fromStdString (object != nullptr ? stringField (*object, "name", std::string ()) : std::string ()), &ok
    );

    if (ok) {
	renameSelected (name);
    }
}

int EditorWindow::pickObject (double x, double y) const {
    if (m_project == nullptr) {
	return -1;
    }

    const auto& objects = m_project->scene ().root ().at ("objects");

    for (size_t i = objects.size (); i > 0; i--) {
	const json& object = objects[i - 1];

	if (!shownOf (object)) {
	    continue;
	}

	const auto bounds = boundsOf (object);

	if (bounds && bounds->contains (turnedAbout (QPointF (x, y), bounds->center (), -angleOf (object)))) {
	    return intField (object, "id", -1);
	}
    }

    return -1;
}

bool EditorWindow::translateObject (int id, double dx, double dy) {
    if (m_project == nullptr) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr || !hasString (*object, "origin")) {
	return false;
    }

    auto origin = PropertyEditors::parseVector ((*object)["origin"].get<std::string> ());

    if (!origin) {
	return false;
    }

    (*origin)[0] += dx;
    (*origin)[1] += dy;
    m_project->scene ().setProperty (id, "origin", PropertyEditors::formatVector (*origin));
    rebuildObjects ();

    return true;
}

void EditorWindow::setPointOfView (int cameraId) {
    m_pointOfView = cameraId;
    updateViewportMode ();
    m_form->setPointOfView (cameraId);

    if (m_project != nullptr) {
	m_previewTimer->start ();
    }
}

bool EditorWindow::movePointOfView (double pixelsX, double pixelsY) {
    if (m_pointOfView < 0 || (pixelsX == 0.0 && pixelsY == 0.0)) {
	return false;
    }

    if (m_project == nullptr || m_project->scene ().object (m_pointOfView) == nullptr) {
	setPointOfView (-1);

	return false;
    }

    constexpr double unitsPerPixel = 1.2;

    return translateObject (m_pointOfView, -pixelsX * unitsPerPixel, pixelsY * unitsPerPixel);
}

bool EditorWindow::resizeObject (int id, double factor) {
    if (m_project == nullptr || !(factor > 0.0)) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr) {
	return false;
    }

    for (const char* key : { "size", "scale" }) {
	if (!object->contains (key) || !(*object)[key].is_string ()) {
	    continue;
	}

	auto values = PropertyEditors::parseVector ((*object)[key].get<std::string> ());

	if (!values) {
	    continue;
	}

	const size_t count = std::string (key) == "size" ? 2 : std::min<size_t> (values->size (), 3);

	for (size_t i = 0; i < count && i < values->size (); i++) {
	    (*values)[i] *= factor;
	}

	m_project->scene ().setProperty (id, key, PropertyEditors::formatVector (*values));
	rebuildObjects ();

	return true;
    }

    return false;
}

bool EditorWindow::rotateObject (int id, double radians) {
    if (m_project == nullptr || !std::isfinite (radians)) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr) {
	return false;
    }

    radians = std::remainder (radians, 2.0 * M_PI);

    std::vector<double> angles { 0.0, 0.0, 0.0 };

    if (const auto current = PropertyEditors::vectorField (*object, "angles"); current && current->size () >= 3) {
	angles = *current;
    }

    angles[2] = std::abs (radians) < 1e-9 ? 0.0 : radians;

    if (std::abs (angles[2] - angleOf (*object)) < 1e-9) {
	return false;
    }

    m_project->scene ().setProperty (id, "angles", PropertyEditors::formatVector (angles));
    rebuildObjects ();

    return true;
}

std::pair<double, double> EditorWindow::dragDelta (QPointF point) const {
    const double dx = point.x () - m_dragX;
    const double dy = point.y () - m_dragY;

    if (m_dragAxis < 0 || m_project == nullptr) {
	return { dx, dy };
    }

    double angle = 0.0;

    if (const json* object = m_project->scene ().object (m_dragId)) {
	angle = angleOf (*object);
    }

    const double ax = m_dragAxis == 0 ? std::cos (angle) : -std::sin (angle);
    const double ay = m_dragAxis == 0 ? std::sin (angle) : std::cos (angle);
    const double along = dx * ax + dy * ay;

    return { along * ax, along * ay };
}

bool EditorWindow::dragObject (int id, double dx, double dy, bool commit) {
    if (!commit) {
	m_viewport->setDragOffset ({ dx, dy });

	return true;
    }

    m_viewport->setDragOffset ({});

    return (dx != 0.0 || dy != 0.0) && translateObject (id, dx, dy);
}

std::string EditorWindow::projectText (const std::string& path) const {
    if (m_project != nullptr) {
	if (auto text = m_project->fileText (path)) {
	    return std::move (*text);
	}
    }

    if (m_folder) {
	return readText (*m_folder / path);
    }

    return {};
}

namespace {
    void listAssetDirectory (
	const std::optional<std::filesystem::path>& folder, const WallpaperEngine::Editor::ProjectBuilder* project,
	const std::string& dir, const std::string& prefix, std::set<std::string>& folders, std::set<std::string>& files
    ) {
	std::error_code ignored;

	if (folder) {
	    for (const auto& entry : std::filesystem::directory_iterator (*folder / dir, ignored)) {
		(entry.is_directory (ignored) ? folders : files).insert (entry.path ().filename ().string ());
	    }
	}

	if (project == nullptr) {
	    return;
	}

	for (const std::string& path : project->filePaths ()) {
	    if (path.compare (0, prefix.size (), prefix) != 0 || path.size () == prefix.size ()) {
		continue;
	    }

	    const std::string rest = path.substr (prefix.size ());
	    const size_t slash = rest.find ('/');

	    if (slash != std::string::npos) {
		folders.insert (rest.substr (0, slash));
	    } else {
		files.insert (rest);
	    }
	}
    }

    bool hasSuffix (const std::string& name, const char* suffix) {
	const size_t length = std::strlen (suffix);

	return name.size () > length && name.ends_with (suffix);
    }

    const char* assetFileKind (const std::string& name, const bool inMaterials, const bool inParticles) {
	if (inMaterials && hasSuffix (name, ".json")) {
	    return "material";
	}

	if (inMaterials && hasSuffix (name, ".tex")) {
	    return "texture";
	}

	return inParticles && hasSuffix (name, ".json") ? "particle" : "file";
    }

    bool hiddenName (const std::string& name) { return name.empty () || name[0] == '.'; }
}

void EditorWindow::fillAssets () {
    m_assetsList->clear ();

    if (!m_folder && m_project == nullptr) {
	return;
    }

    std::set<std::string> folders;
    std::set<std::string> files;
    const std::string dir = m_assetsDir.toStdString ();
    const std::string prefix = dir.empty () ? std::string () : dir + "/";

    listAssetDirectory (m_folder, m_project.get (), dir, prefix, folders, files);

    if (!m_video && dir.empty ()) {
	folders.insert ("materials");
	folders.insert ("particles");
	files.clear ();
    }

    const QIcon folderIcon = Icons::icon ("folder", Colours::text, 30);
    const QIcon fileIcon = Icons::icon ("file", Colours::text, 30);
    const QIcon materialIcon = Icons::icon ("acorn", Colours::text, 30);
    const QIcon imageIcon = Icons::icon ("image", Colours::text, 30, true);
    const auto add = [this] (const QIcon& icon, const QString& label, const QString& path, const char* kind) {
	auto* item = new QListWidgetItem (icon, label);

	item->setData (Qt::UserRole + 1, path);
	item->setData (Qt::UserRole + 2, kind);
	m_assetsList->addItem (item);
    };

    if (!dir.empty ()) {
	const size_t slash = dir.rfind ('/');

	add (
	    folderIcon, "..", slash == std::string::npos ? QString () : QString::fromStdString (dir.substr (0, slash)),
	    "dir"
	);
    }

    for (const std::string& name : folders) {
	if (hiddenName (name)) {
	    continue;
	}

	QString label = QString::fromStdString (name);

	// the two asset roots of a scene have names of their own in the original's pane
	if (!m_video && dir.empty ()
	    && (label == "materials" || label == "particles" || label == "models" || label == "sounds")) {
	    label[0] = label[0].toUpper ();
	}

	add (folderIcon, label, QString::fromStdString (prefix + name), "dir");
    }

    const bool inMaterials = !m_video && prefix.starts_with ("materials/");
    const bool inParticles = !m_video && prefix.starts_with ("particles/");

    for (const std::string& name : files) {
	if (hiddenName (name)) {
	    continue;
	}

	const std::string_view kind = assetFileKind (name, inMaterials, inParticles);
	const QIcon& shown = kind == "material" ? materialIcon : kind == "texture" ? imageIcon : fileIcon;

	add (shown, QString::fromStdString (name), QString::fromStdString (prefix + name), kind.data ());
    }
}

void EditorWindow::enterAssets (const QString& dir) {
    m_assetsDir = dir;
    fillAssets ();
}

bool EditorWindow::showMaterial (const QString& path) {
    if (m_project == nullptr) {
	return false;
    }

    const json material = json::parse (projectText (path.toStdString ()), nullptr, false, true);

    if (!material.is_object () || !material.contains ("passes")) {
	return false;
    }

    m_materialPath = path;
    m_materialPanel->setAssets (m_assets, assetLocale (m_assets));
    m_materialPanel->setMaterial (path, material);
    m_propertiesStack->setCurrentWidget (m_materialPanel);
    m_rightTabs->setCurrentIndex (0);

    return true;
}

bool EditorWindow::importFont (const QString& file, QString* error) {
    QFile source (file);

    if (m_project == nullptr || !source.open (QIODevice::ReadOnly)) {
	if (error != nullptr) {
	    *error = "cannot read " + file;
	}

	return false;
    }

    const QByteArray bytes = source.readAll ();
    const std::string target = "fonts/" + QFileInfo (file).fileName ().toStdString ();

    editProjectFile (target, std::vector<uint8_t> (bytes.begin (), bytes.end ()));

    return m_selected < 0 || setPropertyValue ("font", target);
}

bool EditorWindow::showTexture (const QString& path) {
    if (m_project == nullptr) {
	return false;
    }

    const std::string text = projectText (path.toStdString ());
    const std::vector<uint8_t> bytes (text.begin (), text.end ());
    const auto info = WallpaperEngine::Editor::describeTexture (bytes);

    if (!info) {
	return false;
    }

    QString name = path;

    if (name.startsWith ("materials/")) {
	name = name.mid (10);
    }

    name.chop (4);
    m_texturePictures.erase (name);
    m_texturePath = path;
    m_texturePanel->setTexture (path, texturePixmap (name), *info, assetLocale (m_assets));
    m_texturePanel->setDuplicateEnabled (
	m_selected >= 0 && layerTextureName (m_selected) == name && textureShared (name)
    );
    m_propertiesStack->setCurrentWidget (m_texturePanel);
    m_rightTabs->setCurrentIndex (0);

    return true;
}

bool EditorWindow::retargetTexture (const QString& path, const WallpaperEngine::Editor::TextureOptions& options) {
    if (m_project == nullptr) {
	return false;
    }

    const std::string text = projectText (path.toStdString ());
    const auto picture = WallpaperEngine::Editor::previewTexture (std::vector<uint8_t> (text.begin (), text.end ()));

    if (!picture) {
	return false;
    }

    WallpaperEngine::Editor::TextureImage image;

    if (!picture->encoded.empty ()) {
	QImage decoded;

	if (!decoded.loadFromData (picture->encoded.data (), static_cast<uint> (picture->encoded.size ()))) {
	    return false;
	}

	decoded = decoded.convertToFormat (QImage::Format_RGBA8888);
	image.width = decoded.width ();
	image.height = decoded.height ();
	image.rgba.assign (decoded.constBits (), decoded.constBits () + static_cast<size_t> (decoded.sizeInBytes ()));
    } else {
	image.width = picture->width;
	image.height = picture->height;
	image.rgba = picture->rgba;
    }

    editProjectFile (path.toStdString (), WallpaperEngine::Editor::compileTexture (image, options));
    updateActions ();
    schedulePreview ();

    return showTexture (path);
}

bool EditorWindow::writeTextureVariants (
    const QString& path, const std::vector<std::vector<WallpaperEngine::Editor::TextureVariant>>& variants,
    QString* error
) {
    const std::string text = projectText (path.toStdString ());
    const auto info = WallpaperEngine::Editor::describeTexture (std::vector<uint8_t> (text.begin (), text.end ()));
    const auto picture = WallpaperEngine::Editor::previewTexture (std::vector<uint8_t> (text.begin (), text.end ()));

    if (!info || !picture || !info->writable || !picture->encoded.empty ()) {
	if (error != nullptr) {
	    *error = "this texture's format cannot be written again";
	}

	return false;
    }

    WallpaperEngine::Editor::TextureOptions options;

    options.encoding = info->encoding;
    options.mipmaps = info->mipmaps > 1;
    options.clampUvs = info->clampUvs;
    options.pointFilter = info->pointFilter;
    options.variants = variants;

    WallpaperEngine::Editor::TextureImage image;

    image.width = picture->width;
    image.height = picture->height;
    image.rgba = picture->rgba;

    try {
	editProjectFile (path.toStdString (), WallpaperEngine::Editor::compileTexture (image, options));
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    m_texturePictures.clear ();
    updateActions ();
    schedulePreview ();

    return true;
}

void EditorWindow::editTextureVariants (const QString& path) {
    QDialog dialog (this);
    auto* layout = new QVBoxLayout (&dialog);
    auto* tree = new QTreeWidget;
    auto* row = new QHBoxLayout;
    auto* addGroup = new QPushButton ("Add Variant Group");
    auto* addOption = new QPushButton ("Add Option...");
    auto* remove = new QPushButton ("Remove");
    auto* buttons = okCancelBox (&dialog);

    dialog.setWindowTitle ("Texture Variants");
    dialog.resize (560, 380);
    tree->setHeaderLabels ({ "Variant", "Condition", "Blend" });
    row->addWidget (addGroup);
    row->addWidget (addOption);
    row->addWidget (remove);
    layout->addWidget (new QLabel (
	"The texture is made again with these variants only. The pictures have to be the size of the texture."
    ));
    layout->addWidget (tree, 1);
    layout->addLayout (row);
    layout->addWidget (buttons);
    connect (addGroup, &QPushButton::clicked, &dialog, [tree] {
	auto* group = new QTreeWidgetItem (tree, { QString ("Group %1").arg (tree->topLevelItemCount () + 1) });

	group->setExpanded (true);
	tree->setCurrentItem (group);
    });
    connect (addOption, &QPushButton::clicked, &dialog, [&dialog, tree] {
	QTreeWidgetItem* current = tree->currentItem ();

	if (current == nullptr) {
	    return;
	}

	QTreeWidgetItem* group = current->parent () != nullptr ? current->parent () : current;
	const QString file = QFileDialog::getOpenFileName (
	    &dialog, "Variant picture", {}, "Pictures (*.png *.jpg *.jpeg *.bmp *.tga)"
	);

	if (file.isEmpty ()) {
	    return;
	}

	bool ok = false;
	const QString name = QInputDialog::getText (
	    &dialog, "Condition", "The user property that has to be true:", QLineEdit::Normal, QString (), &ok
	);

	if (!ok || name.trimmed ().isEmpty ()) {
	    return;
	}

	const bool blend
	    = QMessageBox::question (&dialog, "Blend", "Blend the picture over the texture (else it replaces it)?")
	    == QMessageBox::Yes;
	auto* option
	    = new QTreeWidgetItem (group, { QFileInfo (file).fileName (), name.trimmed (), blend ? "yes" : "no" });

	option->setData (0, Qt::UserRole, file);
	group->setExpanded (true);
    });
    connect (remove, &QPushButton::clicked, &dialog, [tree] { delete tree->currentItem (); });

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    std::vector<std::vector<WallpaperEngine::Editor::TextureVariant>> variants;
    QString error;

    for (int g = 0; g < tree->topLevelItemCount (); g++) {
	std::vector<WallpaperEngine::Editor::TextureVariant> group;

	for (int o = 0; o < tree->topLevelItem (g)->childCount (); o++) {
	    QTreeWidgetItem* option = tree->topLevelItem (g)->child (o);

	    if (option == nullptr) {
		continue;
	    }

	    const auto image = textureImageOf (option->data (0, Qt::UserRole).toString (), &error);

	    if (!image) {
		QMessageBox::warning (this, "Texture Variants", error);

		return;
	    }

	    group.push_back (
		{ *image, json { { "condition", option->text (1).toStdString () } }.dump (), option->text (2) == "yes" }
	    );
	}

	if (!group.empty ()) {
	    variants.push_back (std::move (group));
	}
    }

    if (!writeTextureVariants (path, variants, &error)) {
	QMessageBox::warning (this, "Texture Variants", error);
    }
}

bool EditorWindow::exportTexturePicture (const QString& path, const QString& png) {
    QString name = path.startsWith ("materials/") ? path.mid (10) : path;

    name.chop (4);
    m_texturePictures.erase (name);

    const QPixmap picture = texturePixmap (name);

    return !picture.isNull () && picture.save (png, "PNG");
}

bool EditorWindow::replaceTexturePicture (
    const QString& path, const QString& picture, const WallpaperEngine::Editor::TextureOptions& options, QString* error
) {
    if (m_project == nullptr) {
	return false;
    }

    const auto image = textureImageOf (picture, error);

    if (!image) {
	return false;
    }

    editProjectFile (path.toStdString (), WallpaperEngine::Editor::compileTexture (*image, options));
    updateActions ();
    schedulePreview ();

    return showTexture (path);
}

QString EditorWindow::newMaterial (const QString& name) {
    if (m_project == nullptr || name.isEmpty () || name.contains ('/') || name.contains ('\\')
	|| name.startsWith ('.')) {
	return {};
    }

    const QString folder
	= m_assetsDir == "materials" || m_assetsDir.startsWith ("materials/") ? m_assetsDir : QString ("materials");
    const QString file = name.endsWith (".json") ? name : name + ".json";
    const QString path = folder + "/" + file;

    if (!projectText (path.toStdString ()).empty ()) {
	return {};
    }

    const std::string blank = WallpaperEngine::Editor::MaterialSchema::blankMaterial ();

    editProjectFile (path.toStdString (), std::vector<uint8_t> (blank.begin (), blank.end ()));
    updateActions ();
    enterAssets (folder);

    for (int i = 0; i < m_assetsList->count (); i++) {
	if (m_assetsList->item (i)->data (Qt::UserRole + 1).toString () == path) {
	    m_assetsList->setCurrentRow (i);
	}
    }

    showMaterial (path);

    return path;
}

QPixmap EditorWindow::texturePixmap (const QString& name) {
    if (const auto known = m_texturePictures.find (name); known != m_texturePictures.end ()) {
	return known->second;
    }

    std::vector<uint8_t> bytes;
    const std::string inProject = projectText ("materials/" + name.toStdString () + ".tex");

    if (!inProject.empty ()) {
	bytes.assign (inProject.begin (), inProject.end ());
    } else if (!m_assets.isEmpty ()) {
	QFile file (QDir (m_assets).filePath ("materials/" + name + ".tex"));

	if (file.open (QIODevice::ReadOnly)) {
	    const QByteArray all = file.readAll ();

	    bytes.assign (all.begin (), all.end ());
	}
    }

    QPixmap picture;

    if (!bytes.empty ()) {
	if (const auto decoded = WallpaperEngine::Editor::previewTexture (bytes)) {
	    if (!decoded->encoded.empty ()) {
		picture.loadFromData (decoded->encoded.data (), static_cast<uint> (decoded->encoded.size ()));
	    } else {
		picture = QPixmap::fromImage (QImage (
						  decoded->rgba.data (), decoded->width, decoded->height,
						  decoded->width * 4, QImage::Format_RGBA8888
		)
						  .copy ());
	    }
	}
    }

    m_texturePictures[name] = picture;

    return picture;
}

std::vector<TexturePickerDialog::Entry> EditorWindow::textureChoices () const {
    std::vector<TexturePickerDialog::Entry> out;
    std::set<QString> names;
    const auto scan = [&names] (const QString& folder) {
	QDirIterator it (folder, { "*.tex" }, QDir::Files, QDirIterator::Subdirectories);

	while (it.hasNext ()) {
	    it.next ();
	    names.insert (QDir (folder).relativeFilePath (it.filePath ()).chopped (4));
	}
    };

    if (!m_assets.isEmpty ()) {
	scan (QDir (m_assets).filePath ("materials"));
    }

    if (m_folder) {
	scan (QString::fromStdString ((*m_folder / "materials").string ()));
    }

    if (m_project != nullptr) {
	for (const auto& [path, bytes] : m_project->assetFiles ()) {
	    if (path.starts_with ("materials/") && path.size () > 14 && path.ends_with (".tex")) {
		names.insert (QString::fromStdString (path.substr (10, path.size () - 14)));
	    }
	}
    }

    out.reserve (names.size ());
    for (const QString& name : names) {
	out.push_back ({ name, QFileInfo (name).fileName () + ".tex" });
    }

    return out;
}

QPixmap EditorWindow::texturePickerPicture () {
    return TexturePickerDialog::grab (textureChoices (), [this] (const QString& name) { return texturePixmap (name); });
}

// Browse of a material's texture: the original's Select Texture window (the textures of the assets and the project), or
// a picture of the user's own, which becomes materials/<name>.tex
void EditorWindow::browseMaterialTexture (int slot, const QString& combo) {
    if (m_project == nullptr || m_materialPath.isEmpty ()) {
	return;
    }

    TexturePickerDialog dialog (textureChoices (), [this] (const QString& name) { return texturePixmap (name); }, this);

    if (dialog.exec () == QDialog::Accepted && dialog.picked ()) {
	setMaterialTextureName (slot, combo, *dialog.picked ());

	return;
    }

    if (!dialog.fileRequested ()) {
	return;
    }

    const QString picture = QFileDialog::getOpenFileName (this, "Choose a texture", {}, PICTURES_FILTER);

    if (!picture.isEmpty ()) {
	QString error;

	if (!setMaterialTexture (slot, combo, picture, &error)) {
	    QMessageBox::warning (this, "Texture", error);
	}
    }
}

bool EditorWindow::setMaterialTextureName (int slot, const QString& combo, const QString& name) {
    json material = m_materialPanel->material ();

    if (!material.contains ("passes") || !material["passes"].is_array () || material["passes"].empty ()) {
	return false;
    }

    json& first = material["passes"][0];
    json textures = first.contains ("textures") && first["textures"].is_array () ? first["textures"] : json::array ();

    while (static_cast<int> (textures.size ()) <= slot) {
	textures.push_back (nullptr);
    }

    textures[static_cast<size_t> (slot)] = name.toStdString ();
    first["textures"] = textures;

    if (!combo.isEmpty ()) {
	first["combos"][combo.toStdString ()] = 1;
    }

    m_materialPanel->setMaterial (m_materialPath, material);
    emit m_materialPanel->changed (m_materialPanel->material ());

    return true;
}

QString EditorWindow::importTexture (const QString& picture, QString* error) {
    const auto image = textureImageOf (picture, error);

    if (!image) {
	return {};
    }

    const std::string name = QFileInfo (picture).completeBaseName ().toStdString ();
    const std::vector<uint8_t> tex = WallpaperEngine::Editor::compileTexture (*image);

    editProjectFile ("materials/" + name + ".tex", tex);
    m_texturePictures.erase (QString::fromStdString (name));
    updateActions ();

    return QString::fromStdString (name);
}

bool EditorWindow::setMaterialTexture (int slot, const QString& combo, const QString& picture, QString* error) {
    const QString name = importTexture (picture, error);

    return !name.isEmpty () && setMaterialTextureName (slot, combo, name);
}

json EditorWindow::cameraPaths (bool add) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("camera") || !object->contains ("path")
	|| !(*object)["path"].is_string ()) {
	return json::object ();
    }

    json file = json::parse (projectText ((*object)["path"].get<std::string> ()), nullptr, false, true);

    if (!file.is_object () || !file.contains ("paths") || !file["paths"].is_array ()) {
	file = { { "paths", json::array () } };
    }

    if (add) {
	const auto origin = PropertyEditors::vectorField (*object, "origin");
	const std::vector<double> eye
	    = origin && origin->size () >= 3 ? *origin : std::vector<double> { 960, 540, 500 };

	file["paths"].push_back (
	    CameraPathDialog::newPath (
		std::string ("Path ") + std::to_string (file["paths"].size () + 1), eye, { eye[0], eye[1], 0.0 }
	    )
	);
    }

    return file;
}

bool EditorWindow::setCameraPaths (const json& file) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !hasString (*object, "path")) {
	return false;
    }

    const std::string out = WallpaperEngine::Editor::writeStyled (file);

    editProjectFile ((*object)["path"].get<std::string> (), std::vector<uint8_t> (out.begin (), out.end ()));
    updateActions ();
    schedulePreview ();

    return true;
}

void EditorWindow::editCameraPaths (bool add) {
    const json file = cameraPaths (add);

    if (!file.contains ("paths")) {
	return;
    }

    if (const auto edited = CameraPathDialog::ask (this, file)) {
	setCameraPaths (*edited);
    }
}

bool EditorWindow::paintEmitterMask (int index) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("dependencies") || !(*object)["dependencies"].is_array ()) {
	return false;
    }

    QImage picture;
    QImage mask;

    for (const auto& record : (*object)["dependencies"]) {
	if (record.is_object () && record.value ("type", std::string ()) == "emitterimage"
	    && record.value ("index", -1) == index) {
	    const QString layerPicture = layerTextureName (record.value ("id", -1));
	    const QString maskName = QString::fromStdString (record.value ("mask", std::string ()));

	    picture = layerPicture.isEmpty () ? QImage () : texturePixmap (layerPicture).toImage ();
	    mask = maskName.isEmpty () ? QImage () : texturePixmap (maskName).toImage ();

	    break;
	}
    }

    int layerId = -1;

    for (const auto& record : (*object)["dependencies"]) {
	if (record.is_object () && record.value ("type", std::string ()) == "emitterimage"
	    && record.value ("index", -1) == index && hasInteger (record, "id")) {
	    layerId = record["id"].get<int> ();
	}
    }

    if (paintOverPreview (
	    std::make_unique<MaskPaintDialog> (
		picture, mask, MaskPaintDialog::Kind::Grey, MaskPaintDialog::MASK_SIZE, this, true
	    ),
	    layerId, [this, index] (const QImage& painted) { saveEmitterMask (index, painted); }
	)) {
	return true;
    }

    MaskPaintDialog dialog (picture, mask, this);

    if (dialog.exec () != QDialog::Accepted) {
	return false;
    }

    return saveEmitterMask (index, dialog.mask ());
}

// the painted mask as the original writes it: an R8 texture of 256 x 256, no mipmaps, clamped, in `materials/masks/` as
// `particlelayerdependency_mask_<8 hex digits>`; painting the same connection again replaces that file
bool EditorWindow::saveEmitterMask (int index, const QImage& mask) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || mask.isNull ()) {
	return false;
    }

    std::string name;

    if (object->contains ("dependencies") && (*object)["dependencies"].is_array ()) {
	for (const auto& record : (*object)["dependencies"]) {
	    const std::string known = record.is_object () ? record.value ("mask", std::string ()) : std::string ();

	    if (record.is_object () && record.value ("index", -1) == index
		&& known.starts_with ("masks/particlelayerdependency_mask_")) {
		name = known;
	    }
	}
    }

    if (name.empty ()) {
	name = "masks/particlelayerdependency_mask_"
	    + QString::number (QRandomGenerator::global ()->generate (), 16).rightJustified (8, '0').toStdString ();
    }

    const QImage grey = mask.convertToFormat (QImage::Format_Grayscale8)
			    .scaled (
				MaskPaintDialog::MASK_SIZE, MaskPaintDialog::MASK_SIZE, Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation
			    );
    WallpaperEngine::Editor::TextureImage image;

    image.width = grey.width ();
    image.height = grey.height ();
    image.rgba.resize (static_cast<size_t> (image.width) * image.height * 4);

    for (int y = 0; y < image.height; y++) {
	for (int x = 0; x < image.width; x++) {
	    const uint8_t value = grey.constScanLine (y)[x];
	    uint8_t* at = &image.rgba[(static_cast<size_t> (y) * image.width + x) * 4];

	    at[0] = at[1] = at[2] = value;
	    at[3] = 255;
	}
    }

    WallpaperEngine::Editor::TextureOptions options;

    options.encoding = WallpaperEngine::Editor::TextureEncoding::R8;
    options.mipmaps = false;
    options.clampUvs = true;

    editProjectFile ("materials/" + name + ".tex", WallpaperEngine::Editor::compileTexture (image, options));
    m_texturePictures.erase (QString::fromStdString (name));
    updateActions ();

    return setEmitterMask (index, QString::fromStdString (name));
}

bool EditorWindow::setEmitterMask (int index, const QString& texture) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("dependencies") || !(*object)["dependencies"].is_array ()) {
	return false;
    }

    json records = (*object)["dependencies"];
    bool found = false;

    for (auto& record : records) {
	if (record.is_object () && record.value ("type", std::string ()) == "emitterimage"
	    && record.value ("index", -1) == index) {
	    if (texture.isEmpty ()) {
		record.erase ("mask");
	    } else {
		record["mask"] = texture.toStdString ();
	    }

	    found = true;
	}
    }

    return found && setPropertyValue ("dependencies", records);
}

void EditorWindow::setShowLightCones (bool on) {
    m_showLightCones = on;
    updateSelectionOutline ();
}

void EditorWindow::setShowPuppetOutline (bool on) {
    m_showPuppetOutline = on;
    updateSelectionOutline ();
}

void EditorWindow::setShowCapsules (bool on) {
    m_showCapsules = on;
    updateSelectionOutline ();
}

void EditorWindow::setShowParticleCollision (bool on) {
    m_showCollision = on;
    updateSelectionOutline ();
}

void EditorWindow::setShowControlPoints (bool on) {
    m_showControlPoints = on;
    updateSelectionOutline ();
}

void EditorWindow::setShowHitboxes (bool on) {
    m_showHitboxes = on;
    updateSelectionOutline ();
}

void EditorWindow::setStatsMode (int mode) {
    m_statsMode = mode;
    m_statsChoices[mode]->setChecked (true);

    {
	const QSignalBlocker blocker (m_statsAction);

	m_statsAction->setChecked (mode == 2);
    }

    applyStatsMode ();
}

void EditorWindow::applyStatsMode () {
    // Automatically is the original's mode that shows only the rows past their warning limit
    m_viewport->setShowStats (m_statsMode != 0);
    m_viewport->setStatsAutoOnly (m_statsMode == 1);
    updateStatsRows ();
}

namespace {
    struct TextureStats {
	double bytes = 0.0;
	int videoTextures = 0;
    };

    void addTextureEstimate (TextureStats& stats, const std::vector<uint8_t>& tex) {
	if (tex.size () < 18 + 16 || std::string (reinterpret_cast<const char*> (tex.data ()), 8) != "TEXV0005") {
	    return;
	}

	uint32_t header[4];

	std::memcpy (header, tex.data () + 18, sizeof header);

	// flag 0x20 of a texture header is the video flag (the library's video textures hold an mp4 with flags 0x22)
	if ((header[1] & 0x20u) != 0) {
	    stats.videoTextures++;
	}

	static const std::map<uint32_t, double> perPixel
	    = { { 0, 4.0 }, { 4, 1.0 }, { 6, 1.0 }, { 7, 0.5 }, { 8, 2.0 }, { 9, 1.0 } };
	const auto known = perPixel.find (header[0]);

	stats.bytes
	    += static_cast<double> (header[2]) * header[3] * (known != perPixel.end () ? known->second : 4.0) * 1.33;
    }

    TextureStats textureStatsOf (const std::map<std::string, std::vector<uint8_t>>& files) {
	TextureStats stats;

	for (const auto& [path, data] : files) {
	    if (path.size () > 4 && path.ends_with (".tex")) {
		addTextureEstimate (stats, data);
	    }
	}

	return stats;
    }

    void countExpensiveEffects (
	const json& objects, const std::function<std::string (const std::string&)>& read, const QString& assets,
	int& expensive, int& veryExpensive
    ) {
	for (const auto& object : objects) {
	    if (!shownOf (object) || !object.contains ("effects") || !object["effects"].is_array ()) {
		continue;
	    }

	    for (const auto& effect : object["effects"]) {
		if (!effect.is_object () || !effect.value ("visible", true) || !effect.contains ("file")
		    || !effect["file"].is_string ()) {
		    continue;
		}

		std::string text = read (effect["file"].get<std::string> ());

		if (text.empty () && !assets.isEmpty ()) {
		    QFile definition (
			QDir (assets).filePath (QString::fromStdString (effect["file"].get<std::string> ()))
		    );

		    if (definition.open (QIODevice::ReadOnly)) {
			text = definition.readAll ().toStdString ();
		    }
		}

		const QRegularExpressionMatch match
		    = QRegularExpression ("\"performance\"\\s*:\\s*\"([a-z]*)\"").match (QString::fromStdString (text));

		if (match.hasMatch ()) {
		    (match.captured (1) == "veryexpensive" ? veryExpensive : expensive)++;
		}
	    }
	}
    }
}

int EditorWindow::addProjectStatsRows (const std::function<void (const QString&, const QString&, bool)>& add) {
    const TextureStats textures = textureStatsOf (m_project->assetFiles ());
    const qint64 megabytes = static_cast<qint64> (textures.bytes) >> 20;
    const json objects = m_project->scene ().root ().value ("objects", json::array ());

    add ("Active texture memory (MB):", QString::number (megabytes), megabytes > 400);

    int lights = 0;

    for (const auto& object : objects) {
	lights += object.contains ("light") ? 1 : 0;
    }

    if (lights > 0) {
	add ("Dynamic light count:", QString::number (lights), lights > 6);
    }

    if (const auto engine = m_preview->engineStats (); engine.valid) {
	add (
	    "Script execution time (ms):", QString::number (engine.scriptMilliseconds, 'f', 3),
	    engine.scriptMilliseconds > 10.0
	);
    }

    int expensive = 0;
    int veryExpensive = 0;

    countExpensiveEffects (
	objects, [this] (const std::string& path) { return projectText (path); }, m_assets, expensive, veryExpensive
    );

    if (expensive > 0) {
	add (
	    expensive > 10 ? "Too many expensive effects used:" : "Expensive effects used:",
	    QString::number (expensive), expensive > 10
	);
    }

    if (veryExpensive > 0) {
	add (
	    veryExpensive > 1 ? "Too many very expensive effects used:" : "Very expensive effects used:",
	    QString::number (veryExpensive), veryExpensive > 1
	);
    }

    return textures.videoTextures;
}

void EditorWindow::updateStatsRows () {
    // the rows, their order and their warning limits are the template of the original's overlay
    // (`editorSceneStatsOverlay` in its scripts.js); what only its renderer knows (script time, particle numbers, video
    // textures, clipping mask passes) is left out
    std::vector<std::pair<QString, QString>> rows;
    QStringList danger;
    const auto add = [&rows, &danger] (const QString& label, const QString& value, bool warning) {
	rows.emplace_back (label, value);

	if (warning) {
	    danger << label;
	}
    };

    if (m_preview->live () && m_framesPerSecond > 0.0) {
	add (
	    m_preview->fpsLimit () > 0 ? "FPS (Limited):" : "FPS:", QString::number (m_framesPerSecond, 'f', 0),
	    m_preview->fpsLimit () > 0
	);
    }

    int videoTextureCount = 0;

    if (m_project != nullptr) {
	videoTextureCount = addProjectStatsRows (add);
    }

    if (const auto engine = m_preview->engineStats (); engine.valid) {
	add ("Draw calls:", QString::number (engine.draws), false);
	add ("Primitives drawn:", QString::number (engine.primitives), false);
	add ("Shader program count:", QString::number (engine.programs), engine.programs > 100);
	add ("Framebuffer copies:", QString::number (engine.copies), false);
	add ("Particle count:", QString::number (engine.particles), false);
	add (
	    "Particle memory (MB):",
	    QString::number (static_cast<double> (engine.particleBytes) / (1024.0 * 1024.0), 'f', 2), false
	);
	add (
	    "Particle simulation time (ms):", QString::number (engine.particleMilliseconds, 'f', 3),
	    engine.particleMilliseconds > 10.0
	);
	add ("Rendertarget changes:", QString::number (engine.targetChanges), engine.targetChanges > 100);
    }

    if (videoTextureCount > 0) {
	add ("Video texture count:", QString::number (videoTextureCount), videoTextureCount > 3);
    }

    if (const auto engine = m_preview->engineStats (); engine.valid && engine.clippingPasses > 0) {
	add ("Clipping mask passes:", QString::number (engine.clippingPasses), engine.clippingPasses > 5);
    }

    m_viewport->setStatsRows (std::move (rows), danger);
}

std::vector<QRectF> EditorWindow::hitboxes () const {
    std::vector<QRectF> boxes;

    if (m_showHitboxes && m_project != nullptr) {
	for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	    if (shownOf (object)) {
		if (const auto box = boundsOf (object)) {
		    boxes.push_back (*box);
		}
	    }
	}
    }

    return boxes;
}

std::vector<std::pair<QPointF, int>> EditorWindow::controlPointMarks () const {
    std::vector<std::pair<QPointF, int>> points;

    if (m_showControlPoints && m_project != nullptr) {
	for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	    const auto origin = PropertyEditors::vectorField (object, "origin");

	    if (!origin || !shownOf (object) || !hasString (object, "particle")) {
		continue;
	    }

	    const json file = json::parse (projectText (object["particle"].get<std::string> ()), nullptr, false, true);

	    if (!file.is_object () || !file.contains ("controlpoint") || !file["controlpoint"].is_array ()) {
		continue;
	    }

	    for (const auto& point : file["controlpoint"]) {
		const auto offset = PropertyEditors::vectorField (point, "offset");

		if (offset && offset->size () >= 2
		    && (hasInteger (point, "flags") ? (point["flags"].get<int> () & 1) == 0 : true)) {
		    points.emplace_back (
			QPointF ((*origin)[0] + (*offset)[0], (*origin)[1] + (*offset)[1]), intField (point, "id", 0)
		    );
		}
	    }
	}
    }

    return points;
}

namespace {
    using Shape = ViewportWidget::CollisionShape;

    std::vector<double> vectorField (const json& entry, const char* key, const std::vector<double>& fallback) {
	const auto parsed = entry.contains (key) && entry[key].is_string ()
	    ? PropertyEditors::parseVector (entry[key].get<std::string> ())
	    : std::nullopt;

	return parsed && parsed->size () >= 2 ? *parsed : fallback;
    }

    struct LayerSpace {
	std::vector<double> origin;
	double sx;
	double sy;
	double cosine;
	double sine;

	[[nodiscard]] QPointF place (double x, double y) const {
	    const double px = x * sx;
	    const double py = y * sy;

	    return QPointF (origin[0] + px * cosine - py * sine, origin[1] + px * sine + py * cosine);
	}
    };

    void addCollisionShapes (std::vector<Shape>& shapes, const json& op, const LayerSpace& space, const QSize& scene) {
	const std::string name = op.is_object () ? op.value ("name", std::string ()) : std::string ();

	if (name == "collisionsphere") {
	    const auto centre = vectorField (op, "origin", { 0.0, -200.0, 0.0 });

	    shapes.push_back (
		{ true, space.place (centre[0], centre[1]), {}, numberField (op, "radius", 50.0) * std::abs (space.sx) }
	    );
	} else if (name == "collisionplane") {
	    const auto normal = vectorField (op, "plane", { 0.0, 1.0, 0.0 });
	    const double length = std::hypot (normal[0], normal[1]);

	    if (length > 1e-9) {
		const double nx = normal[0] / length;
		const double ny = normal[1] / length;
		const double distance = numberField (op, "distance", -150.0);

		shapes.push_back (
		    { false, space.place (nx * distance - ny * 4000.0, ny * distance + nx * 4000.0),
		      space.place (nx * distance + ny * 4000.0, ny * distance - nx * 4000.0), 0.0 }
		);
	    }
	} else if (name == "collisionquad") {
	    const auto centre = vectorField (op, "origin", { 0.0, -150.0, 0.0 });
	    const auto size = vectorField (op, "size", { 200.0, 200.0 });
	    const auto normal = vectorField (op, "plane", { 0.0, 1.0, 0.0 });
	    const double length = std::hypot (normal[0], normal[1]);
	    const double rx = length > 1e-9 ? normal[1] / length : 1.0;
	    const double ry = length > 1e-9 ? -normal[0] / length : 0.0;

	    shapes.push_back (
		{ false, space.place (centre[0] - rx * size[0] / 2.0, centre[1] - ry * size[0] / 2.0),
		  space.place (centre[0] + rx * size[0] / 2.0, centre[1] + ry * size[0] / 2.0), 0.0 }
	    );
	} else if (name == "collisionbounds") {
	    const QPointF low (0, 0);
	    const QPointF high (scene.width (), scene.height ());

	    shapes.push_back ({ false, low, { high.x (), low.y () }, 0.0 });
	    shapes.push_back ({ false, { high.x (), low.y () }, high, 0.0 });
	    shapes.push_back ({ false, high, { low.x (), high.y () }, 0.0 });
	    shapes.push_back ({ false, { low.x (), high.y () }, low, 0.0 });
	}
    }
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::collisionOperatorShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (!m_showCollision || m_project == nullptr) {
	return shapes;
    }

    const QSize scene = sceneSize ();

    for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	const auto origin = PropertyEditors::vectorField (object, "origin");

	if (!origin || origin->size () < 2 || !shownOf (object) || !object.contains ("particle")
	    || !object["particle"].is_string ()) {
	    continue;
	}

	const auto scale = PropertyEditors::vectorField (object, "scale");
	const json file = json::parse (projectText (object["particle"].get<std::string> ()), nullptr, false, true);

	if (!file.is_object () || !file.contains ("operator") || !file["operator"].is_array ()) {
	    continue;
	}

	const double turn = angleOf (object);
	const LayerSpace space { *origin, scale && scale->size () >= 2 ? (*scale)[0] : 1.0,
				 scale && scale->size () >= 2 ? (*scale)[1] : 1.0, std::cos (turn), std::sin (turn) };

	for (const auto& op : file["operator"]) {
	    addCollisionShapes (shapes, op, space, scene);
	}
    }

    return shapes;
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::capsuleShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (m_showCapsules && m_project != nullptr) {
	for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	    const auto origin = PropertyEditors::vectorField (object, "origin");

	    if (!origin || origin->size () < 2 || !shownOf (object) || !object.contains ("image")
		|| !object["image"].is_string ()) {
		continue;
	    }

	    const json model = modelOf (object);

	    if (!hasString (model, "puppet")) {
		continue;
	    }

	    const auto scale = PropertyEditors::vectorField (object, "scale");
	    const double sx = scale && scale->size () >= 2 ? (*scale)[0] : 1.0;
	    const double sy = scale && scale->size () >= 2 ? (*scale)[1] : 1.0;
	    const std::string bytes = modelFile (model, "puppet");
	    const double turn = angleOf (object);
	    const double cosine = std::cos (turn);
	    const double sine = std::sin (turn);
	    const auto place = [&] (const std::array<double, 2>& corner) {
		const double px = corner[0] * sx;
		const double py = corner[1] * sy;

		return QPointF ((*origin)[0] + px * cosine - py * sine, (*origin)[1] + px * sine + py * cosine);
	    };

	    for (const auto& capsule :
		 WallpaperEngine::Editor::boneCapsules (std::vector<uint8_t> (bytes.begin (), bytes.end ()))) {
		for (size_t i = 0; i < 4; i++) {
		    const auto& from = capsule.corners[i];
		    const auto& to = capsule.corners[(i + 1) % 4];
		    ViewportWidget::CollisionShape edge;

		    edge.a = place ({ from[0], from[1] });
		    edge.b = place ({ to[0], to[1] });
		    edge.capsule = true;
		    shapes.push_back (edge);
		}
	    }
	}
    }

    return shapes;
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::puppetOutlineShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (!m_showPuppetOutline || m_project == nullptr) {
	return shapes;
    }

    for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	const auto origin = PropertyEditors::vectorField (object, "origin");

	if (!origin || origin->size () < 2 || !shownOf (object) || !object.contains ("image")
	    || !object["image"].is_string ()) {
	    continue;
	}

	const json model = modelOf (object);

	if (!hasString (model, "puppet")) {
	    continue;
	}

	const auto scale = PropertyEditors::vectorField (object, "scale");
	const double sx = scale && scale->size () >= 2 ? (*scale)[0] : 1.0;
	const double sy = scale && scale->size () >= 2 ? (*scale)[1] : 1.0;
	const double cosine = std::cos (angleOf (object));
	const double sine = std::sin (angleOf (object));
	const auto place = [&] (const std::array<float, 2>& point) {
	    const double px = point[0] * sx;
	    const double py = point[1] * sy;

	    return QPointF ((*origin)[0] + px * cosine - py * sine, (*origin)[1] + px * sine + py * cosine);
	};
	const std::string bytes = modelFile (model, "puppet");
	const auto outline
	    = WallpaperEngine::Editor::puppetOutline (std::vector<uint8_t> (bytes.begin (), bytes.end ()));

	for (const auto& edge : outline.edges) {
	    ViewportWidget::CollisionShape line;

	    line.a = place (outline.vertices[edge[0]]);
	    line.b = place (outline.vertices[edge[1]]);
	    line.mesh = true;
	    shapes.push_back (line);
	}

	for (const auto& bone : outline.bones) {
	    ViewportWidget::CollisionShape joint;

	    joint.circle = true;
	    joint.a = place (bone.position);
	    joint.radius = 4.0;
	    joint.bone = true;
	    shapes.push_back (joint);

	    if (bone.parent >= 0 && static_cast<size_t> (bone.parent) < outline.bones.size ()) {
		ViewportWidget::CollisionShape line;

		line.a = place (outline.bones[static_cast<size_t> (bone.parent)].position);
		line.b = joint.a;
		line.bone = true;
		shapes.push_back (line);
	    }
	}
    }

    return shapes;
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::lightConeShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (!m_showLightCones || m_project == nullptr) {
	return shapes;
    }

    for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	if (!shownOf (object) || stringField (object, "light", std::string ()) != "lspot") {
	    continue;
	}

	const auto origin = PropertyEditors::vectorField (object, "origin");
	const auto angles = PropertyEditors::vectorField (object, "angles");

	if (!origin || origin->size () < 2) {
	    continue;
	}

	const double ay = angles && angles->size () >= 3 ? (*angles)[1] : 0.0;
	const double az = angles && angles->size () >= 3 ? (*angles)[2] : 0.0;
	const double axis[3] = { std::cos (az) * std::cos (ay), std::sin (az) * std::cos (ay), -std::sin (ay) };
	double helper[3] = { 0.0, 0.0, 1.0 };

	if (std::abs (axis[2]) > 0.9) {
	    helper[0] = 1.0;
	    helper[2] = 0.0;
	}

	double u[3] = { axis[1] * helper[2] - axis[2] * helper[1], axis[2] * helper[0] - axis[0] * helper[2],
			axis[0] * helper[1] - axis[1] * helper[0] };
	const double uLength = std::sqrt (u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);

	for (double& value : u) {
	    value /= uLength;
	}

	const double v[3]
	    = { axis[1] * u[2] - axis[2] * u[1], axis[2] * u[0] - axis[0] * u[2], axis[0] * u[1] - axis[1] * u[0] };
	const double reach = numberField (object, "radius", 30.0);

	for (const char* key : { "outercone", "innercone" }) {
	    const double degrees = object.contains (key) && object[key].is_number ()
		? object[key].get<double> ()
		: (std::string (key) == "outercone" ? 30.0 : 20.0);
	    const double theta = degrees * 3.14159265358979323846 / 180.0;
	    const auto edge = [&] (double phase) {
		const double c = std::cos (phase);
		const double s = std::sin (phase);
		const double x = std::cos (theta) * axis[0] + std::sin (theta) * (c * u[0] + s * v[0]);
		const double y = std::cos (theta) * axis[1] + std::sin (theta) * (c * u[1] + s * v[1]);

		return QPointF ((*origin)[0] + reach * x, (*origin)[1] + reach * y);
	    };
	    constexpr int STEPS = 48;

	    for (int i = 0; i < STEPS; i++) {
		ViewportWidget::CollisionShape line;

		line.a = edge (2.0 * 3.14159265358979323846 * i / STEPS);
		line.b = edge (2.0 * 3.14159265358979323846 * (i + 1) / STEPS);
		line.cone = true;
		shapes.push_back (line);
	    }

	    if (std::string (key) == "outercone") {
		for (int i = 0; i < 8; i++) {
		    ViewportWidget::CollisionShape ray;

		    ray.a = QPointF ((*origin)[0], (*origin)[1]);
		    ray.b = edge (2.0 * 3.14159265358979323846 * i / 8);
		    ray.cone = true;
		    shapes.push_back (ray);
		}
	    }
	}
    }

    return shapes;
}

void EditorWindow::updateSelectionOutline () {
    std::optional<QRectF> bounds;
    double angle = 0.0;

    m_viewport->setHitboxes (this->hitboxes ());
    m_viewport->setControlPoints (this->controlPointMarks ());

    std::vector<ViewportWidget::CollisionShape> shapes = this->collisionOperatorShapes ();
    const auto capsules = this->capsuleShapes ();
    const auto outline = this->puppetOutlineShapes ();
    const auto cones = this->lightConeShapes ();

    shapes.insert (shapes.end (), cones.begin (), cones.end ());
    shapes.insert (shapes.end (), capsules.begin (), capsules.end ());
    shapes.insert (shapes.end (), outline.begin (), outline.end ());
    m_viewport->setCollisionShapes (shapes);

    if (m_project != nullptr && m_selected >= 0) {
	if (const json* object = m_project->scene ().object (m_selected)) {
	    bounds = boundsOf (*object);
	    angle = angleOf (*object);
	}
    }

    m_viewport->setSceneSize (sceneSize ());
    m_viewport->setSelection (bounds);
    m_viewport->setSelectionAngle (angle);
}

int EditorWindow::addSoundFile (const QString& path, QString* error) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    QFile source (path);

    if (!source.open (QIODevice::ReadOnly)) {
	if (error != nullptr) {
	    *error = "cannot read " + path;
	}

	return -1;
    }

    const QByteArray bytes = source.readAll ();
    const QFileInfo info (path);
    const std::string target = "sounds/" + info.fileName ().toStdString ();

    const int id = addObject (
	WallpaperEngine::Editor::ObjectTemplates::sound (info.completeBaseName ().toStdString (), { target })
    );

    if (id >= 0) {
	addCompanionFile (target, std::vector<uint8_t> (bytes.begin (), bytes.end ()));
    }

    return id;
}

void EditorWindow::editParticleFile (const QString& file) {
    if (m_project == nullptr) {
	return;
    }

    const std::string path = file.toStdString ();
    const json parsed = json::parse (projectText (path), nullptr, false, true);

    if (!parsed.is_object ()) {
	QMessageBox::information (
	    this, "Particle", "The particle file " + file + " is not in the project yet (save it first) or is not JSON."
	);

	return;
    }

    std::set<std::string> known;

    for (const std::string& name : m_project->filePaths ()) {
	known.insert (name);
    }

    if (m_folder) {
	std::error_code failure;

	for (const auto& entry : std::filesystem::directory_iterator (*m_folder / "particles", failure)) {
	    if (entry.is_regular_file () && entry.path ().extension () == ".json") {
		known.insert ("particles/" + entry.path ().filename ().string ());
	    }
	}
    }

    ParticleEditorDialog::Host host;

    for (const std::string& name : known) {
	if (name.starts_with ("particles/") && name.size () > 15 && name.ends_with (".json")) {
	    host.files << QString::fromStdString (name);
	}
    }

    host.current = file;
    host.load = [this] (const QString& name) {
	return json::parse (projectText (name.toStdString ()), nullptr, false, true);
    };
    host.save = [this] (const QString& name, const json& particle) {
	const std::string out = particle.dump (1, '\t');

	editProjectFile (name.toStdString (), std::vector<uint8_t> (out.begin (), out.end ()));
    };
    host.create = [this] (const QString& wanted, const QString& source) -> QString {
	QString clean = wanted;

	clean.replace (QRegularExpression ("[^A-Za-z0-9 _.-]"), "_");

	std::string target = "particles/" + clean.toStdString () + ".json";

	for (int n = 2; !projectText (target).empty (); n++) {
	    target = "particles/" + clean.toStdString () + "_" + std::to_string (n) + ".json";
	}

	std::string text = source.isEmpty () ? std::string () : projectText (source.toStdString ());

	if (text.empty () && !m_assets.isEmpty ()) {
	    QFile example (m_assets + "/particles/example.json");

	    if (example.open (QIODevice::ReadOnly)) {
		text = example.readAll ().toStdString ();
	    }
	}

	if (text.empty ()) {
	    return {};
	}

	editProjectFile (target, std::vector<uint8_t> (text.begin (), text.end ()));

	return QString::fromStdString (target);
    };
    host.remove = [this] (const QString& name) {
	const std::string path = name.toStdString ();

	if (m_folder) {
	    std::error_code ignored;

	    std::filesystem::remove (*m_folder / path, ignored);
	}

	if (const auto before = currentFile (path)) {
	    hookFiles ();
	    m_project->scene ().recordFile (path, before, std::nullopt);
	}

	updateActions ();

	return true;
    };

    QString chosen = file;

    ParticleEditorDialog window (parsed, QFileInfo (file).completeBaseName (), this);

    window.setLocale (m_assets.isEmpty () ? QString () : QDir (m_assets).filePath ("../locale/ui_en-us.json"));
    window.setHost (host);

    if (!m_assets.isEmpty ()) {
	window.setPreview (m_preview->engine (), m_assets);
    }

    if (window.exec () == QDialog::Accepted) {
	const std::optional<json> edited = window.particle ();

	chosen = window.currentFile ();

	if (!chosen.isEmpty ()) {
	    const std::string out = edited->dump (1, '\t');

	    editProjectFile (chosen.toStdString (), std::vector<uint8_t> (out.begin (), out.end ()));

	    if (chosen != file && m_selected >= 0 && m_project->scene ().object (m_selected) != nullptr
		&& m_project->scene ().object (m_selected)->contains ("particle")) {
		setPropertyValue ("particle", chosen.toStdString ());
	    }
	}

	updateActions ();
	schedulePreview ();
    }
}

bool EditorWindow::addFileToSelectedSound (const QString& path, QString* error) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("sound") || !(*object)["sound"].is_array ()) {
	if (error != nullptr) {
	    *error = "select a sound layer first";
	}

	return false;
    }

    QFile source (path);

    if (!source.open (QIODevice::ReadOnly)) {
	if (error != nullptr) {
	    *error = "cannot read " + path;
	}

	return false;
    }

    const QByteArray bytes = source.readAll ();
    const std::string target = "sounds/" + QFileInfo (path).fileName ().toStdString ();
    json files = (*object)["sound"];

    if (std::find (files.begin (), files.end (), json (target)) == files.end ()) {
	files.push_back (target);
    }

    if (!setPropertyValue ("sound", files)) {
	return false;
    }

    addCompanionFile (target, std::vector<uint8_t> (bytes.begin (), bytes.end ()));

    return true;
}

bool EditorWindow::removeFileFromSelectedSound (int index) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("sound") || !(*object)["sound"].is_array () || index < 0
	|| index >= static_cast<int> ((*object)["sound"].size ())) {
	return false;
    }

    json files = (*object)["sound"];

    files.erase (static_cast<size_t> (index));

    return setPropertyValue ("sound", files);
}

void EditorWindow::chooseSound () {
    const QString path = QFileDialog::getOpenFileName (this, "Add a sound", {}, "Audio (*.wav *.mp3 *.ogg *.flac)");

    if (path.isEmpty ()) {
	return;
    }

    QString error;

    if (addSoundFile (path, &error) < 0) {
	QMessageBox::warning (this, "Add sound", error);
    }
}

std::vector<std::string> EditorWindow::availableEffects () const {
    return m_assets.isEmpty () ? std::vector<std::string> {}
			       : WallpaperEngine::Editor::EffectPackager::listEffects (m_assets.toStdString ());
}

int EditorWindow::addEffect (const QString& name, QString* error) {
    if (m_project == nullptr || m_selected < 0 || m_project->scene ().object (m_selected) == nullptr) {
	if (error != nullptr) {
	    *error = "select an object first";
	}

	return -1;
    }

    if (m_assets.isEmpty ()) {
	if (error != nullptr) {
	    *error = "Wallpaper Engine's assets folder is not set (--assets <folder> or LWE_ASSETS_DIR)";
	}

	return -1;
    }

    try {
	const auto effect
	    = WallpaperEngine::Editor::EffectPackager::makeEffect (m_assets.toStdString (), name.toStdString ());

	const int id = m_project->scene ().addEffect (m_selected, effect.entry);

	for (const auto& [path, bytes] : effect.files) {
	    addCompanionFile (path, bytes);
	}

	rebuildObjects ();

	return id;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return -1;
    }
}

void EditorWindow::removeEffect (int effectId) {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    try {
	m_project->scene ().removeEffect (m_selected, effectId);
	rebuildObjects ();
    } catch (const std::exception&) { }
}

// the effects of the assets folder in the groups and with the titles of the original's Add Effect window: the group is
// the effect.json's `group`, the group order and the effect order (by folder) are the window's, the titles and
// descriptions come from the install's locale file when it is there
std::vector<AddAssetDialog::Group> EditorWindow::effectGroups () const {
    std::vector<AddAssetDialog::Group> groups;

    if (m_assets.isEmpty ()) {
	return groups;
    }

    const json locale = assetLocale (m_assets);
    const auto localised = [&locale] (const std::string& key, const QString& fallback) {
	return Editor::localised (locale, key, fallback);
    };

    const char* const order[] = { "animate", "interactive", "blur", "colorize", "distort", "enhance" };
    std::map<std::string, std::vector<AddAssetDialog::Entry>> byGroup;

    for (const std::string& name : availableEffects ()) {
	QFile file (QDir (m_assets).filePath (QString ("effects/%1/effect.json").arg (QString::fromStdString (name))));
	std::string group = "colorize";
	std::string titleKey;
	std::string descriptionKey;
	std::string performance;

	if (file.open (QIODevice::ReadOnly)) {
	    const QString text = QString::fromUtf8 (file.readAll ());
	    const auto read = [&text] (const char* key) {
		const QRegularExpressionMatch match
		    = QRegularExpression (QString ("\"%1\"\\s*:\\s*\"([^\"]*)\"").arg (key)).match (text);

		return match.hasMatch () ? match.captured (1).toStdString () : std::string ();
	    };

	    if (const std::string found = read ("group"); !found.empty ()) {
		group = found;
	    }

	    titleKey = read ("name");
	    descriptionKey = read ("description");
	    performance = read ("performance");
	}

	QString label = QString::fromStdString (name);

	label[0] = label[0].toUpper ();

	QString hint = localised (descriptionKey, QString ());

	hint.remove (QRegularExpression ("<[^>]*>"));
	QString tag;

	if (performance == "veryexpensive") {
	    tag = localised ("ui_editor_effects_modal_performance_warning_very_expensive", "Very Expensive");
	} else if (performance == "expensive") {
	    tag = localised ("ui_editor_effects_modal_performance_warning_expensive", "Expensive");
	}

	byGroup[group].push_back ({ localised (titleKey, label), QString::fromStdString (name), hint, {}, tag });
    }

    for (const char* group : order) {
	if (const auto found = byGroup.find (group); found != byGroup.end ()) {
	    QString title = localised (std::string ("ui_editor_effects_modal_group_") + group, QString (group));

	    groups.push_back ({ title, found->second });
	}
    }

    return groups;
}

void EditorWindow::chooseEffect () {
    const auto groups = effectGroups ();

    if (groups.empty ()) {
	QMessageBox::information (
	    this, "Add effect", "Wallpaper Engine's assets folder is not set (--assets <folder> or LWE_ASSETS_DIR)."
	);

	return;
    }

    AddAssetDialog dialog ("Add Effect", groups, this);

    dialog.setBrowseHandler ([this] { browseWorkshopAssets (); });

    if (dialog.exec () != QDialog::Accepted || !dialog.picked ()) {
	return;
    }

    const auto name = dialog.picked ();

    QString error;

    if (addEffect (*name, &error) < 0) {
	QMessageBox::warning (this, "Add effect", error);
    }
}

void EditorWindow::chooseEffectToRemove () {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("effects") || (*object)["effects"].empty ()) {
	return;
    }

    QStringList items;
    std::vector<int> ids;
    std::map<QString, int> seen;

    for (const auto& effect : (*object)["effects"]) {
	const QString label
	    = QString::fromStdString (stringField (effect, "name", stringField (effect, "file", "effect")));
	const int number = ++seen[label];

	items << (number == 1 ? label : QString ("%1 (%2)").arg (label).arg (number));
	ids.push_back (intField (effect, "id", -1));
    }

    bool ok = false;
    const QString chosen = QInputDialog::getItem (this, "Remove effect", "Effect", items, 0, false, &ok);

    if (ok) {
	removeEffect (ids[static_cast<size_t> (items.indexOf (chosen))]);
    }
}

void EditorWindow::selectLayers (const std::vector<int>& ids) {
    m_objects->clearSelection ();

    for (QTreeWidgetItemIterator it (m_objects); *it != nullptr; ++it) {
	QTreeWidgetItem* item = *it;

	if (std::find (ids.begin (), ids.end (), item->data (0, ID_ROLE).toInt ()) != ids.end ()) {
	    if (m_objects->selectedItems ().isEmpty ()) {
		m_objects->setCurrentItem (item);
	    }

	    item->setSelected (true);
	}
    }
}

std::vector<int> EditorWindow::selectedLayerIds () const {
    std::vector<int> ids;

    for (const QTreeWidgetItem* item : m_objects->selectedItems ()) {
	ids.push_back (item->data (0, ID_ROLE).toInt ());
    }

    return ids;
}

void EditorWindow::removeSelected () {
    if (m_project == nullptr) {
	return;
    }

    std::vector<int> ids = selectedLayerIds ();

    if (ids.empty () && m_selected >= 0) {
	ids.push_back (m_selected);
    }

    if (ids.empty ()) {
	return;
    }

    for (const int id : ids) {
	if (m_project->scene ().object (id) != nullptr) {
	    detachChildrenOf (id);
	    m_project->scene ().removeObject (id);
	}
    }

    m_selected = -1;
    rebuildObjects ();
}

void EditorWindow::chooseImage () {
    const QString path
	= QFileDialog::getOpenFileName (this, "Add an image", {}, "Images (*.png *.jpg *.jpeg *.bmp *.webp *.gif)");

    if (path.isEmpty ()) {
	return;
    }

    ImportImageDialog::confirmGifSize (this, path, false);

    const auto chosen = ImportImageDialog::ask (this, path, QImage (path), [this] (const QString& name) {
	return previousImport (name);
    });

    if (!chosen) {
	return;
    }

    QString error;

    if (importImage (path, chosen->name, chosen->options, chosen->crop, &error, chosen->normalMap, chosen->cropPadding)
	< 0) {
	QMessageBox::warning (this, "Add image", error);
    }
}

void EditorWindow::askSolid () {
    bool ok = false;
    const QString size
	= QInputDialog::getText (this, "Add a solid layer", "Size (width x height)", QLineEdit::Normal, "512x512", &ok);
    const auto parts = size.split ('x');

    if (ok && parts.size () == 2 && parts[0].toInt () > 0 && parts[1].toInt () > 0) {
	addSolid ("Solid", parts[0].toInt (), parts[1].toInt ());
    } else if (ok) {
	QMessageBox::warning (this, "Add solid layer", "write the size like 512x512");
    }
}

void EditorWindow::askText () {
    bool ok = false;
    const QString text = QInputDialog::getText (this, "Add text", "Text", QLineEdit::Normal, "Hello", &ok);

    if (ok && !text.isEmpty ()) {
	addText (text);
    }
}

bool EditorWindow::exportPackage (const std::filesystem::path& file, QString* error) {
    namespace fs = std::filesystem;

    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return false;
    }

    std::map<std::string, std::vector<uint8_t>> entries;

    if (m_folder) {
	std::error_code failure;

	for (const auto& entry : fs::recursive_directory_iterator (*m_folder, failure)) {
	    if (!entry.is_regular_file ()) {
		continue;
	    }

	    const std::string name = entry.path ().lexically_relative (*m_folder).generic_string ();

	    if (name == "project.json" || name == "scene.json" || name.ends_with (".pkg")
		|| WallpaperEngine::Editor::isHiddenPath (name)) {
		continue;
	    }

	    const std::string bytes = readFile (entry.path ());

	    entries[name] = std::vector<uint8_t> (bytes.begin (), bytes.end ());
	}
    }

    const std::string scene = m_project->scene ().text ();

    entries["scene.json"] = std::vector<uint8_t> (scene.begin (), scene.end ());

    for (const auto& [name, bytes] : m_project->assetFiles ()) {
	if (name != "project.json" && name != "scene.json") {
	    entries[name] = bytes;
	}
    }

    std::vector<WallpaperEngine::Editor::PackedFile> packed;

    packed.reserve (entries.size ());
    for (auto& [name, bytes] : entries) {
	packed.push_back ({ name, std::move (bytes) });
    }

    const auto data = WallpaperEngine::Editor::writePackage (packed);

    if (!writeFile (file, data.data (), data.size ())) {
	if (error != nullptr) {
	    *error = "the package could not be written";
	}

	return false;
    }

    statusBar ()->showMessage ("exported " + QString::fromStdString (file.string ()), 5000);

    return true;
}

void EditorWindow::chooseExport () {
    const QString path = QFileDialog::getSaveFileName (this, "Export scene.pkg", "scene.pkg", "Packages (*.pkg)");

    if (path.isEmpty ()) {
	return;
    }

    QString error;

    if (!exportPackage (path.toStdString (), &error)) {
	QMessageBox::warning (this, "Export", error);
    }
}

void EditorWindow::selectObject (int id) {
    for (QTreeWidgetItemIterator it (m_objects); *it != nullptr; ++it) {
	if ((*it)->data (0, ID_ROLE).toInt () == id) {
	    m_objects->setCurrentItem (*it);

	    return;
	}
    }
}

void EditorWindow::formValue (const QString& key, const json& value) {
    // the lock itself is saved as the layer's `locktransforms` (taken out again when it is off, like the original's
    // default pruning)
    if (key == "locktransforms") {
	const json* object
	    = m_selected >= 0 && m_project != nullptr ? m_project->scene ().object (m_selected) : nullptr;

	if (value.is_boolean () && value.get<bool> ()) {
	    setPropertyValue (key, value);
	} else if (object != nullptr && object->contains ("locktransforms")) {
	    removeProperty ("locktransforms");
	}

	return;
    }

    // the boxes that are only in the file while they are on (the original prunes the default); a second spot light
    // with a projected texture is allowed and warned about, it counts as a plain one
    if (key == "castvolumetrics" || key == "usecookie") {
	if (m_form->locked ()) {
	    return;
	}

	if (!(value.is_boolean () && value.get<bool> ())) {
	    removeProperty (key);

	    return;
	}

	if (key == "usecookie" && m_project != nullptr) {
	    for (const auto& other : m_project->scene ().root ().value ("objects", json::array ())) {
		if (other.value ("id", -1) != m_selected && other.value ("usecookie", false)
		    && stringField (other, "light", std::string ()) == "lspot") {
		    QMessageBox::information (
			this, "Too many Spot Lights with Projected Textures",
			"Only 1 spot light with a projected texture can be used at the same time. Others will be "
			"reverted to normal lights automatically."
		    );
		    break;
		}
	    }

	    // the cones are one: the inner cone follows the outer (the original hides its slider)
	    const json* object = m_project->scene ().object (m_selected);

	    if (object != nullptr && object->contains ("outercone")
		&& object->value ("innercone", json ()) != (*object)["outercone"]) {
		setPropertyValue ("innercone", (*object)["outercone"]);
		setPropertyValue (key, value);
		m_project->scene ().joinLast ();

		return;
	    }
	}

	setPropertyValue (key, value);

	return;
    }

    if (key == "light" && value.is_string ()) {
	if (!m_form->locked ()) {
	    setLightType (QString::fromStdString (value.get<std::string> ()));
	}

	return;
    }

    if (!m_form->locked ()) {
	setPropertyValue (key, value);
    }
}

bool EditorWindow::setLightType (const QString& type) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("light")) {
	return false;
    }

    json changed;

    try {
	changed = WallpaperEngine::Editor::ObjectTemplates::changeLightType (
	    *object, type.toStdString (), sceneSize ().width (), scenePerspective ()
	);
    } catch (const std::exception&) {
	return false;
    }

    if (changed == *object) {
	return true;
    }

    WallpaperEngine::Editor::SceneDocument& scene = m_project->scene ();
    const json before = *object;
    bool first = true;
    const auto joined = [&first, &scene] {
	if (!first) {
	    scene.joinLast ();
	}

	first = false;
    };

    for (const auto& [key, value] : before.items ()) {
	if (!changed.contains (key)) {
	    scene.eraseProperty (m_selected, key);
	    joined ();
	}
    }

    for (const auto& [key, value] : changed.items ()) {
	if (!before.contains (key) || before[key] != value) {
	    scene.setProperty (m_selected, key, value);
	    joined ();
	}
    }

    rebuildObjects ();
    updateActions ();

    return true;
}

bool EditorWindow::setLightCookie (const QString& name) {
    if (name == "cookie/flashlight1") {
	return !m_project->scene ().object (m_selected)->contains ("cookie") || removeProperty ("cookie");
    }

    return setPropertyValue ("cookie", name.toStdString ());
}

bool EditorWindow::setPropertyValue (const QString& key, nlohmann::json value) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    if (key.startsWith (QString::fromStdString (INSTANCE_PREFIX))) {
	const json* object = m_project->scene ().object (m_selected);
	json overrides = object != nullptr ? instanceOverrides (*object) : json::object ();

	overrides[key.mid (static_cast<qsizetype> (INSTANCE_PREFIX.size ())).toStdString ()] = std::move (value);
	m_project->scene ().setProperty (m_selected, "instanceoverride", std::move (overrides));
	rebuildObjects ();
	updateActions ();

	return true;
    }

    m_project->scene ().setProperty (m_selected, key.toStdString (), std::move (value));
    rebuildObjects ();
    updateActions ();

    return true;
}

bool EditorWindow::setSceneValue (const QString& section, const QString& key, nlohmann::json value) {
    if (m_project == nullptr) {
	return false;
    }

    if (section == "general") {
	m_project->scene ().setGeneral (key.toStdString (), std::move (value));
    } else if (section == "camera") {
	m_project->scene ().setCamera (key.toStdString (), std::move (value));
    } else {
	return false;
    }

    rebuildObjects ();

    return true;
}

bool EditorWindow::removeProperty (const QString& key) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr || !object->contains (key.toStdString ()) || key == "id") {
	return false;
    }

    m_project->scene ().eraseProperty (m_selected, key.toStdString ());
    rebuildObjects ();

    return true;
}

std::vector<std::pair<std::string, json>> EditorWindow::commonProperties () {
    return { { "alpha", 1.0 },
	     { "angles", "0.00000 0.00000 0.00000" },
	     { "brightness", 1.0 },
	     { "color", "1.00000 1.00000 1.00000" },
	     { "colorBlendMode", 0 },
	     { "locktransforms", false },
	     { "origin", "0.00000 0.00000 0.00000" },
	     { "parallaxDepth", "1.00000 1.00000" },
	     { "scale", "1.00000 1.00000 1.00000" },
	     { "size", "100.00000 100.00000" },
	     { "visible", true } };
}

void EditorWindow::showPropertyMenu (const QPoint& where) {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr) {
	return;
    }

    QMenu menu (this);
    auto* add = menu.addMenu ("Add property");

    for (const auto& [key, value] : commonProperties ()) {
	if (!object->contains (key)) {
	    add->addAction (QString::fromStdString (key), this, [this, key, value] {
		setPropertyValue (QString::fromStdString (key), value);
	    });
	}
    }

    add->addSeparator ();
    add->addAction ("Other...", this, [this] {
	bool ok = false;
	const QString key = QInputDialog::getText (this, "Add property", "Key", QLineEdit::Normal, {}, &ok);

	if (ok && !key.trimmed ().isEmpty ()) {
	    setPropertyValue (key.trimmed (), "");
	}
    });

    if (auto* item = m_properties->itemAt (where)) {
	const QString key = item->data (0, KEY_ROLE).toString ();

	if (key != "id") {
	    menu.addAction ("Remove " + key, this, [this, key] { removeProperty (key); });
	}
    }

    menu.exec (m_properties->viewport ()->mapToGlobal (where));
}

bool EditorWindow::editProperty (const QString& key, const QString& text) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    json value = json::parse (text.toStdString (), nullptr, false);

    if (value.is_discarded ()) {
	value = text.toStdString ();
    }

    m_project->scene ().setProperty (m_selected, key.toStdString (), std::move (value));
    rebuildObjects ();
    updateActions ();

    return true;
}

std::optional<std::vector<uint8_t>> EditorWindow::diskFile (const std::string& path) const {
    if (!m_folder) {
	return std::nullopt;
    }

    return tryReadBytes (*m_folder / path);
}

std::optional<std::string> EditorWindow::currentText (const std::string& path) const {
    if (auto text = m_project->fileText (path)) {
	return text;
    }

    return m_folder ? tryReadText (*m_folder / path) : std::nullopt;
}

std::optional<std::vector<uint8_t>> EditorWindow::currentFile (const std::string& path) const {
    if (auto bytes = m_project->file (path)) {
	return bytes;
    }

    return diskFile (path);
}

bool EditorWindow::hasFile (const std::string& path) const {
    std::error_code error;

    return m_project->hasFile (path) || (m_folder && std::filesystem::is_regular_file (*m_folder / path, error));
}

void EditorWindow::editProjectFile (const std::string& path, std::vector<uint8_t> bytes, bool coalesce) {
    if (m_project == nullptr) {
	return;
    }

    hookFiles ();

    const bool merge
	= coalesce && m_lastFilePath == path && m_lastFileClock.isValid () && m_lastFileClock.elapsed () < 800;

    m_project->scene ().recordFile (path, currentFile (path), std::move (bytes), merge);
    m_lastFilePath = path;
    m_lastFileClock.restart ();
}

void EditorWindow::joinNewFiles (const std::vector<std::string>& known) {
    for (const std::string& path : m_project->filePaths ()) {
	if (std::find (known.begin (), known.end (), path) == known.end ()) {
	    recordCompanion (path, diskFile (path), *m_project->file (path));
	}
    }
}

void EditorWindow::addCompanionFile (const std::string& path, std::vector<uint8_t> bytes) {
    recordCompanion (path, currentFile (path), std::move (bytes));
}

void EditorWindow::recordCompanion (
    const std::string& path, std::optional<std::vector<uint8_t>> before, std::vector<uint8_t> bytes
) {
    hookFiles ();

    if (before == std::make_optional (bytes)) {
	m_project->addFile (path, std::move (bytes));

	return;
    }

    m_project->scene ().recordFile (path, std::move (before), std::move (bytes));
    m_project->scene ().joinLast ();
}

void EditorWindow::hookFiles () {
    m_project->scene ().setFileSink (
	[this] (const std::string& path, const WallpaperEngine::Editor::SceneDocument::FileBytes& bytes) {
	    if (bytes) {
		m_project->addFile (path, *bytes);
	    } else {
		m_project->removeFile (path);
	    }

	    m_texturePictures.clear ();
	}
    );
    m_project->scene ().setProjectSink ([this] (const std::string& key, const json& value) {
	m_project->setProjectValue (key, value);
    });
}

void EditorWindow::refreshFilePanes () {
    if (m_propertiesStack != nullptr && m_propertiesStack->currentWidget () == m_texturePanel
	&& !m_texturePath.isEmpty () && !showTexture (m_texturePath)) {
	m_propertiesStack->setCurrentWidget (m_form);
    }

    if (m_propertiesStack != nullptr && m_propertiesStack->currentWidget () == m_materialPanel
	&& !m_materialPath.isEmpty ()) {
	if (!showMaterial (m_materialPath)) {
	    m_propertiesStack->setCurrentWidget (m_form);
	}
    }

    fillAssets ();
}

void EditorWindow::undo () {
    if (m_project != nullptr && m_project->scene ().canUndo ()) {
	hookFiles ();
	m_project->scene ().undo ();
	m_lastFilePath.clear ();
	rebuildObjects ();
	refreshFilePanes ();
	schedulePreview ();
    }
}

void EditorWindow::redo () {
    if (m_project != nullptr && m_project->scene ().canRedo ()) {
	hookFiles ();
	m_project->scene ().redo ();
	m_lastFilePath.clear ();
	rebuildObjects ();
	refreshFilePanes ();
	schedulePreview ();
    }
}

// the eye and the red cross of the original's Layers rows: on the selected and the hovered row, an eye-slash stays on a
// hidden one
void EditorWindow::refreshRowIcons (QTreeWidgetItem* hovered) {
    for (QTreeWidgetItemIterator it (m_objects); *it != nullptr; ++it) {
	QTreeWidgetItem* row = *it;
	const bool active = row == m_objects->currentItem () || row == hovered;
	const QVariant shown = row->data (2, Qt::UserRole);

	if (!shown.isValid ()) {
	    row->setIcon (2, QIcon ());
	} else if (active || !shown.toBool ()) {
	    row->setIcon (2, Icons::icon (shown.toBool () ? "eye" : "eye-slash", Colours::accent, 14));
	} else {
	    row->setIcon (2, QIcon ());
	}

	// the cross removes the layer, so it is only on the selected row: a click on a hovered one would select and
	// remove it in one go
	row->setIcon (3, row == m_objects->currentItem () ? Icons::removeBadge (16) : QIcon ());
    }
}

// a key of the wrong kind in a project makes the JSON library throw: an exception cannot cross the Qt frames between a
// signal and this slot (the process ends), so it stops here
void EditorWindow::rebuildObjects () {
    try {
	rebuildObjectsNow ();
    } catch (const std::exception& failure) {
	m_rebuildFailed = true;
	reportFailure (failure.what ());
    }
}

void EditorWindow::rebuildObjectsNow () {
    if (m_flyProject != m_project.get ()) {
	m_flyProject = m_project.get ();
	m_flyOffset = {};
	m_preview->setViewOffset ({});
    }

    if (m_viewport != nullptr) {
	m_viewport->setFlyMode (scenePerspective ());
    }

    const int keep = m_selected;

    if (m_viewport != nullptr && m_viewport->showsStats ()) {
	updateStatsRows ();
    }

    m_rebuilding = true;
    m_objects->clear ();

    if (m_project != nullptr) {
	const json& objects = m_project->scene ().root ().at ("objects");
	std::map<int, QTreeWidgetItem*> rows;
	std::map<int, int> parents;

	for (const auto& object : objects) {
	    auto* item = new QTreeWidgetItem;
	    const int id = intField (object, "id", -1);

	    // a layer without a name shows what it is, as the original's list does (Camera, Text Layer, Light)
	    const std::string name = stringField (object, "name", "");

	    item->setText (
		0,
		name.empty () ? (object.contains ("camera")      ? "Camera"
				     : object.contains ("light") ? "Light"
				     : object.contains ("text")  ? "Text Layer"
				     : object.contains ("sound") ? "Sound"
								 : "(no name)")
			      : QString::fromStdString (name)
	    );

	    item->setToolTip (0, kindOf (object));
	    item->setIcon (0, layerIcon (object, id == keep));
	    item->setText (1, QString::number (id));
	    item->setData (0, ID_ROLE, id);

	    const auto visible = object.find ("visible");

	    if (visible == object.end () || visible->is_boolean ()) {
		const bool shown = visible == object.end () || visible->get<bool> ();

		item->setData (2, Qt::UserRole, shown);
	    } else {
		item->setText (2, "bound");
	    }

	    rows[id] = item;
	    parents[id] = intField (object, "parent", -1);
	}

	// a layer with a parent hangs under it (as in the original's list); a parent that is missing or loops back
	// leaves it at the top
	for (const auto& object : objects) {
	    const int id = intField (object, "id", -1);
	    QTreeWidgetItem* item = rows[id];
	    int up = parents[id];
	    bool loops = false;

	    for (int steps = 0; up >= 0 && steps < 64; steps++) {
		if (up == id) {
		    loops = true;

		    break;
		}

		up = rows.count (up) > 0 ? parents[up] : -1;
	    }

	    if (parents[id] >= 0 && parents[id] != id && rows.count (parents[id]) > 0 && !loops) {
		rows[parents[id]]->addChild (item);
	    } else {
		m_objects->addTopLevelItem (item);
	    }
	}

	m_objects->expandAll ();

	if (rows.count (keep) > 0) {
	    m_objects->setCurrentItem (rows[keep]);
	}
    }

    m_rebuilding = false;

    if (m_objects->currentItem () == nullptr) {
	m_selected = -1;
    }

    refreshRowIcons (nullptr);

    rebuildProperties ();
    rebuildSceneSettings ();
    rebuildEffectSettings ();

    if (!m_video) {
	fillFiles ();
	refreshUserProperties ();
    }

    updateActions ();
    schedulePreview ();
}

bool EditorWindow::setEffectConstant (int effectId, int pass, const QString& key, json value) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr || !object->contains ("effects")) {
	return false;
    }

    json effects = (*object)["effects"];

    for (auto& effect : effects) {
	if (intField (effect, "id", -1) != effectId || !effect.contains ("passes") || pass < 0
	    || static_cast<size_t> (pass) >= effect["passes"].size ()) {
	    continue;
	}

	json& target = effect["passes"][static_cast<size_t> (pass)];
	const std::string name = key.toStdString ();

	if (value.is_null ()) {
	    if (target.contains ("constantshadervalues")) {
		target["constantshadervalues"].erase (name);

		if (target["constantshadervalues"].empty ()) {
		    target.erase ("constantshadervalues");
		}
	    }
	} else {
	    if (value.is_number () && m_assets.size () > 0) {
		const std::string file = stringField (effect, "file", std::string ());
		const size_t from = file.find ('/');
		const size_t to = file.find ('/', from + 1);

		if (from != std::string::npos && to != std::string::npos) {
		    for (const auto& constant : WallpaperEngine::Editor::EffectPackager::constants (
			     m_assets.toStdString (), file.substr (from + 1, to - from - 1)
			 )) {
			if (constant.key == name && constant.hasRange) {
			    value = std::clamp (value.get<double> (), constant.minimum, constant.maximum);
			}
		    }
		}
	    }

	    target["constantshadervalues"][name] = std::move (value);
	}

	m_project->scene ().setProperty (m_selected, "effects", std::move (effects));
	rebuildObjects ();

	return true;
    }

    return false;
}

bool EditorWindow::setEffectTexture (int effectId, int pass, size_t slot, const QString& texture) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("effects")) {
	return false;
    }

    json effects = (*object)["effects"];

    for (auto& effect : effects) {
	if (intField (effect, "id", -1) != effectId || !effect.contains ("passes") || pass < 0
	    || static_cast<size_t> (pass) >= effect["passes"].size ()) {
	    continue;
	}

	json& target = effect["passes"][static_cast<size_t> (pass)];
	json textures
	    = target.contains ("textures") && target["textures"].is_array () ? target["textures"] : json::array ();

	while (textures.size () <= slot) {
	    textures.push_back (nullptr);
	}

	textures[slot] = texture.isEmpty () ? json (nullptr) : json (texture.toStdString ());

	while (!textures.empty () && textures.back ().is_null ()) {
	    textures.erase (textures.size () - 1);
	}

	if (textures.empty ()) {
	    target.erase ("textures");
	} else {
	    target["textures"] = textures;
	}

	m_project->scene ().setProperty (m_selected, "effects", std::move (effects));
	rebuildObjects ();
	schedulePreview ();

	return true;
    }

    return false;
}

// the mask of an effect slot as the library's scenes have it: `masks/<effect>_mask_<40 hex digits>`, 1024 x 1024
// RGBA8888 without mipmaps, clamped; painting the same slot again replaces its file
bool EditorWindow::saveEffectMask (int effectId, int pass, size_t slot, const QString& mode, const QImage& mask) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || mask.isNull () || !object->contains ("effects")) {
	return false;
    }

    std::string effectName;
    std::string name;

    for (const auto& effect : (*object)["effects"]) {
	if (intField (effect, "id", -1) != effectId) {
	    continue;
	}

	const std::string file = stringField (effect, "file", std::string ());
	const size_t from = file.find ('/');
	const size_t to = from == std::string::npos ? from : file.find ('/', from + 1);

	effectName = to == std::string::npos ? std::string ("effect") : file.substr (from + 1, to - from - 1);

	if (pass >= 0 && static_cast<size_t> (pass) < effect.value ("passes", json::array ()).size ()) {
	    const json& textures = effect["passes"][static_cast<size_t> (pass)].value ("textures", json::array ());

	    if (textures.is_array () && slot < textures.size () && textures[slot].is_string ()
		&& textures[slot].get<std::string> ().starts_with ("masks/")) {
		name = textures[slot].get<std::string> ();
	    }
	}
    }

    if (effectName.empty ()) {
	return false;
    }

    if (name.empty ()) {
	QString digits;

	while (digits.size () < 40) {
	    digits += QString::number (QRandomGenerator::global ()->generate (), 16).rightJustified (8, '0');
	}

	name = "masks/" + effectName + "_mask_" + digits.left (40).toStdString ();
    }

    const int size = WallpaperEngine::Editor::EffectPackager::MASK_TEXTURE_SIZE;
    QImage picture = mask.convertToFormat (QImage::Format_RGBA8888);

    if (picture.width () != size || picture.height () != size) {
	picture = picture.scaled (size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    WallpaperEngine::Editor::TextureImage image = textureFromImage (picture);

    if (mode == "opacitymask" || mode == "depth") {
	for (size_t i = 0; i + 3 < image.rgba.size (); i += 4) {
	    image.rgba[i + 1] = image.rgba[i + 2] = image.rgba[i];
	    image.rgba[i + 3] = 255;
	}
    }

    WallpaperEngine::Editor::TextureOptions options;

    options.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
    options.mipmaps = false;
    options.clampUvs = true;
    editProjectFile ("materials/" + name + ".tex", WallpaperEngine::Editor::compileTexture (image, options));
    m_texturePictures.erase (QString::fromStdString (name));

    return setEffectTexture (effectId, pass, slot, QString::fromStdString (name));
}

bool EditorWindow::paintEffectMask (int effectId, int pass, size_t slot, const QString& mode) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("effects")) {
	return false;
    }

    QImage mask;
    QImage picture;
    const QString layerPicture = layerTextureName (m_selected);

    if (!layerPicture.isEmpty ()) {
	picture = texturePixmap (layerPicture).toImage ();
    }

    for (const auto& effect : (*object)["effects"]) {
	if (intField (effect, "id", -1) != effectId || pass < 0
	    || static_cast<size_t> (pass) >= effect.value ("passes", json::array ()).size ()) {
	    continue;
	}

	const json& textures = effect["passes"][static_cast<size_t> (pass)].value ("textures", json::array ());

	if (textures.is_array () && slot < textures.size () && textures[slot].is_string ()) {
	    mask = texturePixmap (QString::fromStdString (textures[slot].get<std::string> ())).toImage ();
	}
    }

    const MaskPaintDialog::Kind kind = mode == "flowmask" ? MaskPaintDialog::Kind::Flow
	: mode == "rgbmask"                               ? MaskPaintDialog::Kind::Colour
							  : MaskPaintDialog::Kind::Grey;
    const int target = m_selected;

    if (paintOverPreview (
	    std::make_unique<MaskPaintDialog> (picture, mask, kind, 512, this, true), target,
	    [this, effectId, pass, slot, mode] (const QImage& painted) {
		saveEffectMask (effectId, pass, slot, mode, painted);
	    }
	)) {
	return true;
    }

    MaskPaintDialog dialog (picture, mask, kind, 512, this);

    if (dialog.exec () != QDialog::Accepted) {
	return false;
    }

    return saveEffectMask (effectId, pass, slot, mode, dialog.mask ());
}

bool EditorWindow::paintOverPreview (
    std::unique_ptr<MaskPaintDialog> painter, int layerId, std::function<void (const QImage&)> save
) {
    const json* layer = m_project != nullptr && layerId >= 0 ? m_project->scene ().object (layerId) : nullptr;

    if (m_painter != nullptr || layer == nullptr || !m_viewport->hasImage () || !isVisible ()) {
	return false;
    }

    const auto box = boundsOf (*layer);

    if (!box) {
	return false;
    }

    m_painter = std::move (painter);
    m_paintSave = std::move (save);

    ViewportWidget::PaintView view;

    view.box = *box;
    view.angle = angleOf (*layer);
    view.coloured = m_painter->coloured ();

    auto refresh = [this, view] () mutable {
	if (m_painter == nullptr) {
	    return;
	}

	view.mask = m_painter->mask ();
	view.showMask = m_painter->showsMask ();
	view.opacity = m_painter->maskOpacity ();
	m_viewport->setPaintView (view);
    };
    const auto toMask = [this] (QPointF fraction) {
	return QPointF (fraction.x () * m_painter->mask ().width (), fraction.y () * m_painter->mask ().height ());
    };

    connect (m_painter.get (), &MaskPaintDialog::changed, this, refresh);
    connect (m_painter.get (), &QDialog::finished, this, [this] (int result) {
	endPaintOverPreview (result == QDialog::Accepted);
    });
    connect (
	m_viewport, &ViewportWidget::paintPressed, this,
	[this, toMask] (QPointF fraction, Qt::KeyboardModifiers keys, QPointF at) {
	    if (m_painter != nullptr) {
		m_painter->setScreenScale (m_viewport->maskScale ());
		m_painter->strokeBegin (toMask (fraction), keys, at);
	    }
	}
    );
    connect (
	m_viewport, &ViewportWidget::paintMoved, this,
	[this, toMask] (QPointF fraction, Qt::KeyboardModifiers keys, QPointF at) {
	    if (m_painter != nullptr) {
		m_painter->strokeMove (toMask (fraction), keys, at);
	    }
	}
    );
    connect (m_viewport, &ViewportWidget::paintReleased, this, [this] {
	if (m_painter != nullptr) {
	    m_painter->strokeEnd ();
	}
    });

    m_tabsBeforePaint.clear ();
    m_tabBeforePaint = m_leftTabs->currentIndex ();

    for (int tab = 0; tab < m_leftTabs->count (); tab++) {
	m_tabsBeforePaint.push_back (m_leftTabs->isTabVisible (tab));
	m_leftTabs->setTabVisible (tab, false);
    }

    m_brushTab = m_leftTabs->addTab (m_painter->panel (), "Brush");
    m_leftTabs->setCurrentIndex (m_brushTab);
    menuBar ()->setEnabled (false);

    for (QToolBar* bar : findChildren<QToolBar*> ()) {
	bar->setEnabled (false);
    }

    m_viewport->setPaintBrushSource ([this] {
	return m_painter != nullptr ? static_cast<double> (m_painter->brushSize ()) : 40.0;
    });
    m_viewport->setFocus ();
    refresh ();

    return true;
}

void EditorWindow::endPaintOverPreview (bool accepted) {
    if (m_painter == nullptr) {
	return;
    }

    std::unique_ptr<MaskPaintDialog> painter = std::move (m_painter);
    const auto save = std::move (m_paintSave);
    const QImage painted = painter->mask ();

    disconnect (painter.get (), nullptr, this, nullptr);
    disconnect (m_viewport, &ViewportWidget::paintPressed, nullptr, nullptr);
    disconnect (m_viewport, &ViewportWidget::paintMoved, nullptr, nullptr);
    disconnect (m_viewport, &ViewportWidget::paintReleased, nullptr, nullptr);
    m_viewport->setPaintView (std::nullopt);
    m_viewport->setPaintBrushSource ({});

    if (QWidget* panel = painter->panel ()) {
	m_leftTabs->removeTab (m_leftTabs->indexOf (panel));
	panel->setParent (nullptr);
	panel->deleteLater ();
    }

    for (int tab = 0; tab < m_leftTabs->count () && tab < static_cast<int> (m_tabsBeforePaint.size ()); tab++) {
	m_leftTabs->setTabVisible (tab, m_tabsBeforePaint[static_cast<size_t> (tab)]);
    }

    m_leftTabs->setCurrentIndex (m_tabBeforePaint);
    menuBar ()->setEnabled (true);

    for (QToolBar* bar : findChildren<QToolBar*> ()) {
	bar->setEnabled (true);
    }

    painter.release ()->deleteLater ();

    if (accepted && save) {
	save (painted);
    }
}

void EditorWindow::rebuildEffectSettings () {
    m_effectSettings->clear ();

    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr || !object->contains ("effects") || m_assets.isEmpty ()) {
	return;
    }

    for (const auto& effect : (*object)["effects"]) {
	const std::string file = stringField (effect, "file", std::string ());
	const size_t from = file.find ('/');
	const size_t to = from == std::string::npos ? from : file.find ('/', from + 1);
	auto* parent = new QTreeWidgetItem (m_effectSettings);

	parent->setText (0, QString::fromStdString (stringField (effect, "name", file)));
	parent->setExpanded (true);

	if (to == std::string::npos) {
	    continue;
	}

	for (const auto& constant : WallpaperEngine::Editor::EffectPackager::constants (
		 m_assets.toStdString (), file.substr (from + 1, to - from - 1)
	     )) {
	    const json& passes = effect.value ("passes", json::array ());

	    if (constant.pass >= passes.size ()) {
		continue;
	    }

	    const json& values = passes[constant.pass].value ("constantshadervalues", json::object ());
	    const bool set = values.contains (constant.key);
	    json shown = set ? values[constant.key] : constant.defaultValue;

	    if (shown.is_object () && shown.contains ("value")) {
		shown = shown["value"];
	    }

	    auto* item = new QTreeWidgetItem (parent);

	    item->setText (0, QString::fromStdString (constant.key));
	    item->setText (1, QString::fromStdString (shown.dump ()) + (set ? "" : "  (default)"));
	    item->setData (0, KEY_ROLE, QString::fromStdString (constant.key));
	    item->setData (0, EFFECT_ROLE, intField (effect, "id", -1));
	    item->setData (0, PASS_ROLE, static_cast<int> (constant.pass));
	    item->setData (1, Qt::UserRole, QString::fromStdString (shown.dump ()));
	}

	const json locale = assetLocale (m_assets);

	for (const auto& slot : WallpaperEngine::Editor::EffectPackager::maskSlots (
		 m_assets.toStdString (), file.substr (from + 1, to - from - 1)
	     )) {
	    const json& passes = effect.value ("passes", json::array ());

	    if (slot.pass >= passes.size ()) {
		continue;
	    }

	    const json& textures = passes[slot.pass].value ("textures", json::array ());
	    const std::string painted
		= textures.is_array () && slot.slot < textures.size () && textures[slot.slot].is_string ()
		? textures[slot.slot].get<std::string> ()
		: std::string ();
	    auto* item = new QTreeWidgetItem (parent);

	    item->setText (
		0, localised (locale, slot.label, QString::fromStdString (slot.label.empty () ? slot.mode : slot.label))
	    );
	    item->setText (
		1,
		painted.empty ()
		    ? QString (
			  "(" + QString::fromStdString (slot.defaultTexture.empty () ? "none" : slot.defaultTexture)
			  + ")  double click to paint"
		      )
		    : QString::fromStdString (painted)
	    );
	    item->setData (0, EFFECT_ROLE, intField (effect, "id", -1));
	    item->setData (0, PASS_ROLE, static_cast<int> (slot.pass));
	    item->setData (0, MASK_SLOT_ROLE, static_cast<int> (slot.slot));
	    item->setData (0, MASK_MODE_ROLE, QString::fromStdString (slot.mode));
	}
    }

    m_effectSettings->resizeColumnToContents (0);
}

void EditorWindow::rebuildSceneSettings () {
    m_sceneSettings->clear ();

    if (m_project == nullptr) {
	m_sceneForm->setObject (-1, nullptr, m_sceneSettings);

	return;
    }

    for (const char* section : { "general", "camera" }) {
	const json& values = m_project->scene ().root ().value (section, json::object ());

	for (const auto& [key, value] : values.items ()) {
	    auto* item = new QTreeWidgetItem (m_sceneSettings);

	    item->setText (0, QString (section) + "." + QString::fromStdString (key));
	    item->setText (1, QString::fromStdString (value.dump ()));
	    item->setData (0, KEY_ROLE, QString::fromStdString (key));
	    item->setData (0, SECTION_ROLE, QString (section));
	}
    }

    m_sceneSettings->resizeColumnToContents (0);
    m_sceneForm->setScene (m_project->scene ().root (), m_sceneSettings);
}

// a key of the wrong kind in a project makes the JSON library throw: an exception cannot cross the Qt frames between a
// signal and this slot (the process ends), so it stops here
void EditorWindow::rebuildProperties () {
    try {
	rebuildPropertiesNow ();
    } catch (const std::exception& failure) {
	m_rebuildFailed = true;
	reportFailure (failure.what ());
    }
}

namespace {
    using TextReader = std::function<std::string (const std::string&)>;

    struct ConnectionContext {
	int imageEmitters = 0;
	int collisionModels = 0;
	std::vector<std::pair<int, QString>> candidates;
	std::vector<std::pair<int, QString>> puppets;
    };

    int countNamed (const json& file, const char* list, const char* name) {
	int count = 0;

	if (file.is_object () && file.contains (list) && file[list].is_array ()) {
	    for (const auto& entry : file[list]) {
		count += entry.is_object () && entry.value ("name", std::string ()) == name ? 1 : 0;
	    }
	}

	return count;
    }

    ConnectionContext connectionContextOf (const json& scene, const json& object, const TextReader& read) {
	ConnectionContext context;

	if (!hasString (object, "particle")) {
	    return context;
	}

	const json file = json::parse (read (object["particle"].get<std::string> ()), nullptr, false, true);

	context.imageEmitters = countNamed (file, "emitter", "layerimage");
	context.collisionModels = countNamed (file, "operator", "collisionmodel");

	for (const auto& other : scene.value ("objects", json::array ())) {
	    // the original's layer image emitter reads an image, a text or a puppet layer
	    if (!((other.contains ("image") || other.contains ("text")) && other.contains ("id")
		  && other["id"].is_number_integer ())) {
		continue;
	    }

	    const std::string name = stringField (other, "name", std::string ());

	    context.candidates.emplace_back (
		other["id"].get<int> (),
		name.empty () ? QString (other.contains ("text") ? "Text Layer" : "Image Layer")
			      : QString::fromStdString (name)
	    );

	    if (hasString (other, "image")) {
		const json model = json::parse (read (other["image"].get<std::string> ()), nullptr, false, true);

		if (model.is_object () && model.contains ("puppet")) {
		    context.puppets.emplace_back (other["id"].get<int> (), context.candidates.back ().second);
		}
	    }
	}

	return context;
    }

    QStringList fontChoices (
	const WallpaperEngine::Editor::ProjectBuilder& project, const std::optional<std::filesystem::path>& folder,
	const QString& assets
    ) {
	QStringList fonts;
	std::set<std::string> found;

	for (const std::string& path : project.filePaths ()) {
	    found.insert (path);
	}

	if (folder) {
	    std::error_code failure;

	    for (const auto& entry : std::filesystem::directory_iterator (*folder / "fonts", failure)) {
		found.insert ("fonts/" + entry.path ().filename ().string ());
	    }
	}

	if (!assets.isEmpty ()) {
	    for (const QFileInfo& entry :
		 QDir (assets + "/fonts").entryInfoList ({ "*.ttf", "*.otf" }, QDir::Files, QDir::Name)) {
		found.insert ("fonts/" + entry.fileName ().toStdString ());
	    }
	}

	for (const std::string& path : found) {
	    const QString text = QString::fromStdString (path);

	    if (text.startsWith ("fonts/")
		&& (text.endsWith (".ttf", Qt::CaseInsensitive) || text.endsWith (".otf", Qt::CaseInsensitive))) {
		fonts << text;
	    }
	}

	return fonts;
    }

    std::vector<QString> cameraPathNamesOf (const json& object, const TextReader& read) {
	std::vector<QString> pathNames;

	if (object.contains ("camera") && hasString (object, "path")) {
	    const json file = json::parse (read (object["path"].get<std::string> ()), nullptr, false, true);

	    if (file.is_object () && file.contains ("paths") && file["paths"].is_array ()) {
		for (const auto& path : file["paths"]) {
		    pathNames.push_back (QString::fromStdString (stringField (path, "name", std::string ("Path"))));
		}
	    }
	}

	return pathNames;
    }
}

void EditorWindow::rebuildPropertiesNow () {
    m_properties->clear ();
    updateSelectionOutline ();

    if (m_project == nullptr || m_selected < 0) {
	m_form->setObject (-1, nullptr, m_properties);

	return;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr) {
	return;
    }

    for (const auto& [key, value] : object->items ()) {
	auto* item = new QTreeWidgetItem (m_properties);

	item->setText (0, QString::fromStdString (key));
	item->setText (1, QString::fromStdString (value.dump ()));
	item->setData (0, KEY_ROLE, QString::fromStdString (key));
    }

    m_properties->resizeColumnToContents (0);

    const TextReader read = [this] (const std::string& path) { return projectText (path); };
    const ConnectionContext connections = connectionContextOf (m_project->scene ().root (), *object, read);

    m_form->setFontChoices (fontChoices (*m_project, m_folder, m_assets));
    m_form->setConnectionContext (
	connections.imageEmitters, connections.candidates,
	[this] (const QString& name) { return texturePixmap (name); }, connections.collisionModels, connections.puppets
    );
    m_form->setCameraPathNames (cameraPathNamesOf (*object, read));
    m_form->setPerspective (scenePerspective ());
    m_form->setObject (m_selected, object, m_properties);
}

bool EditorWindow::setEmitterConnection (int index, int layerId) {
    return setLayerConnection ("emitterimage", index, layerId);
}

bool EditorWindow::setCollisionConnection (int index, int layerId) {
    return setLayerConnection ("collisionmodel", index, layerId);
}

bool EditorWindow::setLayerConnection (const std::string& type, int index, int layerId) {
    const json* object = m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;

    if (object == nullptr) {
	return false;
    }

    json records = object->contains ("dependencies") && (*object)["dependencies"].is_array ()
	? (*object)["dependencies"]
	: json::array ();
    json kept = json::array ();

    for (const auto& record : records) {
	if (!(record.is_object () && record.value ("type", std::string ()) == type
	      && record.value ("index", -1) == index)) {
	    kept.push_back (record);
	}
    }

    if (layerId >= 0) {
	kept.push_back ({ { "id", layerId }, { "index", index }, { "type", type } });
    }

    if (kept.empty ()) {
	return removeProperty ("dependencies");
    }

    return setPropertyValue ("dependencies", kept);
}

void EditorWindow::bindUserProperty (const QString& key) {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr || !object->contains (key.toStdString ())) {
	return;
    }

    bool ok = false;
    QStringList known;

    const json existing = userProperties ();

    for (const auto& [property, entry] : existing.items ()) {
	known << QString::fromStdString (property);
    }

    const QString name
	= (known.isEmpty ()
	       ? QInputDialog::getText (
		     this, "Bind User Property", "Name of the user property", QLineEdit::Normal, key.toLower (), &ok
		 )
	       : QInputDialog::getItem (this, "Bind User Property", "User property", known, 0, true, &ok))
	      .trimmed ();

    if (!ok || name.isEmpty ()) {
	return;
    }

    json current = (*object)[key.toStdString ()];

    if (current.is_object () && current.contains ("value")) {
	current = current["value"];
    }

    setPropertyValue (key, json { { "user", name.toStdString () }, { "value", current } });
}

// the script a new binding starts with: the original's template, typed after the property's value
QString EditorWindow::scriptTemplate (const QString& key, const json& value) {
    QString type = "Vec3";

    if (value.is_boolean ()) {
	type = "boolean";
    } else if (value.is_number ()) {
	type = "number";
    } else if (value.is_string ()) {
	const auto vector = PropertyEditors::parseVector (value.get<std::string> ());

	type = vector && vector->size () == 2 ? "Vec2"
	    : vector && vector->size () == 4  ? "Vec4"
	    : vector                          ? "Vec3"
					      : "string";
    }

    return QString (
	       "'use strict';\n\n/**\n * @param {%1} value - for property '%2'\n * @return {%1} - update current "
	       "property value\n */\nexport function update(value) {\n\n\treturn value;\n}\n"
    )
	.arg (type, key);
}

bool EditorWindow::setPropertyScript (int id, const QString& key, const QString& source) {
    if (m_project == nullptr) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr || !object->contains (key.toStdString ())) {
	return false;
    }

    json current = (*object)[key.toStdString ()];
    json wrapped = current.is_object () ? current : json { { "value", current } };

    if (source.trimmed ().isEmpty ()) {
	wrapped.erase ("script");
	wrapped.erase ("scriptproperties");
    } else {
	wrapped["script"] = source.toStdString ();

	if (!wrapped.contains ("scriptproperties")) {
	    wrapped["scriptproperties"] = json::object ();
	}
    }

    const json result = wrapped.size () == 1 && wrapped.contains ("value") ? wrapped["value"] : wrapped;

    m_project->scene ().setProperty (id, key.toStdString (), result);
    rebuildObjects ();
    updateActions ();

    return true;
}

bool EditorWindow::setPropertyAnimation (int id, const QString& key, const json& animation) {
    if (m_project == nullptr) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr || !object->contains (key.toStdString ())) {
	return false;
    }

    const json current = (*object)[key.toStdString ()];
    json wrapped = current.is_object () ? current : json { { "value", current } };

    if (animation.is_null ()) {
	wrapped.erase ("animation");
    } else {
	wrapped["animation"] = animation;
    }

    const json result = wrapped.size () == 1 && wrapped.contains ("value") ? wrapped["value"] : wrapped;

    m_project->scene ().setProperty (id, key.toStdString (), result);
    rebuildObjects ();
    updateActions ();

    return true;
}

void EditorWindow::bindAnimation (const QString& key) {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr || !object->contains (key.toStdString ())) {
	return;
    }

    const json& current = (*object)[key.toStdString ()];
    const json plain = current.is_object () && current.contains ("value") ? current["value"] : current;

    if (TimelineDialog::componentsOf (plain) == 0) {
	QMessageBox::information (
	    this, "Timeline Animation", "Only numbers and vectors (positions, scales, colours) can be animated."
	);

	return;
    }

    QString label = key;

    label[0] = label[0].toUpper ();

    const json existing = current.is_object () && current.contains ("animation") ? current["animation"] : json ();

    if (const auto made = TimelineDialog::ask (this, label, plain, existing)) {
	setPropertyAnimation (m_selected, key, *made);
    }
}

namespace {
    QString scriptTypeOf (const json& plain) {
	if (plain.is_boolean ()) {
	    return QString ("Boolean");
	}

	if (plain.is_number ()) {
	    return QString ("Number");
	}

	if (plain.is_string ()) {
	    const auto vector = PropertyEditors::parseVector (plain.get<std::string> ());

	    return vector && vector->size () == 2 ? QString ("Vec2")
		: vector && vector->size () == 4  ? QString ("Vec4")
		: vector                          ? QString ("Vec3")
						  : QString ("String");
	}

	return QString ("Vec3");
    }

    void checkScriptSyntax (QPlainTextEdit* edit, QLabel* result) {
	const QString program = QStandardPaths::findExecutable ("node");

	if (program.isEmpty ()) {
	    result->setText ("Node.js was not found, the script cannot be checked here.");

	    return;
	}

	QTemporaryDir folder;
	QFile file (folder.filePath ("script.mjs"));

	if (!folder.isValid () || !file.open (QIODevice::WriteOnly)) {
	    result->setText ("The script could not be written for the check.");

	    return;
	}

	file.write (edit->toPlainText ().toUtf8 ());
	file.close ();

	QProcess check;

	check.start (program, { "--check", file.fileName () });

	if (!check.waitForFinished (8000)) {
	    check.kill ();
	    result->setText ("The check took too long.");

	    return;
	}

	if (check.exitCode () == 0) {
	    result->setStyleSheet ("color: #3fb97f;");
	    result->setText ("Compiled without errors.");
	} else {
	    result->setStyleSheet ("color: #e5575a;");
	    result->setText (
		QString::fromUtf8 (check.readAllStandardError ())
		    .section ('\n', 0, 4)
		    .replace (file.fileName (), "script")
	    );
	}
    }

    void addScriptWorkshopMenu (
	EditorWindow& window, QDialog& dialog, QDialogButtonBox* buttons, QPlainTextEdit* edit,
	const QString& scriptType
    ) {
	auto* workshop = buttons->addButton ("Workshop", QDialogButtonBox::ActionRole);
	auto* workshopMenu = new QMenu (workshop);

	workshopMenu->addAction ("Browse Scripts on Workshop", &dialog, [&window] {
	    window.browseWorkshopAssets ("script");
	});

	auto* replace = workshopMenu->addMenu ("Replace with an installed script");
	const auto packs = window.assetPacks ();
	int scripts = 0;

	for (const auto& pack : packs) {
	    if (pack.kind == "script") {
		scripts++;
		replace->addAction (
		    QString::fromStdString (pack.title), &dialog,
		    [edit, text = QString::fromStdString (pack.script)] { edit->setPlainText (text); }
		);
	    }
	}

	if (scripts == 0) {
	    replace->addAction ("Empty - subscribe to scripts on Workshop")->setEnabled (false);
	}

	if (Editor::EditorWindow::assetCreationOn ()) {
	    workshopMenu->addSeparator ();
	    workshopMenu->addAction ("Share Script on Workshop", &dialog, [&window, edit, scriptType] {
		window.shareScript (edit->toPlainText (), scriptType);
	    });
	}

	workshop->setMenu (workshopMenu);
    }
}

void EditorWindow::bindScript (const QString& key) {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);

    if (object == nullptr || !object->contains (key.toStdString ())) {
	return;
    }

    const json& current = (*object)[key.toStdString ()];
    const json plain = current.is_object () && current.contains ("value") ? current["value"] : current;
    QString source
	= hasString (current, "script") ? QString::fromStdString (current["script"].get<std::string> ()) : QString ();
    QDialog dialog (this);
    auto* layout = new QVBoxLayout (&dialog);
    auto* edit = new QPlainTextEdit (source.isEmpty () ? scriptTemplate (key, plain) : source);
    auto* buttons = okCancelBox (&dialog);
    QString label = key;

    label[0] = label[0].toUpper ();
    dialog.setWindowTitle ("Script - " + label);
    dialog.resize (900, 560);
    edit->setStyleSheet ("QPlainTextEdit { font-family: monospace; font-size: 13px; background-color: #1e1e1e; }");
    edit->setTabStopDistance (28);
    auto* compile = buttons->addButton ("Compile", QDialogButtonBox::ActionRole);
    auto* result = new QLabel;

    result->setWordWrap (true);
    layout->addWidget (edit, 1);
    layout->addWidget (result);
    layout->addWidget (buttons);

    addScriptWorkshopMenu (*this, dialog, buttons, edit, scriptTypeOf (plain));
    connect (compile, &QPushButton::clicked, &dialog, [edit, result] { checkScriptSyntax (edit, result); });

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    const QString text = edit->toPlainText ();

    setPropertyScript (m_selected, key, source.isEmpty () && text == scriptTemplate (key, plain) ? QString () : text);
}

void EditorWindow::updateActions () {
    const bool has = m_project != nullptr;

    m_undo->setEnabled (has && m_project->scene ().canUndo ());
    m_redo->setEnabled (has && m_project->scene ().canRedo ());
    const bool any = has || m_video.has_value ();

    m_save->setEnabled (any && m_folder.has_value ());
    m_detailsAction->setEnabled (has && !m_video.has_value ());
    m_applyAction->setEnabled (any);
    m_closeAction->setEnabled (any);
    m_templateAction->setVisible (
	has && m_project->project ().contains ("templateoptions")
	&& m_project->project ()["templateoptions"].is_array ()
    );
    setWindowTitle (
	any ? projectTitle () + (hasUnsavedChanges () ? " *" : "") + " - Wallpaper Editor"
	    : QString ("Wallpaper Editor")
    );
}

std::vector<std::filesystem::path> EditorWindow::recentProjects () {
    std::vector<std::filesystem::path> out;

    for (const QString& entry : editorSettings ().value ("recent").toStringList ()) {
	std::error_code error;

	if (std::filesystem::is_directory (entry.toStdString (), error)) {
	    out.emplace_back (entry.toStdString ());
	}
    }

    return out;
}

void EditorWindow::rememberProject (const std::filesystem::path& folder) {
    QSettings settings = editorSettings ();
    QStringList recent = settings.value ("recent").toStringList ();
    const QString entry = QString::fromStdString (folder.string ());

    recent.removeAll (entry);
    recent.prepend (entry);

    while (recent.size () > 10) {
	recent.removeLast ();
    }

    settings.setValue ("recent", recent);
}

void EditorWindow::fillRecentMenu () {
    m_recent->clear ();

    const auto recent = recentProjects ();

    for (const auto& folder : recent) {
	m_recent->addAction (
	    QString::fromStdString (folder.filename ().string ()) + "  -  "
		+ QString::fromStdString (folder.parent_path ().string ()),
	    this, [this, folder] {
		if (!maybeSave ()) {
		    return;
		}

		QString error;

		if (!openFolder (folder, &error)) {
		    QMessageBox::warning (this, "Open", error);
		}
	    }
	);
    }

    if (recent.empty ()) {
	m_recent->addAction ("(nothing yet)")->setEnabled (false);
    }
}

QString EditorWindow::projectTitle () const {
    if (m_video) {
	return QString::fromStdString (m_video->title);
    }

    if (m_project == nullptr) {
	return {};
    }

    return QString::fromStdString (stringField (
	m_project->project (), "title", m_folder ? m_folder->filename ().string () : std::string ("Untitled")
    ));
}

EditorWindow::Details EditorWindow::projectDetails () const {
    Details details;

    if (m_project == nullptr) {
	return details;
    }

    const json& project = m_project->project ();

    details.description = QString::fromStdString (stringField (project, "description", std::string ()));
    details.rating = QString::fromStdString (stringField (project, "contentrating", std::string ("Everyone")));

    if (project.contains ("tags") && project["tags"].is_array ()) {
	for (const json& tag : project["tags"]) {
	    if (tag.is_string ()) {
		details.tags << QString::fromStdString (tag.get<std::string> ());
	    }
	}
    }

    return details;
}

bool EditorWindow::setProjectDetails (const Details& details) {
    if (m_project == nullptr) {
	return false;
    }

    json tags = json::array ();

    for (const QString& tag : details.tags) {
	if (!tag.trimmed ().isEmpty () && !tag.contains (',')) {
	    tags.push_back (tag.trimmed ().toStdString ());
	}
    }

    const Details before = projectDetails ();
    const json& project = m_project->project ();

    if (details.description != before.description
	|| (!project.contains ("description") && !details.description.isEmpty ())) {
	m_project->setProjectValue ("description", details.description.toStdString ());
    }

    if (!project.contains ("tags") || tags != project["tags"]) {
	m_project->setProjectValue ("tags", tags);
    }

    if (details.rating != before.rating || !project.contains ("contentrating")) {
	m_project->setProjectValue ("contentrating", details.rating.toStdString ());
    }

    updateActions ();

    return true;
}

bool EditorWindow::setProjectTitle (const QString& title) {
    if (m_project == nullptr || title.trimmed ().isEmpty ()) {
	return false;
    }

    m_project->setProjectValue ("title", title.trimmed ().toStdString ());
    updateActions ();

    return true;
}

QColor EditorWindow::schemeColor () const {
    if (m_project != nullptr) {
	const json& project = m_project->project ();

	if (project.contains ("general") && project["general"].is_object ()
	    && project["general"].contains ("properties") && project["general"]["properties"].is_object ()
	    && project["general"]["properties"].contains ("schemecolor")
	    && project["general"]["properties"]["schemecolor"].is_object ()) {
	    const json& value = project["general"]["properties"]["schemecolor"].value ("value", json ());

	    if (value.is_string ()) {
		if (const auto parts = PropertyEditors::parseVector (value.get<std::string> ());
		    parts && parts->size () >= 3) {
		    return QColor::fromRgbF (
			std::clamp ((*parts)[0], 0.0, 1.0), std::clamp ((*parts)[1], 0.0, 1.0),
			std::clamp ((*parts)[2], 0.0, 1.0)
		    );
		}
	    }
	}
    }

    return QColor::fromRgbF (0.0, 0.0, 0.0);
}

bool EditorWindow::setSchemeColor (const QColor& colour) {
    if (m_project == nullptr) {
	return false;
    }

    json general = m_project->project ().contains ("general") && m_project->project ()["general"].is_object ()
	? m_project->project ()["general"]
	: json::object ();

    if (!general.contains ("properties") || !general["properties"].is_object ()) {
	general["properties"] = json::object ();
    }

    json entry = general["properties"].contains ("schemecolor") && general["properties"]["schemecolor"].is_object ()
	? general["properties"]["schemecolor"]
	: json::object ();

    entry["value"] = PropertyEditors::formatVector ({ colour.redF (), colour.greenF (), colour.blueF () });

    if (!entry.contains ("type")) {
	entry["type"] = "color";
    }

    if (!entry.contains ("text")) {
	entry["text"] = "ui_browse_properties_scheme_color";
    }

    if (!entry.contains ("order")) {
	entry["order"] = 0;
    }

    general["properties"]["schemecolor"] = entry;
    m_project->setProjectValue ("general", general);
    updateActions ();

    return true;
}

bool EditorWindow::setPreviewImage (const QImage& picture) {
    if (m_project == nullptr || !m_folder || picture.isNull ()) {
	return false;
    }

    const QString target = QString::fromStdString ((*m_folder / "preview.jpg").string ());

    if (!picture.scaledToWidth (std::min (picture.width (), 640), Qt::SmoothTransformation)
	     .convertToFormat (QImage::Format_RGB32)
	     .save (target, "JPEG", 90)) {
	return false;
    }

    m_project->setProjectValue ("preview", "preview.jpg");
    updateActions ();

    return true;
}

bool EditorWindow::setSceneResolution (int width, int height) {
    if (m_project == nullptr || width < 1 || height < 1) {
	return false;
    }

    if (sceneSize () == QSize (width, height)) {
	return true;
    }

    m_project->scene ().setGeneral ("orthogonalprojection", json { { "width", width }, { "height", height } });
    rebuildObjects ();
    schedulePreview ();

    return true;
}

bool EditorWindow::autosaveNow () {
    if (!m_autosave || !m_folder || !hasUnsavedChanges ()) {
	return false;
    }

    QString error;

    if (!save (&error)) {
	log ("autosave: " + error);

	return false;
    }

    statusBar ()->showMessage ("Project saved", 3000);

    return true;
}

bool EditorWindow::hasUnsavedChanges () const {
    return m_video ? m_videoDirty
		   : (m_project != nullptr && (m_project->scene ().modified () || m_project->projectChanged ()));
}

bool EditorWindow::maybeSave () {
    if (!hasUnsavedChanges ()) {
	return true;
    }

    const auto answer = QMessageBox::question (
	this, "Unsaved Changes",
	"You have unsaved changes in your project. Would you like to save or discard them now?",
	QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel
    );

    if (answer == QMessageBox::Cancel) {
	return false;
    }

    if (answer == QMessageBox::Save) {
	QString error;

	if (!save (&error)) {
	    QMessageBox::warning (this, "Save", error);

	    return false;
	}
    }

    return true;
}

bool EditorWindow::eventFilter (QObject* watched, QEvent* event) {
    if (m_objects != nullptr && watched == m_objects->viewport () && event->type () == QEvent::Leave) {
	refreshRowIcons (nullptr);
    }

    return QMainWindow::eventFilter (watched, event);
}

void EditorWindow::dragEnterEvent (QDragEnterEvent* event) {
    if (event->mimeData ()->hasUrls () && event->mimeData ()->urls ().size () == 1
	&& event->mimeData ()->urls ().front ().isLocalFile ()) {
	event->acceptProposedAction ();
    }
}

void EditorWindow::dropEvent (QDropEvent* event) {
    if (event->mimeData ()->hasUrls () && !event->mimeData ()->urls ().isEmpty ()) {
	const QString path = event->mimeData ()->urls ().front ().toLocalFile ();

	event->acceptProposedAction ();

	QTimer::singleShot (0, this, [this, path] { startFrom (path); });
    }
}

void EditorWindow::restoreLayout () {
    QSettings settings = editorSettings ();

    m_saveLayout = true;

    if (settings.contains ("layout/geometry")) {
	restoreGeometry (settings.value ("layout/geometry").toByteArray ());
    }

    const auto sizes = [&settings] (const char* key) {
	QList<int> out;

	for (const QVariant& value : settings.value (key).toList ()) {
	    out << value.toInt ();
	}

	return out;
    };

    if (const auto main = sizes ("layout/main"); main.size () == 3 && main[1] > 0) {
	m_mainSplit->setSizes (main);
    }

    if (const auto centre = sizes ("layout/centre"); centre.size () == 2 && centre[0] > 0) {
	m_centerSplit->setSizes (centre);
    }

    const QStringList closed = settings.value ("layout/closedTabs").toStringList ();

    for (int i = 0; i < m_bottomTabs->count (); i++) {
	if (closed.contains (m_bottomTabs->tabText (i))) {
	    m_bottomTabs->setTabVisible (i, false);
	}
    }
}

QStringList EditorWindow::savedLayouts () {
    QSettings settings = editorSettings ();

    settings.beginGroup ("layouts");

    return settings.childKeys ();
}

void EditorWindow::saveNamedLayout (const QString& name) {
    QVariantMap state;
    QVariantList main;
    QVariantList centre;
    QStringList closed;

    for (const int size : m_mainSplit->sizes ()) {
	main << size;
    }

    for (const int size : m_centerSplit->sizes ()) {
	centre << size;
    }

    for (int i = 0; i < m_bottomTabs->count (); i++) {
	if (!m_bottomTabs->isTabVisible (i)) {
	    closed << m_bottomTabs->tabText (i);
	}
    }

    state["main"] = main;
    state["centre"] = centre;
    state["closed"] = closed;
    QSettings settings = editorSettings ();

    settings.beginGroup ("layouts");
    settings.setValue (name, state);
}

bool EditorWindow::applyNamedLayout (const QString& name) {
    QSettings settings = editorSettings ();

    settings.beginGroup ("layouts");

    if (!settings.contains (name)) {
	return false;
    }

    const QVariantMap state = settings.value (name).toMap ();
    const auto sizes = [&state] (const char* key) {
	QList<int> out;

	for (const QVariant& value : state.value (key).toList ()) {
	    out << value.toInt ();
	}

	return out;
    };

    if (const auto main = sizes ("main"); main.size () == 3 && main[1] > 0) {
	m_mainSplit->setSizes (main);
    }

    if (const auto centre = sizes ("centre"); centre.size () == 2 && centre[0] > 0) {
	m_centerSplit->setSizes (centre);
    }

    const QStringList closed = state.value ("closed").toStringList ();

    for (int i = 0; i < m_bottomTabs->count (); i++) {
	m_bottomTabs->setTabVisible (i, !closed.contains (m_bottomTabs->tabText (i)));
    }

    return true;
}

void EditorWindow::setBottomTabVisible (int index, bool visible) { m_bottomTabs->setTabVisible (index, visible); }

bool EditorWindow::bottomTabVisible (int index) const { return m_bottomTabs->isTabVisible (index); }

void EditorWindow::setSplitterSizes (const QList<int>& main, const QList<int>& centre) {
    m_mainSplit->setSizes (main);
    m_centerSplit->setSizes (centre);
}

QList<int> EditorWindow::mainSplitterSizes () const { return m_mainSplit->sizes (); }

void EditorWindow::deleteNamedLayout (const QString& name) {
    QSettings settings = editorSettings ();

    settings.beginGroup ("layouts");
    settings.remove (name);
}

void EditorWindow::closeEvent (QCloseEvent* event) {
    if (maybeSave ()) {
	if (m_saveLayout) {
	    QSettings settings = editorSettings ();
	    QVariantList main;
	    QVariantList centre;
	    QStringList closed;

	    for (const int size : m_mainSplit->sizes ()) {
		main << size;
	    }

	    for (const int size : m_centerSplit->sizes ()) {
		centre << size;
	    }

	    for (int i = 0; i < m_bottomTabs->count (); i++) {
		if (!m_bottomTabs->isTabVisible (i)) {
		    closed << m_bottomTabs->tabText (i);
		}
	    }

	    settings.setValue ("layout/geometry", saveGeometry ());
	    // a simple layout (video, page) has its own sizes that would not suit a scene
	    if (!m_video) {
		settings.setValue ("layout/main", main);
		settings.setValue ("layout/centre", centre);
	    }

	    settings.setValue ("layout/closedTabs", closed);
	}

	event->accept ();
    } else {
	event->ignore ();
    }
}

void EditorWindow::setWorkspace (const std::filesystem::path& path) { m_workspace = path; }

void EditorWindow::addLibraryRoot (const std::filesystem::path& root) { m_extraLibraryRoots.push_back (root); }

std::vector<std::filesystem::path> EditorWindow::libraryRoots () const {
    std::vector<std::filesystem::path> roots = m_extraLibraryRoots;
    const QString fromEnvironment = qEnvironmentVariable ("LWE_WORKSHOP_DIR");

    for (const QString& part : fromEnvironment.split (':', Qt::SkipEmptyParts)) {
	roots.emplace_back (part.toStdString ());
    }

    try {
	for (auto& root : Steam::FileSystem::workshopContentDirectories (431960)) {
	    roots.push_back (std::move (root));
	}
    } catch (const std::exception&) { }

    std::vector<std::filesystem::path> unique;

    for (const auto& root : roots) {
	std::error_code error;

	if (std::filesystem::is_directory (root, error)
	    && std::find (unique.begin (), unique.end (), root) == unique.end ()) {
	    unique.push_back (root);
	}
    }

    return unique;
}

bool EditorWindow::newWallpaper (const QString& name, int width, int height, QString* error, bool scene3d) {
    leaveVideoMode ();
    if (name.trimmed ().isEmpty () || width < 16 || height < 16) {
	if (error != nullptr) {
	    *error = "a wallpaper needs a name and a size of at least 16 x 16";
	}

	return false;
    }

    try {
	std::filesystem::create_directories (m_workspace);

	const auto folder
	    = WallpaperEngine::Editor::WallpaperSource::newProjectPath (name.trimmed ().toStdString (), m_workspace);

	std::filesystem::create_directories (folder);
	m_project = std::make_unique<ProjectBuilder> (
	    scene3d ? ProjectBuilder::create3D (name.trimmed ().toStdString ())
		    : ProjectBuilder::create2D (name.trimmed ().toStdString (), width, height)
	);
	m_copiedFrom = nullptr;
	m_folder = folder;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    m_selected = -1;
    m_image = QImage ();
    m_previewValues.clear ();
    m_preview->setProperties ({});

    if (!save (error)) {
	return false;
    }

    rebuildObjects ();
    rememberProject (*m_folder);
    const QString where = QString::fromStdString (m_folder->string ());

    statusBar ()->showMessage (
	scene3d ? QString ("new 3D wallpaper in %1").arg (where)
		: QString ("new %1 x %2 wallpaper in %3").arg (width).arg (height).arg (where)
    );

    return true;
}

void EditorWindow::enterVideoMode () {
    m_project.reset ();
    m_copiedFrom = nullptr;
    m_selected = -1;
    rebuildObjects ();

    setSimpleLayout (true);

    for (QAction* action : m_sceneOnly) {
	action->setEnabled (false);
    }

    m_viewport->setSelection (std::nullopt);
}

void EditorWindow::leaveVideoMode () {
    if (!m_video) {
	return;
    }

    unwatchPage ();
    m_preview->stop ();
    m_videoLive = false;
    m_video.reset ();
    m_picture = QImage ();
    m_videoDirty = false;
    setSimpleLayout (false);

    for (QAction* action : m_sceneOnly) {
	action->setEnabled (true);
    }

    m_image = QImage ();
    m_viewport->setEmptyText ("no preview");
    m_viewport->setImage (QImage ());
}

bool EditorWindow::openVideoFolder (const std::filesystem::path& folder, QString* error) {
    namespace VW = WallpaperEngine::Editor::VideoWallpaper;

    const auto settings = VW::readSettings (folder);

    if (!settings) {
	if (error != nullptr) {
	    *error = QString::fromStdString (folder.string ())
		+ " is not a video wallpaper (no project.json of type video)";
	}

	return false;
    }

    if (settings->type == WallpaperEngine::Editor::VideoWallpaper::ProjectType::Web) {
	if (!std::filesystem::is_regular_file (folder / settings->file)) {
	    if (error != nullptr) {
		*error = "the web page " + QString::fromStdString ((folder / settings->file).string ()) + " is missing";
	    }

	    return false;
	}

	const auto files = WallpaperEngine::Editor::WebWallpaper::scan (folder);

	m_video = *settings;
	m_videoInfo = {};
	m_videoDirty = false;
	m_folder = folder;
	m_leftTabs->setTabText (m_projectTab, "Web page");
	m_videoPanel->setSettings (*m_video);
	enterVideoMode ();
	m_videoPanel->setInfo (QString ("%1  -  %2 files, %3")
				   .arg (QString::fromStdString (settings->file))
				   .arg (files.count)
				   .arg (QLocale ().formattedDataSize (static_cast<qint64> (files.bytes), 1)));
	showWebPreview ();
	rememberProject (folder);
	updateActions ();
	statusBar ()->showMessage ("web wallpaper " + QString::fromStdString (folder.string ()));
	watchPage ();
	schedulePreview ();

	return true;
    }

    if (settings->type == WallpaperEngine::Editor::VideoWallpaper::ProjectType::Image) {
	return openPictureFolder (folder, *settings, error);
    }

    const auto info = VW::probe (folder / settings->file);

    if (!info.ok) {
	if (error != nullptr) {
	    *error = QString::fromStdString (
		"the video " + (folder / settings->file).string () + " cannot be read: " + info.error
	    );
	}

	return false;
    }

    m_viewport->setEmptyText ("no preview");
    m_leftTabs->setTabText (m_projectTab, "Video");

    m_video = *settings;
    m_videoInfo = info;
    finishMediaOpen (
	folder,
	QString ("%1  -  %2 x %3, %4 fps, %5 s, %6, %7")
	    .arg (QString::fromStdString (settings->file))
	    .arg (info.width)
	    .arg (info.height)
	    .arg (info.fps, 0, 'f', 1)
	    .arg (info.duration, 0, 'f', 1)
	    .arg (QString::fromStdString (info.codec))
	    .arg (info.hasAudio ? "with sound" : "no sound"),
	"video"
    );

    return true;
}

// what opening a video or a picture project ends with, once m_video and m_videoInfo are set
void EditorWindow::finishMediaOpen (const std::filesystem::path& folder, const QString& info, const QString& kind) {
    m_videoDirty = false;
    m_folder = folder;
    m_videoPanel->setSettings (*m_video);
    enterVideoMode ();
    m_videoPanel->setInfo (info);
    showVideoFrame (m_videoFraction);
    rememberProject (folder);
    updateActions ();
    statusBar ()->showMessage (kind + " wallpaper " + QString::fromStdString (folder.string ()));

    if (m_videoLive) {
	refreshPreview ();
    }
}

bool EditorWindow::openPictureFolder (
    const std::filesystem::path& folder, const WallpaperEngine::Editor::VideoWallpaper::Settings& settings,
    QString* error
) {
    QImageReader reader (QString::fromStdString ((folder / settings.file).string ()));

    // .jfif is a jpeg the suffix does not name
    reader.setDecideFormatFromContent (true);

    const QImage picture = reader.read ();

    if (picture.isNull ()) {
	if (error != nullptr) {
	    *error = "the picture " + QString::fromStdString ((folder / settings.file).string ())
		+ " cannot be read: " + reader.errorString ();
	}

	return false;
    }

    m_viewport->setEmptyText ("no preview");
    m_leftTabs->setTabText (m_projectTab, "Picture");

    m_video = settings;
    m_videoInfo = {};
    m_videoInfo.ok = true;
    m_videoInfo.width = picture.width ();
    m_videoInfo.height = picture.height ();
    m_picture = picture;
    finishMediaOpen (
	folder,
	QString ("%1  -  %2 x %3")
	    .arg (QString::fromStdString (settings.file))
	    .arg (picture.width ())
	    .arg (picture.height ()),
	"picture"
    );

    return true;
}

void EditorWindow::showVideoFrame (double fraction) {
    if (!m_video || isWebProject ()) {
	return;
    }

    if (isPictureProject ()) {
	if (!m_videoLive) {
	    m_image = m_picture;
	    m_viewport->setSceneSize ({ m_videoInfo.width, m_videoInfo.height });
	    m_viewport->setSelection (std::nullopt);
	    m_viewport->setImage (m_image);
	}

	return;
    }

    m_videoFraction = std::clamp (fraction, 0.0, 1.0);

    // the engine's picture stays while it plays, the slider only picks the frame for when it does not
    if (m_videoLive) {
	return;
    }

    const auto frame = WallpaperEngine::Editor::VideoWallpaper::frameAt (
	*m_folder / m_video->file, m_videoFraction * m_videoInfo.duration, 960
    );

    if (!frame) {
	m_image = QImage ();
	m_viewport->setImage (QImage ());

	return;
    }

    QImage picture (frame->width, frame->height, QImage::Format_RGBA8888);

    for (int y = 0; y < frame->height; y++) {
	std::copy_n (
	    frame->rgba.begin () + static_cast<std::ptrdiff_t> (y) * frame->width * 4,
	    static_cast<size_t> (frame->width) * 4, picture.scanLine (y)
	);
    }

    m_image = picture;
    m_viewport->setSceneSize ({ m_videoInfo.width, m_videoInfo.height });
    m_viewport->setSelection (std::nullopt);
    m_viewport->setImage (m_image);
}

bool EditorWindow::setVideoPreviewFraction (double fraction) {
    if (!m_video || isWebProject ()) {
	return false;
    }

    showVideoFrame (fraction);

    return !m_image.isNull ();
}

WallpaperEngine::Editor::VideoWallpaper::Settings EditorWindow::videoSettings () const {
    return m_video.value_or (WallpaperEngine::Editor::VideoWallpaper::Settings {});
}

bool EditorWindow::setVideoSettings (const WallpaperEngine::Editor::VideoWallpaper::Settings& settings) {
    if (!m_video) {
	return false;
    }

    auto next = settings;

    next.file = m_video->file;
    next.preview = m_video->preview;
    m_video = next;
    m_videoDirty = true;
    updateActions ();

    return true;
}

namespace {
    // preview.jpg, unless a picture wallpaper's own picture has that name (in any case: on Windows it is one file)
    std::string previewNameFor (const std::string& mainFile) {
	const bool taken = WallpaperEngine::Data::Utils::lowerCase (mainFile) == "preview.jpg";

	return taken ? "preview_thumb.jpg" : "preview.jpg";
    }
}

bool EditorWindow::useVideoFrameAsPreview () {
    if (!m_video || !m_folder || m_image.isNull ()) {
	return false;
    }

    const std::string name = previewNameFor (m_video->file);
    const QString target = QString::fromStdString ((*m_folder / name).string ());

    std::error_code ignored;

    std::filesystem::remove (*m_folder / name, ignored);

    if (!m_image.convertToFormat (QImage::Format_RGB32).save (target, "JPEG", 90)) {
	return false;
    }

    m_video->preview = name;
    m_videoDirty = true;
    m_videoPanel->setSettings (*m_video);
    updateActions ();

    return true;
}

bool EditorWindow::replaceVideo (const QString& path, QString* error) {
    namespace VW = WallpaperEngine::Editor::VideoWallpaper;

    if (!isPlainVideoProject () || !m_folder) {
	if (error != nullptr) {
	    *error = "no video project";
	}

	return false;
    }

    const auto info = VW::probe (path.toStdString ());

    if (!info.ok) {
	if (error != nullptr) {
	    *error = "that file is not a video: " + QString::fromStdString (info.error);
	}

	return false;
    }

    try {
	const std::filesystem::path source = path.toStdString ();
	const std::string name = source.filename ().string ();

	const BusyCopy busy (statusBar (), "copying the video into the project...");

	VW::copyFile (source, *m_folder / name);

	if (name != m_video->file) {
	    std::error_code ignored;

	    std::filesystem::remove (*m_folder / m_video->file, ignored);
	}

	m_video->file = name;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    m_videoDirty = true;

    return save (error) && reloadVideo (error);
}

bool EditorWindow::reloadVideo (QString* error) {
    if (!m_video || !m_folder) {
	return false;
    }

    return openVideoFolder (*m_folder, error);
}

bool EditorWindow::newVideoWallpaper (const QString& videoPath, const QString& title, QString* error) {
    namespace VW = WallpaperEngine::Editor::VideoWallpaper;

    const auto info = VW::probe (videoPath.toStdString ());

    if (!info.ok) {
	if (error != nullptr) {
	    *error = "that file is not a video: " + QString::fromStdString (info.error);
	}

	return false;
    }

    try {
	VW::Settings settings;

	settings.title = title.trimmed ().toStdString ();

	const BusyCopy busy (statusBar (), "copying the video into the project...");
	const auto folder = VW::createProject (m_workspace, videoPath.toStdString (), settings);

	leaveVideoMode ();

	if (!openVideoFolder (folder, error)) {
	    return false;
	}
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    if (!useVideoFrameAsPreview ()) {
	statusBar ()->showMessage ("the video has no frame to make a preview picture from");
    }

    return save (error);
}

bool EditorWindow::optimizeVideoQuick (QString* error, bool* skipped) {
    if (!isPlainVideoProject () || !m_folder) {
	if (error != nullptr) {
	    *error = "no video project";
	}

	return false;
    }

    if (const QString missing = m_optimizer->problem (); !missing.isEmpty ()) {
	if (error != nullptr) {
	    *error = missing;
	}

	return false;
    }

    const QString video = QString::fromStdString ((*m_folder / m_video->file).string ());
    const QJsonObject plan = m_optimizer->plan (video, {});

    if (plan.value ("event") != "plan") {
	if (error != nullptr) {
	    *error = plan.value ("message").toString ();
	}

	return false;
    }

    if (plan.contains ("skip")) {
	if (skipped != nullptr) {
	    *skipped = true;
	}

	return true;
    }

    if (!save (error)) {
	return false;
    }

    QEventLoop loop;
    QTimer timeout;
    QString failure;
    bool smaller = false;
    const auto result
	= connect (m_optimizer, &VideoOptimizer::resultReady, &loop, [&] (qint64 before, qint64 after, const QString&) {
	      smaller = after > 0 && after < before;
	      m_optimizer->answer (smaller);
	  });
    const auto finished = connect (m_optimizer, &VideoOptimizer::finished, &loop, [&] (bool) { loop.quit (); });
    const auto failed = connect (m_optimizer, &VideoOptimizer::failed, &loop, [&] (const QString& message) {
	failure = message;
	loop.quit ();
    });

    timeout.setSingleShot (true);
    connect (&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start (1800000);
    m_optimizer->optimize (QString::fromStdString (m_folder->string ()), plan.value ("options").toObject (), {});
    loop.exec ();
    disconnect (result);
    disconnect (finished);
    disconnect (failed);

    if (!failure.isEmpty ()) {
	if (error != nullptr) {
	    *error = failure;
	}

	return false;
    }

    return reloadVideo (error);
}

void EditorWindow::unwatchPage () {
    if (m_pageWatcher != nullptr) {
	m_pageWatcher->removePaths (m_pageWatcher->files ());
	m_pageWatcher->removePaths (m_pageWatcher->directories ());
    }
}

// the page's folders and files are watched so that an edit in any editor restarts the preview; a file that is replaced
// (many editors save through a rename) is watched again after every change
void EditorWindow::watchPage () {
    if (!isWebProject () || !m_folder) {
	return;
    }

    if (m_pageWatcher == nullptr) {
	m_pageWatcher = new QFileSystemWatcher (this);

	const auto changed = [this] (const QString& path) {
	    if (m_folder && path == QString::fromStdString ((*m_folder / "preview.jpg").string ())) {
		return;
	    }

	    watchPage ();
	    schedulePreview ();
	};

	connect (m_pageWatcher, &QFileSystemWatcher::fileChanged, this, changed);
	connect (m_pageWatcher, &QFileSystemWatcher::directoryChanged, this, changed);
    }

    unwatchPage ();

    constexpr int LIMIT = 2000;
    QStringList paths { QString::fromStdString (m_folder->string ()) };
    int files = 0;
    std::error_code ignored;

    for (std::filesystem::recursive_directory_iterator
	     it (*m_folder, std::filesystem::directory_options::skip_permission_denied, ignored),
	 end;
	 it != end && paths.size () < LIMIT; it.increment (ignored)) {
	const std::string name = it->path ().filename ().string ();

	if (!name.empty () && name[0] == '.') {
	    if (it->is_directory (ignored)) {
		it.disable_recursion_pending ();
	    }

	    continue;
	}

	if (it->is_directory (ignored)) {
	    paths << QString::fromStdString (it->path ().string ());
	} else if (it->is_regular_file (ignored) && files++ < LIMIT) {
	    paths << QString::fromStdString (it->path ().string ());
	}
    }

    m_pageWatcher->addPaths (paths);
}

void EditorWindow::showWebPreview () {
    m_image = QImage ();
    m_viewport->setEmptyText (
	"A web page is drawn by the engine (live preview, needs --engine and --assets).\nUntil then the preview "
	"picture of the panel is shown here."
    );

    if (m_video && m_folder && !m_video->preview.empty ()) {
	m_image = QImage (QString::fromStdString ((*m_folder / m_video->preview).string ()));
    }

    m_viewport->setSelection (std::nullopt);

    if (!m_image.isNull ()) {
	m_viewport->setSceneSize ({ m_image.width (), m_image.height () });
    }

    m_viewport->setImage (m_image);
}

bool EditorWindow::newWebWallpaper (const QString& pagePath, const QString& title, QString* error) {
    namespace VW = WallpaperEngine::Editor::VideoWallpaper;

    try {
	VW::Settings settings;

	settings.title = title.trimmed ().toStdString ();

	const BusyCopy busy (statusBar (), "copying the page into the project...");
	const auto folder
	    = WallpaperEngine::Editor::WebWallpaper::createProject (m_workspace, pagePath.toStdString (), settings);

	if (!openVideoFolder (folder, error)) {
	    return false;
	}
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return save (error);
}

bool EditorWindow::useWebPreview (const QString& imagePath, QString* error) {
    if ((!isWebProject () && !isPictureProject ()) || !m_folder) {
	if (error != nullptr) {
	    *error = "no web or picture wallpaper";
	}

	return false;
    }

    QImage picture (imagePath);

    if (picture.isNull ()) {
	if (error != nullptr) {
	    *error = imagePath + " is not a picture";
	}

	return false;
    }

    if (picture.width () > 640) {
	picture = picture.scaledToWidth (640, Qt::SmoothTransformation);
    }

    const std::string name = previewNameFor (m_video->file);
    std::error_code ignored;

    std::filesystem::remove (*m_folder / name, ignored);

    if (!picture.convertToFormat (QImage::Format_RGB32)
	     .save (QString::fromStdString ((*m_folder / name).string ()), "JPEG", 90)) {
	if (error != nullptr) {
	    *error = "the preview picture could not be written";
	}

	return false;
    }

    m_video->preview = name;
    m_videoDirty = true;
    m_videoPanel->setSettings (*m_video);

    if (isWebProject ()) {
	showWebPreview ();
    }
    updateActions ();

    return true;
}

nlohmann::json EditorWindow::webProperties () const {
    if (!isWebProject () || !m_folder) {
	return json::object ();
    }

    try {
	return WallpaperEngine::Editor::WebWallpaper::readProperties (*m_folder);
    } catch (const std::exception&) {
	return json::object ();
    }
}

bool EditorWindow::setWebProperties (const json& properties, QString* error) {
    if (!isWebProject () || !m_folder) {
	if (error != nullptr) {
	    *error = "no web wallpaper";
	}

	return false;
    }

    if (!save (error)) {
	return false;
    }

    try {
	WallpaperEngine::Editor::WebWallpaper::writeProperties (*m_folder, properties);

	if (const auto fresh = WallpaperEngine::Editor::VideoWallpaper::readSettings (*m_folder)) {
	    m_video->schemeColor = fresh->schemeColor;
	    m_videoPanel->setSettings (*m_video);
	}
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return true;
}

void EditorWindow::chooseWebPreview () {
    if (!isWebProject () && !isPictureProject ()) {
	return;
    }

    const QString path = QFileDialog::getOpenFileName (
	this, "Choose the preview picture", {}, "Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif);;All files (*)"
    );

    if (path.isEmpty ()) {
	return;
    }

    QString error;

    if (!useWebPreview (path, &error)) {
	QMessageBox::warning (this, "Preview picture", error);
    }
}

void EditorWindow::editWebProperties () {
    if (!isWebProject ()) {
	return;
    }

    using WallpaperEngine::Editor::WebWallpaper::propertiesHints;

    QDialog dialog (this);
    auto* layout = new QVBoxLayout (&dialog);
    auto* edit = new QPlainTextEdit (QString::fromStdString (webProperties ().dump (4)));
    auto* hints = new QLabel;
    auto* add = new QPushButton ("Add a property...");

    dialog.setWindowTitle ("User properties");
    dialog.resize (620, 520);
    edit->setFont (QFontDatabase::systemFont (QFontDatabase::FixedFont));
    hints->setWordWrap (true);
    layout->addWidget (new QLabel (
	"The options the page reads through wallpaperPropertyListener (project.json general.properties), as JSON:"
    ));
    layout->addWidget (edit, 1);
    layout->addWidget (hints);

    auto* addMenu = new QMenu (add);

    const std::vector<std::pair<QString, json>> skeletons = {
	{ "Slider",
	  { { "type", "slider" },
	    { "text", "Amount" },
	    { "value", 50 },
	    { "min", 0 },
	    { "max", 100 },
	    { "step", 1 } } },
	{ "Checkbox", { { "type", "bool" }, { "text", "Enabled" }, { "value", true } } },
	{ "Colour", { { "type", "color" }, { "text", "Colour" }, { "value", "1 1 1" } } },
	{ "Drop-down list",
	  { { "type", "combo" },
	    { "text", "Mode" },
	    { "value", "a" },
	    { "options",
	      json::array ({ { { "label", "A" }, { "value", "a" } }, { { "label", "B" }, { "value", "b" } } }) } } },
	{ "Text", { { "type", "textinput" }, { "text", "Text" }, { "value", "" } } },
	{ "Label", { { "type", "text" }, { "text", "A note for the user" } } },
    };

    const auto refresh = [edit, hints] {
	json parsed = json::parse (edit->toPlainText ().toStdString (), nullptr, false);

	if (parsed.is_discarded ()) {
	    hints->setStyleSheet ("color: #e5575a;");
	    hints->setText ("This is not valid JSON yet.");
	} else if (!parsed.is_object ()) {
	    hints->setStyleSheet ("color: #e5575a;");
	    hints->setText ("The properties have to be an object: { \"name\": { ... } }.");
	} else {
	    QStringList lines;

	    for (const auto& hint : propertiesHints (parsed)) {
		lines << QString::fromStdString (hint);
	    }

	    hints->setStyleSheet ("color: #b8860b;");
	    hints->setText (lines.isEmpty () ? QString () : "Written anyway, but: " + lines.join ("; "));
	}
    };

    for (const auto& [label, skeleton] : skeletons) {
	addMenu->addAction (label, &dialog, [edit, skeleton, label] {
	    json parsed = json::parse (edit->toPlainText ().toStdString (), nullptr, false);

	    if (!parsed.is_object ()) {
		return;
	    }

	    std::string key = label.toLower ().remove (QRegularExpression ("[^a-z]")).toStdString ();

	    for (int n = 2; parsed.contains (key); n++) {
		key = label.toLower ().remove (QRegularExpression ("[^a-z]")).toStdString () + std::to_string (n);
	    }

	    json entry = skeleton;

	    entry["order"] = static_cast<int> (parsed.size ()) + 1;
	    parsed[key] = entry;
	    edit->setPlainText (QString::fromStdString (parsed.dump (4)));
	});
    }

    add->setMenu (addMenu);

    auto* buttons = new QDialogButtonBox (QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    buttons->addButton (add, QDialogButtonBox::ActionRole);
    layout->addWidget (buttons);
    connect (buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, edit] {
	if (json::parse (edit->toPlainText ().toStdString (), nullptr, false).is_object ()) {
	    dialog.accept ();
	}
    });
    connect (buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect (edit, &QPlainTextEdit::textChanged, &dialog, refresh);
    refresh ();

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    QString error;

    if (!setWebProperties (json::parse (edit->toPlainText ().toStdString ()), &error)) {
	QMessageBox::warning (this, "User properties", error);
    }
}

void EditorWindow::chooseNewWeb () {
    if (!maybeSave ()) {
	return;
    }

    const QString path = QFileDialog::getOpenFileName (
	this, "Choose the page (its whole folder is copied)", {}, "Web pages (*.html *.htm);;All files (*)"
    );

    if (path.isEmpty ()) {
	return;
    }

    newWebFrom (path);
}

void EditorWindow::newWebFrom (const QString& path) {
    const auto files
	= WallpaperEngine::Editor::WebWallpaper::scan (std::filesystem::path (path.toStdString ()).parent_path ());

    if (files.count > WallpaperEngine::Editor::WebWallpaper::MAX_FILES
	|| files.bytes > WallpaperEngine::Editor::WebWallpaper::MAX_BYTES) {
	QMessageBox::warning (
	    this, "New web wallpaper",
	    "The page's folder holds too much to be a wallpaper (more than 20000 files or 2 GB). Put the page and what "
	    "it loads in a folder of their own."
	);

	return;
    }

    if (QMessageBox::question (
	    this, "New web wallpaper",
	    QString ("Copy the %1 files (%2) of the folder %3 into the new wallpaper?")
		.arg (files.count)
		.arg (QLocale ().formattedDataSize (static_cast<qint64> (files.bytes), 1))
		.arg (QFileInfo (path).absolutePath ())
	)
	!= QMessageBox::Yes) {
	return;
    }

    bool ok = false;
    const QString title = QInputDialog::getText (
	this, "New web wallpaper", "Title", QLineEdit::Normal, QFileInfo (path).dir ().dirName (), &ok
    );

    if (!ok || title.trimmed ().isEmpty ()) {
	return;
    }

    QString error;

    if (!newWebWallpaper (path, title, &error)) {
	QMessageBox::warning (this, "New web wallpaper", error);

	return;
    }

    if (m_video->preview.empty ()) {
	QMessageBox::information (
	    this, "Preview picture", "The wallpaper needs a preview picture for the Workshop: choose one in the panel."
	);
    }
}

void EditorWindow::chooseNewVideo () {
    if (!maybeSave ()) {
	return;
    }

    const QString path = QFileDialog::getOpenFileName (
	this, "Choose the video", {}, "Videos (*.mp4 *.mkv *.webm *.mov *.avi *.m4v);;All files (*)"
    );

    if (path.isEmpty ()) {
	return;
    }

    newVideoFrom (path);
}

void EditorWindow::newVideoFrom (const QString& path) {
    bool ok = false;
    const QString title = QInputDialog::getText (
	this, "New video wallpaper", "Title", QLineEdit::Normal, QFileInfo (path).completeBaseName (), &ok
    );

    if (!ok || title.trimmed ().isEmpty ()) {
	return;
    }

    QString error;

    if (!newVideoWallpaper (path, title, &error)) {
	QMessageBox::warning (this, "New video wallpaper", error);

	return;
    }

    if (m_optimizer->problem ().isEmpty ()
	&& QMessageBox::question (
	       this, "Optimize the video?",
	       "Convert it to H.265 and shrink it (we_manager's optimization)? That makes a much smaller file that "
	       "plays as well."
	   ) == QMessageBox::Yes) {
	optimizeVideo ();
    }
}

void EditorWindow::chooseReplaceVideo () {
    const QString path = QFileDialog::getOpenFileName (
	this, "Choose the new video", {}, "Videos (*.mp4 *.mkv *.webm *.mov *.avi *.m4v);;All files (*)"
    );

    if (path.isEmpty ()) {
	return;
    }

    QString error;

    if (!replaceVideo (path, &error)) {
	QMessageBox::warning (this, "Replace the video", error);
    }
}

void EditorWindow::optimizeVideo () {
    if (!isPlainVideoProject () || !m_folder) {
	return;
    }

    if (const QString missing = m_optimizer->problem (); !missing.isEmpty ()) {
	QMessageBox::information (this, "Optimize the video", missing);

	return;
    }

    QString error;

    if (!save (&error)) {
	QMessageBox::warning (this, "Optimize the video", error);

	return;
    }

    VideoOptimizeDialog dialog (
	m_optimizer, QString::fromStdString (m_folder->string ()),
	QString::fromStdString ((*m_folder / m_video->file).string ()), this
    );

    dialog.exec ();

    if (dialog.replaced ()) {
	reloadVideo (&error);
    }
}

bool EditorWindow::openPath (const std::filesystem::path& path, QString* error) {
    if (std::filesystem::exists (path / "scene.json")) {
	return openFolder (path, error);
    }

    const auto item = WallpaperEngine::Editor::WallpaperSource::describe (path);

    if (item.id.empty ()) {
	if (error != nullptr) {
	    *error = QString::fromStdString (path.string ()) + " has no scene.json and no project.json";
	}

	return false;
    }

    return openItem (item, false, error);
}

bool EditorWindow::openItem (
    const WallpaperEngine::Editor::WallpaperSource::Item& item, bool startOver, QString* error
) {
    try {
	const auto copy = WallpaperEngine::Editor::WallpaperSource::workingCopyPath (item, m_workspace);

	if (startOver || !std::filesystem::exists (copy)) {
	    const BusyCopy busy (statusBar (), "making your working copy...");

	    std::filesystem::create_directories (m_workspace);
	    WallpaperEngine::Editor::WallpaperSource::createWorkingCopy (item, m_workspace, startOver);
	}

	if (!openFolder (copy, error)) {
	    return false;
	}
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    statusBar ()->showMessage (
	"working copy of " + QString::fromStdString (item.title) + " in " + QString::fromStdString (m_folder->string ())
    );

    return true;
}

bool EditorWindow::saveAs (const std::filesystem::path& folder, QString* error) {
    namespace fs = std::filesystem;

    if (m_video && m_folder) {
	if (!save (error)) {
	    return false;
	}

	try {
	    const BusyCopy busy (statusBar (), "copying the project...");

	    if (isWebProject ()) {
		WallpaperEngine::Editor::WebWallpaper::exportFolder (*m_folder, folder);
	    } else {
		WallpaperEngine::Editor::VideoWallpaper::exportFolder (*m_folder, folder);
	    }
	} catch (const std::exception& problem) {
	    if (error != nullptr) {
		*error = problem.what ();
	    }

	    return false;
	}

	m_folder = folder;
	rememberProject (folder);
	updateActions ();

	if (isWebProject ()) {
	    watchPage ();
	    schedulePreview ();
	}

	return true;
    }

    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return false;
    }

    std::error_code failure;

    if (fs::exists (folder, failure)) {
	if (error != nullptr) {
	    *error = QString::fromStdString (folder.string ()) + " exists already";
	}

	return false;
    }

    try {
	if (m_folder) {
	    if (!save (error)) {
		return false;
	    }

	    fs::copy (*m_folder, folder, fs::copy_options::recursive);
	    fs::remove (folder / ".lwe-origin", failure);
	} else {
	    fs::create_directories (folder);
	}
    } catch (const std::exception& problem) {
	if (error != nullptr) {
	    *error = problem.what ();
	}

	return false;
    }

    m_folder = folder;
    rememberProject (folder);

    return save (error);
}

void EditorWindow::ensurePreviewFile () {
    const QImage picture = previewPicture ();

    if (m_project == nullptr || !m_folder || picture.isNull ()) {
	return;
    }

    const std::string current = stringField (m_project->project (), "preview", "");

    if (!current.empty () && std::filesystem::exists (*m_folder / current)) {
	return;
    }

    const QString target = QString::fromStdString ((*m_folder / "preview.jpg").string ());

    if (picture.scaledToWidth (std::min (picture.width (), 640), Qt::SmoothTransformation)
	    .convertToFormat (QImage::Format_RGB32)
	    .save (target, "JPEG", 90)) {
	m_project->setProjectValue ("preview", "preview.jpg");
    }
}

bool EditorWindow::exportWallpaperFolder (const std::filesystem::path& folder, QString* error) {
    if (m_video && m_folder) {
	if (!save (error)) {
	    return false;
	}

	try {
	    const BusyCopy busy (
		statusBar (),
		isWebProject ()           ? "copying the page into the wallpaper folder..."
		    : isPictureProject () ? "copying the picture into the wallpaper folder..."
					  : "copying the video into the wallpaper folder..."
	    );

	    if (isWebProject ()) {
		WallpaperEngine::Editor::WebWallpaper::exportFolder (*m_folder, folder);
	    } else {
		WallpaperEngine::Editor::VideoWallpaper::exportFolder (*m_folder, folder);
	    }
	} catch (const std::exception& failure) {
	    if (error != nullptr) {
		*error = failure.what ();
	    }

	    return false;
	}

	statusBar ()->showMessage ("exported " + QString::fromStdString (folder.string ()), 5000);

	return true;
    }

    if (m_project == nullptr || !m_folder) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return false;
    }

    if (!save (error)) {
	return false;
    }

    ensurePreviewFile ();

    if (!save (error)) {
	return false;
    }

    try {
	WallpaperEngine::Editor::WallpaperSource::exportWallpaper (*m_folder, folder);
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    statusBar ()->showMessage ("exported " + QString::fromStdString (folder.string ()), 5000);

    return true;
}

// the original's Open Wallpaper window: the projects of the projects folder, with Delete
void EditorWindow::chooseProject () {
    if (!maybeSave ()) {
	return;
    }

    OpenProjectDialog dialog (m_workspace, this);

    if (dialog.exec () != QDialog::Accepted || !dialog.chosen ()) {
	return;
    }

    QString error;

    if (!openPath (*dialog.chosen (), &error)) {
	QMessageBox::warning (this, "Open", error);
    }
}

void EditorWindow::chooseFolder () {
    if (!maybeSave ()) {
	return;
    }

    const QString folder = QFileDialog::getExistingDirectory (this, "Open a project folder or a wallpaper folder");

    if (folder.isEmpty ()) {
	return;
    }

    QString error;

    if (!openPath (folder.toStdString (), &error)) {
	QMessageBox::warning (this, "Open", error);
    }
}

void EditorWindow::chooseNewWallpaper () {
    if (!maybeSave ()) {
	return;
    }

    const auto chosen = NewWallpaperDialog::ask (
	this, QString (), "My wallpaper", false,
	m_assets.isEmpty () ? QList<NewWallpaperDialog::Template> ()
			    : NewWallpaperDialog::listTemplates (QDir (m_assets).filePath (".."))
    );

    if (!chosen) {
	return;
    }

    QString error;

    if (!chosen->templateFolder.isEmpty ()) {
	if (!newFromTemplate (chosen->name, chosen->templateFolder, chosen->resolution, &error)) {
	    QMessageBox::warning (this, "New wallpaper", error);
	} else {
	    QTimer::singleShot (0, this, [this] { runTemplateWizard (); });
	}

	return;
    }

    if (!newWallpaper (
	    chosen->name, chosen->resolution.width (), chosen->resolution.height (), &error, chosen->scene3d
	)) {
	QMessageBox::warning (this, "New wallpaper", error);
    }
}

namespace {
    bool copyTree (const std::filesystem::path& from, const std::filesystem::path& to, QString* error) {
	std::error_code failure;

	std::filesystem::create_directories (to, failure);

	for (const auto& entry : std::filesystem::recursive_directory_iterator (from, failure)) {
	    const auto target = to / std::filesystem::relative (entry.path (), from);

	    if (entry.is_directory ()) {
		std::filesystem::create_directories (target, failure);
	    } else if (entry.is_regular_file ()) {
		std::filesystem::copy_file (
		    entry.path (), target, std::filesystem::copy_options::overwrite_existing, failure
		);
	    }

	    if (failure) {
		if (error != nullptr) {
		    *error = QString::fromStdString (failure.message ());
		}

		return false;
	    }
	}

	return true;
    }
}

bool EditorWindow::newFromTemplate (
    const QString& name, const QString& templateFolder, QSize resolution, QString* error
) {
    if (name.trimmed ().isEmpty ()) {
	if (error != nullptr) {
	    *error = "a wallpaper needs a name";
	}

	return false;
    }

    std::filesystem::create_directories (m_workspace);

    const auto folder
	= WallpaperEngine::Editor::WallpaperSource::newProjectPath (name.trimmed ().toStdString (), m_workspace);

    if (!copyTree (templateFolder.toStdString (), folder, error)) {
	return false;
    }

    std::error_code ignored;

    std::filesystem::remove (folder / "template.json", ignored);

    for (const auto& entry : std::filesystem::recursive_directory_iterator (folder, ignored)) {
	const auto& source = entry.path ();
	const std::string extension = source.extension ().string ();

	if (!entry.is_regular_file () || (extension != ".png" && extension != ".jpg" && extension != ".jpeg")) {
	    continue;
	}

	auto options = source;

	options.replace_extension (".tex-json");

	if (source.parent_path ().filename () != "materials") {
	    continue;
	}

	QString failure;
	const auto image = textureImageOf (QString::fromStdString (source.string ()), &failure);

	if (!image) {
	    continue;
	}

	const json settings = std::filesystem::exists (options) ? json::parse (readFile (options), nullptr, false, true)
								: json::object ();
	auto target = source;

	target.replace_extension (".tex");

	const auto bytes = WallpaperEngine::Editor::compileTexture (
	    *image, WallpaperEngine::Editor::textureOptionsFromJson (settings.is_object () ? settings : json::object ())
	);
	WallpaperEngine::Editor::writeBytes (target, bytes);
    }

    if (!openFolder (folder, error)) {
	return false;
    }

    setProjectTitle (name);

    {
	const json description = json::parse (
	    readFile (std::filesystem::path (templateFolder.toStdString ()) / "template.json"), nullptr, false, true
	);
	const std::string preview
	    = description.is_object () ? description.value ("preview", std::string ()) : std::string ();

	if (!preview.empty () && WallpaperEngine::Editor::staysInside (preview)
	    && std::filesystem::exists (folder / preview)) {
	    m_project->setProjectValue ("preview", preview);
	}
    }

    if (resolution.isValid ()) {
	setSceneResolution (resolution.width (), resolution.height ());
    }

    return true;
}

namespace {
    std::vector<int> layersDrawingTexture (
	const json& objects, const std::string& texture, const std::function<std::string (const std::string&)>& read
    ) {
	std::vector<int> ids;

	for (const auto& object : objects) {
	    if (!hasString (object, "image") || !object.contains ("id") || !object["id"].is_number_integer ()) {
		continue;
	    }

	    const json model = json::parse (read (object["image"].get<std::string> ()), nullptr, false, true);
	    const json material = hasString (model, "material")
		? json::parse (read (model["material"].get<std::string> ()), nullptr, false, true)
		: json ();
	    bool uses = false;

	    if (material.is_object () && material.contains ("passes") && material["passes"].is_array ()) {
		for (const auto& pass : material["passes"]) {
		    for (const auto& name : pass.value ("textures", json::array ())) {
			uses = uses || (name.is_string () && name.get<std::string> () == texture);
		    }
		}
	    }

	    if (uses) {
		ids.push_back (object["id"].get<int> ());
	    }
	}

	return ids;
    }
}

bool EditorWindow::replaceTemplateTexture (
    const QString& destination, const QString& picture, bool adjustProjection, QString* error
) {
    if (m_project == nullptr || !m_folder) {
	return false;
    }

    std::filesystem::path target = destination.toStdString ();

    if (!WallpaperEngine::Editor::staysInside (destination.toStdString ())) {
	if (error != nullptr) {
	    *error = "the template names a file outside the project";
	}

	return false;
    }

    const auto animated = animatedFramesOf (picture);
    const auto image = animated ? std::optional<WallpaperEngine::Editor::TextureImage> (animated->images[0])
				: textureImageOf (picture, error);

    if (!image) {
	return false;
    }

    auto options = target;

    options.replace_extension (".tex-json");
    target.replace_extension (".tex");

    const json settings = json::parse (projectText (options.generic_string ()), nullptr, false, true);
    const auto textureOptions
	= WallpaperEngine::Editor::textureOptionsFromJson (settings.is_object () ? settings : json::object ());

    try {
	editProjectFile (
	    target.generic_string (),
	    animated ? WallpaperEngine::Editor::compileSpriteSheet (animated->images, animated->seconds, textureOptions)
		     : WallpaperEngine::Editor::compileTexture (*image, textureOptions)
	);
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }
    m_texturePictures.clear ();

    if (adjustProjection) {
	setSceneResolution (image->width, image->height);

	// the layers that draw this texture sit in the middle of the new scene (the original centres the layer of the
	// template's material)
	const std::string texture = target.stem ().string ();

	for (const int id : layersDrawingTexture (
		 json (m_project->scene ().root ().value ("objects", json::array ())), texture,
		 [this] (const std::string& path) { return projectText (path); }
	     )) {
	    const json* object = m_project->scene ().object (id);
	    const auto at = object != nullptr ? PropertyEditors::vectorField (*object, "origin") : std::nullopt;

	    m_project->scene ().setProperty (
		id, "origin",
		PropertyEditors::formatVector (
		    { image->width / 2.0, image->height / 2.0, at && at->size () >= 3 ? (*at)[2] : 0.0 }
		)
	    );
	}

	rebuildObjects ();
    }

    updateActions ();
    schedulePreview ();

    return true;
}

namespace {
    struct TemplateImport {
	QString picture;
	std::map<std::string, json> values;
	bool dominantColour = false;
    };

    std::optional<TemplateImport> askTemplateImport (QWidget* parent, const json& option) {
	const QString title = QString::fromStdString (option.value ("name", std::string ("Import image")));
	const bool animatedOnly = option.contains ("parameters") && option["parameters"].is_object ()
	    && option["parameters"].value ("animatedonly", false);

	QDialog dialog (parent);
	auto* layout = new QVBoxLayout (&dialog);
	auto* description = new QLabel (QString::fromStdString (option.value ("description", std::string ())));
	auto* last = new QLabel;

	if (hasString (option, "last") && !option["last"].get<std::string> ().empty ()) {
	    last->setText ("Last import: " + QString::fromStdString (option["last"].get<std::string> ()));
	    last->setWordWrap (true);
	}

	auto* row = new QHBoxLayout;
	auto* path = new QLineEdit;
	auto* browse = new QPushButton ("Browse...");
	auto* buttons = okCancelBox (&dialog);
	std::map<std::string, std::function<json ()>> values;
	bool dominantColour = false;

	dialog.setWindowTitle (title);
	dialog.setMinimumWidth (460);
	description->setWordWrap (true);
	path->setPlaceholderText (animatedOnly ? "A GIF" : "A picture");
	row->addWidget (path, 1);
	row->addWidget (browse);
	layout->addWidget (description);

	if (!last->text ().isEmpty ()) {
	    layout->addWidget (last);
	}

	layout->addLayout (row);

	for (const json& extra : option.value ("options", json::array ())) {
	    const std::string key = extra.is_object () ? extra.value ("key", std::string ()) : std::string ();
	    const std::string type = extra.is_object () ? extra.value ("type", std::string ()) : std::string ();

	    if (key == "schemeColorFromDominantColor") {
		dominantColour = true;
	    } else if (type == "checkbox") {
		auto* box = new QCheckBox (QString::fromStdString (extra.value ("label", key)));

		box->setChecked (extra.value ("value", false));
		layout->addWidget (box);
		values[key] = [box] () -> json { return box->isChecked (); };
	    } else if (type == "slider") {
		auto* line = new QHBoxLayout;
		auto* bar = new QSlider (Qt::Horizontal);
		auto* shown = new QLabel;

		bar->setRange (extra.value ("min", 0), extra.value ("max", 100));
		bar->setValue (static_cast<int> (extra.value ("value", 0.0)));
		shown->setNum (bar->value ());
		shown->setMinimumWidth (30);
		QObject::connect (bar, &QSlider::valueChanged, shown, qOverload<int> (&QLabel::setNum));
		line->addWidget (new QLabel (QString::fromStdString (extra.value ("label", key))));
		line->addWidget (bar, 1);
		line->addWidget (shown);
		layout->addLayout (line);
		values[key] = [bar] () -> json { return bar->value (); };
	    }
	}

	layout->addWidget (buttons);
	QObject::connect (browse, &QPushButton::clicked, &dialog, [&] {
	    const QString chosen
		= QFileDialog::getOpenFileName (&dialog, title, {}, animatedOnly ? "GIF (*.gif)" : PICTURES_FILTER);

	    if (!chosen.isEmpty ()) {
		path->setText (chosen);
	    }
	});

	if (dialog.exec () != QDialog::Accepted || path->text ().trimmed ().isEmpty ()) {
	    return std::nullopt;
	}

	TemplateImport chosen;

	chosen.picture = path->text ().trimmed ();
	chosen.dominantColour = dominantColour;

	if (!ImportImageDialog::confirmGifSize (&dialog, chosen.picture, true)) {
	    return std::nullopt;
	}

	for (const auto& [key, value] : values) {
	    chosen.values[key] = value ();
	}

	return chosen;
    }
}

// the template's own switches go into the texture's .tex-json before the picture is compiled with it; the wizard
// remembers what was imported last (the original keeps it in the option)
bool EditorWindow::applyTemplateImport (
    const json& option, const QString& picture, const std::map<std::string, json>& values
) {
    QString error;
    const std::string destination = option.value ("destination", std::string ());

    if (!WallpaperEngine::Editor::staysInside (destination)) {
	QMessageBox::warning (this, "Template Wizard", "the template names a file outside the project");

	return false;
    }

    std::filesystem::path settingsPath = destination;

    settingsPath.replace_extension (".tex-json");

    json settings = json::parse (projectText (settingsPath.generic_string ()), nullptr, false, true);

    if (!settings.is_object ()) {
	settings = json::object ();
    }

    for (const auto& [key, value] : values) {
	if (key == "gif_compression") {
	    settings["format"] = value.get<bool> () ? "dxt5" : "rgba8888";
	} else if (key == "gif_pointfilter") {
	    settings["nointerpolation"] = value.get<bool> ();
	}
    }

    if (!values.empty ()) {
	const std::string text = settings.dump (1, '\t');

	editProjectFile (settingsPath.generic_string (), std::vector<uint8_t> (text.begin (), text.end ()));
    }

    if (!replaceTemplateTexture (
	    QString::fromStdString (destination), picture, option.value ("adjustprojection", false), &error
	)) {
	QMessageBox::warning (this, "Template Wizard", error);

	return false;
    }

    json written = m_project->project ().value ("templateoptions", json::array ());

    for (json& entry : written) {
	if (entry.is_object () && entry.value ("destination", std::string ()) == destination) {
	    entry["last"] = QFileInfo (picture).fileName ().toStdString ();
	}
    }

    hookFiles ();
    m_project->scene ().recordProjectValue (
	"templateoptions", m_project->project ().value ("templateoptions", json::array ()), written
    );
    m_project->scene ().joinLast ();

    return true;
}

void EditorWindow::runTemplateWizard () {
    if (m_project == nullptr) {
	return;
    }

    const json options = m_project->project ().value ("templateoptions", json::array ());

    for (const json& option : options) {
	if (!option.is_object () || option.value ("type", std::string ()) != "replacetexture") {
	    continue;
	}

	const auto chosen = askTemplateImport (this, option);

	if (!chosen || !applyTemplateImport (option, chosen->picture, chosen->values)) {
	    continue;
	}

	if (chosen->dominantColour) {
	    const QImage first = QImageReader (chosen->picture).read ();

	    if (!first.isNull ()) {
		setSchemeColor (NewWallpaperDialog::dominantColour (first));
	    }
	}
    }
}

bool EditorWindow::startFromPicture (const QString& path, const NewWallpaperDialog::Result& chosen, QString* error) {
    QString layerFile = path;
    QTemporaryDir scaled;

    if (chosen.resizeImage) {
	const QImage picture (path);

	if (picture.isNull ()) {
	    if (error != nullptr) {
		*error = "cannot decode " + path;
	    }

	    return false;
	}

	// scaled to cover the scene, the part that does not fit cut off at the sides that are too long
	QImage cover = picture.scaled (chosen.resolution, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);

	cover = cover.copy (
	    (cover.width () - chosen.resolution.width ()) / 2, (cover.height () - chosen.resolution.height ()) / 2,
	    chosen.resolution.width (), chosen.resolution.height ()
	);
	layerFile = scaled.filePath (QFileInfo (path).completeBaseName () + ".png");

	if (!cover.save (layerFile)) {
	    if (error != nullptr) {
		*error = "cannot write the scaled picture";
	    }

	    return false;
	}
    }

    if (!newWallpaper (chosen.name, chosen.resolution.width (), chosen.resolution.height (), error)
	|| addImageFile (layerFile, error) < 0) {
	return false;
    }

    if (chosen.hasScheme) {
	setSchemeColor (chosen.scheme);
    }

    return true;
}

void EditorWindow::startFrom (const QString& path) {
    if (!maybeSave ()) {
	return;
    }

    const QString extension = QFileInfo (path).suffix ().toLower ();

    if (QStringList { "jpeg", "jpg", "png", "tga", "gif", "bmp", "webp" }.contains (extension)) {
	const auto chosen = NewWallpaperDialog::ask (
	    this, path, QFileInfo (path).completeBaseName (),
	    editorSettings ().value ("resizeNewWallpapers", true).toBool ()
	);
	QString error;

	if (chosen && !startFromPicture (path, *chosen, &error)) {
	    QMessageBox::warning (this, "New wallpaper", error);
	}
    } else if (QStringList { "mp4", "mkv", "webm", "mov", "avi", "m4v" }.contains (extension)) {
	newVideoFrom (path);
    } else if (QStringList { "html", "htm" }.contains (extension)) {
	newWebFrom (path);
    } else if (extension == "obj" || extension == "fbx") {
	// a model starts a 3D scene with it (the original asks for the project name and the scheme colour)
	bool ok = false;
	const QString name = QInputDialog::getText (
	    this, "New Scene Wallpaper", "Project name", QLineEdit::Normal, QFileInfo (path).completeBaseName (), &ok
	);
	QString error;

	const auto chosen = ok && !name.trimmed ().isEmpty () ? askModelOptions (path) : std::nullopt;

	if (chosen && (!newWallpaper (name, 1920, 1080, &error, true) || addModelFile (path, &error, &*chosen) < 0)) {
	    QMessageBox::warning (this, "New wallpaper", error);
	}
    } else {
	QMessageBox::information (
	    this, "Create Wallpaper",
	    "The editor makes wallpapers from pictures (.jpeg, .png, .tga, .gif), videos (.mp4), web pages (.html) and "
	    "3D models "
	    "(.obj, .fbx). Applications are not supported."
	);
    }
}

void EditorWindow::reportFailure (const QString& what) {
    statusBar ()->showMessage ("an action failed on damaged data: " + what, 8000);
    log ("an action failed on damaged data and was dropped: " + what);
}

bool EditorWindow::closeProject () {
    if (!maybeSave ()) {
	return false;
    }

    leaveVideoMode ();
    m_project.reset ();
    m_folder.reset ();
    m_selected = -1;
    m_previewValues.clear ();
    m_preview->setProperties ({});
    m_texturePictures.clear ();
    rebuildObjects ();
    updateActions ();
    statusBar ()->showMessage ("project closed", 4000);

    return true;
}

void EditorWindow::showWelcome () {
    const auto choice = WelcomeDialog::ask (this, recentProjects ());

    switch (choice.kind) {
	case WelcomeDialog::Choice::CreateFile:
	    startFrom (choice.path);
	    break;
	case WelcomeDialog::Choice::Recent:
	    {
		QString error;

		if (!openFolder (choice.path.toStdString (), &error)) {
		    QMessageBox::warning (this, "Open", error);
		}

		break;
	    }
	case WelcomeDialog::Choice::Template:
	    chooseNewWallpaper ();
	    showAddAsset ();
	    break;
	case WelcomeDialog::Choice::ViewAll:
	    chooseProject ();
	    break;
	case WelcomeDialog::Choice::None:
	    break;
    }
}

void EditorWindow::chooseLibraryItem (
    const QString& title, const std::vector<WallpaperEngine::Editor::WallpaperSource::Item>& items
) {
    if (items.empty ()) {
	QMessageBox::information (this, title, "There are no wallpapers here.");

	return;
    }

    WallpaperPicker picker (title, items, this);

    if (picker.exec () != QDialog::Accepted || !picker.chosen ()) {
	return;
    }

    const auto item = *picker.chosen ();
    bool startOver = false;

    if (std::filesystem::exists (WallpaperEngine::Editor::WallpaperSource::workingCopyPath (item, m_workspace))) {
	QMessageBox box (this);

	box.setWindowTitle ("Working copy");
	box.setText ("You already have a working copy of \"" + QString::fromStdString (item.title) + "\".");
	box.setInformativeText ("Continue with it, or start over from the original (your copy is deleted)?");

	auto* keep = box.addButton ("Continue my copy", QMessageBox::AcceptRole);
	auto* fresh = box.addButton ("Start over", QMessageBox::DestructiveRole);

	box.addButton (QMessageBox::Cancel);
	box.exec ();

	if (box.clickedButton () == static_cast<QAbstractButton*> (fresh)) {
	    startOver = true;
	} else if (box.clickedButton () != static_cast<QAbstractButton*> (keep)) {
	    return;
	}
    }

    QString error;

    if (!openItem (item, startOver, &error)) {
	QMessageBox::warning (this, "Open", error);
    }
}

void EditorWindow::chooseFromLibrary () {
    if (!maybeSave ()) {
	return;
    }

    std::vector<WallpaperEngine::Editor::WallpaperSource::Item> items;

    for (const auto& root : libraryRoots ()) {
	auto found = WallpaperEngine::Editor::WallpaperSource::listWallpapers (root);

	items.insert (items.end (), found.begin (), found.end ());
    }

    if (items.empty () && libraryRoots ().empty ()) {
	QMessageBox::information (
	    this, "Workshop library",
	    "No Steam Workshop folder for Wallpaper Engine was found. Open a folder or a backup instead, or set "
	    "LWE_WORKSHOP_DIR."
	);

	return;
    }

    chooseLibraryItem ("Open from the Workshop library", items);
}

void EditorWindow::chooseFromBackup () {
    if (!maybeSave ()) {
	return;
    }

    QSettings settings = editorSettings ();
    const QString folder = QFileDialog::getExistingDirectory (
	this, "The backup folder (or one backed up wallpaper)", settings.value ("backupRoot").toString ()
    );

    if (folder.isEmpty ()) {
	return;
    }

    settings.setValue ("backupRoot", folder);

    if (!WallpaperEngine::Editor::WallpaperSource::describe (folder.toStdString ()).id.empty ()) {
	QString error;

	if (!openPath (folder.toStdString (), &error)) {
	    QMessageBox::warning (this, "Open", error);
	}

	return;
    }

    chooseLibraryItem (
	"Open from a backup", WallpaperEngine::Editor::WallpaperSource::listWallpapers (folder.toStdString ())
    );
}

void EditorWindow::saveAsClicked () {
    if (m_project == nullptr && !m_video) {
	return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText (
	this, "Save As", "Choose a new project name:", QLineEdit::Normal, projectTitle (), &ok
    );

    if (!ok || name.trimmed ().isEmpty ()) {
	return;
    }

    QString error;

    std::filesystem::create_directories (m_workspace);

    const auto folder
	= WallpaperEngine::Editor::WallpaperSource::newProjectPath (name.trimmed ().toStdString (), m_workspace);

    if (!saveAs (folder, &error)) {
	QMessageBox::warning (this, "Save as", error);

	return;
    }

    if (m_video) {
	m_video->title = name.trimmed ().toStdString ();
	m_videoDirty = true;
	m_videoPanel->setSettings (*m_video);
	updateActions ();
    } else {
	setProjectTitle (name);
    }

    saveClicked ();
}

void EditorWindow::chooseExportWallpaper () {
    if (m_project == nullptr && !m_video) {
	return;
    }

    const QString parent = QFileDialog::getExistingDirectory (
	this, "Export into which folder? (a folder named after the project is made inside)"
    );

    if (parent.isEmpty ()) {
	return;
    }

    QString error;
    const auto folder = WallpaperEngine::Editor::WallpaperSource::newProjectPath (
	projectTitle ().toStdString (), parent.toStdString ()
    );

    if (!exportWallpaperFolder (folder, &error)) {
	QMessageBox::warning (this, "Export", error);
    }
}

QString EditorWindow::workshopUrl () const {
    const QString id = uploadedItemId ();

    return id.isEmpty () ? QString () : "https://steamcommunity.com/sharedfiles/filedetails/?id=" + id;
}

std::optional<WallpaperEngine::Editor::PublishFolder::ItemId> EditorWindow::itemToUpdate () const {
    using WallpaperEngine::Editor::PublishFolder::pathFor;
    using WallpaperEngine::Editor::PublishFolder::readItemId;

    if ((m_project == nullptr && !m_video) || !m_folder) {
	return std::nullopt;
    }

    const auto own = readItemId (*m_folder);

    if (own) {
	if (!own->id.empty () && WallpaperEngine::Editor::PublishFolder::readUpdateMarker (*m_folder) == own->id) {
	    return own;
	}
    }

    if (auto earlier = readItemId (pathFor (m_workspace, projectTitle ().toStdString ()))) {
	return earlier;
    }

    return own;
}

QString EditorWindow::uploadedItemId () const {
    const auto item = itemToUpdate ();

    return item ? QString::fromStdString (item->id) : QString ();
}

bool EditorWindow::exportForPublishing (std::filesystem::path* folder, QString* error, bool asNewItem) {
    using WallpaperEngine::Editor::PublishFolder::carryItemId;
    using WallpaperEngine::Editor::PublishFolder::dropItemId;
    using WallpaperEngine::Editor::PublishFolder::pathFor;

    if (m_project == nullptr && !m_video) {
	if (error != nullptr) {
	    *error = "there is no project to publish";
	}

	return false;
    }

    const auto target = pathFor (m_workspace, projectTitle ().toStdString ());
    std::error_code ignored;
    const auto earlier = itemToUpdate ();

    if (std::filesystem::exists (target, ignored)) {
	if (!std::filesystem::is_regular_file (target / "project.json", ignored)) {
	    if (error != nullptr) {
		*error = "the folder " + QString::fromStdString (target.string ())
		    + " exists and is not an earlier export";
	    }

	    return false;
	}

	std::filesystem::remove_all (target, ignored);
    }

    if (!exportWallpaperFolder (target, error)) {
	return false;
    }

    if (asNewItem) {
	if (!dropItemId (target)) {
	    if (error != nullptr) {
		*error = "the item id could not be taken out of the new export";
	    }

	    return false;
	}
    } else if (earlier && !carryItemId (target, *earlier)) {
	if (error != nullptr) {
	    *error = "the earlier item id could not be written into the new export";
	}

	return false;
    }

    if (folder != nullptr) {
	*folder = target;
    }

    return true;
}

QString EditorWindow::weManagerProgram () {
    const QString named = qEnvironmentVariable ("LWE_WE_MANAGER");

    if (!named.isEmpty ()) {
	return QFileInfo (named).isExecutable () ? named : QString ();
    }

    for (const char* name : { "we-manager", "we_manager" }) {
	const QString found = QStandardPaths::findExecutable (name);

	if (!found.isEmpty ()) {
	    return found;
	}
    }

    return {};
}

// the rules that decide whether an item is removed again, as the original's Workshop Rules window says them
bool EditorWindow::showWorkshopRules () {
    QMessageBox rules (this);

    rules.setWindowTitle ("Workshop Rules");
    rules.setText (
	"Before submitting your wallpaper to the Workshop, make sure that it does not violate the Steam Terms of "
	"Service, otherwise it will be removed:"
    );
    rules.setInformativeText (
	"In particular, the following rules exist for wallpapers, the preview image and description:\n\n"
	"- No photographic/real life pornography or nudity\n- No offensive content or violence/gore\n- No copyright "
	"infringements\n"
	"- No advertisements\n- No misleading previews"
    );
    rules.setStandardButtons (QMessageBox::Ok | QMessageBox::Cancel);

    return rules.exec () == QMessageBox::Ok;
}

std::filesystem::path EditorWindow::applyLibrary () {
    const QString override = qEnvironmentVariable ("LWE_EDITOR_LIBRARY");

    if (!override.isEmpty ()) {
	return override.toStdString ();
    }

    return (dataRoot () + "/editor-library").toStdString ();
}

// the open project as a wallpaper folder in the library: replaced when it is ours (a project.json from an earlier
// apply), anything else in its place is left alone
bool EditorWindow::exportForApplying (std::filesystem::path* folder, QString* error) {
    if (m_project == nullptr && !m_video) {
	if (error != nullptr) {
	    *error = "there is no project to apply";
	}

	return false;
    }

    std::error_code ignored;
    const auto target
	= WallpaperEngine::Editor::PublishFolder::applyPathFor (applyLibrary (), projectTitle ().toStdString ());

    std::filesystem::create_directories (target.parent_path (), ignored);

    if (std::filesystem::exists (target, ignored)) {
	if (!std::filesystem::is_regular_file (target / "project.json", ignored)) {
	    if (error != nullptr) {
		*error = "the folder " + QString::fromStdString (target.string ())
		    + " exists and is not an earlier export";
	    }

	    return false;
	}

	std::filesystem::remove_all (target, ignored);
    }

    if (!exportWallpaperFolder (target, error)) {
	return false;
    }

    if (folder != nullptr) {
	*folder = target;
    }

    return true;
}

void EditorWindow::applyWallpaper () {
    if (m_project == nullptr && !m_video) {
	return;
    }

    QString error;
    std::filesystem::path folder;

    if (m_folder && hasUnsavedChanges () && !save (&error)) {
	QMessageBox::warning (this, "Apply Wallpaper", error);

	return;
    }

    if (!exportForApplying (&folder, &error)) {
	QMessageBox::warning (this, "Apply Wallpaper", error);

	return;
    }

    const QString program = weManagerProgram ();
    const QString shown = QString::fromStdString (folder.string ());

    if (program.isEmpty () || !QProcess::startDetached (program, { "--apply", shown })) {
	QMessageBox::information (
	    this, "Apply Wallpaper",
	    "The wallpaper is ready in the library folder:\n\n" + shown
		+ "\n\nOpen we_manager and choose it from the library of the wallpaper editor to show it. "
		  "(we_manager was not found on the PATH, set LWE_WE_MANAGER to its program to apply from here.)"
	);

	return;
    }

    statusBar ()->showMessage ("handed " + shown + " to we_manager to apply", 8000);
}

void EditorWindow::publishToWorkshop () {
    if (m_project == nullptr && !m_video) {
	return;
    }

    // the original's Workshop Rules window, once before the first upload
    {
	QSettings settings = editorSettings ();

	if (!settings.value ("workshopRulesSeen", false).toBool ()) {
	    if (!showWorkshopRules ()) {
		return;
	    }

	    settings.setValue ("workshopRulesSeen", true);
	}
    }

    bool asNewItem = false;
    const QString item = uploadedItemId ();

    if (!item.isEmpty ()) {
	QMessageBox ask (this);

	ask.setWindowTitle ("Share Wallpaper on Workshop");
	ask.setText ("This wallpaper is already on the Workshop (item " + item + ").");
	ask.setInformativeText ("Update that item, or upload this wallpaper as a new item?");

	QPushButton* update = ask.addButton ("Update item", QMessageBox::AcceptRole);
	QPushButton* another = ask.addButton ("Upload as new item", QMessageBox::ActionRole);

	ask.addButton (QMessageBox::Cancel);
	ask.exec ();

	if (ask.clickedButton () == another) {
	    asNewItem = true;
	} else if (ask.clickedButton () != update) {
	    return;
	}
    }

    handToWeManager (asNewItem);
}

void EditorWindow::updateOnWorkshop () {
    const QString item = uploadedItemId ();

    if (item.isEmpty ()) {
	QMessageBox::information (
	    this, "Update Wallpaper on Workshop",
	    "This wallpaper has no Workshop item yet. Open an uploaded wallpaper from the Workshop library, or use "
	    "Share Wallpaper on Workshop first."
	);

	return;
    }

    const auto answer = QMessageBox::question (
	this, "Update Wallpaper on Workshop",
	"Send the changes to Workshop item " + item
	    + "?\n\nEveryone subscribed to it gets the new version. The change "
	      "note, title, description and visibility are confirmed in we_manager's window. If the item is not yours, "
	      "we_manager makes a new item instead."
    );

    if (answer == QMessageBox::Yes) {
	handToWeManager (false);
    }
}

void EditorWindow::handToWeManager (bool asNewItem) {
    if (m_project == nullptr && !m_video) {
	return;
    }

    QString error;
    std::filesystem::path folder;

    if (!exportForPublishing (&folder, &error, asNewItem)) {
	QMessageBox::warning (this, "Publish", error);

	return;
    }

    const QString program = weManagerProgram ();
    const QString shown = QString::fromStdString (folder.string ());

    if (program.isEmpty () || !QProcess::startDetached (program, { "--publish", shown })) {
	QMessageBox::information (
	    this, "Publish",
	    "The wallpaper folder is ready:\n\n" + shown
		+ "\n\nOpen we_manager, go to Workshop, press \"Publish a wallpaper...\" and choose this folder. "
		  "(we_manager was not found on the PATH, set LWE_WE_MANAGER to its program to open it from here.)"
	);

	return;
    }

    statusBar ()->showMessage ("handed " + shown + " to we_manager", 8000);
}

// the original's Project Settings window: title, scheme colour, preview picture (capture the preview or import a file),
// the scene's resolution, then what the Workshop page needs (description, genre tags, content rating)
QImage EditorWindow::projectSettingsPicture () {
    QImage picture;

    askProjectDetails (&picture);

    return picture;
}

void EditorWindow::askProjectDetails (QImage* grabInstead) {
    if (m_project == nullptr) {
	return;
    }

    const Details now = projectDetails ();
    QDialog dialog (this);
    auto* form = new QFormLayout (&dialog);
    auto* title = new QLineEdit (projectTitle ());
    auto* colour = new QPushButton;
    auto* thumbnail = new QLabel ("Missing");
    auto* capture = new QPushButton ("Capture preview");
    auto* import = new QPushButton ("Import file");
    auto* width = new QSpinBox;
    auto* height = new QSpinBox;
    auto* description = new QPlainTextEdit (now.description);
    auto* tags = new QLineEdit (now.tags.join (", "));
    auto* rating = new QComboBox;
    QColor chosenColour = schemeColor ();
    QImage chosenPreview;

    dialog.setWindowTitle ("Project Settings");
    dialog.setMinimumWidth (520);

    const auto paintColour = [colour, &chosenColour] {
	colour->setText (chosenColour.name ());
	colour->setStyleSheet (
	    QString ("QPushButton { background-color: %1; color: %2; border: 1px solid #2e323b; padding: 4px 12px; }")
		.arg (chosenColour.name (), chosenColour.lightnessF () > 0.5 ? "#000" : "#fff")
	);
    };

    paintColour ();
    connect (colour, &QPushButton::clicked, &dialog, [&] {
	const QColor picked = QColorDialog::getColor (chosenColour, &dialog, "Scheme color");

	if (picked.isValid ()) {
	    chosenColour = picked;
	    paintColour ();
	}
    });

    thumbnail->setFixedSize (128, 72);
    thumbnail->setAlignment (Qt::AlignCenter);
    thumbnail->setStyleSheet ("border: 1px solid #2e323b;");

    {
	const std::string current = stringField (m_project->project (), "preview", "");
	QImage existing;

	if (m_folder && !current.empty ()) {
	    existing.load (QString::fromStdString ((*m_folder / current).string ()));
	}

	if (!existing.isNull ()) {
	    thumbnail->setPixmap (
		QPixmap::fromImage (existing).scaled (thumbnail->size (), Qt::KeepAspectRatio, Qt::SmoothTransformation)
	    );
	}
    }

    capture->setEnabled (!previewPicture ().isNull ());
    connect (capture, &QPushButton::clicked, &dialog, [&] {
	chosenPreview = previewPicture ();
	thumbnail->setPixmap (
	    QPixmap::fromImage (chosenPreview)
		.scaled (thumbnail->size (), Qt::KeepAspectRatio, Qt::SmoothTransformation)
	);
    });
    connect (import, &QPushButton::clicked, &dialog, [&] {
	const QString file
	    = QFileDialog::getOpenFileName (&dialog, "Preview image", {}, "Pictures (*.png *.jpg *.jpeg *.bmp *.gif)");
	QImage picked (file);

	if (!picked.isNull ()) {
	    chosenPreview = picked;
	    thumbnail->setPixmap (
		QPixmap::fromImage (chosenPreview)
		    .scaled (thumbnail->size (), Qt::KeepAspectRatio, Qt::SmoothTransformation)
	    );
	}
    });

    width->setRange (1, 16384);
    height->setRange (1, 16384);
    width->setValue (sceneSize ().width ());
    height->setValue (sceneSize ().height ());
    description->setMinimumHeight (110);
    tags->setPlaceholderText ("Anime, Nature, Abstract");
    rating->addItems ({ "Everyone", "Questionable", "Mature" });
    rating->setCurrentText (now.rating);

    auto* previewRow = new QHBoxLayout;
    auto* previewButtons = new QVBoxLayout;
    auto* resolution = new QHBoxLayout;

    previewButtons->addWidget (capture);
    previewButtons->addWidget (import);
    previewRow->addWidget (thumbnail);
    previewRow->addLayout (previewButtons);
    resolution->addWidget (width);
    resolution->addWidget (new QLabel (QString::fromUtf8 ("\u00d7")));
    resolution->addWidget (height);
    resolution->addStretch (1);

    form->addRow (formHeading ("General"));
    form->addRow ("Title", title);
    form->addRow ("Scheme color", colour);
    form->addRow ("Preview image", previewRow);
    form->addRow (formHeading ("Scene"));
    form->addRow ("Resolution", resolution);
    form->addRow (formHeading ("Workshop"));
    form->addRow ("Description", description);
    form->addRow ("Genre tags", tags);
    form->addRow ("Content rating", rating);

    auto* buttons = okCancelBox (&dialog);

    form->addRow (buttons);

    if (grabInstead != nullptr) {
	dialog.show ();
	QApplication::processEvents ();
	*grabInstead = dialog.grab ().toImage ();

	return;
    }

    if (dialog.exec () == QDialog::Accepted) {
	Details chosen;

	chosen.description = description->toPlainText ();
	chosen.rating = rating->currentText ();

	for (const QString& tag : tags->text ().split (',', Qt::SkipEmptyParts)) {
	    chosen.tags << tag.trimmed ();
	}

	setProjectDetails (chosen);

	if (title->text ().trimmed () != projectTitle ()) {
	    setProjectTitle (title->text ());
	}

	if (chosenColour != schemeColor ()) {
	    setSchemeColor (chosenColour);
	}

	if (!chosenPreview.isNull () && !setPreviewImage (chosenPreview)) {
	    QMessageBox::information (
		this, "Preview image", "Save the project into a folder first, the preview picture is a file of it."
	    );
	}

	setSceneResolution (width->value (), height->value ());
    }
}

void EditorWindow::saveClicked () {
    QString error;

    if (!save (&error)) {
	QMessageBox::warning (this, "Save", error);
    }
}
}
