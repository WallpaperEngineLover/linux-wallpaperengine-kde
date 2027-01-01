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
#include "PsdImport.h"
#include "PuppetImport.h"
#include "PuppetSheetDialog.h"
#include "PuppetWarpDialog.h"
#include "QuickEffectsDialog.h"
#include "RatingBoxes.h"
#include "ShaderDialog.h"
#include "TexturePanel.h"
#include "TimelineDialog.h"
#include "TranslationsDialog.h"
#include "UiTranslation.h"
#include "UserPropertyDialog.h"
#include "WallpaperEngine/Editor/AppearanceEdit.h"
#include "WallpaperEngine/Editor/AssimpScene.h"
#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/ModelCompiler.h"
#include "WallpaperEngine/Editor/PuppetCompiler.h"
#include "WallpaperEngine/Editor/PuppetFile.h"
#include "WallpaperEngine/Editor/PuppetMath.h"
#include "WallpaperEngine/Editor/SkeletalIkPreview.h"
#include "WallpaperEngine/Editor/SkeletalModel.h"
#include "WallpaperEngine/Editor/TextureChannels.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"
#include "WallpaperEngine/Editor/UserProperty.h"
#include "WallpaperEngine/Render/ImageDecoder.h"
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
#include "WallpaperEngine/Editor/CustomEffect.h"
#include "WallpaperEngine/Editor/DropPlace.h"
#include "WallpaperEngine/Editor/EffectPackager.h"
#include "WallpaperEngine/Editor/EmbeddedTextures.h"
#include "WallpaperEngine/Editor/FbxReader.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/MaterialSchema.h"
#include "WallpaperEngine/Editor/ModelFeatures.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/PsdPuppet.h"
#include "WallpaperEngine/Editor/PublishFolder.h"
#include "WallpaperEngine/Editor/PuppetAttachments.h"
#include "WallpaperEngine/Editor/PuppetDepth.h"
#include "WallpaperEngine/Editor/SceneMotion.h"
#include "WallpaperEngine/Editor/ScriptSnippets.h"
#include "WallpaperEngine/Editor/StyledJsonWriter.h"
#include "WallpaperEngine/Editor/TexturePreview.h"
#include "WallpaperEngine/Editor/WebWallpaper.h"
#include "WallpaperEngine/Logging/Log.h"

#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <numbers>
#include <random>
#include <set>
#include <sstream>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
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
#include <QScopeGuard>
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
#include <QTextBlock>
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

namespace PuppetFile = WallpaperEngine::Editor::PuppetFile;

using nlohmann::json;
using WallpaperEngine::Editor::boolField;
using WallpaperEngine::Editor::firstPass;
using WallpaperEngine::Editor::hasInteger;
using WallpaperEngine::Editor::hasNumber;
using WallpaperEngine::Editor::hasString;
using WallpaperEngine::Editor::intField;
using WallpaperEngine::Editor::listField;
using WallpaperEngine::Editor::numberField;
using WallpaperEngine::Editor::ProjectBuilder;
using WallpaperEngine::Editor::readText;
using WallpaperEngine::Editor::stringField;
using WallpaperEngine::Editor::tryReadBytes;
using WallpaperEngine::Editor::tryReadText;
using WallpaperEngine::Editor::UndoStep;

namespace Editor {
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
    constexpr int OPTIONS_ROLE = Qt::UserRole + 8;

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

    std::optional<LayerSpace> layerSpaceOf (const json& object) {
	const auto origin = PropertyEditors::vectorField (object, "origin");

	if (!origin || origin->size () < 2) {
	    return std::nullopt;
	}

	const auto scale = PropertyEditors::vectorField (object, "scale");
	const bool scaled = scale && scale->size () >= 2;
	const double turn = angleOf (object);
	const glm::dvec2 middle = alignedMiddle (object);
	LayerSpace space { *origin, scaled ? (*scale)[0] : 1.0, scaled ? (*scale)[1] : 1.0, std::cos (turn),
			   std::sin (turn) };
	const QPointF drawn = space.place (middle.x, middle.y);

	space.origin = { drawn.x (), drawn.y () };

	return space;
    }

    std::optional<QRectF> boundsOf (const json& object) {
	const auto space = layerSpaceOf (object);

	if (!space) {
	    return std::nullopt;
	}

	const auto size = PropertyEditors::vectorField (object, "size");
	const bool sized = size && size->size () >= 2;
	const double width = (sized ? (*size)[0] : 64.0) * std::abs (space->sx);
	const double height = (sized ? (*size)[1] : 64.0) * std::abs (space->sy);

	return QRectF (space->origin[0] - width / 2.0, space->origin[1] - height / 2.0, width, height);
    }

    std::string layerKind (const json& object) {
	for (const char* key : { "image", "text", "particle", "light", "sound", "camera", "model", "path" }) {
	    if (object.contains (key)) {
		return key;
	    }
	}

	return {};
    }

    // the icon of a layer in the list: the original's star for a particle system, a picture for an image, a rectangle
    // for a solid, and so on
    QIcon layerIcon (const json& object, bool) {
	const QColor colour = Colours::text;

	if (!Icons::available ()) {
	    return {};
	}

	if (WallpaperEngine::Editor::boolField (object, "locktransforms", false)) {
	    return Icons::icon ("lock", QColor (0xd9, 0x82, 0x0b), 14, true);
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

	if (object.contains ("path")) {
	    return Icons::icon ("pencil-alt", colour, 14);
	}

	if (hasString (object, "image")
	    && object["image"].get<std::string> ().find ("solidlayer") != std::string::npos) {
	    return Icons::icon ("square", colour, 14);
	}

	return Icons::icon ("image", colour, 14, true);
    }

    QString kindOf (const json& object) {
	for (const char* key : { "image", "particle", "sound", "text", "light", "model", "camera", "path" }) {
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
	    // a click that waits must not close or change the project below the caller
	    QApplication::processEvents (QEventLoop::ExcludeUserInputEvents);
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

    bool writePreview (const std::filesystem::path& path, const QImage& picture) {
	QByteArray jpeg;
	QBuffer buffer (&jpeg);

	return buffer.open (QIODevice::WriteOnly)
	    && picture.convertToFormat (QImage::Format_RGB32).save (&buffer, "JPEG", 90)
	    && writeFile (path, jpeg.constData (), static_cast<size_t> (jpeg.size ()));
    }
}

void EditorWindow::viewportPressed (QPointF point, Qt::KeyboardModifiers modifiers) {
    m_dragId = -1;
    m_resizeId = -1;
    m_rotateId = -1;
    m_dragAxis = -1;
    m_pressedAt = point;
    m_pressedWith = modifiers;
    m_pressMoved = false;
    m_viewport->setGrabbed (true);

    m_pressedPath = pressOnPath (point);

    if (m_pressedPath) {
	return;
    }

    if (scenePerspective ()) {
	if (pressOnSpaceGizmo (point)) {
	    return;
	}

	m_viewport->setGrabbed (false);
    } else {
	const auto gizmo = m_viewport->gizmo ();
	const bool locked = m_form != nullptr && m_form->locked ();

	if (modifiers.testAnyFlags (Qt::ShiftModifier | Qt::ControlModifier)) {
	    clickLayer (point, modifiers);
	} else if (pressOnSelection (point, gizmo, locked)) {
	    return;
	} else {
	    const auto layers = layersUnder (point);

	    m_dragId = holdsSelected (point, layers) ? m_selected : layers.empty () ? -1 : layers.front ();
	    m_dragX = point.x ();
	    m_dragY = point.y ();

	    const auto selected = selectedLayerIds ();

	    // one of several selected layers takes the others along
	    if (m_dragId >= 0 && std::find (selected.begin (), selected.end (), m_dragId) == selected.end ()) {
		selectObject (m_dragId);
	    }

	    if (m_dragId < 0) {
		m_viewport->setGrabbed (false);
	    }

	    if (gizmo == ViewportWidget::Gizmo::Rotate || gizmo == ViewportWidget::Gizmo::Scale || locked
		|| (m_form != nullptr && m_form->locked ())) {
		m_dragId = -1;
	    }
	}
    }

    if (!modifiers.testFlag (Qt::ShiftModifier)) {
	m_steps.start (m_selected);
	m_stepTimer.start ();
    }
}

// the selected layer is dragged by its middle, where the original has its gizmo, whatever is in front of it, and
// anywhere when holding the button went on to it
bool EditorWindow::holdsSelected (QPointF point, const std::vector<int>& layers) const {
    constexpr double REACH = 12.0;

    if (std::find (layers.begin (), layers.end (), m_selected) == layers.end ()) {
	return false;
    }

    const auto bounds = boundsOf (inScene (*m_project->scene ().object (m_selected)));

    return m_steppedTo == m_selected
	|| (bounds
	    && QLineF (m_viewport->toWidget (point), m_viewport->toWidget (bounds->center ())).length () <= REACH);
}

void EditorWindow::clickLayer (QPointF point, Qt::KeyboardModifiers modifiers) {
    const auto layers = layersUnder (point);

    if (layers.empty ()) {
	return;
    }

    const int id = layers.front ();

    if (!modifiers.testAnyFlags (Qt::ShiftModifier | Qt::ControlModifier)) {
	selectObject (id);

	return;
    }

    std::vector<int> selected = selectedLayerIds ();
    const auto had = std::find (selected.begin (), selected.end (), id);

    if (had == selected.end ()) {
	selected.push_back (id);
    } else if (!modifiers.testFlag (Qt::ShiftModifier)) {
	selected.erase (had);
    }

    selectLayers (selected);
}

void EditorWindow::stepThroughLayers () {
    const int id = m_steps.next (layersUnder (m_pressedAt), m_selected);

    if (id < 0) {
	m_stepTimer.stop ();

	return;
    }

    m_steppedTo = id;
    // the click that ends the hold does not take the first layer again
    m_pressMoved = true;
    selectObject (id);

    if (m_dragId >= 0) {
	m_dragId = m_form != nullptr && m_form->locked () ? -1 : id;
    }
}

bool EditorWindow::pressOnSelection (QPointF point, ViewportWidget::Gizmo gizmo, bool locked) {
    if (m_project == nullptr || m_selected < 0) {
	return false;
    }

    if (const json* object = m_project->scene ().object (m_selected)) {
	const json placed = inScene (*object);

	if (const auto bounds = boundsOf (placed)) {
	    const QPointF at = m_viewport->toWidget (point);
	    const double angle = angleOf (placed);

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
		m_rotateFrom = angle;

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
    connect (m_viewport, &ViewportWidget::moved, this, &EditorWindow::viewportMoved);
    connect (m_viewport, &ViewportWidget::released, this, &EditorWindow::viewportReleased);
    // the original's time between two layers
    m_stepTimer.setInterval (700);
    connect (&m_stepTimer, &QTimer::timeout, this, &EditorWindow::stepThroughLayers);
}

void EditorWindow::viewportMoved (QPointF point) {
    if (point != m_pressedAt) {
	m_pressMoved = true;
	m_stepTimer.stop ();
    }

    if (m_spaceDrag) {
	dragSpace (point, false);

	return;
    }

    if (m_pathDrag) {
	dragPath (point, false);

	return;
    }

    if (m_rotateId >= 0) {
	m_rotateAngle = std::atan2 (point.y () - m_rotateCentre.y (), point.x () - m_rotateCentre.x ()) - M_PI / 2.0;
	m_viewport->setSelectionAngle (m_rotateAngle);
    } else if (m_resizeId >= 0) {
	const QPointF local = turnedAbout (point, m_resizeCentre, -m_rotateAngle);
	const double fx = std::abs (local.x () - m_resizeCentre.x ()) / std::max (1e-6, m_resizeHalf.width ());
	const double fy = std::abs (local.y () - m_resizeCentre.y ()) / std::max (1e-6, m_resizeHalf.height ());

	m_resizeFactor = std::max (0.05, std::max (fx, fy));
	m_viewport->setSelection (QRectF (
	    m_resizeCentre.x () - m_resizeHalf.width () * m_resizeFactor,
	    m_resizeCentre.y () - m_resizeHalf.height () * m_resizeFactor, m_resizeHalf.width () * 2.0 * m_resizeFactor,
	    m_resizeHalf.height () * 2.0 * m_resizeFactor
	));
    } else if (m_dragId >= 0) {
	const auto [dx, dy] = dragDelta (point);

	dragObject (m_dragId, dx, dy, false);
    }
}

void EditorWindow::viewportReleased (QPointF point) {
    m_stepTimer.stop ();

    if (m_spaceDrag) {
	dragSpace (point, true);

	return;
    }

    if (m_pathDrag) {
	dragPath (point, true);

	return;
    }

    if (scenePerspective ()) {
	if (!m_pressMoved && !m_pressedPath && point == m_pressedAt) {
	    clickLayer (point, m_pressedWith);
	}

	return;
    }

    if (m_rotateId >= 0) {
	const int id = m_rotateId;

	m_rotateId = -1;

	if (movedLayers ().size () > 1) {
	    const glm::dvec3 middle = movedMiddle ();

	    changeSelected (
		glm::translate (glm::dmat4 (1.0), middle)
		* glm::rotate (glm::dmat4 (1.0), m_rotateAngle - m_rotateFrom, glm::dvec3 (0.0, 0.0, 1.0))
		* glm::translate (glm::dmat4 (1.0), -middle)
	    );
	} else if (const LayerPose up = parentPose (id); !rotateObject (id, up.turn () * (m_rotateAngle - up.rz))) {
	    updateSelectionOutline ();
	}

	return;
    }

    if (m_resizeId >= 0) {
	const int id = m_resizeId;

	m_resizeId = -1;

	if (std::abs (m_resizeFactor - 1.0) > 1e-3 && movedLayers ().size () > 1) {
	    const glm::dvec3 middle = movedMiddle ();

	    changeSelected (
		glm::translate (glm::dmat4 (1.0), middle) * glm::scale (glm::dmat4 (1.0), glm::dvec3 (m_resizeFactor))
		* glm::translate (glm::dmat4 (1.0), -middle)
	    );
	} else if (std::abs (m_resizeFactor - 1.0) > 1e-3) {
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

	countFrame ();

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
    m_objects->setObjectName ("layers");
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
	const int effect = item->data (0, EFFECT_ROLE).toInt ();
	const int pass = item->data (0, PASS_ROLE).toInt ();

	if (item->data (0, MASK_SLOT_ROLE).isValid ()) {
	    const size_t slot = static_cast<size_t> (item->data (0, MASK_SLOT_ROLE).toInt ());

	    if (const QString mode = item->data (0, MASK_MODE_ROLE).toString (); !mode.isEmpty ()) {
		paintEffectMask (effect, pass, slot, mode);
	    } else {
		chooseEffectTexture (effect, pass, slot);
	    }

	    return;
	}

	if (column != 1 || !item->data (0, EFFECT_ROLE).isValid () || !item->data (0, KEY_ROLE).isValid ()) {
	    return;
	}

	const QString key = item->data (0, KEY_ROLE).toString ();

	if (item->data (0, OPTIONS_ROLE).isValid ()) {
	    const QStringList labels = item->data (0, OPTIONS_ROLE).toStringList ();
	    const QVariantList values = item->data (1, OPTIONS_ROLE).toList ();
	    bool ok = false;
	    const QString chosen = QInputDialog::getItem (
		this, item->text (0), item->text (0), labels,
		std::max (0, static_cast<int> (values.indexOf (item->data (1, Qt::UserRole)))), false, &ok
	    );

	    if (ok) {
		setEffectCombo (effect, pass, key.toStdString (), values[labels.indexOf (chosen)].toInt ());
	    }

	    return;
	}

	const json shown = json::parse (item->data (1, Qt::UserRole).toString ().toStdString (), nullptr, false);

	if (shown.is_discarded () || shown.is_null ()) {
	    return;
	}

	if (auto value = PropertyEditors::edit (this, key, shown)) {
	    setEffectConstant (effect, pass, key, std::move (*value));
	}
    });
    connect (m_effectSettings, &QTreeWidget::customContextMenuRequested, this, [this] (const QPoint& where) {
	auto* item = m_effectSettings->itemAt (where);

	if (item == nullptr || !item->data (0, EFFECT_ROLE).isValid ()) {
	    return;
	}

	QMenu menu (this);

	fillEffectSettingMenu (&menu, item);
	menu.exec (m_effectSettings->viewport ()->mapToGlobal (where));
    });
    connect (m_effectSettings, &QTreeWidget::itemChanged, this, [this] (QTreeWidgetItem* item, int column) {
	if (column == 0 && item->parent () == nullptr && item->data (0, EFFECT_ROLE).isValid ()) {
	    const int id = item->data (0, EFFECT_ROLE).toInt ();
	    const bool shown = item->checkState (0) == Qt::Checked;

	    // the change rebuilds the tree the item is in
	    QTimer::singleShot (0, this, [this, id, shown] { setEffectShown (id, shown); });
	}
    });
}

void EditorWindow::fillEffectSettingMenu (QMenu* menu, const QTreeWidgetItem* item) {
    const int effect = item->data (0, EFFECT_ROLE).toInt ();

    if (item->parent () == nullptr) {
	fillBindingMenu (menu->addMenu ("Visible"), { "visible", effect });

	return;
    }

    const int pass = item->data (0, PASS_ROLE).toInt ();

    if (item->data (0, MASK_SLOT_ROLE).isValid ()) {
	const size_t slot = static_cast<size_t> (item->data (0, MASK_SLOT_ROLE).toInt ());

	if (const QString mode = item->data (0, MASK_MODE_ROLE).toString (); !mode.isEmpty ()) {
	    menu->addAction ("Paint...", this, [this, effect, pass, slot, mode] {
		paintEffectMask (effect, pass, slot, mode);
	    });
	}

	menu->addAction ("Choose Texture...", this, [this, effect, pass, slot] {
	    chooseEffectTexture (effect, pass, slot);
	});
	menu->addAction ("Back to the default", this, [this, effect, pass, slot] {
	    setEffectTexture (effect, pass, slot, QString ());
	});
	menu->addSeparator ();
	fillTextureMenu (
	    menu, json::parse (item->data (1, Qt::UserRole).toString ().toStdString (), nullptr, false),
	    [this, effect, pass, slot] (const QString& name) { setEffectUserTexture (effect, pass, slot, name); }
	);

	return;
    }

    const std::string key = item->data (0, KEY_ROLE).toString ().toStdString ();

    if (item->data (0, OPTIONS_ROLE).isValid ()) {
	menu->addAction ("Back to the default", this, [this, effect, pass, key] {
	    setEffectCombo (effect, pass, key, std::nullopt);
	});

	return;
    }

    fillBindingMenu (menu, { key, effect, pass });
    menu->addSeparator ();
    menu->addAction ("Back to the default", this, [this, effect, pass, key] {
	setEffectConstant (effect, pass, QString::fromStdString (key), json ());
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

    connect (m_objects, &QTreeWidget::itemSelectionChanged, this, [this] {
	const auto rows = m_objects->selectedItems ();
	const bool several = rows.size () > 1;

	// the rows of several layers come and go with the second one
	if (m_rebuilding || m_changingSeveral) {
	    return;
	}

	// a layer that Ctrl took out of the selection is still the list's current one
	if (!rows.isEmpty () && !rows.contains (m_objects->currentItem ())) {
	    m_objects->setCurrentItem (rows.front (), 0, QItemSelectionModel::NoUpdate);
	}

	if (several || m_severalShown) {
	    m_severalShown = several;
	    rebuildProperties ();
	}

	refreshGlobalTimeline ();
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

void EditorWindow::log (const QString& line) const {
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

    connect (m_sceneForm, &PropertyForm::bindingMenuRequested, this, &EditorWindow::fillRowMenu);
    connect (m_sceneForm, &PropertyForm::bindScriptRequested, this, [this] (const QString& key) {
	bindScript (WallpaperEngine::Editor::PropertyBinding::targetOf (key.toStdString ()));
    });
    connect (m_sceneForm, &PropertyForm::bindAnimationRequested, this, [this] (const QString& key) {
	bindAnimation (WallpaperEngine::Editor::PropertyBinding::targetOf (key.toStdString ()));
    });

    m_files = new QTreeWidget;
    m_files->setHeaderHidden (true);
    m_files->setIconSize (QSize (14, 14));
    m_filesTab = m_leftTabs->addTab (m_files, "Imported Files");
    connect (m_leftTabs, &QTabWidget::currentChanged, this, [this] (int tab) {
	if (tab == m_filesTab && std::exchange (m_filesStale, false)) {
	    m_files->clear ();
	    fillSceneFiles ();
	}
    });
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

namespace {
    constexpr const char* ASSET_MIME = "application/x-lwe-asset";

    bool droppable (const QString& kind) {
	return kind == "material" || kind == "particle" || kind == "model" || kind == "sound";
    }

    class AssetList : public QListWidget {
    protected:
	[[nodiscard]] QMimeData* mimeData (const QList<QListWidgetItem*>& items) const override {
	    if (items.size () != 1 || !droppable (items.front ()->data (Qt::UserRole + 2).toString ())) {
		return nullptr;
	    }

	    auto* data = new QMimeData;

	    data->setData (ASSET_MIME, items.front ()->data (Qt::UserRole + 1).toString ().toUtf8 ());

	    return data;
	}
    };
}

void EditorWindow::buildAssetsPane () {
    using namespace Colours;

    auto* assets = new AssetList;

    assets->setViewMode (QListView::IconMode);
    assets->setIconSize (QSize (34, 34));
    assets->setGridSize (QSize (100, 76));
    assets->setMovement (QListView::Static);
    assets->setDragEnabled (true);
    assets->setDragDropMode (QAbstractItemView::DragOnly);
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
    m_log->installEventFilter (this);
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
    connect (addProperty, &QPushButton::clicked, this, [this] { addUserProperty (); });
    auto* translations = new QPushButton ("Edit Translations");
    auto* userButtons = new QHBoxLayout;

    connect (translations, &QPushButton::clicked, this, [this] { editTranslations (); });
    userButtons->addWidget (addProperty);
    userButtons->addWidget (translations);
    userButtons->addStretch (1);
    userLayout->addLayout (userButtons);
    userLayout->addWidget (userList, 1);
    m_bottomTabs->addTab (m_userPropertiesPane, "User Properties");
    buildGlobalTimelinePane ();
}

void EditorWindow::buildPropertyPanels () {
    using namespace Colours;

    m_form = new PropertyForm;
    m_materialPanel = new MaterialPanel;
    m_materialPanel->setPictureProvider ([this] (const QString& name) { return texturePixmap (name); });
    m_propertiesStack = new QStackedWidget;
    m_propertiesStack->addWidget (m_form);
    m_propertiesStack->addWidget (m_materialPanel);
    m_form->setEffectTitles ([this] (const json& effect) { return effectTitle (effect); });
    m_form->setMaterialBlock ([this] (const QString& path) { return spriteMaterial (path); });
    m_texturePanel = new TexturePanel;
    m_propertiesStack->addWidget (m_texturePanel);
    connect (m_texturePanel, &TexturePanel::optionsChanged, this, [this] {
	retargetTexture (m_texturePath, [this] (auto& options) { m_texturePanel->apply (options); });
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
	    retargetTexture (m_texturePath, [&] (auto& options) {
		m_texturePanel->apply (options);
		options.bilateralKernel = kernel->value ();
		options.bilateralStrength = static_cast<float> (strength->value ());
	    });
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

	if (file.isEmpty ()) {
	    return;
	}

	auto options = textureOptionsOf (m_texturePath.mid (10).chopped (4).toStdString ());

	m_texturePanel->apply (options);

	if (!replaceTexturePicture (m_texturePath, file, options, &error)) {
	    QMessageBox::warning (this, "Replace Texture", error);
	}
    });
    m_rightTabs->addTab (m_propertiesStack, "Properties");
    connect (m_materialPanel, &MaterialPanel::changed, this, [this] (const json& material) {
	writeMaterial (m_materialPath, material);
	// a sprite's form can hold the same file, its next change would bring the old one back
	refreshSpriteMaterial ();
    });
    connect (m_materialPanel, &MaterialPanel::textureMenuRequested, this, &EditorWindow::fillTextureMenu);
    connect (m_materialPanel, &MaterialPanel::browseTextureRequested, this, [this] (int slot, const QString& combo) {
	browseMaterialTexture (slot, combo);
    });
}

void EditorWindow::connectPropertyForm () {
    connect (m_form, &PropertyForm::componentChanged, this, [this] (const QString& key, int component, double value) {
	forSelectedLayers ([this, key, component, value] {
	    const json* object = m_project->scene ().object (m_selected);
	    auto numbers = object != nullptr ? PropertyEditors::vectorField (*object, key.toStdString ().c_str ())
					     : std::nullopt;

	    if (!numbers) {
		numbers = std::vector<double> (3, key == "scale" ? 1.0 : 0.0);
	    }

	    if (component >= 0 && static_cast<size_t> (component) < numbers->size ()) {
		(*numbers)[static_cast<size_t> (component)] = value;
		formValue (key, json (PropertyEditors::formatVector (*numbers)));
	    }
	});
    });
    connect (m_form, &PropertyForm::valueChanged, this, [this] (const QString& key, const json& value) {
	forSelectedLayers ([this, key, value] { formValue (key, value); });
    });
    connect (m_form, &PropertyForm::sliderPressed, this, [this] {
	m_sliderDepth = m_project != nullptr ? m_project->scene ().undoDepth () : 0;
    });
    connect (m_form, &PropertyForm::sliderReleased, this, [this] {
	if (m_project != nullptr) {
	    m_project->scene ().joinSince (m_sliderDepth + 1);
	}

	rebuildProperties ();
    });
    connect (m_form, &PropertyForm::visibleToggled, this, [this] (bool shown) {
	if (m_selected >= 0 && !m_rebuilding) {
	    setVisible (m_selected, shown);
	}
    });
    connect (m_form, &PropertyForm::bindAnimationRequested, this, [this] (const QString& key) {
	bindAnimation (WallpaperEngine::Editor::PropertyBinding::targetOf (key.toStdString ()));
    });
    connect (m_form, &PropertyForm::pathAnimationRequested, this, &EditorWindow::askPathAnimation);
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
    connect (m_form, &PropertyForm::bindScriptRequested, this, [this] (const QString& key) {
	bindScript (WallpaperEngine::Editor::PropertyBinding::targetOf (key.toStdString ()));
    });
    connect (m_form, &PropertyForm::bindingMenuRequested, this, &EditorWindow::fillRowMenu);
    connect (m_form, &PropertyForm::clipActionRequested, this, &EditorWindow::changeClip);
    connect (m_form, &PropertyForm::clipAdded, this, &EditorWindow::addClip);
    connect (m_form, &PropertyForm::effectShown, this, [this] (int id, bool shown) { setEffectShown (id, shown); });
    connect (m_form, &PropertyForm::collisionConnectionRequested, this, [this] (int index, int layerId) {
	setCollisionConnection (index, layerId);
    });
    connect (m_form, &PropertyForm::pathActionRequested, this, [this] (PropertyForm::PathAction action, int point) {
	editPath (action, point);
    });
    connect (m_form, &PropertyForm::pathVectorChanged, this, [this] (int point, int part, const QString& value) {
	setPathVector (point, part, value);
    });
    connect (m_form, &PropertyForm::pathConnectionRequested, this, [this] (int layerId) {
	setPathConnection (layerId);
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
	if (!m_flyShift.none ()) {
	    setFlyShift ({});
	}
    });
    connect (m_viewport, &ViewportWidget::viewTurned, this, &EditorWindow::turnView);
    connect (m_viewport, &ViewportWidget::flySpeedChanged, this, [this] (double speed) {
	statusBar ()->showMessage ("Camera movement speed: " + QString::number (speed), 3000);
    });
    connect (m_form, &PropertyForm::cameraPathsRequested, this, [this] (bool add) { editCameraPaths (add); });
    connect (m_form, &PropertyForm::resetInstanceRequested, this, [this] { removeProperty ("instanceoverride"); });
    connect (m_form, &PropertyForm::editPuppetWarpRequested, this, [this] (int id) { editPuppetWarp (id); });
    connect (m_form, &PropertyForm::layerTextureRequested, this, [this] {
	if (const QString name = layerTextureName (m_selected);
	    name.isEmpty () || !showTexture ("materials/" + name + ".tex")) {
	    statusBar ()->showMessage ("The texture of this layer is not in the project", 5000);
	}
    });
    connect (m_form, &PropertyForm::layerMaterialRequested, this, [this] {
	const json* object = m_project != nullptr ? m_project->scene ().object (m_selected) : nullptr;
	const std::string material = object != nullptr ? stringField (modelOf (*object), "material") : std::string ();

	if (material.empty () || !showMaterial (QString::fromStdString (material))) {
	    statusBar ()->showMessage ("The material of this layer is not in the project", 5000);
	}
    });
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

	if (const std::string file = effectFileAt (row);
	    !file.empty () && WallpaperEngine::Editor::CustomEffect::isCustom (effectDefinition (file))) {
	    menu.addAction ("Edit Shaders", this, [this, file] { editShaders (file); });
	}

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
    // before the first show the splitter has no sizes of its own
    if (simple && isVisible () && m_rightTabs->isVisible ()) {
	m_sceneSizes = m_mainSplit->sizes ();
    }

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
	m_mainSplit->setSizes (m_sceneSizes.isEmpty () ? QList<int> { 250, 700, 300 } : m_sceneSizes);
	fillFiles ();
    }
}

void EditorWindow::fillFiles () {
    m_files->clear ();
    m_propertiesStack->setCurrentWidget (m_form);
    m_filesStale = false;

    if (!m_folder) {
	return;
    }

    std::error_code ignored;

    fillAssets ();

    m_filesStale = !m_video && m_leftTabs->currentIndex () != m_filesTab;

    if (!m_video) {
	if (!m_filesStale) {
	    fillSceneFiles ();
	}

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

	    std::string path = it->path ().lexically_relative (*m_folder).generic_string ();

	    if (m_project == nullptr || !m_project->isDeleted (path)) {
		paths.insert (std::move (path));
	    }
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
	connect (action, &QAction::triggered, this, [this, gizmo = tools[i].gizmo] { useGizmo (gizmo); });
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
    connect (m_gridAction, &QAction::toggled, m_viewport, &ViewportWidget::setShowGrid);
    connect (m_gridAction, &QAction::toggled, this, [this] {
	if (m_project != nullptr && scenePerspective ()) {
	    schedulePreview ();
	}
    });
    connect (m_selectionBoxAction, &QAction::toggled, m_viewport, &ViewportWidget::setShowSelectionBox);

    for (const auto& [action, key] :
	 { std::pair { m_gridAction, "view/grid" }, { m_selectionBoxAction, "view/selectionBox" } }) {
	const bool on = editorSettings ().value (key, true).toBool ();

	// the viewport starts with both on, a button that is off at the start does not tell it
	action->setChecked (!on);
	action->setChecked (on);
	connect (action, &QAction::toggled, this, [key = key] (bool now) { editorSettings ().setValue (key, now); });
    }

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
    connect (m_bottomPanelAction, &QAction::toggled, this, [this] (bool on) {
	m_bottomTabs->setVisible (on);

	if (!on) {
	    releaseTimeline ();
	}
    });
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
    const auto shown
	= [this, debug] (const char* label, const char* key, bool standard, void (EditorWindow::*show) (bool)) {
	      QAction* action = debug->addAction (label);

	      action->setCheckable (true);
	      connect (action, &QAction::toggled, this, show);
	      action->setChecked (editorSettings ().value (key, standard).toBool ());
	      connect (action, &QAction::toggled, this, [key] (bool on) { editorSettings ().setValue (key, on); });
	  };

    shown ("Show Particle Collision", "view/particleCollision", true, &EditorWindow::setShowParticleCollision);
    shown ("Show Particle Control Points", "view/controlPoints", false, &EditorWindow::setShowControlPoints);
    shown ("Show Hitboxes", "view/hitboxes", false, &EditorWindow::setShowHitboxes);
    shown ("Show Collision Capsules", "view/capsules", false, &EditorWindow::setShowCapsules);
    shown ("Show Puppet Mesh and Bones", "view/puppetOutline", false, &EditorWindow::setShowPuppetOutline);
    shown ("Show Light Cones", "view/lightCones", false, &EditorWindow::setShowLightCones);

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
    created->addAction ("Picture with Quick Effects...", this, &EditorWindow::chooseQuickEffects);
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
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("cube"), "Import Puppet from PSD", this, [this] {
	choosePsdPuppet (false);
    }));
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("cube"), "Reimport PSD Puppet", this, [this] {
	choosePsdPuppet (true);
    }));
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("volume-up"), "Import Sound", this, &EditorWindow::chooseSound));
    edit->addAction (menuGlyph ("cube"), "Import Model", this, [this] {
	const QString path
	    = QFileDialog::getOpenFileName (this, "Import Model", {}, "3D models (*.obj *.fbx *.osmodel)");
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
    m_sceneOnly.push_back (edit->addAction (menuGlyph ("star"), "Add Sprite", this, [this] {
	if (!scenePerspective ()) {
	    QMessageBox::warning (this, "Add Sprite", "Sprites can only be added to 3D scenes.");
	    return;
	}

	const QString path = QFileDialog::getOpenFileName (
	    this, "Add Sprite (cancel for the default sprite)", {},
	    "Pictures (*.png *.jpg *.jpeg *.gif *.webp *.bmp *.tga)"
	);
	QString error;

	if (addSprite (path, &error) < 0) {
	    QMessageBox::warning (this, "Add Sprite", error);
	}
    }));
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
	m_sceneSizes.clear ();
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

    for (int i = 0; i < 4; i++) {
	const char* const names[] = { "Assets", "Log", "User Properties", "Global Timeline" };
	const char* const glyphs[] = { "copy", "terminal", "user", "film" };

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

    const auto drawnWith = [this] { return std::pair { m_assets, m_preview->engine () }; };
    const auto before = drawnWith ();

    setAssets (assets->text ().trimmed ());

    if (!engine->text ().trimmed ().isEmpty ()) {
	setEngine (engine->text ().trimmed ());
    }

    if (m_project != nullptr && drawnWith () != before) {
	const auto selected = selectedLayerIds ();

	rebuildObjects ();
	keepSelected (selected);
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

    takeTyped ();

    if (hasUnsavedChanges ()) {
	QString error;

	if (QMessageBox::question (
		this, "Clean Project",
		"The files are looked for in the wallpaper as it was saved, and it has changes that are not. Save it "
		"now?"
	    )
	    != QMessageBox::Yes) {
	    return;
	}

	if (!mayOverwrite ()) {
	    return;
	}

	if (!save (&error)) {
	    QMessageBox::warning (this, "Clean Project", error);

	    return;
	}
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

    QStringList chosen;

    for (int i = 0; i < list->count (); i++) {
	if (list->item (i)->checkState () == Qt::Checked) {
	    chosen << list->item (i)->text ();
	}
    }

    const WallpaperEngine::Editor::UndoStep step (m_project->scene ());
    const QStringList kept = cleanFiles (chosen, [] (const QString& path) { return QFile::moveToTrash (path); });
    qsizetype moved = chosen.size () - kept.size ();

    if (!kept.isEmpty ()
	&& QMessageBox::question (
	       this, "Clean Project",
	       "These files could not be moved into the trash. Delete them for good?\n\n" + kept.join ("\n")
	   ) == QMessageBox::Yes) {
	moved += kept.size () - cleanFiles (kept, [] (const QString& path) { return QFile::remove (path); }).size ();
    }

    statusBar ()->showMessage (QString ("%1 files removed").arg (moved));
    fillFiles ();
}

// takes files of the saved project off the disk, those that stayed are returned. The undo list keeps what was in them:
// an older step may bring back a layer that needs them
QStringList EditorWindow::cleanFiles (const QStringList& files, const std::function<bool (const QString&)>& away) {
    QStringList kept;

    for (const QString& file : files) {
	const std::string path = file.toStdString ();
	auto before = sharedFile (path);

	if (!away (QString::fromStdString ((*m_folder / path).string ()))) {
	    kept << file;
	    continue;
	}

	if (before) {
	    m_project->scene ().recordFile (path, std::move (before), std::nullopt);
	} else {
	    m_project->removeFile (path);
	}
    }

    // the folder is that far already
    m_project->markFilesSaved ();
    m_project->scene ().markSaved ();
    updateActions ();

    return kept;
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

json EditorWindow::projectLocalization () const {
    const json* texts = WallpaperEngine::Editor::objectAt (m_project->project (), { "general", "localization" });

    return texts != nullptr ? *texts : json ();
}

void EditorWindow::storeUserProperties (const json& properties, const json& localization) {
    json general = m_project->project ().contains ("general") && m_project->project ()["general"].is_object ()
	? m_project->project ()["general"]
	: json::object ();

    general["properties"] = properties;

    if (localization.is_null ()) {
	general.erase ("localization");
    } else {
	general["localization"] = localization;
    }

    m_project->scene ().recordProjectValue (
	"general", m_project->project ().value ("general", json::object ()), general
    );
    m_project->setProjectValue ("general", general);
    refreshUserProperties ();
    updateActions ();
}

void EditorWindow::editTranslations () {
    if (m_project == nullptr || m_video) {
	return;
    }

    TranslationsDialog dialog (userProperties (), projectLocalization (), QDir (m_assets).filePath ("../locale"), this);

    askBeforeLosing (&dialog, [&dialog] { return dialog.result (); });

    if (dialog.exec () == QDialog::Accepted) {
	const auto [properties, localization] = dialog.result ();

	storeUserProperties (properties, localization);
    }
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

    const auto defaultOf
	= [] (const json& property) { return property.is_object () ? property.value ("value", json ()) : json (); };

    // the preview goes on with the new default
    if (defaultOf (properties.value (name, json ())) != defaultOf (entry)
	&& m_previewValues.remove (QString::fromStdString (name)) > 0) {
	m_preview->setProperties (m_previewValues);
    }

    properties[name] = std::move (entry);

    storeUserProperties (properties, projectLocalization ());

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
    m_project->scene ().recordProjectValue ("general", m_project->project ()["general"], general);
    m_project->setProjectValue ("general", general);
    refreshUserProperties ();
    updateActions ();

    return true;
}

void EditorWindow::askUserProperty (const std::string& name, const json& existing) {
    const json properties = userProperties ();
    QStringList taken;

    for (const auto& [key, entry] : properties.items ()) {
	taken << QString::fromStdString (key);
    }

    if (const auto made = UserPropertyDialog::ask (
	    this, name, existing, taken,
	    { .read = [this] (const std::string& path) { return projectText (path); },
	      .properties = properties,
	      .scene = !isWebProject () }
	)) {
	json property = made->property;

	// another property can have a picture of this name
	if (made->picture) {
	    property["image"] = freeFileName (stringField (property, "image"), *made->picture);
	}

	setUserProperty (made->name, property);

	if (made->picture) {
	    addCompanionFile (stringField (property, "image"), *made->picture);
	}
    }
}

void EditorWindow::addUserProperty () {
    if (m_project != nullptr && !m_video) {
	askUserProperty ({}, {});
    }
}

void EditorWindow::editUserProperty (const QString& name) {
    const json properties = userProperties ();
    const std::string key = name.toStdString ();

    if (m_project == nullptr || !properties.contains (key)) {
	return;
    }

    askUserProperty (key, properties[key]);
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
    const json& assetLocale (const QString& assets);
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
    } else if (label.starts_with ("user_")) {
	const json* english
	    = WallpaperEngine::Editor::objectAt (m_project->project (), { "general", "localization", "en-us" });

	if (english != nullptr) {
	    shownTitle = QString::fromStdString (stringField (*english, label.c_str (), label));
	}
    }

    if (type == "image") {
	shownTitle
	    = QString::fromStdString (std::filesystem::path (stringField (entry, "image", "")).filename ().string ());
    } else if (type == "divider" || type == "groupend") {
	shownTitle = type == "divider" ? "Divider" : "Group end";

	for (const auto& style : WallpaperEngine::Editor::UserProperty::dividerStyles ()) {
	    if (type == "divider" && stringField (entry, "style", "") == style.id) {
		shownTitle = style.label;
	    }
	}
    }

    auto* title = new QLabel (
	QString::fromStdString (WallpaperEngine::Editor::UserProperty::richText (shownTitle.toStdString ()))
    );

    title->setTextFormat (Qt::RichText);
    title->setOpenExternalLinks (true);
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

QString EditorWindow::settingLabel (const std::string& label) const {
    return PropertyEditors::panelLabel (assetLocale (m_assets), label);
}

namespace {
    // read once per assets folder; a folder without one is looked at again
    const json& assetLocale (const QString& assets) {
	static std::map<QString, json> known;
	static const json none = json::object ();

	if (const auto found = known.find (assets); found != known.end ()) {
	    return found->second;
	}

	QFile file (QDir (assets).filePath ("../locale/ui_en-us.json"));

	if (file.open (QIODevice::ReadOnly)) {
	    json locale = json::parse (file.readAll ().toStdString (), nullptr, false);

	    if (locale.is_object ()) {
		return known.emplace (assets, std::move (locale)).first->second;
	    }
	}

	return none;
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
	const json& locale = assetLocale (m_assets);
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
	    { "Path", "path", {} },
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

    if (effects && assetCreationOn ()) {
	addCreationButtons (dialog);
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
    } else if (id == "path") {
	addPath ();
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
    m_thumbnails.reset ();

    if (isWebProject ()) {
	schedulePreview ();
    }
}

void EditorWindow::setAssets (const QString& path) {
    m_assets = path;
    m_thumbnails.reset ();
    m_texturePictures.clear ();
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
		rebuildObjects ();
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

// a video has a live preview of its own: the button and the menu show that of the open wallpaper
void EditorWindow::showLivePreview () {
    for (QAction* action : { m_liveAction, m_runAction }) {
	const QSignalBlocker blocker (action);

	action->setChecked (livePreview ());
    }

    m_lowFpsAction->setEnabled (m_preview->live ());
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

	    // the playhead's message right behind must not take the place of the size
	    if (process == 0 || !m_preview->resizeLive (size) || !m_preview->setTimeline ("0.00000")) {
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
    m_preview->setTimeline ({});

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

    countFrame ();

    m_image = QImage ();
    m_viewport->setSceneSize (sceneSize ());
    m_viewport->setGlBacked (true);
    updateSpaceGizmo ();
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
    updateSpaceGizmo ();
}

void EditorWindow::newProject (int width, int height) {
    leaveVideoMode ();
    takeProject (ProjectBuilder::create2D ("Untitled", width, height));
    m_folder.reset ();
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

	takeProject (ProjectBuilder::open (readFile (scenePath), projectText));
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    leaveVideoMode ();
    m_folder = folder;
    takeOverDisk ();
    m_rebuildFailed = false;
    rebuildObjects ();

    if (m_rebuildFailed) {
	replaceProject (nullptr);
	m_folder.reset ();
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

namespace {
    QByteArray digestOf (const void* bytes, size_t size) {
	return QCryptographicHash::hash (
	    QByteArrayView (static_cast<const char*> (bytes), static_cast<qsizetype> (size)), QCryptographicHash::Sha1
	);
    }

    std::optional<QByteArray> contentOf (const std::filesystem::path& file) {
	const auto text = tryReadText (file);

	return text ? std::optional (digestOf (text->data (), text->size ())) : std::nullopt;
    }
}

// what another program wrote into the project.json of a video or a page stays, unless it was changed here too
void EditorWindow::takeForeignSettings () {
    using Settings = WallpaperEngine::Editor::VideoWallpaper::Settings;

    const auto now = WallpaperEngine::Editor::VideoWallpaper::readSettings (*m_folder);
    bool taken = false;

    if (!now) {
	return;
    }

    const auto take = [&] (auto member) {
	if ((*m_video).*member == m_videoSaved.*member && (*m_video).*member != (*now).*member) {
	    (*m_video).*member = (*now).*member;
	    taken = true;
	}
    };

    for (const auto text : { &Settings::title, &Settings::description, &Settings::contentRating, &Settings::violence,
			     &Settings::sexualContent, &Settings::file, &Settings::preview, &Settings::schemeColor }) {
	take (text);
    }

    take (&Settings::tags);

    if (taken) {
	m_videoPanel->setSettings (*m_video);
    }
}

bool EditorWindow::save (QString* error) {
    if (m_video && m_folder) {
	try {
	    // an untouched project.json stays as it is (the library's files carry keys and a layout of their own)
	    if (m_videoDirty || !std::filesystem::exists (*m_folder / "project.json")) {
		takeForeignSettings ();
		WallpaperEngine::Editor::VideoWallpaper::writeSettings (*m_folder, *m_video);
		m_videoSaved = *m_video;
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

    if (const QStringList changed = changedOnDisk (); !changed.isEmpty ()) {
	if (error != nullptr) {
	    *error = changed.join (", ")
		+ " was changed by another program since it was opened or saved here, File > Save can write over it";
	}

	return false;
    }

    std::string failed;
    const auto write = [this] (const std::string& name, const std::vector<uint8_t>& bytes) {
	// project.json is only written for a folder that has none or when a project value (the title, the preview) was
	// set; an opened one is otherwise left as it is
	const bool skipped
	    = name == "project.json" && std::filesystem::exists (*m_folder / name) && !m_project->projectChanged ();

	if (skipped) {
	    return true;
	}

	if (!writeFile (*m_folder / name, bytes.data (), bytes.size ())) {
	    return false;
	}

	// a save that fails with a later file must not take this one for another program's
	if (name == "scene.json" || name == "project.json") {
	    m_known[name] = digestOf (bytes.data (), bytes.size ());
	}

	return true;
    };

    if (!m_project->applyTo (*m_folder, failed, write)) {
	if (error != nullptr) {
	    *error = QString::fromStdString (failed) + " could not be written";
	}

	return false;
    }

    m_project->markFilesSaved ();
    m_project->scene ().markSaved ();
    m_project->markProjectSaved ();
    takeOverDisk ();
    updateActions ();
    statusBar ()->showMessage ("saved");

    return true;
}

QStringList EditorWindow::changedOnDisk () const {
    QStringList changed;

    if (!m_folder || m_project == nullptr) {
	return changed;
    }

    for (const auto& [name, known] : m_known) {
	// this one is only written when something in it was changed here
	if (name == "project.json" && !m_project->projectChanged ()) {
	    continue;
	}

	if (const auto now = contentOf (*m_folder / name); now && *now != known) {
	    changed << QString::fromStdString (name);
	}
    }

    return changed;
}

void EditorWindow::takeOverDisk () {
    m_known.clear ();

    for (const char* name : { "scene.json", "project.json" }) {
	if (const auto now = m_folder ? contentOf (*m_folder / name) : std::nullopt) {
	    m_known[name] = *now;
	}
    }
}

bool EditorWindow::mayOverwrite () {
    const QStringList changed = changedOnDisk ();

    if (changed.isEmpty ()) {
	return true;
    }

    if (QMessageBox::question (
	    this, "Save",
	    changed.join (", ")
		+ " was changed by another program since it was opened or saved here. Write over it with what is "
		  "open here?"
	)
	!= QMessageBox::Yes) {
	return false;
    }

    takeOverDisk ();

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
    // Qt alone reads no .tga
    QImage readPicture (const QString& path) {
	const QImage picture (path);

	if (!picture.isNull ()) {
	    return picture;
	}

	const auto decoded = decodedPicture (fileBytes (path));

	return decoded ? imageFromTexture (*decoded) : QImage ();
    }

    std::optional<WallpaperEngine::Editor::TextureImage> textureImageOf (const QString& path, QString* error) {
	auto image = decodedPicture (fileBytes (path), path);

	if (!image && error != nullptr) {
	    *error = "cannot decode " + path;
	}

	return image;
    }

    struct Frames {
	std::vector<WallpaperEngine::Editor::TextureImage> images;
	std::vector<float> seconds;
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

	while (frames.images.size () < 4096) {
	    QImage picture = reader.read ();

	    if (picture.isNull ()) {
		break;
	    }

	    auto image = textureFromImage (picture);

	    for (size_t i = 0; i < image.rgba.size (); i += 4) {
		if (image.rgba[i + 3] == 0) {
		    std::fill_n (image.rgba.begin () + static_cast<std::ptrdiff_t> (i), 3, uint8_t { 0 });
		}
	    }

	    if (!frames.images.empty ()
		&& (image.width != frames.images[0].width || image.height != frames.images[0].height)) {
		break;
	    }

	    frames.images.push_back (std::move (image));
	}

	if (frames.images.size () < 2) {
	    return std::nullopt;
	}

	const auto bytes = tryReadBytes (path.toStdString ());

	if (bytes) {
	    frames.seconds = WallpaperEngine::Editor::gifDelays (
		std::span (reinterpret_cast<const uint8_t*> (bytes->data ()), bytes->size ())
	    );
	}

	frames.seconds.resize (frames.images.size (), 0.1f);

	return frames;
    }
}

std::optional<ImportImageDialog::Previous> EditorWindow::previousImport (const QString& name) const {
    const std::string stem = "materials/" + imageName (name.toStdString ());

    if (m_project == nullptr || name.isEmpty () || !hasFile (stem + ".tex")) {
	return std::nullopt;
    }

    const json stored = projectJson (stem + ".tex-json");

    ImportImageDialog::Previous previous;

    if (stored.is_object ()) {
	previous.cover = WallpaperEngine::Editor::textureOptionsFromJson (stored).cover;
    }

    if (!stored.is_object () || !stored.contains ("cropx0") || !stored.contains ("cropx1")
	|| !stored.contains ("cropy0") || !stored.contains ("cropy1")) {
	previous.crop = false;

	return previous.cover ? std::optional (previous) : std::nullopt;
    }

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
	std::optional<WallpaperEngine::Editor::TextureCrop> crop;
	std::optional<std::pair<float, float>> origin;
	std::optional<std::pair<float, float>> cropOffset;
    };

    CropPlan planCrop (const QSize& picture, const QRect& opaque, bool crop, int cropPadding, const QSize& scene) {
	CropPlan plan;

	if (!crop || opaque.isNull ()) {
	    return plan;
	}

	const int padding = std::max (0, cropPadding);
	const QRect kept = ImportImageDialog::paddedBounds (opaque, padding, picture);
	const double offsetX = kept.x () + kept.width () * 0.5 - picture.width () * 0.5;
	const double offsetY = -(kept.y () + kept.height () * 0.5 - picture.height () * 0.5);

	plan.crop = WallpaperEngine::Editor::TextureCrop { opaque.left (), opaque.top (), opaque.right () + 1,
							   opaque.bottom () + 1, padding };
	plan.cropOffset = std::pair<float, float> { static_cast<float> (offsetX), static_cast<float> (offsetY) };
	plan.origin = std::pair<float, float> { static_cast<float> (scene.width () / 2.0 + offsetX),
						static_cast<float> (scene.height () / 2.0 + offsetY) };

	return plan;
    }
}

WallpaperEngine::Editor::TextureOptions EditorWindow::textureOptionsOf (const std::string& name) const {
    const json settings = projectJson ("materials/" + name + ".tex-json");

    if (settings.is_object ()) {
	auto options = WallpaperEngine::Editor::textureOptionsFromJson (settings);

	options.crop.reset ();

	return options;
    }

    if (const auto current = currentFile ("materials/" + name + ".tex")) {
	if (const auto info = WallpaperEngine::Editor::describeTexture (*current); info && info->writable) {
	    return WallpaperEngine::Editor::optionsOf (*info);
	}
    }

    return {};
}

void EditorWindow::editTexture (
    const std::string& name, const WallpaperEngine::Editor::TextureImage& image,
    const WallpaperEngine::Editor::TextureOptions& options, const bool dropOld
) {
    const std::string texture = "materials/" + name + ".tex";
    const auto settings = currentFile ("materials/" + name + ".tex-json");
    const auto old = dropOld ? importedPictureFile (name) : std::nullopt;

    if (!settings) {
	editProjectFile (texture, WallpaperEngine::Editor::compileTexture (image, options));

	return;
    }

    auto files = WallpaperEngine::Editor::textureFiles (
	name, image, options, std::string (settings->begin (), settings->end ())
    );

    editProjectFile (texture, std::move (files.at (texture)));

    for (auto& [path, bytes] : files) {
	if (path != texture) {
	    addCompanionFile (path, std::move (bytes));
	}
    }

    if (old && !files.contains (*old)) {
	deleteProjectFile (*old);
	m_project->scene ().joinLast ();
    }
}

int EditorWindow::reimportImage (
    const std::string& wanted, const std::vector<int>& users, const WallpaperEngine::Editor::TextureImage& image,
    const WallpaperEngine::Editor::TextureOptions& options
) {
    const UndoStep step (m_project->scene ());
    const auto before = currentFile ("materials/" + wanted + ".tex");
    const auto oldInfo = before ? WallpaperEngine::Editor::describeTexture (*before) : std::nullopt;

    const auto [width, height] = WallpaperEngine::Editor::texturePictureSize (image, options);
    const auto old = importedPictureFile (wanted);
    auto files = WallpaperEngine::Editor::textureFiles (
	wanted, image, options, projectText ("materials/" + wanted + ".tex-json")
    );

    for (auto& [path, bytes] : files) {
	// a companion joins the edit before it, which for the first file is not of this step
	if (currentFile (path) != bytes) {
	    editProjectFile (path, std::move (bytes));
	}
    }

    if (old && !files.contains (*old)) {
	deleteProjectFile (*old);
    }

    for (const int id : users) {
	const json* object = m_project->scene ().object (id);
	const auto size
	    = object != nullptr ? PropertyEditors::parseVector (stringField (*object, "size", "")) : std::nullopt;

	if (oldInfo && size && size->size () >= 2 && std::lround ((*size)[0]) == oldInfo->width
	    && std::lround ((*size)[1]) == oldInfo->height && (oldInfo->width != width || oldInfo->height != height)) {
	    m_project->scene ().setProperty (
		id, "size",
		PropertyEditors::formatVector ({ static_cast<double> (width), static_cast<double> (height) })
	    );
	}
    }

    m_selected = users.front ();
    rebuildObjects ();
    refitPuppets (wanted);

    return users.front ();
}

void EditorWindow::addNormalMap (
    const std::string& material, const WallpaperEngine::Editor::TextureImage& normal, std::vector<uint8_t> file
) {
    WallpaperEngine::Editor::TextureOptions mapOptions;

    mapOptions.encoding = WallpaperEngine::Editor::TextureEncoding::Rg88;
    mapOptions.normalizeVectors = true;
    mapOptions.halfMipmaps = true;
    mapOptions.clampUvs = true;

    const std::string mapName = material + "_normal";
    const std::string materialPath = "materials/" + material + ".json";
    json materialJson = projectJson (materialPath);

    if (materialJson.is_object () && materialJson.contains ("passes") && materialJson["passes"].is_array ()
	&& !materialJson["passes"].empty ()) {
	// LIGHTING stays off until the material turns it on, the normal map waits for it
	materialJson["passes"][0]["combos"]["NORMALMAP"] = 1;
	materialJson["passes"][0]["textures"] = json::array ({ material, mapName });

	const std::string text = WallpaperEngine::Editor::writeStyled (materialJson);

	m_project->addFile (materialPath, bytesOf (text));

	for (auto& [path, bytes] : WallpaperEngine::Editor::textureFiles (
		 mapName, normal, WallpaperEngine::Editor::withSource (mapOptions, std::move (file))
	     )) {
	    m_project->addFile (path, std::move (bytes));
	}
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

    const auto animated = animatedFramesOf (path);
    const auto image = animated ? std::optional<WallpaperEngine::Editor::TextureImage> (animated->images[0])
				: textureImageOf (path, error);

    if (!image) {
	return -1;
    }

    const QImage picture (image->rgba.data (), image->width, image->height, image->width * 4, QImage::Format_RGBA8888);
    const std::string wanted = imageName (name.toStdString ());
    const std::string modelPath = "models/" + wanted + ".json";
    const auto previous = previousImport (name);
    std::vector<int> users;

    if (previous) {
	for (const auto& entry : m_project->scene ().root ()["objects"]) {
	    if (stringField (entry, "image") == modelPath && hasInteger (entry, "id")) {
		users.push_back (entry["id"].get<int> ());
	    }
	}
    }

    const bool reimport = !users.empty () && !animated;
    const QRect opaque = reimport && previous->crop ? previous->bounds : ImportImageDialog::opaqueBounds (picture);
    const CropPlan plan = planCrop (picture.size (), opaque, crop, cropPadding, sceneSize ());
    auto used = WallpaperEngine::Editor::withSource (options, fileBytes (path));

    used.crop = plan.crop;

    if (reimport) {
	used.cover = previous->cover;

	// a crop of the old picture can leave nothing of this one
	return addedOrNothing (error, [&] { return reimportImage (wanted, users, *image, used); });
    }

    // the normal map is read first: a picture that cannot be read must not leave the layer behind
    std::optional<WallpaperEngine::Editor::TextureImage> normal;

    if (!normalMap.isEmpty ()) {
	normal = textureImageOf (normalMap, error);

	if (!normal) {
	    return -1;
	}
    }

    if (animated) {
	const auto sheet = WallpaperEngine::Editor::importedAnimationOptions ();

	// the frames of a sheet are not cropped
	used.crop.reset ();
	used.mipmaps = sheet.mipmaps;
	used.pointFilter = sheet.pointFilter;
    }

    return addedOrNothing (error, [&] {
	const std::string material = freeTextureName (wanted);
	const auto known = m_project->filePaths ();
	const int id = animated ? m_project->addAnimatedImage (material, animated->images, animated->seconds, used)
				: m_project->addImage (material, *image, used, plan.origin, plan.cropOffset);

	if (normal) {
	    addNormalMap (material, *normal, fileBytes (normalMap));
	}

	return selectAdded (id, known);
    });
}

int EditorWindow::addImageFile (const QString& path, QString* error, const QSize cover) {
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

    return addedOrNothing (error, [&] {
	const auto known = m_project->filePaths ();
	const std::string name = freeTextureName (QFileInfo (path).completeBaseName ().toStdString ());
	auto options = WallpaperEngine::Editor::withSource (
	    animated ? WallpaperEngine::Editor::importedAnimationOptions ()
		     : WallpaperEngine::Editor::importedImageOptions (),
	    fileBytes (path)
	);

	if (cover.isValid () && !animated) {
	    options.cover = std::pair { cover.width (), cover.height () };
	}

	const int id = animated ? m_project->addAnimatedImage (name, animated->images, animated->seconds, options)
				: m_project->addImage (name, *image, options);

	return selectAdded (id, known);
    });
}

namespace {
    bool isOpenSpaceModel (const QString& path) { return QFileInfo (path).suffix ().toLower () == "osmodel"; }

    // the file name of an .osmodel's one buffer, which `buffers[0].uri` names next to it
    std::string openSpaceBuffer (const std::string& text) {
	const auto document = WallpaperEngine::Editor::parseOrDiscard (text, false);

	if (!document.is_object () || !document.contains ("buffers") || !document["buffers"].is_array ()
	    || document["buffers"].empty () || !document["buffers"][0].value ("uri", nlohmann::json ()).is_string ()) {
	    throw std::runtime_error ("the model names no buffer");
	}

	const std::string uri = document["buffers"][0]["uri"].get<std::string> ();

	if (!WallpaperEngine::Editor::staysInside (uri)) {
	    throw std::runtime_error ("the model's buffer is not next to it: " + uri);
	}

	return uri;
    }

    std::pair<std::string, std::vector<uint8_t>> readOpenSpaceModel (const QString& path) {
	QFile file (path);

	if (!file.open (QIODevice::ReadOnly)) {
	    throw std::runtime_error ("cannot read " + path.toStdString ());
	}

	const std::string text = file.readAll ().toStdString ();
	const std::string uri = openSpaceBuffer (text);
	QFile buffer (QFileInfo (path).absoluteDir ().filePath (QString::fromStdString (uri)));

	if (!buffer.open (QIODevice::ReadOnly)) {
	    throw std::runtime_error ("cannot read the model's buffer " + uri);
	}

	const QByteArray bytes = buffer.readAll ();

	return { text, bytesOf (bytes) };
    }

    // WE 2.9's `<model>.features.json` next to a model (the model's extension replaced); none when there is no such
    // file, a refusal ("Failed parsing model features: ...") for one that is no features file
    std::optional<WallpaperEngine::Editor::ModelFeatures> readModelFeatures (const QString& path) {
	const QFileInfo info (path);
	QFile file (info.absoluteDir ().filePath (info.completeBaseName () + ".features.json"));

	if (!file.exists ()) {
	    return std::nullopt;
	}

	if (!file.open (QIODevice::ReadOnly)) {
	    throw std::runtime_error ("Failed parsing model features: cannot read " + file.fileName ().toStdString ());
	}

	try {
	    return WallpaperEngine::Editor::ModelFeatures::parse (file.readAll ().toStdString ());
	} catch (const std::exception& failure) {
	    throw std::runtime_error (std::string ("Failed parsing model features: ") + failure.what ());
	}
    }

    // a picture a model names, else the one of that name next to the model; empty when there is none
    QString modelPicture (const QDir& folder, const std::string& name) {
	const std::filesystem::path beside = folder.absolutePath ().toStdString ();
	auto file = WallpaperEngine::Editor::modelFile (beside, name);

	if (file.empty ()) {
	    file = WallpaperEngine::Editor::modelFile (beside, name.substr (name.find_last_of ("/\\") + 1));
	}

	return QString::fromStdString (file.string ());
    }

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

		    if (WallpaperEngine::Editor::modelFile (folder.absolutePath ().toStdString (), name.toStdString ())
			    .empty ()) {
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

	library = WallpaperEngine::Editor::objMaterialLibrary (text, path.toStdString ());
    }
}

std::optional<ImportModelDialog::Result> EditorWindow::askModelOptions (const QString& path, bool newScene) {
    std::vector<ImportModelDialog::Material> materials;
    ImportModelDialog::Offer offer;

    if (isOpenSpaceModel (path)) {
	try {
	    const auto [text, buffer] = readOpenSpaceModel (path);
	    const auto model
		= WallpaperEngine::Editor::compileOpenSpaceModel (text, buffer, [] (const std::string& material) {
		      return material;
		  });
	    const QDir folder = QFileInfo (path).absoluteDir ();
	    std::set<std::string> seen;

	    for (const std::string& label : model.materials) {
		if (!seen.insert (label).second) {
		    continue;
		}

		const auto texture = model.textureOfMaterial.find (label);
		const QString file
		    = texture != model.textureOfMaterial.end () ? modelPicture (folder, texture->second) : QString ();

		materials.push_back ({ label, file });
	    }

	    offer = { model.hasVertexColors, model.hasVertexAlpha };
	} catch (const std::exception&) { }
	offer.placement = newScene || scenePerspective ();

	return ImportModelDialog::ask (this, path, materials, offer);
    }

    try {
	std::string text, library, original;

	readModelSource (path, text, library, &original);

	const QDir folder = QFileInfo (path).absoluteDir ();
	const auto model
	    = WallpaperEngine::Editor::parseObj (text, library, WallpaperEngine::Editor::ObjMode::Compiler);

	offer = { model.hasVertexColors, model.hasVertexAlpha };

	std::vector<WallpaperEngine::Editor::Assimp::EmbeddedTexture> embedded;

	if (!original.empty ()) {
	    try {
		embedded = WallpaperEngine::Editor::Assimp::importFbxScene (original).textures;
	    } catch (const std::exception&) { }
	}

	if (!embedded.empty ()) {
	    m_embeddedPreviews = std::make_unique<QTemporaryDir> ();
	}

	std::set<std::string> listed;

	for (const auto& mesh : model.meshes) {
	    if (!listed.insert (mesh.material).second) {
		continue;
	    }

	    const auto picture = model.textureOfMaterial.find (mesh.material);
	    QString file3D
		= picture != model.textureOfMaterial.end () ? modelPicture (folder, picture->second) : QString ();
	    const auto index = picture != model.textureOfMaterial.end ()
		? WallpaperEngine::Editor::embeddedTextureFor (embedded, picture->second)
		: std::nullopt;
	    const auto name
		= index ? WallpaperEngine::Editor::embeddedTextureName (embedded[*index], *index, false) : std::nullopt;

	    if (name && m_embeddedPreviews && m_embeddedPreviews->isValid ()) {
		QFile preview (m_embeddedPreviews->filePath (QString::fromStdString (*name)));

		if (preview.exists ()
		    || (preview.open (QIODevice::WriteOnly)
			&& preview.write (
			       reinterpret_cast<const char*> (embedded[*index].data.data ()),
			       static_cast<qint64> (embedded[*index].data.size ())
			   ) == static_cast<qint64> (embedded[*index].data.size ()))) {
		    file3D = preview.fileName ();
		}
	    }

	    materials.push_back ({ mesh.material, file3D });
	}
    } catch (const std::exception&) { }
    offer.placement = newScene || scenePerspective ();

    return ImportModelDialog::ask (this, path, materials, offer);
}

WallpaperEngine::Editor::ModelPlacement EditorWindow::modelPlacement (const ImportModelDialog::Result* chosen) const {
    WallpaperEngine::Editor::ModelPlacement placement;

    placement.autoScale = chosen == nullptr || chosen->autoScale;

    if (chosen == nullptr || chosen->placeInView) {
	const QVector3D focus = viewFocus ();

	placement.origin = { focus.x (), focus.y (), focus.z () };
    } else {
	placement.origin = chosen->origin;
    }

    return placement;
}

int EditorWindow::addModelFile (const QString& path, QString* error, const ImportModelDialog::Result* chosen) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    return addedOrNothing (error, [&] {
	std::string text, library, original;

	const QDir folder = QFileInfo (path).absoluteDir ();
	const auto features = readModelFeatures (path);

	const auto known = m_project->filePaths ();
	const std::string name
	    = freeImageName (QFileInfo (path).completeBaseName ().toStdString (), [this] (const std::string& texture) {
		  const std::string stem = WallpaperEngine::Editor::fileStem (texture);

		  return hasFile (texture) || hasFile ("models/" + stem + "/" + stem + ".mdl");
	      });
	std::map<std::string, WallpaperEngine::Editor::ProjectBuilder::ModelTexture> pictures;
	std::map<std::string, WallpaperEngine::Editor::ProjectBuilder::ModelMaterialPick> picks;
	const auto load = [&pictures] (const QString& file, const std::string& key) {
	    QFile pictureFile (file);
	    const QImage picture = readPicture (file);

	    if (key.empty () || pictures.count (key) || picture.isNull () || !pictureFile.open (QIODevice::ReadOnly)) {
		return;
	    }

	    const QByteArray bytes = pictureFile.readAll ();

	    pictures[key] = { bytesOf (bytes), textureFromImage (picture) };
	};

	const auto takePicks = [&] {
	    if (chosen != nullptr) {
		for (const auto& [material, pick] : chosen->picks) {
		    load (pick.texture, pick.texture.toStdString ());
		    load (pick.normal, pick.normal.toStdString ());
		    picks[material] = { pick.texture.toStdString (), pick.normal.toStdString (), pick.options };
		}
	    }
	};

	if (isOpenSpaceModel (path)) {
	    if (!scenePerspective ()) {
		throw std::runtime_error ("OpenSpace models can only be imported into 3D scenes.");
	    }

	    const auto [osmodel, buffer] = readOpenSpaceModel (path);
	    const auto compiled
		= WallpaperEngine::Editor::compileOpenSpaceModel (osmodel, buffer, [] (const std::string& material) {
		      return material;
		  });
	    for (const auto& [label, texture] : compiled.textureOfMaterial) {
		load (modelPicture (folder, texture), texture);
	    }

	    takePicks ();

	    const int id = m_project->addOpenSpaceModel3D (
		name, osmodel, buffer, pictures, WallpaperEngine::Editor::TextureOptions {}, picks,
		features ? &*features : nullptr, chosen == nullptr || chosen->vertexColors, modelPlacement (chosen)
	    );

	    return selectAdded (id, known);
	}

	readModelSource (path, text, library, &original);

	// a 3D scene gets what the editor makes of a model there: the files as they are, an mdl from the real
	// compiler's rules, `generic4` materials, a layer without a transform and no light of its own
	if (scenePerspective ()) {
	    // an FBX's embedded pictures win over files of the same name (WE 2.9's import)
	    std::vector<WallpaperEngine::Editor::Assimp::EmbeddedTexture> embedded;
	    // the scene's own materials too: an animated model's materials are named after their texture paths
	    std::vector<WallpaperEngine::Editor::Assimp::Material> sceneMaterials;

	    if (!original.empty ()) {
		try {
		    auto scene = WallpaperEngine::Editor::Assimp::importFbxScene (original);

		    embedded = std::move (scene.textures);
		    sceneMaterials = std::move (scene.materials);
		} catch (const std::exception&) { }
	    }

	    const auto loadEmbedded = [&pictures, &embedded] (const std::string& key, bool normal = false) {
		const auto index = WallpaperEngine::Editor::embeddedTextureFor (embedded, key);

		if (key.empty () || pictures.count (key) || !index) {
		    return false;
		}

		const auto& texture = embedded[*index];
		const auto fileName = WallpaperEngine::Editor::embeddedTextureName (texture, *index, normal);

		if (!fileName) {
		    throw std::runtime_error (
			"the model's embedded picture " + texture.fileName + " is no picture the editor imports"
		    );
		}

		const QImage picture = QImage::fromData (
		    QByteArray::fromRawData (
			reinterpret_cast<const char*> (texture.data.data ()),
			static_cast<qsizetype> (texture.data.size ())
		    )
		);
		auto image = picture.isNull () ? decodedPicture (texture.data) : textureFromImage (picture);

		if (!image) {
		    throw std::runtime_error ("cannot decode the model's embedded picture " + texture.fileName);
		}

		pictures[key] = { texture.data, std::move (*image), *fileName };

		return true;
	    };

	    for (const auto& [material, info] : WallpaperEngine::Editor::parseObj (text, library).materials) {
		if (!loadEmbedded (info.texture)) {
		    load (modelPicture (folder, info.texture), info.texture);
		}
	    }

	    for (const auto& material : sceneMaterials) {
		loadEmbedded (material.texture);
	    }

	    takePicks ();

	    // the model's own normal map (embedded, else the file next to the model) for a material the window gave
	    // none; a material is known by its name (static models) or its texture's stem (animated ones)
	    for (const auto& material : sceneMaterials) {
		const std::string& normal = material.normalTexture;

		if (normal.empty ()) {
		    continue;
		}

		if (!loadEmbedded (normal, true)) {
		    load (modelPicture (folder, normal), normal);
		}

		if (!pictures.count (normal)) {
		    continue;
		}

		for (const std::string& label : { material.name,
						  WallpaperEngine::Editor::fileStem (
						      material.texture.empty () ? material.name : material.texture
						  ) }) {
		    auto& pick = picks[label];

		    if (pick.normal.empty ()) {
			pick.normal = normal;
		    }
		}
	    }

	    const int id = m_project->addModel3D (
		name, text, library, pictures, WallpaperEngine::Editor::TextureOptions {}, picks, original,
		features ? &*features : nullptr, chosen == nullptr || chosen->vertexColors, modelPlacement (chosen)
	    );

	    return selectAdded (id, known);
	}

	const WallpaperEngine::Editor::ObjModel model = WallpaperEngine::Editor::parseObj (text, library);
	std::map<std::string, WallpaperEngine::Editor::TextureImage> textures;

	for (const auto& [material, info] : model.materials) {
	    if (info.texture.empty () || textures.count (info.texture)) {
		continue;
	    }

	    const QImage picture = readPicture (modelPicture (folder, info.texture));

	    if (!picture.isNull ()) {
		textures[info.texture] = textureFromImage (picture);
	    }
	}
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
    });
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

    return addedOrNothing (error, [&] {
	const double radians = swayDegrees * 3.14159265358979323846 / 180.0;
	const auto known = m_project->filePaths ();
	const int id = m_project->addPuppet (
	    freeTextureName (QFileInfo (path).completeBaseName ().toStdString ()), *image,
	    WallpaperEngine::Editor::ObjectTemplates::swayPuppet (image->height, subdivision, radians)
	);

	return selectAdded (id, known);
    });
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

	addCompanionFile (path, bytesOf (text));
	m_project->scene ().setProperty (id, "path", path);
	m_project->scene ().joinLast ();
	rebuildObjects ();
    }

    return id;
}

int EditorWindow::addSprite (const QString& picture, QString* error) {
    if (m_project == nullptr) {
	if (error != nullptr) {
	    *error = "no project";
	}

	return -1;
    }

    std::optional<WallpaperEngine::Editor::TextureImage> image;
    std::string name;

    if (!picture.isEmpty ()) {
	image = textureImageOf (picture, error);

	if (!image) {
	    return -1;
	}

	name = freeTextureName (QFileInfo (picture).completeBaseName ().toStdString ());
    }

    return addedOrNothing (error, [&] {
	const auto known = m_project->filePaths ();
	const int id = m_project->addSprite (name, image, [this] (const std::string& file) { return hasFile (file); });

	return selectAdded (id, known);
    });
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

// `sub_18021E050`: the parallax depth is only for a layer without a parent in a 2D scene with camera parallax, the size
// only for solid and composition layers
std::set<std::string> EditorWindow::rowsLeftOut (const json& object) const {
    std::set<std::string> rows;
    const bool image = hasString (object, "image");
    json model = image ? modelOf (object) : json::object ();

    // the solid, composition and fullscreen models come with the installation
    if (!model.is_object () && !m_assets.isEmpty ()) {
	model = json::parse (
	    readText (std::filesystem::path (m_assets.toStdString ()) / stringField (object, "image")), nullptr, false,
	    true
	);
    }

    const auto is = [&model] (const char* flag) {
	return WallpaperEngine::Editor::hasBoolean (model, flag) && model[flag].get<bool> ();
    };
    const bool whole = is ("fullscreen") || is ("projectlayer");
    // without the installation a solid cannot be told from a picture
    const bool known = model.is_object () || !m_assets.isEmpty ();

    if (scenePerspective () || !sceneFlag ("cameraparallax") || hasInteger (object, "parent") || whole) {
	rows.insert ("parallaxDepth");
    }

    if (image && known && (whole || (!is ("passthrough") && !is ("solidlayer")))) {
	rows.insert ("size");
    }

    return rows;
}

const json* EditorWindow::selectedLayer () const {
    return m_project != nullptr && m_selected >= 0 ? m_project->scene ().object (m_selected) : nullptr;
}

bool EditorWindow::sceneFlag (const char* key) const {
    if (m_project == nullptr) {
	return false;
    }

    const json& root = m_project->scene ().root ();

    if (!root.contains ("general") || !root["general"].is_object () || !root["general"].contains (key)) {
	return false;
    }

    const json& stored = root["general"][key];
    const json& value = stored.is_object () && stored.contains ("value") ? stored["value"] : stored;

    return value.is_boolean () && value.get<bool> ();
}

namespace {
    bool sceneCamera (const json& root, const ViewShift& shift, QVector3D& eye, QVector3D& centre, QVector3D& up) {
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

	eye = *e + shift.eye;
	centre = *c + shift.centre;
	up = shift.up.value_or (*u);

	return true;
    }
}

// the 3D view keys: right, up and forward distances along the camera as it is now (the original's:
// forward is centre - eye, right is forward x up, up is right x forward), added to eye and centre
void EditorWindow::flyView (QVector3D distance) {
    const auto view = cameraView ();

    if (!view) {
	return;
    }

    const auto& [eye, centre, up] = *view;
    const QVector3D forward = (centre - eye).normalized ();
    const QVector3D right = QVector3D::crossProduct (forward, up).normalized ();
    const QVector3D above = QVector3D::crossProduct (right, forward);

    const QVector3D moved = right * distance.x () + above * distance.y () + forward * distance.z ();
    ViewShift shift = m_flyShift;

    shift.eye += moved;
    shift.centre += moved;
    setFlyShift (shift);
}

void EditorWindow::setFlyShift (const ViewShift& shift) {
    m_flyShift = shift;
    m_preview->setViewShift (shift);
    updateSpaceGizmo ();
    schedulePreview ();
}

void EditorWindow::turnView (QPointF pixels, bool roll) {
    namespace SceneView = WallpaperEngine::Editor::SceneView;

    const auto view = cameraView ();

    if (!view) {
	return;
    }

    const auto wide = [] (const QVector3D& v) { return glm::dvec3 (v.x (), v.y (), v.z ()); };
    const auto narrow = [] (const glm::dvec3& v) {
	return QVector3D (static_cast<float> (v.x), static_cast<float> (v.y), static_cast<float> (v.z));
    };
    const SceneView::Camera camera { wide ((*view)[0]), wide ((*view)[1]), wide ((*view)[2]) };
    const SceneView::Camera now
	= roll ? SceneView::rolled (camera, pixels.x ()) : SceneView::turned (camera, pixels.x (), pixels.y ());
    ViewShift shift = m_flyShift;

    shift.centre += narrow (now.centre) - (*view)[1];

    if (roll) {
	shift.up = narrow (now.up);
    }

    setFlyShift (shift);
}

std::optional<std::array<QVector3D, 3>> EditorWindow::cameraView () const {
    QVector3D eye;
    QVector3D centre;
    QVector3D up;

    if (m_project == nullptr || !sceneCamera (m_project->scene ().root (), m_flyShift, eye, centre, up)) {
	return std::nullopt;
    }

    return std::array { eye, centre, up };
}

QVector3D EditorWindow::viewFocus () const {
    const auto view = cameraView ();

    if (!view) {
	return {};
    }

    const auto& [eye, centre, up] = *view;
    const auto place = WallpaperEngine::Editor::ObjectTemplates::placeInView (
	{ eye.x (), eye.y (), eye.z () }, { centre.x (), centre.y (), centre.z () }
    );

    return { place[0], place[1], place[2] };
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

// a new particle file never shares its material: it gets a copy named after itself, which among models is hidden by
// what stands before it
std::string EditorWindow::withOwnMaterial (const std::string& particle, const std::string& name) {
    json system = json::parse (particle, nullptr, false, true);
    const std::string source = stringField (system, "material");
    std::string text = source.empty () ? std::string () : installedText (source);

    json material = json::parse (text, nullptr, false, true);

    if (!material.is_object ()) {
	return particle;
    }

    std::string path = "materials/particle/" + name + ".json";

    for (int n = 1; currentFile (path); n++) {
	path = "materials/particle/" + name + "_" + std::to_string (n) + ".json";
    }

    if (json* pass = firstPass (material); pass != nullptr && scenePerspective ()) {
	(*pass)["depthtest"] = "enabled";
	text = WallpaperEngine::Editor::writeStyled (material);
    }

    addCompanionFile (path, bytesOf (text));
    system["material"] = path;

    return WallpaperEngine::Editor::writeStyled (system);
}

int EditorWindow::addParticles (const QString& name) {
    const QSize scene = sceneSize ();

    // every particle layer has a file of its own: one with the same name would be replaced by the example, and two
    // layers would share it
    std::string unique = WallpaperEngine::Editor::windowsFileName (name.toStdString ());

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

	    const std::string text = withOwnMaterial (bytes.toStdString (), unique);

	    addCompanionFile ("particles/" + unique + ".json", bytesOf (text));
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

    const bool added = changeOrNothing (error, [&] {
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
	}

	if (!ids.empty ()) {
	    for (const auto& [path, bytes] : preset.files) {
		addCompanionFile (path, bytes);
	    }
	}

	m_selected = ids.empty () ? m_selected : ids.back ();
	rebuildObjects ();
    });

    if (!added) {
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

static LayerPose stacked (const LayerPose& up, const LayerPose& local) {
    const double c = std::cos (up.rz);
    const double s = std::sin (up.rz);
    const double lx = local.x * up.sx;
    const double ly = local.y * up.sy;

    return { up.x + lx * c - ly * s, up.y + lx * s + ly * c, up.z + local.z * up.sz, up.rz + up.turn () * local.rz,
	     up.sx * local.sx,       up.sy * local.sy,       up.sz * local.sz };
}

static LayerPose poseOf (const glm::dmat4& place) {
    const double sx = std::hypot (place[0].x, place[0].y);
    const double area = place[0].x * place[1].y - place[0].y * place[1].x;

    return { place[3].x,
	     place[3].y,
	     place[3].z,
	     std::atan2 (place[0].y, place[0].x),
	     sx,
	     sx > 0.0 ? area / sx : 0.0,
	     glm::length (glm::dvec3 (place[2])) };
}

LayerPose EditorWindow::parentPose (int id, int depth) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || depth > 32) {
	return {};
    }

    if (const int along = depth == 0 ? bentPathOf (m_project->scene (), *object) : -1; along >= 0) {
	return worldPose (along, depth + 1);
    }

    if (const auto place = pathPlaceOf (m_project->scene (), *object); place && place->path != id) {
	return stacked (
	    worldPose (place->path, depth + 1),
	    { place->position.x, place->position.y, place->position.z, place->angle }
	);
    }

    const int parent = intField (*object, "parent", -1);

    if (parent < 0 || parent == id) {
	return {};
    }

    const LayerPose above = worldPose (parent, depth + 1);
    const auto point = attachmentPlaceOf (*object);

    return point ? stacked (above, poseOf (*point)) : above;
}

LayerPose EditorWindow::worldPose (int id, int depth) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    return object != nullptr ? stacked (parentPose (id, depth), localPoseOf (*object)) : LayerPose {};
}

json EditorWindow::inScene (const json& object) const {
    const int id = intField (object, "id", -1);

    if (!object.contains ("origin")
	|| ((!object.contains ("parent") || m_project->scene ().object (intField (object, "parent", -1)) == nullptr)
	    && !pathPlaceOf (m_project->scene (), object) && bentPathOf (m_project->scene (), object) < 0)) {
	return object;
    }

    const LayerPose pose = worldPose (id);
    auto angles = vectorOr (object, "angles", { 0.0, 0.0, 0.0 });
    json placed = object;

    angles[2] = pose.rz;
    placed["origin"] = PropertyEditors::formatVector ({ pose.x, pose.y, pose.z });
    placed["angles"] = PropertyEditors::formatVector (angles);
    placed["scale"] = PropertyEditors::formatVector ({ pose.sx, pose.sy, pose.sz });

    return placed;
}

bool EditorWindow::layerPassesThrough (int id) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return false;
    }

    const std::string path = (*object)["image"].get<std::string> ();
    const json model = json::parse (installedText (path), nullptr, false, true);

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

	    std::set<int> seen { id };
	    const std::function<int (int)> below = [&] (int layer) {
		int deepest = 0;

		for (const auto& other : m_project->scene ().root ()["objects"]) {
		    // the parents of a damaged scene can run in a circle
		    if (hasInteger (other, "id") && intField (other, "parent", -1) == layer
			&& seen.insert (other["id"].get<int> ()).second) {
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

    if (!changeParent (id, parentId)) {
	return false;
    }

    m_selected = id;
    rebuildObjects ();

    return true;
}

bool EditorWindow::detachFromParent (int id) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !object->contains ("parent")) {
	return false;
    }

    changeParent (id, -1);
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
    json withoutEffectIds (json effect) {
	effect.erase ("id");

	if (effect.contains ("passes") && effect["passes"].is_array ()) {
	    for (auto& pass : effect["passes"]) {
		pass.erase ("id");
	    }
	}

	return effect;
    }

    json withoutIds (json object) {
	object.erase ("id");

	if (object.contains ("effects") && object["effects"].is_array ()) {
	    for (auto& effect : object["effects"]) {
		effect = withoutEffectIds (std::move (effect));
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
    std::set<int> seen { source };
    std::function<void (int)> collect = [&] (int id) {
	for (const auto& other : m_project->scene ().root ()["objects"]) {
	    if (hasInteger (other, "id") && intField (other, "parent", -1) == id
		&& seen.insert (other["id"].get<int> ()).second) {
		collect (other["id"].get<int> ());
	    }
	}
    };

    collect (source);

    // drawn in the order of the scene, as the layers they are made of
    std::vector<json> below;

    for (const json& other : m_project->scene ().root ()["objects"]) {
	if (const int id = intField (other, "id", -1); id != source && seen.contains (id)) {
	    below.push_back (other);
	}
    }

    const int copy = addObject (withoutIds (*object));
    std::map<int, int> made { { source, copy } };

    for (const json& child : below) {
	made[intField (child, "id", -1)] = m_project->scene ().addObject (withoutIds (child));
	m_project->scene ().joinLast ();
    }

    m_project->scene ().linkCopies (made);
    m_selected = copy;
    rebuildObjects ();

    return copy;
}

void EditorWindow::nudgeSelected (double dx, double dy) {
    if (m_project == nullptr) {
	return;
    }

    const auto selected = selectedLayerIds ();
    auto layers = movedLayers ();
    const UndoStep step (m_project->scene ());

    if (layers.empty () && m_selected >= 0) {
	layers.push_back (m_selected);
    }

    bool moved = false;

    {
	const auto done = qScopeGuard ([this] { m_changingSeveral = false; });

	m_changingSeveral = true;

	for (const int id : layers) {
	    if (const json* object = m_project->scene ().object (id);
		object != nullptr && !boolField (*object, "locktransforms", false)) {
		moved = translateObject (id, dx, dy) || moved;
	    }
	}
    }

    if (moved) {
	rebuildObjects ();
    }

    keepSelected (selected);
}

bool EditorWindow::copyProperties () {
    const json* object = selectedLayer ();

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
    const json* object = selectedLayer ();

    if (object == nullptr || !m_copiedProperties.is_object () || kindOf (m_copiedProperties) != kindOf (*object)) {
	statusBar ()->showMessage ("copy the properties of a layer of the same kind first");

	return false;
    }

    const UndoStep step (m_project->scene ());

    for (const auto& [key, value] : m_copiedProperties.items ()) {
	if ((*object).contains (key) && (*object)[key] == value) {
	    continue;
	}

	m_project->scene ().setProperty (m_selected, key, value);
	object = m_project->scene ().object (m_selected);
    }

    rebuildObjects ();

    return true;
}

bool EditorWindow::copyLayer () {
    const json* object = selectedLayer ();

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
    }

    return true;
}

bool EditorWindow::centerSelected () { return centerSelectedAt (0.0, 0.0); }

json EditorWindow::projectJson (const std::string& path) const {
    return WallpaperEngine::Editor::parseOrDiscard (projectText (path));
}

const json& EditorWindow::sceneRoot () const {
    static const json none = json::object ();

    return m_project != nullptr ? m_project->scene ().root () : none;
}

json EditorWindow::modelOf (const json& object) const { return projectJson (object["image"].get<std::string> ()); }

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
    const json* object = selectedLayer ();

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

    auto& scene = m_project->scene ();
    const UndoStep step (scene);

    for (const auto& [key, value] : m_copiedTransform.items ()) {
	scene.setProperty (m_selected, key, value);
    }

    rebuildObjects ();

    return true;
}

EditorWindow::Files EditorWindow::effectFiles (const json& effects) const {
    Files files;
    const auto take = [this, &files] (const std::string& path) {
	if (auto bytes = sharedFile (path)) {
	    files.emplace (path, std::move (*bytes));
	}
    };

    for (const json& effect : effects) {
	const std::string file = stringField (effect, "file");
	const json definition = effectDefinition (file);

	take (file);

	for (const json& path : listField (definition, "dependencies")) {
	    take (path.is_string () ? path.get<std::string> () : std::string ());
	}

	for (const json& pass : listField (effect, "passes")) {
	    for (const json& texture : listField (pass, "textures")) {
		for (const char* kind : { ".tex", ".tex-json" }) {
		    take (texture.is_string () ? "materials/" + texture.get<std::string> () + kind : std::string ());
		}
	    }
	}
    }

    return files;
}

void EditorWindow::bringFiles (const Files& files) {
    for (const auto& [path, bytes] : files) {
	if (!hasFile (path)) {
	    recordCompanion (path, std::nullopt, bytes);
	}
    }
}

bool EditorWindow::copyEffectAt (int row) {
    const json* object = selectedLayer ();

    if (object == nullptr || !object->contains ("effects") || !(*object)["effects"].is_array () || row < 0
	|| static_cast<size_t> (row) >= (*object)["effects"].size ()) {
	return false;
    }

    m_copiedEffect = (*object)["effects"][static_cast<size_t> (row)];
    m_copiedEffectFiles = effectFiles (json::array ({ m_copiedEffect }));

    return true;
}

bool EditorWindow::pasteEffect () {
    if (m_project == nullptr || m_selected < 0 || !m_copiedEffect.is_object () || m_copiedEffect.empty ()) {
	return false;
    }

    m_project->scene ().addEffect (m_selected, withoutEffectIds (m_copiedEffect));
    bringFiles (m_copiedEffectFiles);
    rebuildObjects ();

    return true;
}

bool EditorWindow::pasteEffectSettings (int row) {
    const json* object = selectedLayer ();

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
    bringFiles (m_copiedEffectFiles);
    rebuildObjects ();

    return true;
}

std::string EditorWindow::effectFileAt (int row) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (m_selected) : nullptr;
    const json effects = object != nullptr ? object->value ("effects", json::array ()) : json::array ();

    return row >= 0 && static_cast<size_t> (row) < effects.size ()
	? stringField (effects[static_cast<size_t> (row)], "file", "")
	: std::string ();
}

bool EditorWindow::duplicateEffectAt (int row) {
    // what was copied before is still there to paste
    const auto done = qScopeGuard ([this, effect = m_copiedEffect, files = m_copiedEffectFiles] {
	m_copiedEffect = effect;
	m_copiedEffectFiles = files;
    });

    if (!copyEffectAt (row) || !pasteEffect ()) {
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

    rebuildObjects ();

    return true;
}

bool EditorWindow::copyEffects () {
    const json* object = selectedLayer ();

    if (object == nullptr || !object->contains ("effects") || !(*object)["effects"].is_array ()
	|| (*object)["effects"].empty ()) {
	return false;
    }

    m_copiedEffects = (*object)["effects"];
    m_copiedEffectsFiles = effectFiles (m_copiedEffects);

    return true;
}

bool EditorWindow::pasteEffects () {
    if (m_project == nullptr || m_selected < 0 || !m_copiedEffects.is_array () || m_copiedEffects.empty ()) {
	return false;
    }

    const UndoStep step (m_project->scene ());

    for (const json& effect : m_copiedEffects) {
	m_project->scene ().addEffect (m_selected, withoutEffectIds (effect));
    }

    bringFiles (m_copiedEffectsFiles);

    rebuildObjects ();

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

	if (isPsdPuppet (m_selected)) {
	    editing->addAction (glyph ("sync-alt"), "Reimport PSD Puppet", this, [this] { choosePsdPuppet (true); });
	}

	editing
	    ->addAction (
		glyph ("pencil-alt"), "Edit with External Image Editor", this, [this] { editLayerExternally (); }
	    )
	    ->setEnabled (!layerTextureName (m_selected).isEmpty ());
    }

    menu.addSeparator ();
    menu.addAction (glyph ("clone"), "Duplicate", this, [this] { duplicateSelected (); });
}

json EditorWindow::puppetModelOf (int id) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;
    json model = object != nullptr && hasString (*object, "image") ? modelOf (*object) : json ();

    return hasString (model, "puppet") ? model : json ();
}

std::vector<uint8_t> EditorWindow::puppetOf (int id) const {
    const json model = puppetModelOf (id);

    return model.is_null () ? std::vector<uint8_t> {} : bytesOf (modelFile (model, "puppet"));
}

const PuppetFacts& EditorWindow::puppetFacts (const json& model) const {
    const std::string path = stringField (model, "puppet");
    const FileStamp stamp = path.empty () ? FileStamp {} : stampOf (path);
    auto& [seen, facts] = m_puppetFacts[path];

    if (seen != stamp) {
	seen = stamp;
	facts = PuppetFacts (bytesOf (modelFile (model, "puppet")));
    }

    return facts;
}

QStringList EditorWindow::parentAttachments (int id) const {
    QStringList names;

    for (const std::string& name : WallpaperEngine::Editor::attachmentNames (puppetOf (id))) {
	names << QString::fromStdString (name);
    }

    return names;
}

bool EditorWindow::setAttachment (int id, const QString& name) {
    if (m_project == nullptr || m_project->scene ().object (id) == nullptr) {
	return false;
    }

    if (name.isEmpty ()) {
	changeParent (id, intField (*m_project->scene ().object (id), "parent", -1));
    } else {
	const UndoStep step (m_project->scene ());

	m_project->scene ().setProperty (id, "attachment", name.toStdString ());
	m_project->scene ().setValue (id, "origin", "0 0 0");
	m_project->scene ().setValue (id, "angles", "0 0 0");
    }

    rebuildObjects ();

    return true;
}

QString EditorWindow::layerTextureName (int id) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return {};
    }

    return QString::fromStdString (modelTexture (modelOf (*object)));
}

bool EditorWindow::exportLayerPicture (int id, const QString& png) {
    const QString name = layerTextureName (id);

    if (name.isEmpty ()) {
	return false;
    }

    const QImage picture = texturePicture (name);

    return !picture.isNull () && picture.save (png, "PNG");
}

std::optional<WallpaperEngine::Editor::TextureImage> EditorWindow::layerTexture (int id) {
    const QString name = layerTextureName (id);

    if (name.isEmpty ()) {
	return std::nullopt;
    }

    const QImage picture = texturePicture (name);

    return picture.isNull () ? std::nullopt : std::optional (textureFromImage (picture));
}

std::vector<uint8_t> EditorWindow::textureBytes (const QString& name) const {
    return bytesOf (installedText ("materials/" + name.toStdString () + ".tex"));
}

std::optional<WallpaperEngine::Editor::TextureImage> EditorWindow::puppetPicture (int id) {
    const std::vector<uint8_t> tex = textureBytes (layerTextureName (id));

    try {
	if (auto merged = tex.empty () ? std::nullopt : WallpaperEngine::Editor::mergedFrames (tex)) {
	    return merged;
	}
    } catch (const std::exception& failure) {
	sLog.error ("Cannot read the texture of layer ", id, ": ", failure.what ());

	return std::nullopt;
    }

    return layerTexture (id);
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

    ForegroundSeparationDialog dialog (*image, this, m_assets);

    const auto applied = [&] {
	const auto result = dialog.result ();
	QString error;

	if (!result) {
	    QMessageBox::information (this, "Foreground Separation", "Nothing was marked as foreground.");

	    return false;
	}

	if (!applyForegroundSeparation (m_selected, result->foreground, result->background, &error)) {
	    QMessageBox::warning (this, "Foreground Separation", error);

	    return false;
	}

	return true;
    };

    askBeforeLosing (&dialog, [&dialog] { return std::pair { dialog.state (), dialog.marks () }; });

    while (dialog.exec () == QDialog::Accepted && !applied ()) { }
}

void EditorWindow::characterSheetCreation () {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    const json* object = m_project->scene ().object (m_selected);
    // a sheet made before opens with its limbs again, cut from the source it was made from
    const auto existing = puppetSheetToUpdate (m_selected);

    // the original refuses a layer with effects: they would be lost with the layer
    if (!existing && object != nullptr && object->contains ("effects") && (*object)["effects"].is_array ()
	&& !(*object)["effects"].empty ()) {
	QMessageBox::information (
	    this, "Image Layer has Effects",
	    "This functionality is not available on image layers with existing effects.\n\nPlease either remove all "
	    "image effects from this layer or re-import a copy of this image with a different name, then try again."
	);

	return;
    }

    const auto image = existing ? existing->source : layerTexture (m_selected);

    if (!image) {
	QMessageBox::warning (this, "Puppet Sheet Creation", "The picture of this layer could not be read.");

	return;
    }

    PuppetSheetDialog dialog (*image, this, m_assets);

    if (existing) {
	dialog.setSeparationSettings (existing->settings);
    }

    if (existing && !dialog.restore (existing->saved, existing->nextLimbId)) {
	QMessageBox::information (
	    this, "Puppet Sheet Creation", "Some limbs of the sheet could not be cut again: cut them before OK."
	);
    }

    const auto agreed = [&] {
	if (const QStringList missing = dialog.withoutPivot (); !missing.isEmpty ()
	    && QMessageBox::question (
		   this, "Missing Pivots",
		   "These limbs have no pivot. They get no bone and move with the limb above them:\n\n"
		       + missing.join ("\n") + "\n\nDo you want to continue?"
	       ) != QMessageBox::Yes) {
	    return false;
	}

	return QMessageBox::question (
		   this, "Confirm Puppet Sheet Creation",
		   existing
		       ? "The character sheet and the puppet of this layer will be made again from the limbs. "
			 "Bones that stay keep their animations.\n\nDo you want to continue?"
		       : "The picture of this layer will be replaced with the character sheet and a puppet warp that "
			 "puts it together again.\n\nDo you want to continue?"
	       )
	    == QMessageBox::Yes;
    };
    const auto applied = [&] {
	PuppetSheetJob job = existing ? *existing : PuppetSheetJob {};
	QString error;

	job.sources = dialog.sources ();
	job.saved = dialog.saved ();
	job.fills = dialog.depthFills ();
	job.nextLimbId = dialog.nextLimbId ();
	job.source = *image;
	job.settings = dialog.separationSettings ();

	if (applyPuppetSheet (m_selected, job, &error) >= 0) {
	    return true;
	}

	QMessageBox::warning (
	    this, "Puppet Sheet Creation", error.isEmpty () ? "Failed to pack texture sheet." : error
	);

	return false;
    };

    const auto cuts = [&dialog] {
	const auto digest = [] (const std::vector<uint8_t>& bytes) {
	    return QCryptographicHash::hash (QByteArrayView (bytes), QCryptographicHash::Sha1).toHex ().toStdString ();
	};
	json all = json::array ();

	for (const auto& saved : dialog.saved ()) {
	    const auto& limb = saved.limb;

	    all.push_back (
		{ limb.id, limb.name, limb.background, limb.smoothJointWeights,
		  limb.pivot ? json (*limb.pivot) : json (), saved.state, saved.underlap, digest (saved.cut.alpha),
		  digest (saved.underlapMask), digest (saved.marks) }
	    );
	}

	return all;
    };

    askBeforeLosing (&dialog, cuts);

    // a No and a failure go back to the limbs, which take long to cut
    while (dialog.exec () == QDialog::Accepted && !(agreed () && applied ())) { }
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
    const auto options = textureOptionsOf (name.toStdString ());

    return changeOrNothing (error, [&] {
	editTexture (name.toStdString (), background, options);

	const auto known = m_project->filePaths ();
	const std::string fresh = freeTextureName (name.toStdString () + "_foreground");
	const int added = m_project->addImage (fresh, foreground, options);

	joinNewFiles (known);

	static const std::set<std::string> placing { "origin",        "scale",  "angles",     "size",   "alignment",
						     "parallaxDepth", "parent", "attachment", "visible" };

	for (const auto& [key, value] : original.items ()) {
	    // the keys of a layer that follows a path or is bent along one place it too
	    if (placing.contains (key) || key.starts_with ("path")) {
		m_project->scene ().setProperty (added, key, value);
	    }
	}

	m_project->scene ().setProperty (
	    added, "name", stringField (original, "name", name.toStdString ()) + " foreground"
	);

	const auto& objects = m_project->scene ().root ().at ("objects");
	size_t at = 0;

	for (size_t i = 0; i < objects.size (); i++) {
	    if (objects[i].contains ("id") && objects[i]["id"] == id) {
		at = i;
	    }
	}

	m_project->scene ().moveObject (added, at + 1);
	m_selected = added;
	rebuildObjects ();
    });
}

// what a 3D model was imported from, next to it: an .fbx, or an .osmodel with its buffer
struct EditorWindow::ModelSource {
    std::string text;
    std::optional<std::vector<uint8_t>> buffer;

    [[nodiscard]] WallpaperEngine::Editor::SkeletalModel compile (
	const json& sidecar, const std::function<std::string (const std::string&)>& materialPath,
	const std::function<std::optional<std::string> (const std::string&)>& read
    ) const {
	return buffer ? WallpaperEngine::Editor::compileOpenSpaceModel (text, *buffer, materialPath, sidecar.dump ())
		      : WallpaperEngine::Editor::compileSkeletalFbx (
			    text, sidecar.dump (), sidecar.value ("skinning", true), materialPath, read
			);
    }
};

std::optional<EditorWindow::ModelSource> EditorWindow::modelSource (const std::string& stem) const {
    if (const auto fbx = currentFile (stem + ".fbx")) {
	return ModelSource { std::string (fbx->begin (), fbx->end ()), std::nullopt };
    }

    const auto model = currentFile (stem + ".osmodel");

    if (!model) {
	return std::nullopt;
    }

    const std::string text (model->begin (), model->end ());
    const std::string uri = openSpaceBuffer (text);
    auto buffer = currentFile (stem.substr (0, stem.find_last_of ('/') + 1) + uri);

    if (!buffer) {
	throw std::runtime_error ("the model's buffer " + uri + " is not in the project");
    }

    return ModelSource { text, std::move (buffer) };
}

// Configure Model: the original's Model Editor of a 3D model that was imported from an animated .fbx or an .osmodel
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
    std::shared_ptr<const ModelSource> source;

    try {
	if (auto found = modelSource (stem)) {
	    source = std::make_shared<const ModelSource> (std::move (*found));
	}
    } catch (const std::exception& failure) {
	QMessageBox::warning (this, "Configure Model", failure.what ());

	return;
    }

    if (source == nullptr) {
	QMessageBox::information (
	    this, "Configure Model",
	    "The Model Editor needs the animated .fbx or the .osmodel the model was imported from, next to the model."
	);

	return;
    }

    json editor = json::object ();
    const json sidecar = projectJson (stem + ".json");

    if (sidecar.is_object () && sidecar.contains ("editor") && sidecar["editor"].is_object ()) {
	editor = sidecar["editor"];
    }

    try {
	// shared: the dialog's callbacks each hold a copy of compileWith
	const auto readProject = [this] (const std::string& path) { return currentText (path); };
	const auto compileWith = [source, readProject] (const json& keys) {
	    return source->compile (
		json { { "editor", keys } }, [] (const std::string&) { return std::string (); }, readProject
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

	input.path = modelPath;
	input.vertexColors
	    = sidecar.is_object () && sidecar.value ("vertexcolors", json ()) == json (true) && input.hasVertexColors;

	for (const auto& mesh : input.meshes) {
	    const json material = projectJson (
		WallpaperEngine::Editor::defaultMaterialPath (
		    "materials/" + stem.substr (0, stem.find_last_of ('/')), mesh.label
		)
	    );

	    if (const json* pass = firstPass (material)) {
		const json blending = pass->value ("blending", json ());

		input.transparentPasses += blending == "translucent" || blending == "additive" ? 1 : 0;
	    }
	}

	input.editor = editor;
	input.embedded = source->buffer.has_value ();
	input.separatedTrs
	    = input.embedded || WallpaperEngine::Editor::separatedTrsOf (sidecar.is_object () ? sidecar.dump () : "{}");
	input.animationsWith = [compileWith, editor] (const std::vector<std::string>& files) {
	    json keys = editor;

	    keys.erase ("clips");
	    keys["additionalfiles"] = files;

	    return ModelEditorDialog::inputFrom (compileWith (keys)).animations;
	};
	input.inProject = [this] (const std::string& file) { return hasFile (file); };
	// the extra animation files are read here, the worker that runs the solve only gets their text
	if (!input.embedded) {
	    input.ikPoses = [source, readProject] (const json& keys) {
		auto files = std::make_shared<std::map<std::string, std::optional<std::string>>> ();

		if (keys.contains ("additionalfiles") && keys["additionalfiles"].is_array ()) {
		    for (const json& file : keys["additionalfiles"]) {
			if (file.is_string ()) {
			    files->emplace (file.get<std::string> (), readProject (file.get<std::string> ()));
			}
		    }
		}

		return [source, files, sidecar = json { { "editor", keys } }.dump ()] {
		    return WallpaperEngine::Editor::ikPoses (
			WallpaperEngine::Editor::compileSkeletalFbx (
			    source->text, sidecar, true, [] (const std::string&) { return std::string (); },
			    [files] (const std::string& path) {
				const auto found = files->find (path);
				return found == files->end () ? std::nullopt : found->second;
			    }
			)
		    );
		};
	    };
	}

	input.layers = object->contains ("animationlayers") && (*object)["animationlayers"].is_array ()
	    ? (*object)["animationlayers"]
	    : json::array ();
	input.firstLayerId = m_project->scene ().nextId ();
	// the files added in one session of the dialog are one step with what is made of them
	const UndoStep step (m_project->scene ());
	input.addFbx = [this, stem] () -> std::string {
	    const QString file = QFileDialog::getOpenFileName (this, "Add FBX File", {}, "FBX files (*.fbx)");
	    const auto read = file.isEmpty () ? std::nullopt : tryReadBytes (file.toStdString ());

	    if (!read) {
		return {};
	    }

	    // the compiler reads further files from the project only: copied next to the model, under a free name when
	    // another file (the model's own .fbx) already has this one
	    const std::string folder = stem.substr (0, stem.find_last_of ('/') + 1);
	    const std::string target = freeFileName (folder + QFileInfo (file).fileName ().toStdString (), *read);

	    editProjectFile (target, *read);

	    return target;
	};

	const json layersBefore = input.layers;
	ModelEditorDialog dialog (std::move (input), this);
	QString error;

	const auto applied = [&] {
	    return applyModelEditor (
		modelPath, dialog.editor (), &error,
		source->buffer ? std::nullopt : std::optional<bool> (dialog.separatedTrs ()),
		source->buffer ? std::nullopt : std::optional<bool> (dialog.vertexColors ())
	    );
	};

	askBeforeLosing (&dialog, [&dialog] {
	    return json { dialog.editor (), dialog.animationLayers (), dialog.separatedTrs (), dialog.vertexColors () };
	});

	// what the compiler refuses goes back to the window
	for (bool done = false; !done;) {
	    if (dialog.exec () != QDialog::Accepted) {
		rollBackTo (step.depth ());

		return;
	    }

	    done = applied ();

	    if (!done) {
		QMessageBox::warning (this, "Configure Model", error);
	    }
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

    rebuildObjects ();
}

// the first pass of every material the model uses gets VERTEXCOLOR or loses it, with the combos left empty by that
void EditorWindow::setVertexColorCombo (const std::vector<std::string>& materials, bool on) {
    for (const std::string& file : std::set<std::string> (materials.begin (), materials.end ())) {
	json material = projectJson (file);

	json* first = firstPass (material);

	if (first == nullptr) {
	    continue;
	}

	json& pass = *first;

	if (on) {
	    if (!pass.contains ("combos") || !pass["combos"].is_object ()) {
		pass["combos"] = json::object ();
	    }

	    pass["combos"]["VERTEXCOLOR"] = 1;
	} else if (pass.contains ("combos") && pass["combos"].is_object ()) {
	    pass["combos"].erase ("VERTEXCOLOR");

	    if (pass["combos"].empty ()) {
		pass.erase ("combos");
	    }
	}

	editProjectJson (file, material);
    }
}

bool EditorWindow::applyModelEditor (
    const std::string& modelPath, const json& editor, QString* error, std::optional<bool> separatedTrs,
    std::optional<bool> vertexColors
) {
    return changeOrNothing (error, [&] {
	const std::string stem = modelPath.substr (0, modelPath.find_last_of ('.'));
	const auto source = modelSource (stem);

	if (!source) {
	    throw std::runtime_error ("the model's .fbx or .osmodel is not in the project");
	}

	json sidecar = projectJson (stem + ".json");

	if (!sidecar.is_object ()) {
	    sidecar = json::object ();
	}

	if (editor.empty ()) {
	    sidecar.erase ("editor");
	} else {
	    sidecar["editor"] = editor;
	}

	if (separatedTrs.has_value ()) {
	    sidecar["separatedtrs"] = *separatedTrs;
	}

	const bool recolour = vertexColors && *vertexColors != (sidecar.value ("vertexcolors", json ()) == json (true));

	if (recolour) {
	    sidecar["vertexcolors"] = *vertexColors;
	}

	const std::string name = stem.substr (stem.find_last_of ('/') + 1);
	const auto compiled = source->compile (
	    sidecar,
	    [name] (const std::string& material) {
		return WallpaperEngine::Editor::defaultMaterialPath ("materials/models/" + name, material);
	    },
	    [this] (const std::string& path) { return currentText (path); }
	);
	editProjectJson (stem + ".json", sidecar);
	editProjectFile (modelPath, compiled.mdl);

	if (recolour) {
	    std::vector<std::string> materials;

	    materials.reserve (compiled.materials.size ());
	    for (const std::string& label : compiled.materials) {
		materials.push_back (WallpaperEngine::Editor::defaultMaterialPath ("materials/models/" + name, label));
	    }

	    setVertexColorCombo (materials, *vertexColors);
	}

	updateActions ();
	schedulePreview ();
    });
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
	start.boneIds.clear ();

	for (const auto& id : saved.value ("boneids", json::array ())) {
	    start.boneIds.push_back (id.is_number_integer () ? id.get<int> () : 0);
	}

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

    void restorePlaced (const json& saved, WarpSettings& start) {
	const json list = saved.value ("placed", json::array ());

	for (const auto& one : list) {
	    if (!one.is_array () || (one.size () != 4 && one.size () != 5 && one.size () != 22)
		|| !std::ranges::all_of (one, [] (const json& number) { return number.is_number (); })) {
		start.placed.clear ();

		return;
	    }

	    start.placed.push_back (
		{ { one[0].get<float> (), one[1].get<float> () },
		  one[2].get<int> (),
		  one[3].get<uint32_t> (),
		  one.size () > 4 ? one[4].get<int> () : 0,
		  one.size () > 5 ? json (one.begin () + 5, one.end ()).get<std::vector<float>> ()
				  : std::vector<float> () }
	    );
	}

	if (start.placed.size () != start.joints.size ()) {
	    start.placed.clear ();
	}

	start.psd = saved.value ("psd", json ());
	start.islandHints = saved.value ("islandhints", json::array ());
    }

    void restoreChannels (const json& saved, WarpSettings& start, const ProjectReader& read, QStringList& left) {
	start.alphaWriting = saved.value ("alphaWriting", true);

	for (const auto& channel : saved.value ("channels", json::array ())) {
	    if (!hasString (channel, "file") || !hasInteger (channel, "id")) {
		continue;
	    }

	    const std::string bytes = read (channel["file"].get<std::string> ());
	    const QImage picture
		= QImage::fromData (reinterpret_cast<const uchar*> (bytes.data ()), static_cast<int> (bytes.size ()));

	    if (picture.isNull ()) {
		left << "a texture channel: its picture " + QString::fromStdString (channel["file"].get<std::string> ())
			+ " is missing";

		continue;
	    }

	    start.channels.push_back (
		{ channel["id"].get<int> (), channel.value ("weight", 1.0), textureFromImage (picture) }
	    );
	}
    }

    void restoreClipping (const json& saved, WarpSettings& start, const ProjectReader& read, QStringList& left) {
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

	    if (restored.picture.isNull ()) {
		left << "a clipping mask: its picture " + QString::fromStdString (mask["file"].get<std::string> ())
			+ " is missing";
	    }

	    start.clipMasks.push_back (restored);
	}

	for (const auto& island : saved["clipping"].value ("islands", json::array ())) {
	    start.islands.push_back (
		{ island.is_object () ? island.value ("mask", -1) : -1,
		  island.is_object () && island.value ("additive", false) }
	    );
	}
    }

    void restoreAppearances (const json& saved, WarpSettings& start) {
	const json groups = saved.value ("appearances", json::array ());
	const bool whole
	    = groups.is_array () && std::ranges::all_of (groups, [] (const json& group) {
		  return group.is_object () && hasInteger (group, "id") && group.contains ("appearances")
		      && group["appearances"].is_array () && !group["appearances"].empty ()
		      && std::ranges::all_of (group["appearances"], [] (const json& one) {
			     return hasInteger (one, "id") && one.contains ("shapes") && one["shapes"].is_array ();
			 });
	      });

	if (whole) {
	    start.appearances = groups;
	    start.appearanceKeys = saved.value ("appearancekeys", json::array ());
	    start.appearanceFrames = std::max (1, intField (saved, "appearanceframes", 60));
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

    // `left`: what is lost when the puppet is made again of them
    void restoreWarpSettings (const json& saved, WarpSettings& start, const ProjectReader& read, QStringList& left) {
	restoreSkeleton (saved, start);
	restorePlaced (saved, start);
	restoreChannels (saved, start, read, left);
	restoreClipping (saved, start, read, left);
	restoreExtrusion (saved, start);
	restoreAppearances (saved, start);
	start.mesh = WallpaperEngine::Editor::PuppetMesh::read (saved.value ("mesh", json ()));
	start.motion = WallpaperEngine::Editor::PuppetMotion::read (saved.value ("motion", json ()));
	start.subdivision = saved.value ("subdivision", 1);
	// saved before the editor had these: the mesh they were made with
	start.padding = saved.value ("padding", 0);
	start.holes = saved.value ("holes", false);
	start.sway = saved.value ("sway", 0.0) > 0.0;
	start.swayDegrees = saved.value ("sway", 8.0) > 0.0 ? saved.value ("sway", 8.0) : 8.0;
	start.delayFrames = saved.value ("delay", 3);
    }
}

namespace {
    // not the size the puppet was made for
    bool pictureResized (const json& file, const WallpaperEngine::Editor::TextureImage& image) {
	const json made = file.is_object () ? file.value ("editor", json::object ()) : json::object ();
	const int width = intField (made, "width", 0);
	const int height = intField (made, "height", 0);

	return width > 0 && height > 0 && (width != image.width || height != image.height);
    }
}

void EditorWindow::refitPuppets (const std::string& texture) {
    std::set<std::string> done;

    for (const json& object : json (m_project->scene ().root ().value ("objects", json::array ()))) {
	const int id = intField (object, "id", -1);

	if (!hasString (object, "image") || layerTextureName (id).toStdString () != texture
	    || !done.insert (object["image"].get<std::string> ()).second) {
	    continue;
	}

	const json file = puppetFileOf (modelOf (object));
	const auto image = file.is_object () ? puppetPicture (id) : std::nullopt;

	if (!image || !pictureResized (file, *image)) {
	    continue;
	}

	QStringList left;
	QString error;
	const auto settings = puppetWarpSettings (id, &left);

	if (!settings || !left.isEmpty () || !applyPuppetWarp (id, *settings, &error)) {
	    statusBar ()->showMessage (
		"The puppet of " + QString::fromStdString (stringField (object, "name"))
		+ " still has the geometry of the old picture: " + (left << error).join (" ")
	    );
	}
    }
}

std::optional<PuppetWarpDialog::Settings> EditorWindow::puppetWarpSettings (int id, QStringList* left) const {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return std::nullopt;
    }

    const json model = modelOf (*object);
    PuppetWarpDialog::Settings settings;

    const auto image = const_cast<EditorWindow*> (this)->puppetPicture (id);
    json file = puppetFileOf (model);
    const bool resized = image && pictureResized (file, *image);

    if (const json own = resized ? json () : ownPuppetSettings (model); own.is_object ()) {
	QStringList missing;

	restoreWarpSettings (own, settings, [this] (const std::string& path) { return projectText (path); }, missing);

	if (left != nullptr) {
	    *left << missing;
	}

	return settings;
    }

    if (!image || !file.is_object ()) {
	return std::nullopt;
    }

    if (resized) {
	if (auto moved = PuppetFile::resized (file, image->width, image->height)) {
	    file = std::move (*moved);
	} else if (left != nullptr) {
	    *left << "the appearances: the picture became too small for their drawings";
	}
    }

    file = PuppetFile::centred (std::move (file));

    try {
	settings = PuppetImport::settingsOf (
	    file, *image,
	    [this] (const std::string& texture) { return texturePicture (QString::fromStdString (texture)); },
	    [this] (const std::string& path) { return projectJson (path); }, left
	);
	PsdImport::takeSource (
	    projectJson ("materials/" + layerTextureName (id).toStdString () + ".tex-json"),
	    file["puppet"].value ("weights", json ()), settings
	);

	return settings;
    } catch (const std::exception& failure) {
	if (left != nullptr) {
	    *left << QString::fromUtf8 (failure.what ());
	}

	return std::nullopt;
    }
}

json EditorWindow::puppetFileOf (const json& model) const {
    if (!hasString (model, "puppet")) {
	return nullptr;
    }

    const json file = projectJson (PuppetFile::pathFor (model["puppet"].get<std::string> ()));

    return file.is_object () ? file : json ();
}

json EditorWindow::ownPuppetSettings (const json& model) const {
    if (model.is_object () && model.contains ("lwepuppet") && model["lwepuppet"].is_object ()) {
	return model["lwepuppet"];
    }

    return PuppetFile::ownPart (puppetFileOf (model));
}

void EditorWindow::editPuppetWarp (int id) {
    if (m_project == nullptr) {
	return;
    }

    const json* object = m_project->scene ().object (id);
    const auto image = puppetPicture (id);

    if (object == nullptr || !image || !hasString (*object, "image")) {
	QMessageBox::warning (this, "Edit Puppet Warp", "The picture of this layer could not be read.");

	return;
    }

    PuppetWarpDialog::Settings start = PuppetWarpDialog::defaultSettings (image->width, image->height);
    QStringList left;

    if (auto stored = puppetWarpSettings (id, &left)) {
	start = std::move (*stored);
    }

    if (!left.isEmpty ()
	&& QMessageBox::question (
	       this, "Edit Puppet Warp",
	       "This editor cannot take over all of this puppet. With OK this is lost:\n\n" + left.join ("\n")
		   + "\n\nDo you want to continue?"
	   ) != QMessageBox::Yes) {
	return;
    }

    PuppetWarpDialog dialog (*image, start, this);
    QString error;

    // what the compiler refuses goes back to the window, it can be an hour of work
    askBeforeLosing (&dialog, [&dialog] { return dialog.settings (); });

    while (dialog.exec () == QDialog::Accepted && !applyPuppetWarp (id, dialog.settings (), &error)) {
	QMessageBox::warning (this, "Edit Puppet Warp", error);
    }
}

// the original's rule: a puppet gets virtual shadow geometry while an image layer that uses it casts shadows and can
// (a genericimage4 material, no fullscreen, passthrough or project layer, no clipping masks or texture channels; the
// puppet is always skinned here); a change recompiles it
bool EditorWindow::castsPuppetShadow (
    const std::string& modelPath, const json& model, const PuppetWarpDialog::Settings& settings
) const {
    if (m_project == nullptr || !settings.clipMasks.empty () || !settings.channels.empty ()) {
	return false;
    }

    for (const char* flag : { "fullscreen", "passthrough", "projectlayer" }) {
	const auto set = model.find (flag);

	if (set != model.end () && set->is_boolean () && set->get<bool> ()) {
	    return false;
	}
    }

    const json material = projectJson (stringField (model, "material"));

    if (const json* pass = firstPass (material); pass == nullptr || stringField (*pass, "shader") != "genericimage4") {
	return false;
    }

    for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	if (!object.is_object () || stringField (object, "image") != modelPath) {
	    continue;
	}

	const json cast = object.value ("castshadow", json ());

	if ((cast.is_boolean () && cast.get<bool> ())
	    || (cast.is_object () && cast.value ("value", json ()).is_boolean () && cast["value"].get<bool> ())) {
	    return true;
	}
    }

    return false;
}

void EditorWindow::refreshPuppetShadow (int id) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr || !hasString (*object, "image")) {
	return;
    }

    const std::string modelPath = (*object)["image"].get<std::string> ();
    const json model = modelOf (*object);

    const json own = ownPuppetSettings (model);

    if (!own.is_object ()) {
	return;
    }

    const auto image = puppetPicture (id);

    if (!image) {
	return;
    }

    PuppetWarpDialog::Settings settings = PuppetWarpDialog::defaultSettings (image->width, image->height);
    QStringList left;

    restoreWarpSettings (own, settings, [this] (const std::string& path) { return projectText (path); }, left);

    if (castsPuppetShadow (modelPath, model, settings) == own.value ("virtualshadow", false)) {
	return;
    }

    if (!left.isEmpty ()) {
	QMessageBox::warning (this, "Cast shadow", "The puppet cannot be made again: " + left.join (", "));

	return;
    }

    QString error;
    const size_t depth = m_project->scene ().undoDepth ();

    if (applyPuppetWarp (id, settings, &error)) {
	m_project->scene ().joinSince (depth);
    } else {
	QMessageBox::warning (this, "Cast shadow", error);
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

    // the engine draws the channel mesh through a buffer the size of the texture, which is only right for a texture
    // without padding (the one library puppet with channels has one): the layer's picture is stored as it is
    {
	WallpaperEngine::Editor::TextureOptions exact;

	exact.encoding = WallpaperEngine::Editor::TextureEncoding::Rgba8888;
	exact.mipmaps = false;
	exact.clampUvs = true;
	exact.forceRaw = true;
	editTexture (baseTexture.toStdString (), picture, exact);
    }

    json remembered = json::array ();
    json channels = json::array ();

    for (size_t i = 0; i < settings.channels.size (); i++) {
	const auto& channel = settings.channels[i];
	const std::string file = "materials/" + base + "_channel_" + std::to_string (channel.id) + ".png";

	editProjectFile (file, pngOf (imageFromTexture (channel.picture)));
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
    editProjectFile (
	"materials/" + base + "_channelmap.tex", WallpaperEngine::Editor::compileTexture (atlas->image, options)
    );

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

    editProjectJson ("materials/" + base + "_channelmap.json", json { { "passes", json::array ({ pass }) } });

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
	const json before = clip.value ("texturechannels", json::array ());
	json tracks = json::array ();

	for (const auto& channel : settings.channels) {
	    // a clip of an imported puppet has its own keys, with more than one value the weight does not touch them
	    const auto keyed = std::ranges::find_if (before, [&channel] (const json& track) {
		return track.value ("id", 0) == channel.id && track.contains ("animation")
		    && std::ranges::any_of (track["animation"], [&track] (const json& one) {
			   return one.value ("value", 0.0) != track["animation"][0].value ("value", 0.0);
		       });
	    });

	    if (keyed != before.end ()) {
		tracks.push_back (*keyed);
		continue;
	    }

	    using WallpaperEngine::Editor::ObjectTemplates::key;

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

	    const bool own = i < settings.constraintKeys.size () && settings.constraintKeys[i].is_object ()
		&& !settings.constraintKeys[i].empty ();

	    // with a preset of its own it is the whole object of the original's editor
	    if (own && settings.constraintKeys[i].contains ("preset")) {
		const int responsiveness = i < settings.responsiveness.size () ? settings.responsiveness[i] : 67;
		json whole = settings.constraintKeys[i];

		if (bone.is_object () && responsiveness != intField (whole, "presetresponsiveness", 67)) {
		    for (const char* key : { "presetresponsiveness", "rf", "tf" }) {
			whole[key] = bone[key];
		    }
		}

		constraints.push_back (std::move (whole));

		continue;
	    }

	    if (own) {
		bone = bone.is_object () ? bone : json::object ();

		for (const auto& [key, value] : settings.constraintKeys[i].items ()) {
		    bone[key] = value;
		}
	    }

	    constraints.push_back (std::move (bone));
	}

	return constraints;
    }

    // a pose with turns, sizes or opacity stays as the file had it
    void addWholePoses (json& list, const WarpSettings& settings) {
	json poses = json::array ();

	for (size_t i = 0; i < settings.placed.size (); i++) {
	    const auto& pose = settings.placed[i].pose;

	    if (pose.size () != 17) {
		continue;
	    }

	    std::string text;

	    for (size_t k = 1; k < pose.size (); k++) {
		text += (k == 1 ? "" : " ") + ObjectTemplates::compactNumber (pose[k]);
	    }

	    poses.push_back ({ { "id", i }, { "alpha", pose[0] }, { "transform", text } });
	}

	if (!poses.empty ()) {
	    list = std::move (poses);
	}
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

	for (size_t i = 0; i < settings.names.size () && i < settings.joints.size (); i++) {
	    source["puppet"]["bones"][i]["name"] = settings.names[i];
	}

	source["puppet"]["padding"] = std::clamp (settings.padding, 0, 200);
	source["puppet"]["holes"] = settings.holes;

	if (!settings.appearances.empty ()) {
	    source["puppet"]["appearancegroups"] = settings.appearances;
	}

	if (settings.islandHints.is_array () && !settings.islandHints.empty ()) {
	    json hints = json::array ();

	    for (const auto& hint : settings.islandHints) {
		// the original's file names the limbs only
		if (hint.value ("bone", 0) == 0) {
		    continue;
		}

		// WE writes the shortest text of each float (std::to_chars)
		char text[64];
		auto end = std::to_chars (text, text + 30, hint.value ("x", 0.0f)).ptr;

		*end++ = ' ';
		end = std::to_chars (end, text + 63, hint.value ("y", 0.0f)).ptr;
		hints.push_back ({ { "boneid", hint.value ("bone", 0) }, { "position", std::string (text, end) } });
	    }

	    source["puppet"]["weightislandhints"] = std::move (hints);
	}

	if (!settings.placed.empty ()) {
	    std::vector<std::array<float, 2>> shifts;
	    std::vector<double> turns;

	    for (size_t i = 0; i < settings.placed.size (); i++) {
		shifts.push_back (settings.placed[i].shift);
		turns.push_back (i < settings.angles.size () ? settings.angles[i][2] * std::numbers::pi / 180.0 : 0.0);
		source["puppet"]["bones"][i]["priority"] = settings.placed[i].priority;

		if (settings.placed[i].offset != 0) {
		    source["puppet"]["bones"][i]["priorityoffset"] = settings.placed[i].offset;
		}
	    }

	    source["puppet"]["referencepose"]
		= WallpaperEngine::Editor::PsdPuppet::referencePose (shifts, parents, turns);
	    addWholePoses (source["puppet"]["referencepose"], settings);
	}

	if (settings.weights.is_array () && !settings.weights.empty ()) {
	    source["puppet"]["weights"] = settings.weights;
	} else if (settings.mesh.empty ()) {
	    source["puppet"]["weights"] = WallpaperEngine::Editor::automaticPuppetWeights (source, picture);
	}

	if (!settings.mesh.empty ()) {
	    source = WallpaperEngine::Editor::PuppetMesh::applied (std::move (source), settings.mesh, picture);
	}

	WallpaperEngine::Editor::PuppetMotion::addTo (source, settings.motion);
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

	depth.points = WallpaperEngine::Editor::puppetGeometry (source, picture).points;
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

    // the keys of the drawings go into the clips without keys of their own, or into a clip made for them
    void addAppearanceKeys (json& source, const WarpSettings& settings) {
	using WallpaperEngine::Editor::AppearanceEdit::selectionsFor;

	const json keys = selectionsFor (settings.appearanceKeys, settings.appearances);

	if (!source.contains ("animations") || source["animations"].empty ()) {
	    if (keys.empty ()) {
		return;
	    }

	    source["animations"] = json::array (
		{ { { "id", 1 },
		    { "name", "Appearances" },
		    { "mode", "loop" },
		    { "fps", 30 },
		    { "length", settings.appearanceFrames },
		    { "wraploop", true },
		    { "bones", json::array () } } }
	    );
	}

	for (json& clip : source["animations"]) {
	    const json own = clip.contains ("appearanceselections")
		? selectionsFor (clip["appearanceselections"], settings.appearances)
		: keys;

	    if (own.empty ()) {
		clip.erase ("appearanceselections");
	    } else {
		clip["appearanceselections"] = own;
	    }
	}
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

	    parts.files.emplace_back ("materials/" + texture + ".png", pngOf (grey));

	    auto pixels = textureFromImage (grey);

	    parts.pictures[texture] = { pixels.width, pixels.height, std::move (pixels.rgba) };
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

    // the depth of an automatic mesh is in the puppet, a locked one has it in its vertices
    json withDepth (const json& locked, const WarpSettings& settings, const ExtrusionDepth& depth) {
	return WallpaperEngine::Editor::lockedWithDepth (
	    locked, depth.points, depth.values,
	    settings.depthPositions.size () == depth.values.size () ? settings.depthPositions
								    : std::vector<std::array<float, 2>> {}
	);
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

	const json locked
	    = settings.mesh.empty () ? WallpaperEngine::Editor::lockedPuppetSource (source, picture) : source;

	if (WallpaperEngine::Editor::vertexIslandCount (locked) != settings.islands.size ()) {
	    throw std::runtime_error (
		"the mesh has another number of vertex islands than the masks were assigned for: use Find Islands again"
	    );
	}

	source = WallpaperEngine::Editor::clippingMaskedSource (
	    settings.extrusion && settings.mesh.empty () ? withDepth (locked, settings, depth) : locked, specs,
	    settings.islands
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

	json placed = json::array ();

	for (const auto& one : settings.placed) {
	    json numbers { one.shift[0], one.shift[1], one.priority, one.source };

	    if (one.offset != 0 || !one.pose.empty ()) {
		numbers.push_back (one.offset);

		for (const float number : one.pose) {
		    numbers.push_back (number);
		}
	    }

	    placed.push_back (std::move (numbers));
	}

	return { { "joints", chain },
		 { "placed", placed },
		 { "psd", settings.psd },
		 { "islandhints", settings.islandHints },
		 { "parents", parents },
		 { "weights", settings.weights.is_array () ? settings.weights : json () },
		 { "subdivision", settings.subdivision },
		 { "padding", settings.padding },
		 { "holes", settings.holes },
		 { "sway", settings.sway ? settings.swayDegrees : 0.0 },
		 { "delay", settings.delayFrames },
		 { "physics", settings.physics },
		 { "responsiveness", settings.responsiveness },
		 { "constraintkeys", settings.constraintKeys },
		 { "blendrules", settings.blendRules },
		 { "names", settings.names },
		 { "boneids", settings.boneIds },
		 { "angles", settings.angles },
		 { "channels", channelFiles },
		 { "alphaWriting", settings.alphaWriting },
		 { "clipping", clippingSaved },
		 { "appearances", settings.appearances },
		 { "appearancekeys", settings.appearanceKeys },
		 { "appearanceframes", settings.appearanceFrames },
		 { "mesh", WallpaperEngine::Editor::PuppetMesh::write (settings.mesh) },
		 { "motion", WallpaperEngine::Editor::PuppetMotion::write (settings.motion) },
		 { "extrusion", settings.extrusion },
		 { "extrusionscale", settings.extrusionScale },
		 { "depthsubdivision", settings.depthSubdivision },
		 { "depth", settings.depth },
		 { "depthpositions", settings.depthPositions } };
    }
}

void EditorWindow::setWarpAnimationLayer (
    int id, const PuppetWarpDialog::Settings& settings, const std::vector<std::pair<int, std::string>>& before,
    const std::vector<std::pair<int, std::string>>& now
) {
    const bool keyed
	= !WallpaperEngine::Editor::AppearanceEdit::selectionsFor (settings.appearanceKeys, settings.appearances)
	       .empty ();

    const auto& clips = settings.motion.clips;
    const json* object = m_project->scene ().object (id);
    const int first = clips.empty () ? 1 : clips.front ().id;
    const auto has = [] (const auto& list, int clip) {
	return std::ranges::find (list, clip, &std::pair<int, std::string>::first) != list.end ();
    };
    const json layers = object != nullptr ? listField (*object, "animationlayers") : json::array ();
    json kept = json::array ();

    for (const json& layer : layers) {
	if (has (now, intField (layer, "animation", 0))) {
	    kept.push_back (layer);
	}
    }

    // the layers stay while the clips they play are there, only the first clip made here is put on by itself
    if (has (before, first) && has (now, first) && (layers.empty () || !kept.empty ())) {
	if (kept.size () != layers.size ()) {
	    m_project->scene ().setProperty (id, "animationlayers", kept);
	}

	return;
    }

    if (settings.sway || !settings.channels.empty () || keyed || !clips.empty ()) {
	const std::string name = !clips.empty () ? clips.front ().name
	    : settings.sway                      ? "Sway"
	    : !settings.channels.empty ()        ? "Channels"
						 : "Appearances";
	const json layer
	    = WallpaperEngine::Editor::ObjectTemplates::animationLayer (m_project->scene ().nextId (), first, name);

	m_project->scene ().setProperty (id, "animationlayers", json::array ({ layer }));
    } else if (object != nullptr && object->contains ("animationlayers")) {
	m_project->scene ().eraseProperty (id, "animationlayers");
    }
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

    for (const auto& [path, bytes] : effect.files) {
	addCompanionFile (path, bytes);
    }
}

// genericimage2 does not move blend shapes
bool EditorWindow::useMorphShader (const std::string& materialPath) {
    json material = projectJson (materialPath);

    json* pass = firstPass (material);

    if (pass == nullptr || stringField (*pass, "shader") != "genericimage2") {
	return false;
    }

    (*pass)["shader"] = "genericimage4";

    editProjectJson (materialPath, material);

    return true;
}

bool EditorWindow::applyPuppetWarp (int id, const PuppetWarpDialog::Settings& wanted, QString* error) {
    PuppetWarpDialog::Settings settings = wanted;

    // a puppet of the original's editor can have bones without a name, a new joint gets one
    settings.names.resize (settings.joints.size ());
    settings.boneIds.resize (settings.joints.size (), 0);

    for (size_t i = 0; i < settings.names.size (); i++) {
	if (settings.names[i].empty () && settings.boneIds[i] == 0) {
	    settings.names[i] = i == 0 ? std::string ("base") : "bone " + std::to_string (i);
	}
    }

    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;
    const auto image = puppetPicture (id);

    if (object == nullptr || !image || !hasString (*object, "image")) {
	if (error != nullptr) {
	    *error = "the layer has no picture";
	}

	return false;
    }

    const std::string modelPath = (*object)["image"].get<std::string> ();
    json model = projectJson (modelPath);
    const std::string materialPath = stringField (model, "material");
    const auto clipsBefore = puppetFacts (model).clips ();

    WallpaperEngine::Editor::PuppetMotion::numberClips (settings.motion, clipsBefore);

    if (!materialPath.starts_with ("materials/") || materialPath.size () < 16) {
	if (error != nullptr) {
	    *error = "the layer's material is not one of the project's";
	}

	return false;
    }

    const UndoStep step (m_project->scene ());

    try {
	const std::vector<uint8_t> alpha = PuppetWarpDialog::alphaOf (*image, settings);

	const WallpaperEngine::Editor::PuppetPicture picture { image->width, image->height, alpha.data () };
	const std::vector<int> parents = jointParents (settings);
	json source = skeletonSource (settings, parents, picture, materialPath);
	const ExtrusionDepth depth = addExtrusion (source, settings, picture);

	if (settings.extrusion && !settings.mesh.empty ()) {
	    source = withDepth (source, settings, depth);
	}

	const std::string base = std::filesystem::path (modelPath).stem ().string ();
	json channelFiles = json::array ();

	if (!settings.channels.empty ()) {
	    channelFiles = applyTextureChannels (id, base, *image, settings, source);
	}

	addAppearanceKeys (source, settings);

	ClippingParts clipping;

	if (!settings.clipMasks.empty ()) {
	    clipping = clippingParts (settings, base);

	    for (auto& [path, bytes] : clipping.files) {
		editProjectFile (path, std::move (bytes));
	    }

	    lockWithMasks (source, settings, picture, clipping.specs, depth);
	}

	if (!settings.mesh.empty () && !settings.motion.shapes.empty ()) {
	    useMorphShader (materialPath);
	}

	const bool shadowGeometry = castsPuppetShadow (modelPath, model, settings);

	if (shadowGeometry) {
	    source["puppet"]["virtualshadowgeometry"] = true;
	}

	const auto mdl = WallpaperEngine::Editor::compilePuppet (
	    source, &picture, clipping.pictures.empty () ? nullptr : &clipping.pictures
	);
	std::string puppetPath
	    = hasString (model, "puppet") ? model["puppet"].get<std::string> () : "models/" + base + "_puppet.mdl";

	// a layer named after this one can have its model where the puppet's file belongs
	for (int n = 2; projectJson (PuppetFile::pathFor (puppetPath)).contains ("material"); n++) {
	    puppetPath = "models/" + base + "_puppet" + std::to_string (n) + ".mdl";
	}

	settings.boneIds
	    = PuppetFile::bonesIds (settings.boneIds, settings.joints.size (), m_project->scene ().nextId ());

	json own = lwePuppetNode (settings, parents, channelFiles, clipping.saved);

	if (shadowGeometry) {
	    own["virtualshadow"] = true;
	}

	const PuppetFile::Picture sheet { image->width, image->height, materialPath,
					  "materials/" + layerTextureName (id).toStdString () };
	const std::string fileText
	    = WallpaperEngine::Editor::writeStyled (PuppetFile::written (source, settings.boneIds, sheet, own));

	model["puppet"] = puppetPath;
	model.erase ("lwepuppet");
	editProjectFile (puppetPath, mdl);
	addCompanionFile (PuppetFile::pathFor (puppetPath), bytesOf (fileText));

	editProjectJson (modelPath, model);
	setWarpAnimationLayer (id, settings, clipsBefore, WallpaperEngine::Editor::clipNames (mdl));

	if (!settings.channels.empty () && !m_assets.isEmpty ()) {
	    ensureChannelEffect (id);
	}

	rebuildObjects ();
    } catch (const std::exception& failure) {
	rollBackTo (step.depth ());

	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return true;
}

int EditorWindow::layersWithTexture (const QString& name) const {
    int users = 0;

    if (m_project == nullptr) {
	return users;
    }

    for (const auto& object : m_project->scene ().root ().value ("objects", json::array ())) {
	if (hasInteger (object, "id") && layerTextureName (object["id"].get<int> ()) == name) {
	    users++;
	}
    }

    return users;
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
    json model = projectJson (modelPath);
    const std::string materialPath = stringField (model, "material");
    json material = projectJson (materialPath);
    std::string textureBytes = projectText ("materials/" + name.toStdString () + ".tex");

    if (!material.is_object () || textureBytes.empty ()) {
	if (error != nullptr) {
	    *error = "the texture is not part of the project (it comes from the assets)";
	}

	return false;
    }

    const std::string fresh = freeTextureName (QFileInfo (name).fileName ().toStdString () + "_copy");

    return changeOrNothing (error, [&] {
	const std::string shared = stringField (model, "puppet");
	QStringList left;
	const auto settings = shared.empty () ? std::nullopt : puppetWarpSettings (id, &left);

	material["passes"][0]["textures"][0] = fresh;
	model["material"] = "materials/" + fresh + ".json";
	editProjectFile ("materials/" + fresh + ".tex", bytesOf (textureBytes));
	editProjectJson ("materials/" + fresh + ".json", material);

	// a puppet names its material, so it needs one of its own that is made again
	if (!shared.empty ()) {
	    const std::string own = "models/" + fresh + "_puppet.mdl";

	    if (!settings || !left.isEmpty ()) {
		throw std::runtime_error (
		    "this puppet cannot be made again with another texture: " + left.join (", ").toStdString ()
		);
	    }

	    model["puppet"] = own;

	    for (const auto& [from, to] :
		 { std::pair { shared, own }, std::pair { PuppetFile::pathFor (shared), PuppetFile::pathFor (own) } }) {
		if (auto bytes = currentFile (from)) {
		    editProjectFile (to, std::move (*bytes));
		}
	    }
	}

	editProjectJson ("models/" + fresh + ".json", model);
	m_project->scene ().setProperty (id, "image", "models/" + fresh + ".json");

	if (QString failure; settings && !applyPuppetWarp (id, *settings, &failure)) {
	    throw std::runtime_error (failure.toStdString ());
	}

	rebuildObjects ();
    });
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

    return changeOrNothing (error, [&] {
	editTexture (
	    name.toStdString (), *image,
	    WallpaperEngine::Editor::withSource (textureOptionsOf (name.toStdString ()), fileBytes (png))
	);
	refitPuppets (name.toStdString ());
	updateActions ();
	schedulePreview ();
    });
}

QString EditorWindow::externalPicture (int id) const {
    return m_externalDir->filePath (layerTextureName (id).replace ('/', '_') + ".png");
}

void EditorWindow::takeExternal (const QString& path) {
    constexpr qint64 GONE_MS = 10000;

    const auto layer = m_externalLayers.find (path);
    const qint64 quiet = m_externalChanged[path].elapsed ();

    if (layer == m_externalLayers.end () || quiet < EXTERNAL_PAUSE_MS - 20) {
	return;
    }

    // an open window works on the layers as they are, and one that is cancelled takes back all that came after it
    if (QApplication::activeModalWidget () != nullptr) {
	if (m_externalHeld.insert (path).second) {
	    QTimer::singleShot (EXTERNAL_PAUSE_MS, this, [this, path] {
		m_externalHeld.erase (path);
		takeExternal (path);
	    });
	}

	return;
    }

    // some programs remove the file before they write it again
    if (!QFileInfo::exists (path)) {
	if (quiet < GONE_MS) {
	    QTimer::singleShot (EXTERNAL_PAUSE_MS, this, [this, path] { takeExternal (path); });
	}

	return;
    }

    m_externalWatcher->addPath (path);

    // the number of a deleted layer goes to the next new one
    if (externalPicture (layer->second) != path) {
	log ("external editor: the layer of " + QFileInfo (path).fileName () + " is gone or has another texture");

	return;
    }

    if (QString error; !importLayerPicture (layer->second, path, &error)) {
	log ("external editor: " + error);
    }
}

void EditorWindow::editLayerExternally () {
    if (m_project == nullptr || m_selected < 0) {
	return;
    }

    if (m_externalDir == nullptr) {
	m_externalDir = std::make_unique<QTemporaryDir> ();
	m_externalWatcher = new QFileSystemWatcher (this);
	connect (m_externalWatcher, &QFileSystemWatcher::fileChanged, this, [this] (const QString& path) {
	    if (QFileInfo::exists (path)) {
		m_externalWatcher->addPath (path);
	    }

	    // one save is told of in several parts, the picture is whole after the last one
	    m_externalChanged[path].start ();
	    QTimer::singleShot (EXTERNAL_PAUSE_MS, this, [this, path] { takeExternal (path); });
	});
    }

    const QString path = externalPicture (m_selected);

    // a layer that is opened again: the picture written here is not a change to take over
    m_externalWatcher->removePath (path);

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
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr) {
	return false;
    }

    m_project->scene ().setProperty (
	id, "visible", WallpaperEngine::Editor::PropertyBinding::withValue (object->value ("visible", json ()), visible)
    );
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
    const auto layers = layersUnder ({ x, y });

    return layers.empty () ? -1 : layers.front ();
}

std::vector<int> EditorWindow::layersUnder (QPointF point) const {
    namespace SceneView = WallpaperEngine::Editor::SceneView;

    if (m_project == nullptr) {
	return {};
    }

    std::vector<SceneView::Hit> hits = pathsUnder (point);
    const auto& objects = m_project->scene ().root ().at ("objects");

    if (scenePerspective ()) {
	const auto ray = rayUnder (point);

	if (!ray) {
	    return {};
	}

	std::ranges::copy (SceneView::hitBoxes (*ray, layerBoxes ()), std::back_inserter (hits));
    } else {
	const auto alive = m_preview->engineStats ().particleBoxes;

	for (const json& stored : objects) {
	    const int id = intField (stored, "id", -1);
	    const auto box = std::ranges::find (alive, id, &PreviewRenderer::EngineStats::ParticleBox::layer);

	    // a path is taken by its curve
	    if (!shownOf (stored) || stored.contains ("path")) {
		continue;
	    }

	    if (stored.contains ("particle") && box != alive.end ()) {
		if (point.x () >= box->low[0] && point.x () <= box->high[0] && point.y () >= box->low[1]
		    && point.y () <= box->high[1]) {
		    hits.push_back ({ id, -box->high[2], false });
		}

		continue;
	    }

	    const json object = inScene (stored);
	    const auto bounds = boundsOf (object);

	    if (bounds && bounds->contains (turnedAbout (point, bounds->center (), -angleOf (object)))) {
		hits.push_back ({ id, -worldMatrix (id)[3].z, false });
	    }
	}
    }

    // of equally near ones the later of the scene counts
    std::map<int, size_t> order;

    for (const json& object : objects) {
	order.emplace (intField (object, "id", -1), order.size ());
    }

    std::ranges::stable_sort (hits, {}, [&order] (const SceneView::Hit& hit) { return order[hit.id]; });

    return SceneView::clickOrder (std::move (hits));
}

bool EditorWindow::translateObject (int id, double dx, double dy) {
    if (m_project == nullptr) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    auto origin = object != nullptr ? PropertyEditors::vectorField (*object, "origin") : std::nullopt;

    if (!origin) {
	return false;
    }

    const LayerPose up = parentPose (id);
    const double c = std::cos (up.rz), s = std::sin (up.rz);

    (*origin)[0] += (dx * c + dy * s) / (up.sx != 0.0 ? up.sx : 1.0);
    (*origin)[1] += (dy * c - dx * s) / (up.sy != 0.0 ? up.sy : 1.0);
    m_project->scene ().setValue (id, "origin", PropertyEditors::formatVector (*origin));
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

    // a picture has the size of its texture and a text that of its letters, whatever the layer says
    const bool sized = hasString (*object, "image") && !rowsLeftOut (*object).contains ("size");
    const char* key = sized && object->contains ("size") ? "size" : "scale";
    auto values = PropertyEditors::vectorField (*object, key);

    // a missing scale is one, a size nobody can read is none
    if (!values && (sized || !object->contains ("size"))) {
	return false;
    }

    std::vector<double> grown = values.value_or (std::vector<double> (3, 1.0));

    for (double& value : grown) {
	value *= factor;
    }

    m_project->scene ().setValue (id, key, PropertyEditors::formatVector (grown));
    rebuildObjects ();

    return true;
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

    m_project->scene ().setValue (id, "angles", PropertyEditors::formatVector (angles));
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
	angle = angleOf (inScene (*object));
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

    if (const auto layers = movedLayers (); (dx != 0.0 || dy != 0.0) && layers.size () > 1
	&& std::find (layers.begin (), layers.end (), id) != layers.end ()) {
	changeSelected (glm::translate (glm::dmat4 (1.0), glm::dvec3 (dx, dy, 0.0)));

	return true;
    }

    return (dx != 0.0 || dy != 0.0) && translateObject (id, dx, dy);
}

std::string EditorWindow::installedText (const std::string& path) const {
    std::string text = projectText (path);

    return text.empty () && !m_assets.isEmpty () ? readText (m_assets.toStdString () + "/" + path) : text;
}

std::string EditorWindow::projectText (const std::string& path) const {
    if (m_project != nullptr) {
	if (auto text = m_project->fileText (path)) {
	    return std::move (*text);
	}
    }

    const auto place = onDisk (path);

    return place ? readText (*place) : std::string ();
}

namespace {
    void listAssetDirectory (
	const std::optional<std::filesystem::path>& folder, const WallpaperEngine::Editor::ProjectBuilder* project,
	const std::string& dir, const std::string& prefix, std::set<std::string>& folders, std::set<std::string>& files
    ) {
	std::error_code ignored;

	if (folder) {
	    for (const auto& entry : std::filesystem::directory_iterator (*folder / dir, ignored)) {
		const std::string name = entry.path ().filename ().string ();

		if (project == nullptr || !project->isDeleted (prefix + name)) {
		    (entry.is_directory (ignored) ? folders : files).insert (name);
		}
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

    const char*
    assetFileKind (const std::string& path, const std::string& name, const bool inMaterials, const bool inParticles) {
	if (path.starts_with ("models/") && (hasSuffix (name, ".mdl") || hasSuffix (name, ".json"))) {
	    return "model";
	}

	if (path.starts_with ("sounds/")) {
	    return "sound";
	}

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
    if (!m_folder && m_project == nullptr) {
	m_assetsShown.clear ();
	m_assetsList->clear ();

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

    std::vector<std::string> shown { m_video ? "video" : "scene", dir };

    shown.insert (shown.end (), folders.begin (), folders.end ());
    shown.emplace_back ();
    shown.insert (shown.end (), files.begin (), files.end ());

    // every change comes by here, the list keeps its place while it holds the same
    if (shown == m_assetsShown) {
	return;
    }

    m_assetsShown = std::move (shown);
    m_assetsList->clear ();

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

	const std::string_view kind = assetFileKind (prefix, name, inMaterials, inParticles);
	const QIcon& icon = kind == "material" ? materialIcon : kind == "texture" ? imageIcon : fileIcon;

	add (icon, QString::fromStdString (name), QString::fromStdString (prefix + name), kind.data ());
    }
}

void EditorWindow::enterAssets (const QString& dir) {
    m_assetsDir = dir;
    fillAssets ();
}

void EditorWindow::writeMaterial (const QString& path, const json& material) {
    if (m_project == nullptr || path.isEmpty ()) {
	return;
    }

    json written = material;

    if (json* pass = firstPass (written)) {
	for (const auto& [key, fallback] : { std::pair<const char*, const char*> { "alphawriting", "default" },
					     { "blending", "normal" },
					     { "colorwrite", "enabled" },
					     { "cullmode", "normal" },
					     { "depthtest", "enabled" },
					     { "depthwrite", "enabled" } }) {
	    if (!pass->contains (key)) {
		(*pass)[key] = fallback;
	    }
	}
    }

    editProjectJson (path.toStdString (), written, true);
    updateActions ();
    schedulePreview ();
}

QWidget* EditorWindow::spriteMaterial (const QString& path) {
    const json material = m_project == nullptr ? json () : projectJson (path.toStdString ());

    if (!material.is_object () || !material.contains ("passes")) {
	return nullptr;
    }

    auto* panel = new MaterialPanel;

    panel->setObjectName ("spriteMaterial");
    panel->setEmbedded ();
    panel->setPictureProvider ([this] (const QString& name) { return texturePixmap (name); });
    panel->setAssets (m_assets, assetLocale (m_assets));
    panel->setMaterial (path, material);
    connect (panel, &MaterialPanel::changed, this, [this, path] (const json& changed) {
	writeMaterial (path, changed);
    });
    connect (panel, &MaterialPanel::textureMenuRequested, this, &EditorWindow::fillTextureMenu);
    connect (panel, &MaterialPanel::browseTextureRequested, this, [this, path, panel] (int slot, const QString& combo) {
	m_materialPath = path;
	m_materialPanel->setAssets (m_assets, assetLocale (m_assets));
	m_materialPanel->setMaterial (path, panel->material ());
	browseMaterialTexture (slot, combo);
	refreshSpriteMaterial ();
    });
    m_spriteMaterial = panel;

    return panel;
}

void EditorWindow::refreshSpriteMaterial () {
    if (m_spriteMaterial == nullptr) {
	return;
    }

    const json material = projectJson (m_spriteMaterial->path ().toStdString ());

    if (material.is_object () && material != m_spriteMaterial->material ()) {
	m_spriteMaterial->setMaterial (m_spriteMaterial->path (), material);
    }
}

bool EditorWindow::showMaterial (const QString& path) {
    if (m_project == nullptr) {
	return false;
    }

    const json material = projectJson (path.toStdString ());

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

    const std::vector<uint8_t> bytes = bytesOf (source.readAll ());
    const std::string target = freeFileName ("fonts/" + QFileInfo (file).fileName ().toStdString (), bytes);
    const UndoStep step (m_project->scene ());

    editProjectFile (target, bytes);

    return m_selected < 0 || setPropertyValue ("font", target);
}

bool EditorWindow::showTexture (const QString& path) {
    if (m_project == nullptr) {
	return false;
    }

    const std::vector<uint8_t> bytes = bytesOf (projectText (path.toStdString ()));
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

std::optional<std::string> EditorWindow::importedPictureFile (const std::string& name) const {
    std::optional<std::string> found;

    for (const char* extension : { ".png", ".jpg", ".jpeg", ".bmp", ".webp", ".tga" }) {
	if (std::string path = "materials/" + name + extension; hasFile (path)) {
	    // nothing says which of several the texture is from
	    if (found) {
		return std::nullopt;
	    }

	    found = std::move (path);
	}
    }

    return found;
}

bool EditorWindow::retargetTexture (
    const QString& path, const std::function<void (WallpaperEngine::Editor::TextureOptions&)>& change
) {
    using SourceFile = WallpaperEngine::Editor::TextureOptions::SourceFile;

    if (m_project == nullptr) {
	return false;
    }

    const std::string name = path.mid (10).chopped (4).toStdString ();
    const std::vector<uint8_t> texture = bytesOf (projectText (path.toStdString ()));
    const json stored = projectJson ("materials/" + name + ".tex-json");
    const auto file = stored.is_object () ? importedPictureFile (name) : std::nullopt;
    auto source = file ? currentFile (*file) : std::nullopt;
    auto image = source ? decodedPicture (*source) : std::nullopt;
    auto options = image ? WallpaperEngine::Editor::textureOptionsFromJson (stored) : textureOptionsOf (name);
    const auto fits = [&] {
	const auto info = WallpaperEngine::Editor::describeTexture (texture);

	try {
	    return info
		&& WallpaperEngine::Editor::texturePictureSize (*image, options)
		== std::pair { info->width, info->height };
	} catch (const std::exception&) {
	    return false;
	}
    };

    // made again from the picture it was imported from, which stays as it is with its crop
    const bool original = image && fits ();

    if (!original) {
	auto picture = WallpaperEngine::Editor::previewTexture (texture, true);

	if (!picture || !picture->encoded.empty ()) {
	    return false;
	}

	image = { picture->width, picture->height, std::move (picture->rgba) };
	options = textureOptionsOf (name);
	// these are in the pixels already
	options.cover.reset ();
	options.bleedTransparent = false;
	options.bilateralKernel = 0;
    }

    change (options);
    options.normalizeVectors
	= options.normalizeVectors && options.encoding == WallpaperEngine::Editor::TextureEncoding::Rg88;

    if (original) {
	options = WallpaperEngine::Editor::withSource (std::move (options), std::move (*source));

	// a JPEG goes into the texture as it is, without the filter
	if (options.bilateralKernel > 0 && options.sourceFile == SourceFile::Jpeg) {
	    options.sourceFile = SourceFile::Png;
	}
    }

    // a picture that does not fit the texture may still be what the user has of it
    editTexture (name, *image, options, original);
    updateActions ();
    schedulePreview ();

    return showTexture (path);
}

bool EditorWindow::writeTextureVariants (
    const QString& path, const std::vector<std::vector<WallpaperEngine::Editor::TextureVariant>>& variants,
    QString* error
) {
    const std::string text = projectText (path.toStdString ());
    const auto info = WallpaperEngine::Editor::describeTexture (bytesOf (text));
    const auto picture = WallpaperEngine::Editor::previewTexture (bytesOf (text), true);

    if (!info || !picture || !info->writable || !picture->encoded.empty ()) {
	if (error != nullptr) {
	    *error = "this texture's format cannot be written again";
	}

	return false;
    }

    WallpaperEngine::Editor::TextureOptions options = WallpaperEngine::Editor::optionsOf (*info);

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
    const QImage picture = texturePicture (name);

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

    const std::string name = path.mid (10).chopped (4).toStdString ();

    return changeOrNothing (
	       error,
	       [&] {
		   editTexture (name, *image, WallpaperEngine::Editor::withSource (options, fileBytes (picture)));
		   refitPuppets (name);
		   updateActions ();
		   schedulePreview ();
	       }
	   )
	&& showTexture (path);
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

    editProjectFile (path.toStdString (), bytesOf (blank));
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

    return m_texturePictures[name] = QPixmap::fromImage (texturePicture (name, false));
}

QImage EditorWindow::texturePicture (const QString& name, bool channels) const {
    const std::vector<uint8_t> bytes = textureBytes (name);
    const auto decoded = bytes.empty () ? std::nullopt : WallpaperEngine::Editor::previewTexture (bytes, channels);

    if (!decoded) {
	return {};
    }

    return decoded->encoded.empty ()
	? QImage (decoded->rgba.data (), decoded->width, decoded->height, decoded->width * 4, QImage::Format_RGBA8888)
	      .copy ()
	: QImage::fromData (decoded->encoded.data (), static_cast<int> (decoded->encoded.size ()));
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

    if (m_folder) {
	scan (QString::fromStdString ((*m_folder / "materials").string ()));
    }

    if (m_project != nullptr) {
	std::erase_if (names, [this] (const QString& name) {
	    return m_project->isDeleted ("materials/" + name.toStdString () + ".tex");
	});
    }

    if (!m_assets.isEmpty ()) {
	scan (QDir (m_assets).filePath ("materials"));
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

    // the same picture again replaces the texture made of it, the one of a layer is not that
    const std::string name
	= freeImageName (QFileInfo (picture).completeBaseName ().toStdString (), [this] (const std::string& texture) {
	      const std::string stem = WallpaperEngine::Editor::fileStem (texture);

	      return hasFile ("materials/" + stem + ".json") || hasFile ("models/" + stem + ".json")
		  || layersWithTexture (QString::fromStdString (stem)) > 0;
	  });

    try {
	editProjectFile ("materials/" + name + ".tex", WallpaperEngine::Editor::compileTexture (*image));
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return {};
    }

    updateActions ();

    return QString::fromStdString (name);
}

bool EditorWindow::setMaterialTexture (int slot, const QString& combo, const QString& picture, QString* error) {
    const QString name = importTexture (picture, error);

    return !name.isEmpty () && setMaterialTextureName (slot, combo, name);
}

json EditorWindow::cameraPaths (bool add) {
    const json* object = selectedLayer ();

    if (object == nullptr || !object->contains ("camera") || !object->contains ("path")
	|| !(*object)["path"].is_string ()) {
	return json::object ();
    }

    json file = projectJson ((*object)["path"].get<std::string> ());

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
    const json* object = selectedLayer ();

    if (object == nullptr || !hasString (*object, "path")) {
	return false;
    }

    editProjectJson ((*object)["path"].get<std::string> (), file);
    rebuildProperties ();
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
    const json* object = selectedLayer ();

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
	    mask = maskName.isEmpty () ? QImage () : texturePicture (maskName);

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
		picture, mask, MaskPaintDialog::Kind::Grey,
		QSize (MaskPaintDialog::MASK_SIZE, MaskPaintDialog::MASK_SIZE), this, true
	    ),
	    layerId, [this, index, owner = m_selected] (const QImage& painted) {
		selectObject (owner);

		if (m_selected == owner) {
		    saveEmitterMask (index, painted);
		}
	    }
	)) {
	return true;
    }

    MaskPaintDialog dialog (picture, mask, this);

    askBeforeLeaving (&dialog, [&dialog] { return dialog.painted (); });

    if (dialog.exec () != QDialog::Accepted) {
	return false;
    }

    return saveEmitterMask (index, dialog.mask ());
}

// the painted mask as the original writes it: an R8 texture of 256 x 256, no mipmaps, clamped, in `materials/masks/` as
// `particlelayerdependency_mask_<8 hex digits>`; painting the same connection again replaces that file
bool EditorWindow::saveEmitterMask (int index, const QImage& mask) {
    const json* object = selectedLayer ();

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

    const UndoStep step (m_project->scene ());

    editProjectFile ("materials/" + name + ".tex", WallpaperEngine::Editor::compileTexture (image, options));
    updateActions ();

    return setEmitterMask (index, QString::fromStdString (name));
}

bool EditorWindow::setEmitterMask (int index, const QString& texture) {
    const json* object = selectedLayer ();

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

    constexpr size_t TEXTURE_HEAD = 18 + 16;

    void addTextureEstimate (TextureStats& stats, const std::vector<uint8_t>& tex) {
	if (tex.size () < TEXTURE_HEAD || std::string (reinterpret_cast<const char*> (tex.data ()), 8) != "TEXV0005") {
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

    void countExpensiveEffects (
	const json& objects, const std::function<std::string (const std::string&)>& read, const QString& assets,
	int& expensive, int& veryExpensive
    ) {
	static const QRegularExpression performance ("\"performance\"\\s*:\\s*\"([a-z]*)\"");

	for (const auto& object : objects) {
	    if (!shownOf (object) || !object.contains ("effects") || !object["effects"].is_array ()) {
		continue;
	    }

	    for (const auto& effect : object["effects"]) {
		if (!hasString (effect, "file")
		    || WallpaperEngine::Editor::PropertyBinding::plain (effect.value ("visible", json (true)))
			== false) {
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

		const QRegularExpressionMatch match = performance.match (QString::fromStdString (text));

		if (match.hasMatch ()) {
		    (match.captured (1) == "veryexpensive" ? veryExpensive : expensive)++;
		}
	    }
	}
    }
}

void EditorWindow::countFrame () {
    if (m_frameClock.isValid () && m_frameClock.elapsed () > 0) {
	const double now = 1000.0 / static_cast<double> (m_frameClock.elapsed ());

	m_framesPerSecond = m_framesPerSecond == 0.0 ? now : m_framesPerSecond * 0.8 + now * 0.2;
    }

    m_frameClock.restart ();

    // the rows read the project's files, too much for every frame
    if (m_viewport->showsStats () && (!m_statsClock.isValid () || m_statsClock.elapsed () >= 500)) {
	updateStatsRows ();
    }
}

std::set<std::string> EditorWindow::projectFilesIn (const std::string& top) const {
    std::set<std::string> found;
    std::error_code ignored;

    for (const std::string& path : m_project->filePaths ()) {
	if (path.starts_with (top + "/")) {
	    found.insert (path);
	}
    }

    if (m_folder) {
	for (std::filesystem::recursive_directory_iterator
		 it (*m_folder / top, std::filesystem::directory_options::skip_permission_denied, ignored),
	     end;
	     it != end; it.increment (ignored)) {
	    std::string path = it->path ().lexically_relative (*m_folder).generic_string ();

	    if (it->is_regular_file (ignored) && !m_project->isDeleted (path)) {
		found.insert (std::move (path));
	    }
	}
    }

    return found;
}

int EditorWindow::addProjectStatsRows (
    const PreviewRenderer::EngineStats& engine, const std::function<void (const QString&, const QString&, bool)>& add
) {
    TextureStats textures;

    for (const std::string& path : projectFilesIn ("materials")) {
	if (!path.ends_with (".tex")) {
	    continue;
	}

	if (const auto held = m_project->sharedFile (path)) {
	    addTextureEstimate (textures, *held);
	} else {
	    std::vector<uint8_t> head (TEXTURE_HEAD);
	    std::ifstream file (*m_folder / path, std::ios::binary);

	    if (file.read (reinterpret_cast<char*> (head.data ()), TEXTURE_HEAD)) {
		addTextureEstimate (textures, head);
	    }
	}
    }

    const qint64 megabytes = static_cast<qint64> (textures.bytes) >> 20;
    const json& objects = listField (m_project->scene ().root (), "objects");

    add ("Active texture memory (MB):", QString::number (megabytes), megabytes > 400);

    int lights = 0;

    for (const auto& object : objects) {
	lights += object.contains ("light") ? 1 : 0;
    }

    if (lights > 0) {
	add ("Dynamic light count:", QString::number (lights), lights > 6);
    }

    if (engine.valid) {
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

    m_statsClock.restart ();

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

    const auto engine = m_preview->engineStats ();
    int videoTextureCount = 0;

    if (m_project != nullptr) {
	videoTextureCount = addProjectStatsRows (engine, add);
    }

    if (engine.valid) {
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

    if (engine.valid && engine.clippingPasses > 0) {
	add ("Clipping mask passes:", QString::number (engine.clippingPasses), engine.clippingPasses > 5);
    }

    m_viewport->setStatsRows (std::move (rows), danger);
}

std::vector<QRectF> EditorWindow::hitboxes () const {
    std::vector<QRectF> boxes;

    if (m_showHitboxes && m_project != nullptr) {
	for (const auto& object : listField (m_project->scene ().root (), "objects")) {
	    if (shownOf (object)) {
		if (const auto box = boundsOf (inScene (object))) {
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
	for (const auto& layer : listField (m_project->scene ().root (), "objects")) {
	    const json object = inScene (layer);
	    const auto origin = PropertyEditors::vectorField (object, "origin");

	    if (!origin || !shownOf (object) || !hasString (object, "particle")) {
		continue;
	    }

	    const json file = projectJson (object["particle"].get<std::string> ());

	    for (const auto& point : listField (file, "controlpoint")) {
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

void EditorWindow::eachShownLayer (
    const char* key, const std::function<void (const json& object, const LayerSpace& space)>& visit
) const {
    if (m_project == nullptr) {
	return;
    }

    for (const auto& layer : listField (m_project->scene ().root (), "objects")) {
	if (!hasString (layer, key) || !shownOf (layer)) {
	    continue;
	}

	const json object = inScene (layer);

	if (const auto space = layerSpaceOf (object)) {
	    visit (object, *space);
	}
    }
}

void EditorWindow::eachShownPuppet (
    const std::function<void (const PuppetFacts& facts, const LayerSpace& space)>& visit
) const {
    eachShownLayer ("image", [&] (const json& object, const LayerSpace& space) {
	if (const json model = modelOf (object); hasString (model, "puppet")) {
	    visit (puppetFacts (model), space);
	}
    });
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::collisionOperatorShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (m_showCollision && m_project != nullptr) {
	const QSize scene = sceneSize ();

	eachShownLayer ("particle", [&] (const json& object, const LayerSpace& space) {
	    const json file = projectJson (object["particle"].get<std::string> ());

	    for (const auto& op : listField (file, "operator")) {
		addCollisionShapes (shapes, op, space, scene);
	    }
	});
    }

    return shapes;
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::capsuleShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (m_showCapsules) {
	eachShownPuppet ([&shapes] (const PuppetFacts& facts, const LayerSpace& space) {
	    for (const auto& capsule : facts.capsules ()) {
		for (size_t i = 0; i < 4; i++) {
		    const auto& from = capsule.corners[i];
		    const auto& to = capsule.corners[(i + 1) % 4];
		    ViewportWidget::CollisionShape edge;

		    edge.a = space.place (from[0], from[1]);
		    edge.b = space.place (to[0], to[1]);
		    edge.capsule = true;
		    shapes.push_back (edge);
		}
	    }
	});
    }

    return shapes;
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::puppetOutlineShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (!m_showPuppetOutline) {
	return shapes;
    }

    eachShownPuppet ([&shapes] (const PuppetFacts& facts, const LayerSpace& space) {
	const auto place = [&space] (const std::array<float, 2>& point) { return space.place (point[0], point[1]); };
	const auto& outline = facts.outline ();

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
    });

    return shapes;
}

std::vector<ViewportWidget::CollisionShape> EditorWindow::lightConeShapes () const {
    std::vector<ViewportWidget::CollisionShape> shapes;

    if (!m_showLightCones || m_project == nullptr) {
	return shapes;
    }

    for (const auto& layer : listField (m_project->scene ().root (), "objects")) {
	const json object = inScene (layer);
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

void EditorWindow::useGizmo (ViewportWidget::Gizmo gizmo) {
    m_viewport->setGizmo (gizmo);
    updateSelectionOutline ();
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
	    const json placed = inScene (*object);

	    bounds = boundsOf (placed);
	    angle = angleOf (placed);
	}
    }

    m_viewport->setSceneSize (sceneSize ());
    m_viewport->setSelection (scenePerspective () ? std::nullopt : bounds);
    m_viewport->setSelectionAngle (angle);
    updateSpaceGizmo ();
}

void EditorWindow::updateSpaceGizmo () {
    m_viewport->setSpaceGizmo (spaceGizmo ());
    showPaths ();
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

    const std::vector<uint8_t> bytes = bytesOf (source.readAll ());
    const QFileInfo info (path);
    const std::string target = freeFileName ("sounds/" + info.fileName ().toStdString (), bytes);

    const int id = addObject (
	WallpaperEngine::Editor::ObjectTemplates::sound (info.completeBaseName ().toStdString (), { target })
    );

    if (id >= 0) {
	addCompanionFile (target, bytes);
    }

    return id;
}

QString EditorWindow::createParticleFile (const QString& wanted, const QString& source) {
    QString clean = wanted;

    clean.replace (QRegularExpression ("[^A-Za-z0-9 _.-]"), "_");

    const std::string stem = "particles/" + WallpaperEngine::Editor::assetName (clean.toStdString ());
    std::string target = stem + ".json";

    for (int n = 2; !projectText (target).empty (); n++) {
	target = stem + "_" + std::to_string (n) + ".json";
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

    // the material's file joins the step before it, which has to be this one
    editProjectFile (target, bytesOf (text));
    text = withOwnMaterial (text, target.substr (10, target.size () - 15));
    addCompanionFile (target, bytesOf (text));

    return QString::fromStdString (target);
}

void EditorWindow::editParticleFile (const QString& file) {
    if (m_project == nullptr) {
	return;
    }

    const std::string path = file.toStdString ();
    const json parsed = projectJson (path);

    if (!parsed.is_object ()) {
	QMessageBox::information (
	    this, "Particle", "The particle file " + file + " is not in the project yet (save it first) or is not JSON."
	);

	return;
    }

    ParticleEditorDialog::Host host;

    host.flatScene = !scenePerspective ();

    for (const std::string& name : projectFilesIn ("particles")) {
	if (name.size () > 15 && name.ends_with (".json")) {
	    host.files << QString::fromStdString (name);
	}
    }

    host.current = file;
    host.load = [this] (const QString& name) { return projectJson (name.toStdString ()); };
    host.save = [this] (const QString& name, const json& particle) {
	const std::string out = particle.dump (1, '\t');

	editProjectFile (name.toStdString (), bytesOf (out));
    };
    host.create = [this] (const QString& wanted, const QString& source) { return createParticleFile (wanted, source); };
    host.remove = [this] (const QString& name) {
	deleteProjectFile (name.toStdString ());
	updateActions ();

	return true;
    };

    const QPointer<MaterialPanel> formMaterial = m_spriteMaterial;
    ParticleEditorDialog* opened = nullptr;

    host.material = [this, &opened] (const QString& name) {
	QWidget* shown = spriteMaterial (name);

	if (const auto* panel = qobject_cast<MaterialPanel*> (shown); panel != nullptr && opened != nullptr) {
	    connect (panel, &MaterialPanel::changed, opened, &ParticleEditorDialog::schedulePreview);
	    connect (panel, &MaterialPanel::browseTextureRequested, opened, &ParticleEditorDialog::schedulePreview);
	}

	return shown;
    };
    host.file
	= [this] (const QString& name) { return currentFile (name.toStdString ()).value_or (std::vector<uint8_t> {}); };

    QString chosen = file;

    ParticleEditorDialog window (parsed, QFileInfo (file).completeBaseName (), this);

    opened = &window;

    window.setLocale (m_assets.isEmpty () ? QString () : QDir (m_assets).filePath ("../locale/ui_en-us.json"));
    window.setHost (host);

    if (!m_assets.isEmpty ()) {
	window.setPreview (m_preview->engine (), m_assets);
    }

    // one opened from the list of files is not the selected layer's
    const json* layer = selectedLayer ();
    const bool own = layer != nullptr && stringField (*layer, "particle") == path;
    const bool accepted = window.exec () == QDialog::Accepted;

    m_spriteMaterial = formMaterial;
    refreshSpriteMaterial ();

    if (accepted) {
	chosen = window.currentFile ();

	if (!chosen.isEmpty ()) {
	    const UndoStep step (m_project->scene ());

	    if (window.edited ()) {
		editProjectFile (chosen.toStdString (), bytesOf (window.particle ().dump (1, '\t')));
	    }

	    if (chosen != file && own) {
		setPropertyValue ("particle", chosen.toStdString ());
	    }
	}

	updateActions ();
	schedulePreview ();
    }

    updateSelectionOutline ();
}

bool EditorWindow::addFileToSelectedSound (const QString& path, QString* error) {
    const json* object = selectedLayer ();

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

    const std::vector<uint8_t> bytes = bytesOf (source.readAll ());
    const std::string target = freeFileName ("sounds/" + QFileInfo (path).fileName ().toStdString (), bytes);
    json files = (*object)["sound"];

    if (std::find (files.begin (), files.end (), json (target)) == files.end ()) {
	files.push_back (target);
    }

    if (!setPropertyValue ("sound", files)) {
	return false;
    }

    addCompanionFile (target, bytes);

    return true;
}

bool EditorWindow::removeFileFromSelectedSound (int index) {
    const json* object = selectedLayer ();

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

WallpaperEngine::Editor::EffectPackager::Reader EditorWindow::effectReader (const std::string& file) const {
    const auto assets = WallpaperEngine::Editor::EffectPackager::assetReader (m_assets.toStdString (), file);

    return [this, assets] (const std::string& path) -> std::optional<std::string> {
	if (auto text = projectText (path); !text.empty ()) {
	    return text;
	}

	return m_assets.isEmpty () ? std::nullopt : assets (path);
    };
}

json EditorWindow::effectDefinition (const std::string& file) const { return projectJson (file); }

std::vector<std::string> EditorWindow::customEffects () const {
    std::vector<std::string> out;

    if (m_project == nullptr) {
	return out;
    }

    for (const std::string& path : projectFilesIn ("effects")) {
	if (path.ends_with ("/effect.json") && currentFile (path)
	    && WallpaperEngine::Editor::CustomEffect::isCustom (effectDefinition (path))) {
	    out.push_back (path);
	}
    }

    return out;
}

WallpaperEngine::Editor::EffectPackager::Effect EditorWindow::effectFor (const std::string& name) const {
    if (!name.starts_with ("effects/")) {
	return WallpaperEngine::Editor::EffectPackager::makeEffect (m_assets.toStdString (), name);
    }

    const json definition = effectDefinition (name);

    if (!definition.is_object ()) {
	throw std::runtime_error ("no effect called " + name);
    }

    WallpaperEngine::Editor::EffectPackager::Effect effect;
    json passes = json::array ();

    for (size_t i = 0; i < definition.value ("passes", json::array ()).size (); i++) {
	passes.push_back (json::object ());
    }

    effect.entry = {
	{ "file", name }, { "name", stringField (definition, "name", name) }, { "passes", passes }, { "visible", true }
    };

    std::vector<std::string> paths { name };

    for (const json& path : definition.value ("dependencies", json::array ())) {
	if (path.is_string ()) {
	    paths.push_back (path.get<std::string> ());
	}
    }

    for (const std::string& path : paths) {
	if (auto bytes = currentFile (path)) {
	    effect.files[path] = std::move (*bytes);
	}
    }

    return effect;
}

QString EditorWindow::createEffect (const QString& source, const QString& name, QString* error) {
    using namespace WallpaperEngine::Editor;

    const auto fail = [error] (const QString& what) {
	if (error != nullptr) {
	    *error = what;
	}

	return QString ();
    };

    if (m_project == nullptr) {
	return fail ("there is no project");
    }

    const std::string folder = CustomEffect::folderOf (name.trimmed ().toStdString ());
    std::error_code ignored;

    if (folder.empty ()) {
	return fail ("the effect needs a name");
    }

    if (currentFile ("effects/" + folder + "/effect.json")
	|| std::filesystem::exists (std::filesystem::path (m_assets.toStdString ()) / "effects" / folder, ignored)) {
	return fail ("Effect name already used.");
    }

    try {
	const auto from = effectFor (source.toStdString ());
	const auto made = CustomEffect::duplicate (
	    from.files, from.entry["file"].get<std::string> (), name.trimmed ().toStdString ()
	);
	const UndoStep step (m_project->scene ());

	for (const auto& [path, bytes] : made.files) {
	    editProjectFile (path, bytes);
	}

	fillAssets ();
	updateActions ();

	return QString::fromStdString (made.file);
    } catch (const std::exception& failure) {
	return fail (failure.what ());
    }
}

bool EditorWindow::deleteCustomEffect (const QString& file, QString* error) {
    const std::string path = file.toStdString ();

    if (m_project == nullptr || !currentFile (path)
	|| !WallpaperEngine::Editor::CustomEffect::isCustom (effectDefinition (path))) {
	return false;
    }

    for (const json& object : m_project->scene ().root ().value ("objects", json::array ())) {
	for (const json& effect : object.value ("effects", json::array ())) {
	    if (stringField (effect, "file", "") == path) {
		if (error != nullptr) {
		    *error = "The layer " + QString::fromStdString (stringField (object, "name", ""))
			+ " still uses this effect.";
		}

		return false;
	    }
	}
    }

    // only the files that carry the effect's name are its own
    const std::string key = stringField (effectDefinition (path), "replacementkey", "");
    std::vector<std::string> gone { path };

    for (const json& dependency : effectDefinition (path).value ("dependencies", json::array ())) {
	if (dependency.is_string () && !key.empty ()
	    && std::filesystem::path (dependency.get<std::string> ()).filename ().string ().starts_with (key)) {
	    gone.push_back (dependency.get<std::string> ());
	}
    }

    const UndoStep step (m_project->scene ());

    for (const std::string& each : gone) {
	deleteProjectFile (each);
    }

    fillAssets ();
    updateActions ();

    return true;
}

void EditorWindow::editShaders (const std::string& effect) {
    const json definition = effectDefinition (effect);

    ShaderDialog (
	QString::fromStdString (stringField (definition, "name", effect)),
	{ .paths = WallpaperEngine::Editor::CustomEffect::shadersOf (definition),
	  .read = [this] (const std::string& path) { return projectText (path); },
	  .write = [this] (const std::string& path, const std::string& text) { writeShader (path, text); } },
	QDir (m_assets).filePath ("../ui/dist/monaco/snippets"), this
    )
	.exec ();
}

void EditorWindow::writeShader (const std::string& path, const std::string& text) {
    editProjectFile (path, bytesOf (text));
    rebuildObjects ();
}

int EditorWindow::addEffect (const QString& name, QString* error, bool keepFiles) {
    if (m_project == nullptr || m_selected < 0 || m_project->scene ().object (m_selected) == nullptr) {
	if (error != nullptr) {
	    *error = "select an object first";
	}

	return -1;
    }

    if (m_assets.isEmpty () && !name.startsWith ("effects/")) {
	if (error != nullptr) {
	    *error = "Wallpaper Engine's assets folder is not set (--assets <folder> or LWE_ASSETS_DIR)";
	}

	return -1;
    }

    try {
	const auto effect = effectFor (name.toStdString ());
	const int id = m_project->scene ().addEffect (m_selected, effect.entry);

	for (const auto& [path, bytes] : effect.files) {
	    if (!keepFiles || !currentFile (path)) {
		addCompanionFile (path, bytes);
	    }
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

    const json& locale = assetLocale (m_assets);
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

    AddAssetDialog::Group own { localised ("ui_editor_effects_modal_group_localeffects", "My Effects"), {} };

    for (const std::string& file : customEffects ()) {
	own.entries.push_back (
	    { QString::fromStdString (stringField (effectDefinition (file), "name", file)),
	      QString::fromStdString (file),
	      {},
	      {},
	      {} }
	);
    }

    if (!own.entries.empty ()) {
	groups.insert (groups.begin (), std::move (own));
    }

    return groups;
}

bool EditorWindow::effectVersionDiffers (const std::string& name) const {
    const std::string file = "effects/" + name + "/effect.json";

    if (name.starts_with ("effects/") || !currentFile (file)) {
	return false;
    }

    const auto shipped = WallpaperEngine::Editor::EffectPackager::assetReader (m_assets.toStdString (), file) (file);
    const json now = effectDefinition (file);
    const json fresh = shipped ? json::parse (*shipped, nullptr, false, true) : json ();

    return fresh.is_object () && now.is_object ()
	&& (!hasInteger (now, "version") || !hasInteger (fresh, "version") || now["version"] != fresh["version"]);
}

void EditorWindow::addCreationButtons (AddAssetDialog& dialog) {
    const auto create = [this, &dialog] (const QString& source, const QString& title, const QString& about) {
	bool ok = false;
	const QString name
	    = QInputDialog::getText (
		  &dialog, title, about + "\n\nChoose a unique name for the new effect:", QLineEdit::Normal, {}, &ok
	    )
		  .trimmed ();
	QString error;

	if (!ok || name.isEmpty ()) {
	    return;
	}

	if (const QString made = createEffect (source, name, &error); !made.isEmpty ()) {
	    dialog.finishWith (made);
	} else {
	    QMessageBox::warning (&dialog, title, error);
	}
    };

    dialog.addEntryButton (
	"New", [] (const QString&) { return true; },
	[create] (const QString&) {
	    create (
		"_empty", "Create New Effect",
		"You are about to create a new, editable effect. You can change the shaders in any way you like."
	    );
	}
    );
    dialog.addEntryButton (
	"Duplicate", [] (const QString& id) { return !id.isEmpty (); },
	[this, create] (const QString& source) {
	    QString shown = source;

	    for (const auto& group : effectGroups ()) {
		for (const auto& entry : group.entries) {
		    if (entry.id == source) {
			shown = entry.label;
		    }
		}
	    }

	    create (
		source, "Duplicate Effect",
		"You are about to duplicate the effect '" + shown
		    + "' and create a new, editable effect where you can change the shaders in any way you like."
	    );
	}
    );
    dialog.addEntryButton (
	"Delete Effect", [] (const QString& id) { return id.startsWith ("effects/"); },
	[this, &dialog] (const QString& file) {
	    if (QMessageBox::question (&dialog, "Delete Effect", "Delete the effect and its shaders from the project?")
		!= QMessageBox::Yes) {
		return;
	    }

	    QString error;

	    if (deleteCustomEffect (file, &error)) {
		dialog.reject ();
	    } else {
		QMessageBox::warning (&dialog, "Delete Effect", error);
	    }
	}
    );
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

    if (assetCreationOn ()) {
	addCreationButtons (dialog);
    }

    if (dialog.exec () != QDialog::Accepted || !dialog.picked ()) {
	return;
    }

    const auto name = dialog.picked ();
    bool keepFiles = false;

    if (effectVersionDiffers (name->toStdString ())) {
	QMessageBox question (this);

	question.setWindowTitle ("Different Effect Version");
	question.setText (
	    "The project has this effect in another version. Adding the new one replaces its files, the settings of "
	    "the "
	    "layers that have it may not fit any more."
	);

	const auto* skip = question.addButton ("Continue without Upgrade", QMessageBox::AcceptRole);

	question.addButton (QMessageBox::Ok);
	question.addButton (QMessageBox::Cancel);

	if (question.exec () == QMessageBox::Cancel) {
	    return;
	}

	keepFiles = question.clickedButton () == skip;
    }

    QString error;

    if (addEffect (*name, &error, keepFiles) < 0) {
	QMessageBox::warning (this, "Add effect", error);
    }
}

void EditorWindow::chooseEffectToRemove () {
    const json* object = selectedLayer ();

    if (object == nullptr || !object->contains ("effects") || (*object)["effects"].empty ()) {
	return;
    }

    QStringList items;
    std::vector<int> ids;
    std::map<QString, int> seen;

    for (const auto& effect : (*object)["effects"]) {
	const QString label = effectTitle (effect);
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
    QList<QTreeWidgetItem*> rows;
    QTreeWidgetItem* main = nullptr;

    for (QTreeWidgetItemIterator it (m_objects); *it != nullptr; ++it) {
	const int id = (*it)->data (0, ID_ROLE).toInt ();

	if (std::find (ids.begin (), ids.end (), id) != ids.end ()) {
	    rows << *it;
	    main = main == nullptr || id == m_selected ? *it : main;
	}
    }

    m_changingSeveral = true;
    m_objects->clearSelection ();

    if (main != nullptr) {
	m_objects->setCurrentItem (main);
    }

    for (QTreeWidgetItem* row : rows) {
	row->setSelected (true);
    }

    m_changingSeveral = false;
    m_severalShown = rows.size () > 1;
    rebuildProperties ();
    refreshGlobalTimeline ();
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

    const UndoStep step (m_project->scene ());

    {
	const auto done = qScopeGuard ([this] { m_changingSeveral = false; });

	m_changingSeveral = true;

	for (const int id : ids) {
	    if (m_project->scene ().object (id) != nullptr) {
		detachChildrenOf (id);
		m_project->scene ().removeObject (id);
	    }
	}
    }

    m_selected = -1;
    rebuildObjects ();
}

void EditorWindow::chooseImage () {
    const QString path = QFileDialog::getOpenFileName (
	this, "Add an image", {}, "Images (*.png *.jpg *.jpeg *.bmp *.webp *.gif *.tga)"
    );

    if (path.isEmpty ()) {
	return;
    }

    ImportImageDialog::confirmGifSize (this, path, false);

    const auto chosen = ImportImageDialog::ask (this, path, readPicture (path), [this] (const QString& name) {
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

    try {
	if (m_folder) {
	    entries = WallpaperEngine::Editor::WallpaperSource::packageFiles (*m_folder);
	}
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    for (const std::string& path : m_project->deletedFiles ()) {
	entries.erase (path);
    }

    for (const auto& [name, bytes] : m_project->assetFiles ()) {
	entries[name] = bytes;
    }

    entries["scene.json"] = bytesOf (m_project->scene ().text ());

    std::vector<uint8_t> data;

    try {
	data = WallpaperEngine::Editor::writeProjectPackage (std::move (entries));
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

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
	    m_objects->setCurrentItem (*it, 0, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

	    return;
	}
    }
}

void EditorWindow::forSelectedLayers (const std::function<void ()>& change) {
    const auto layers = selectedLayerIds ();

    if (m_project == nullptr || layers.size () < 2) {
	change ();

	return;
    }

    const UndoStep step (m_project->scene ());

    {
	const auto done = qScopeGuard ([this, shown = m_selected] {
	    m_changingSeveral = false;
	    m_selected = shown;
	});

	m_changingSeveral = true;

	for (const int id : layers) {
	    m_selected = id;
	    change ();
	}
    }

    rebuildObjects ();
    selectLayers (layers);
    updateActions ();
}

void EditorWindow::toggleLayerLock (int id) {
    const json* object = m_project != nullptr ? m_project->scene ().object (id) : nullptr;

    if (object == nullptr) {
	return;
    }

    if (WallpaperEngine::Editor::boolField (*object, "locktransforms", false)) {
	m_project->scene ().eraseProperty (id, "locktransforms");
    } else {
	m_project->scene ().setProperty (id, "locktransforms", true);
    }

    rebuildObjects ();
}

namespace {
    bool choosesPath (const QString& key) {
	return key == "pathsource" || key == "pathfollow" || key == "pathdeformsource";
    }
}

void EditorWindow::formValue (const QString& key, const json& value) {
    // the form knows the lock of the layer it shows, another one of several can have its own
    if (const json* layer = selectedLayer (); layer != nullptr && (key == "origin" || key == "angles" || key == "scale")
	&& boolField (*layer, "locktransforms")) {
	return;
    }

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
		if (intField (other, "id", -1) != m_selected && other.contains ("usecookie")
		    && WallpaperEngine::Editor::PropertyBinding::plain (other["usecookie"]) == true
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

    if (key == "castshadow") {
	if (!m_form->locked ()) {
	    setPropertyValue (key, value);
	    refreshPuppetShadow (m_selected);
	}

	return;
    }

    if (key == "light" && value.is_string ()) {
	if (!m_form->locked ()) {
	    setLightType (QString::fromStdString (value.get<std::string> ()));
	}

	return;
    }

    if (!m_form->locked ()) {
	// without a path the layer stops following it and stays where it is
	if (value.is_null () && !choosesPath (key)) {
	    removeProperty (key);
	} else if (const json* layer = selectedLayer (); key == "text" && layer != nullptr) {
	    // each of several layers keeps what its own text is bound to
	    const json bound = layer->value ("text", json ());

	    setPropertyValue (key, WallpaperEngine::Editor::PropertyBinding::withValue (bound, value));
	} else {
	    setPropertyValue (key, value);
	}
    }
}

bool EditorWindow::setLightType (const QString& type) {
    const json* object = selectedLayer ();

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
    const UndoStep step (scene);

    for (const auto& [key, value] : before.items ()) {
	if (!changed.contains (key)) {
	    scene.eraseProperty (m_selected, key);
	}
    }

    for (const auto& [key, value] : changed.items ()) {
	if (!before.contains (key) || before[key] != value) {
	    scene.setProperty (m_selected, key, value);
	}
    }

    rebuildObjects ();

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

    // everything that belongs to the layer is found by it, the Undo steps too
    if (key == "id") {
	return false;
    }

    if (key.startsWith (QString::fromStdString (INSTANCE_PREFIX))) {
	const json* object = m_project->scene ().object (m_selected);
	json overrides = object != nullptr ? instanceOverrides (*object) : json::object ();

	overrides[key.mid (static_cast<qsizetype> (INSTANCE_PREFIX.size ())).toStdString ()] = std::move (value);
	m_project->scene ().setProperty (m_selected, "instanceoverride", std::move (overrides));
	rebuildObjects ();

	return true;
    }

    if (key.startsWith ("animationlayers.")) {
	const auto target = WallpaperEngine::Editor::PropertyBinding::targetOf (key.toStdString ());

	return storeBound (
	    target, WallpaperEngine::Editor::PropertyBinding::withValue (bindableValue (target), std::move (value))
	);
    }

    if (choosesPath (key)) {
	if (!setPathUse (key.toStdString (), value)) {
	    statusBar ()->showMessage ("the layer cannot use this path");
	    rebuildProperties ();

	    return false;
	}
    } else if (!m_project->scene ().setValue (m_selected, key.toStdString (), std::move (value))) {
	return false;
    }

    rebuildObjects ();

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
    rebuildProperties ();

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
    if (m_project == nullptr || m_selected < 0 || key == "id") {
	return false;
    }

    json value = json::parse (text.toStdString (), nullptr, false);

    if (value.is_discarded ()) {
	value = text.toStdString ();
    }

    m_project->scene ().setProperty (m_selected, key.toStdString (), std::move (value));
    rebuildObjects ();

    return true;
}

std::optional<std::filesystem::path> EditorWindow::onDisk (const std::string& path) const {
    if (!m_folder || !WallpaperEngine::Editor::staysInside (path)
	|| (m_project != nullptr && m_project->isDeleted (path))) {
	return std::nullopt;
    }

    return *m_folder / path;
}

std::optional<std::vector<uint8_t>> EditorWindow::diskFile (const std::string& path) const {
    const auto place = onDisk (path);

    return place ? tryReadBytes (*place) : std::nullopt;
}

std::optional<std::string> EditorWindow::currentText (const std::string& path) const {
    if (auto text = m_project->fileText (path)) {
	return text;
    }

    const auto place = onDisk (path);

    return place ? tryReadText (*place) : std::nullopt;
}

std::optional<std::vector<uint8_t>> EditorWindow::currentFile (const std::string& path) const {
    if (auto bytes = m_project->file (path)) {
	return bytes;
    }

    return diskFile (path);
}

std::optional<WallpaperEngine::Editor::SharedBytes> EditorWindow::sharedFile (const std::string& path) const {
    if (auto held = m_project->sharedFile (path)) {
	return held;
    }

    auto bytes = diskFile (path);

    return bytes ? std::optional<WallpaperEngine::Editor::SharedBytes> (std::move (*bytes)) : std::nullopt;
}

bool EditorWindow::hasFile (const std::string& path) const {
    const auto place = onDisk (path);
    std::error_code error;

    return m_project->hasFile (path) || (place && std::filesystem::is_regular_file (*place, error));
}

void EditorWindow::editProjectFile (const std::string& path, std::vector<uint8_t> bytes, bool coalesce) {
    if (m_project == nullptr) {
	return;
    }

    const bool merge
	= coalesce && m_lastFilePath == path && m_lastFileClock.isValid () && m_lastFileClock.elapsed () < 800;

    m_project->scene ().recordFile (path, sharedFile (path), std::move (bytes), merge);
    m_lastFilePath = path;
    m_lastFileClock.restart ();
}

void EditorWindow::deleteProjectFile (const std::string& path) {
    if (auto before = sharedFile (path)) {
	m_project->scene ().recordFile (path, std::move (before), std::nullopt);
    }
}

void EditorWindow::editProjectJson (const std::string& path, const json& value, bool coalesce) {
    editProjectFile (path, bytesOf (WallpaperEngine::Editor::writeStyled (value)), coalesce);
}

void EditorWindow::joinNewFiles (const std::vector<std::string>& known) {
    for (const std::string& path : m_project->filePaths ()) {
	if (std::find (known.begin (), known.end (), path) == known.end ()) {
	    auto before = diskFile (path);

	    recordCompanion (
		path, before ? std::optional<WallpaperEngine::Editor::SharedBytes> (std::move (*before)) : std::nullopt,
		*m_project->sharedFile (path)
	    );
	}
    }
}

int EditorWindow::selectAdded (int id, const std::vector<std::string>& known) {
    joinNewFiles (known);
    m_selected = id;
    rebuildObjects ();

    return id;
}

std::string EditorWindow::freeFileName (const std::string& wanted, const std::vector<uint8_t>& bytes) const {
    const std::filesystem::path path = wanted;
    const std::string stem
	= (path.parent_path () / WallpaperEngine::Editor::assetName (path.stem ().string ())).generic_string ();
    const std::string extension = path.extension ().string ();
    std::string name = stem + extension;

    for (int n = 2; hasFile (name) && currentFile (name) != bytes; n++) {
	name = stem + "_" + std::to_string (n) + extension;
    }

    return name;
}

std::string EditorWindow::freeTextureName (const std::string& wanted) const {
    // a layer keeps its model and material when it goes on with another texture and its own is cleaned away
    return freeImageName (wanted, [this] (const std::string& texture) {
	const std::string stem = WallpaperEngine::Editor::fileStem (texture);

	return hasFile (texture) || hasFile ("materials/" + stem + ".json") || hasFile ("models/" + stem + ".json");
    });
}

void EditorWindow::addCompanionFile (const std::string& path, std::vector<uint8_t> bytes) {
    recordCompanion (path, sharedFile (path), std::move (bytes));
}

void EditorWindow::recordCompanion (
    const std::string& path, std::optional<WallpaperEngine::Editor::SharedBytes> before,
    WallpaperEngine::Editor::SharedBytes bytes
) {

    if (before == std::make_optional (bytes)) {
	m_project->addFile (path, std::move (bytes));

	return;
    }

    m_project->scene ().recordFile (path, std::move (before), std::move (bytes));
    m_project->scene ().joinLast ();
}

// everything that belongs to the project that was open goes with it
void EditorWindow::replaceProject (std::unique_ptr<ProjectBuilder> project) {
    endPaintOverPreview (false);

    {
	const QSignalBlocker blocker (m_globalTimeline);

	releaseTimeline ();
	m_globalTimeline->dropDrag ();
	m_globalTimeline->setFrame (0);
    }

    // a layer that is still held is one of the project before
    m_stepTimer.stop ();
    m_dragId = m_resizeId = m_rotateId = -1;
    m_spaceDrag.reset ();
    m_pathDrag.reset ();
    m_viewport->resetView ();
    m_previewTimer->stop ();
    m_preview->forget ();
    // it would be taken for a picture of the next project, its preview file too
    m_image = QImage ();
    m_viewport->setGlBacked (false);
    m_viewport->setImage (m_image);
    m_project = std::move (project);
    m_known.clear ();
    m_assetsDir.clear ();
    m_copiedFrom = nullptr;
    // they name files of the project they are from
    m_copiedProperties = json ();
    m_selected = -1;
    m_puppetFacts.clear ();
    m_modelBoxes.clear ();
    m_effectFacts.clear ();
    m_texturePictures.clear ();
    m_lastFilePath.clear ();
    m_previewValues.clear ();
    m_preview->setProperties ({});
    forgetAutoKeys ();

    if (!m_externalLayers.empty ()) {
	m_externalWatcher->removePaths (m_externalWatcher->files ());
	m_externalLayers.clear ();
    }

    if (m_pointOfView >= 0) {
	setPointOfView (-1);
    }
}

void EditorWindow::takeProject (ProjectBuilder project) {
    replaceProject (std::make_unique<ProjectBuilder> (std::move (project)));
    m_project->scene ().setFileSink (
	[this] (const std::string& path, const WallpaperEngine::Editor::SceneDocument::FileBytes& bytes) {
	    if (bytes) {
		m_project->addFile (path, *bytes);
	    } else {
		m_project->deleteFile (path);
	    }

	    m_texturePictures.clear ();
	    m_modelBoxes.erase (path);
	    m_puppetFacts.erase (path);
	}
    );
    m_project->scene ().setProjectSink ([this] (const std::string& key, const json& value, const json& from) {
	if (key != "general") {
	    m_project->setProjectValue (key, value);

	    return;
	}

	// picking the scheme colour is no step of the undo list: a step that did not change it leaves it as it is now
	const auto schemeOf = [] (const json& general) {
	    const json* scheme = WallpaperEngine::Editor::objectAt (general, { "properties", "schemecolor" });

	    return scheme != nullptr ? *scheme : json ();
	};
	json general = value;
	const json* now
	    = WallpaperEngine::Editor::objectAt (m_project->project (), { "general", "properties", "schemecolor" });

	if (now != nullptr && schemeOf (value) == schemeOf (from)) {
	    general["properties"]["schemecolor"] = *now;
	}

	m_project->setProjectValue (key, std::move (general));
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

    refreshSpriteMaterial ();

    // with a folder open the rebuilt layer list has filled them already
    if (!m_folder) {
	fillAssets ();
    }
}

// a rebuilt list has one layer selected, so the others that are still there are taken again
void EditorWindow::keepSelected (std::vector<int> layers) {
    std::erase_if (layers, [this] (int id) { return m_project->scene ().object (id) == nullptr; });

    if (layers.size () > 1) {
	selectLayers (layers);
    }
}

void EditorWindow::stepHistory (const std::function<void (WallpaperEngine::Editor::SceneDocument& scene)>& step) {
    const auto selected = selectedLayerIds ();
    const auto lastPoint = [this] {
	const json* path = pathEditing () ? selectedPath () : nullptr;

	return path != nullptr ? static_cast<int> (WallpaperEngine::Editor::PathEdit::read (*path).points.size ()) - 1
			       : -1;
    };
    const bool atEnd = m_pathPoint == lastPoint ();
    QWidget* panel = m_propertiesStack->currentWidget ();
    const int tab = m_rightTabs->currentIndex ();

    step (m_project->scene ());

    // the next click goes on from the end of the path as it is now
    if (pathEditing ()) {
	m_pathPoint = atEnd ? lastPoint () : std::min (m_pathPoint, lastPoint ());
    }

    m_lastFilePath.clear ();
    forgetAutoKeys ();
    rebuildObjects ();
    keepSelected (selected);
    m_propertiesStack->setCurrentWidget (panel);
    refreshFilePanes ();
    m_rightTabs->setCurrentIndex (tab);
    schedulePreview ();
}

void EditorWindow::undo () {
    takeTyped ();

    if (m_project != nullptr && m_project->scene ().canUndo ()) {
	stepHistory (&WallpaperEngine::Editor::SceneDocument::undo);
    }
}

void EditorWindow::rollBackTo (size_t undoDepth) {
    if (m_project->scene ().undoDepth () > undoDepth) {
	stepHistory ([undoDepth] (WallpaperEngine::Editor::SceneDocument& scene) { scene.rollBackTo (undoDepth); });
    }
}

bool EditorWindow::changeOrNothing (QString* error, const std::function<void ()>& change) {
    const UndoStep step (m_project->scene ());
    const auto known = m_project->filePaths ();
    [[maybe_unused]] const int selected = m_selected;

    try {
	change ();

	return true;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}
    }

    m_selected = selected;
    rollBackTo (step.depth ());

    // what was made but not recorded yet
    for (const std::string& path : m_project->filePaths ()) {
	if (std::ranges::find (known, path) == known.end ()) {
	    m_project->removeFile (path);
	}
    }

    return false;
}

int EditorWindow::addedOrNothing (QString* error, const std::function<int ()>& add) {
    int id = -1;

    changeOrNothing (error, [&] { id = add (); });

    return id;
}

void EditorWindow::redo () {
    takeTyped ();

    if (m_project != nullptr && m_project->scene ().canRedo ()) {
	stepHistory (&WallpaperEngine::Editor::SceneDocument::redo);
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
    // once for all of them, when the last one has its change
    if (m_changingSeveral) {
	return;
    }

    try {
	rebuildObjectsNow ();
    } catch (const std::exception& failure) {
	m_rebuilding = false;
	m_rebuildFailed = true;
	reportFailure (failure.what ());
    }
}

void EditorWindow::rebuildObjectsNow () {
    std::set<int> folded;
    int scrolled = 0;

    if (m_flyProject == m_project.get ()) {
	scrolled = m_objects->verticalScrollBar ()->value ();

	for (QTreeWidgetItemIterator it (m_objects, QTreeWidgetItemIterator::HasChildren); *it != nullptr; ++it) {
	    if (!(*it)->isExpanded ()) {
		folded.insert ((*it)->data (0, ID_ROLE).toInt ());
	    }
	}
    }

    if (m_flyProject != m_project.get ()) {
	m_flyProject = m_project.get ();
	m_flyShift = {};
	m_preview->setViewShift ({});

	if (m_viewport != nullptr) {
	    m_viewport->resetFlySpeed ();
	}
    }

    if (m_viewport != nullptr) {
	m_viewport->setFlyMode (scenePerspective ());
	// a 3D scene has no tool for everything at once
	m_gizmoActions[0]->setVisible (!scenePerspective ());

	if (scenePerspective () && m_viewport->gizmo () == ViewportWidget::Gizmo::Multi) {
	    m_gizmoActions[1]->setChecked (true);
	    m_viewport->setGizmo (ViewportWidget::Gizmo::Translate);
	}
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

	for (const int id : folded) {
	    if (const auto row = rows.find (id); row != rows.end ()) {
		row->second->setExpanded (false);
	    }
	}

	if (scrolled > 0) {
	    m_objects->doItemsLayout ();
	    m_objects->verticalScrollBar ()->setValue (scrolled);
	}

	if (rows.count (keep) > 0) {
	    m_objects->setCurrentItem (rows[keep]);
	}
    }

    m_rebuilding = false;

    if (m_objects->currentItem () == nullptr) {
	m_selected = -1;
    }

    refreshRowIcons (nullptr);

    // its number goes to the next new layer, which a drag would move then
    if (m_pointOfView >= 0) {
	const json* camera = m_project != nullptr ? m_project->scene ().object (m_pointOfView) : nullptr;

	if (camera == nullptr || !camera->contains ("camera")) {
	    setPointOfView (-1);
	}
    }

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
    return changeEffectPass (effectId, pass, [&] (const json& effect, json& target) {
	const std::string name = key.toStdString ();

	if (value.is_null ()) {
	    if (target.contains ("constantshadervalues")) {
		target["constantshadervalues"].erase (name);

		if (target["constantshadervalues"].empty ()) {
		    target.erase ("constantshadervalues");
		}
	    }
	} else {
	    if (value.is_number ()) {
		const std::string file = stringField (effect, "file", std::string ());

		for (const auto& constant : settingsOf (file)) {
		    if (constant.key == name && constant.pass == static_cast<size_t> (pass) && constant.hasRange) {
			value = std::clamp (value.get<double> (), constant.minimum, constant.maximum);
		    }
		}
	    }

	    json& constant = target["constantshadervalues"][name];

	    constant = WallpaperEngine::Editor::PropertyBinding::withValue (constant, std::move (value));
	}
    });
}

bool EditorWindow::setEffectTexture (int effectId, int pass, size_t slot, const QString& texture) {
    return changeEffectPass (effectId, pass, [&] (const json&, json& target) {
	WallpaperEngine::Editor::PropertyBinding::setSlot (
	    target, "textures", slot, texture.isEmpty () ? json () : json (texture.toStdString ())
	);
    });
}

// what the original measures a new mask by: the layer's picture, one frame of an animated one, and the scene for a
// layer that shows what lies below it
QSize EditorWindow::paintedSize (int id) const {
    if (layerPassesThrough (id)) {
	return sceneSize ();
    }

    if (const QString name = layerTextureName (id); !name.isEmpty ()) {
	if (const auto info = WallpaperEngine::Editor::describeTexture (textureBytes (name))) {
	    return info->animated && info->frameWidth > 0 && info->frameHeight > 0
		? QSize (info->frameWidth, info->frameHeight)
		: QSize (info->width, info->height);
	}
    }

    const json* object = m_project->scene ().object (id);
    const auto size = object != nullptr ? PropertyEditors::vectorField (*object, "size") : std::nullopt;

    return size && size->size () >= 2 && (*size)[0] >= 1.0 && (*size)[1] >= 1.0
	? QSize (static_cast<int> ((*size)[0]), static_cast<int> ((*size)[1]))
	: sceneSize ();
}

// the mask of an effect slot, `masks/<effect>_mask_<40 hex digits>`: a new one has the format the original gives it, no
// mipmaps and is clamped; painting the same slot again replaces its file, which stays the kind of texture it is
bool EditorWindow::saveEffectMask (int effectId, int pass, size_t slot, const QString& mode, const QImage& mask) {
    const json* object = selectedLayer ();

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

    using Encoding = WallpaperEngine::Editor::TextureEncoding;

    const bool grey = mode == "opacitymask" || mode == "depth";
    WallpaperEngine::Editor::TextureImage image = textureFromImage (mask);

    if (grey) {
	for (size_t i = 0; i + 3 < image.rgba.size (); i += 4) {
	    image.rgba[i + 1] = image.rgba[i + 2] = image.rgba[i];
	    image.rgba[i + 3] = 255;
	}
    }

    const auto before = currentFile ("materials/" + name + ".tex");
    const auto info = before ? WallpaperEngine::Editor::describeTexture (*before) : std::nullopt;
    WallpaperEngine::Editor::TextureOptions options;

    if (info && info->writable) {
	options = textureOptionsOf (name);
    } else {
	options.encoding = grey ? Encoding::R8 : mode == "flowmask" ? Encoding::Rg88 : Encoding::Rgba8888;
	options.mipmaps = false;
	options.clampUvs = true;
    }

    const UndoStep step (m_project->scene ());

    editTexture (name, image, options);

    return setEffectTexture (effectId, pass, slot, QString::fromStdString (name));
}

bool EditorWindow::paintEffectMask (int effectId, int pass, size_t slot, const QString& mode) {
    const json* object = selectedLayer ();

    if (object == nullptr || !object->contains ("effects")) {
	return false;
    }

    QImage mask;
    QImage picture;
    int textureScale = 0;
    bool painted = false;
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
	    const std::string name = textures[slot].get<std::string> ();

	    mask = texturePicture (QString::fromStdString (name));
	    painted = !mask.isNull () && name.starts_with ("masks/");
	}

	for (const auto& known : effectFacts (stringField (effect, "file")).pictures) {
	    if (known.pass == static_cast<size_t> (pass) && known.slot == slot) {
		textureScale = known.textureScale;
	    }
	}
    }

    const MaskPaintDialog::Kind kind = mode == "flowmask" ? MaskPaintDialog::Kind::Flow
	: mode == "rgbmask"                               ? MaskPaintDialog::Kind::Colour
							  : MaskPaintDialog::Kind::Grey;
    const int target = m_selected;
    QSize size = mask.size ();

    if (!painted) {
	const QSize layer = paintedSize (target);
	const auto [width, height]
	    = WallpaperEngine::Editor::EffectPackager::maskSize (layer.width (), layer.height (), textureScale);

	size = { width, height };
    }

    if (paintOverPreview (
	    std::make_unique<MaskPaintDialog> (picture, mask, kind, size, this, true), target,
	    [this, target, effectId, pass, slot, mode] (const QImage& painted) {
		selectObject (target);
		saveEffectMask (effectId, pass, slot, mode, painted);
	    }
	)) {
	return true;
    }

    MaskPaintDialog dialog (picture, mask, kind, size, this);

    askBeforeLeaving (&dialog, [&dialog] { return dialog.painted (); });

    if (dialog.exec () != QDialog::Accepted) {
	return false;
    }

    return !dialog.toStore () || saveEffectMask (effectId, pass, slot, mode, dialog.mask ());
}

bool EditorWindow::paintOverPreview (
    std::unique_ptr<MaskPaintDialog> painter, int layerId, std::function<void (const QImage&)> save
) {
    const json* layer = m_project != nullptr && layerId >= 0 ? m_project->scene ().object (layerId) : nullptr;

    if (m_painter != nullptr || layer == nullptr || !m_viewport->hasImage () || !isVisible ()) {
	return false;
    }

    const json placed = inScene (*layer);
    const auto box = boundsOf (placed);

    if (!box) {
	return false;
    }

    m_painter = std::move (painter);
    m_paintSave = std::move (save);

    ViewportWidget::PaintView view;

    view.box = *box;
    view.angle = angleOf (placed);

    if (const auto space = layerSpaceOf (placed)) {
	view.flippedX = space->sx < 0.0;
	view.flippedY = space->sy < 0.0;
    }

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
    const bool changed = painter->toStore ();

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

    if (accepted && changed && save) {
	save (painted);
    }
}

void EditorWindow::rebuildEffectSettings () {
    using namespace WallpaperEngine::Editor;

    const QSignalBlocker blocker (m_effectSettings);
    const auto boundMark = [] (const json& value) {
	QStringList parts;

	for (const auto& [part, label] : { std::pair { "user", "user property" },
					   std::pair { "animation", "animation" }, std::pair { "script", "script" } }) {
	    if (PropertyBinding::has (value, part)) {
		parts << label;
	    }
	}

	return parts.isEmpty () ? QString () : "  [" + parts.join (", ") + "]";
    };

    const json& locale = assetLocale (m_assets);
    const int scrolled = m_effectSettings->verticalScrollBar ()->value ();

    m_effectSettings->clear ();

    const json* object = selectedLayer ();

    if (object == nullptr || !object->contains ("effects") || m_assets.isEmpty ()) {
	return;
    }

    for (const auto& effect : (*object)["effects"]) {
	const std::string file = stringField (effect, "file", std::string ());
	auto* parent = new QTreeWidgetItem (m_effectSettings);

	const json visible = effect.value ("visible", json (true));

	parent->setText (0, effectTitle (effect));
	parent->setText (1, boundMark (visible).trimmed ());
	parent->setData (0, EFFECT_ROLE, intField (effect, "id", -1));
	parent->setCheckState (0, (PropertyBinding::plain (visible) == false) ? Qt::Unchecked : Qt::Checked);
	parent->setExpanded (true);

	const auto& facts = effectFacts (file);

	for (const auto& constant : facts.constants) {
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

	    const std::string label = constant.label.empty () ? constant.key : constant.label;

	    item->setText (0, localised (locale, label, QString::fromStdString (label)));
	    item->setToolTip (0, QString::fromStdString (constant.key));
	    item->setText (
		1,
		QString::fromStdString (shown.dump ())
		    + (set ? boundMark (values[constant.key]) : QString ("  (default)"))
	    );
	    item->setData (0, KEY_ROLE, QString::fromStdString (constant.key));
	    item->setData (0, EFFECT_ROLE, intField (effect, "id", -1));
	    item->setData (0, PASS_ROLE, static_cast<int> (constant.pass));
	    item->setData (1, Qt::UserRole, QString::fromStdString (shown.dump ()));
	}

	for (const auto& combo : facts.combos) {
	    const json& passes = effect.value ("passes", json::array ());

	    if (combo.pass >= passes.size ()) {
		continue;
	    }

	    const json chosen = passes[combo.pass].value ("combos", json::object ());
	    const int value = intField (chosen, combo.key.c_str (), combo.defaultValue);
	    QStringList labels;
	    QVariantList values;
	    auto* item = new QTreeWidgetItem (parent);

	    for (const auto& [label, number] : combo.options) {
		labels << localised (locale, label, QString::fromStdString (label));
		values << number;
	    }

	    const auto at = values.indexOf (value);

	    item->setText (0, localised (locale, combo.label, QString::fromStdString (combo.label)));
	    item->setText (
		1, (at >= 0 ? labels[at] : QString::number (value)) + (chosen.contains (combo.key) ? "" : "  (default)")
	    );
	    item->setData (0, KEY_ROLE, QString::fromStdString (combo.key));
	    item->setData (0, EFFECT_ROLE, intField (effect, "id", -1));
	    item->setData (0, PASS_ROLE, static_cast<int> (combo.pass));
	    item->setData (0, OPTIONS_ROLE, labels);
	    item->setData (1, OPTIONS_ROLE, values);
	    item->setData (1, Qt::UserRole, value);
	}

	for (const auto& slot : facts.pictures) {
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
			  + ")  double click to " + (slot.mode.empty () ? "choose" : "paint")
		      )
		    : QString::fromStdString (painted)
	    );
	    item->setData (0, EFFECT_ROLE, intField (effect, "id", -1));
	    item->setData (0, PASS_ROLE, static_cast<int> (slot.pass));
	    item->setData (0, MASK_SLOT_ROLE, static_cast<int> (slot.slot));
	    item->setData (0, MASK_MODE_ROLE, QString::fromStdString (slot.mode));

	    const json user = PropertyBinding::userTexture (passes[slot.pass], slot.slot);

	    item->setData (1, Qt::UserRole, QString::fromStdString (user.dump ()));

	    if (!user.is_null ()) {
		item->setText (
		    1,
		    item->text (1) + "  ["
			+ QString::fromStdString (
			    user.is_string () ? user.get<std::string> () : stringField (user, "name", "")
			)
			+ "]"
		);
	    }
	}
    }

    m_effectSettings->resizeColumnToContents (0);

    if (scrolled > 0) {
	m_effectSettings->doItemsLayout ();
	m_effectSettings->verticalScrollBar ()->setValue (scrolled);
    }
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
    if (m_changingSeveral) {
	return;
    }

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
	bool readsPath = false;
	std::vector<std::pair<int, QString>> paths;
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

	for (const auto& other : listField (scene, "objects")) {
	    if (other.is_object () && other.contains ("path") && hasInteger (other, "id")) {
		const std::string name = stringField (other, "name", "Path");

		context.paths.emplace_back (other["id"].get<int> (), QString::fromStdString (name));
	    }
	}

	if (!hasString (object, "particle")) {
	    return context;
	}

	const json file = json::parse (read (object["particle"].get<std::string> ()), nullptr, false, true);

	context.imageEmitters = countNamed (file, "emitter", "layerimage");
	context.collisionModels = countNamed (file, "operator", "collisionmodel");
	context.readsPath = countNamed (file, "emitter", "layerpath") + countNamed (file, "operator", "movementpath")
		+ countNamed (file, "operator", "forcepath")
	    > 0;

	for (const auto& other : listField (scene, "objects")) {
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
		const std::string path = "fonts/" + entry.path ().filename ().string ();

		if (!project.isDeleted (path)) {
		    found.insert (path);
		}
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

namespace {
    // The colour a particle system draws with before a layer changes it (`sub_18063E1B0`): the middle of the last
    // colour initializer, else what the first colour change starts with
    std::string particleColour (const json& system) {
	std::array<float, 3> colour { 1.0f, 1.0f, 1.0f };
	bool found = false;
	const auto read = [] (const json& value, const std::vector<double>& missing) {
	    const auto numbers
		= value.is_string () ? PropertyEditors::parseVector (value.get<std::string> ()) : std::nullopt;

	    return numbers && numbers->size () == 3 ? *numbers : missing;
	};

	for (const json& entry : listField (system, "initializer")) {
	    const std::string name = stringField (entry, "name");

	    if (name == "colorrandom") {
		const auto low = read (entry.value ("min", json ()), { 0, 0, 0 });
		const auto high = read (entry.value ("max", json ()), { 255, 255, 255 });

		for (size_t c = 0; c < 3; c++) {
		    colour[c] = static_cast<float> ((low[c] + high[c]) * 0.5 / 255.0);
		}

		found = true;
	    } else if (name == "hsvcolorrandom") {
		const auto middle = [&entry] (const std::string& key, float low) {
		    return std::clamp (
			(numberField<float> (entry, (key + "min").c_str (), low)
			 + numberField<float> (entry, (key + "max").c_str (), 1.0f))
			    * 0.5f,
			0.0f, 1.0f
		    );
		};
		const QColor rgb
		    = QColor::fromHsvF (middle ("hue", 0.0f), middle ("saturation", 0.5f), middle ("value", 0.5f));

		colour = { static_cast<float> (rgb.redF ()), static_cast<float> (rgb.greenF ()),
			   static_cast<float> (rgb.blueF ()) };
		found = true;
	    } else if (name == "colorlist" && entry.contains ("colors") && entry["colors"].is_array ()) {
		for (const json& one : entry["colors"]) {
		    if (const auto rgb = read (one, {}); rgb.size () == 3) {
			colour
			    = { static_cast<float> (rgb[0]), static_cast<float> (rgb[1]), static_cast<float> (rgb[2]) };
			found = true;

			break;
		    }
		}
	    }
	}

	if (!found) {
	    const json operators = listField (system, "operator");
	    const auto change = std::ranges::find_if (operators, [] (const json& entry) {
		return stringField (entry, "name") == "colorchange";
	    });

	    if (change != operators.end ()) {
		const auto start = read (change->value ("startvalue", json ()), { 1, 1, 1 });

		colour
		    = { static_cast<float> (start[0]), static_cast<float> (start[1]), static_cast<float> (start[2]) };
	    }
	}

	return WallpaperEngine::Editor::ObjectTemplates::vector3 (colour[0], colour[1], colour[2]);
    }
}

void EditorWindow::rebuildPropertiesNow () {
    // only until another layer is taken
    if (m_steppedTo != m_selected) {
	m_steppedTo = -1;
    }

    if (m_pathShown != m_selected) {
	m_pathShown = m_selected;
	m_pathDrag.reset ();

	if (m_pathObject != m_selected) {
	    m_pathObject = -1;
	    m_pathPoint = -1;
	}
    }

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
    m_form->setClips (puppetFacts (puppetModelOf (m_selected)).clips ());
    m_form->setPerspective (scenePerspective ());
    m_form->setLeftOut (rowsLeftOut (*object));
    m_form->setSceneFlags (sceneFlag ("hdr"), sceneFlag ("transparentsorting"));
    m_form->setPaths (connections.paths, connections.readsPath);
    m_form->setPathEditing (pathEditing (), m_pathPoint);
    m_form->setInstanceColour (particleColour (projectJson (stringField (*object, "particle"))));
    m_form->setObject (m_selected, object, m_properties);
    showSharedProperties ();
}

void EditorWindow::showSharedProperties () {
    const auto layers = selectedLayerIds ();

    if (layers.size () < 2 || m_form->holdsSlider ()
	|| std::find (layers.begin (), layers.end (), m_selected) == layers.end ()) {
	return;
    }

    std::vector<std::unique_ptr<PropertyForm>> forms;
    std::vector<const PropertyForm*> others;
    const std::string kind = layerKind (*m_project->scene ().object (m_selected));
    bool sameKind = true;

    for (const int id : layers) {
	const json* object = m_project->scene ().object (id);

	if (id == m_selected || object == nullptr) {
	    continue;
	}

	auto& form = forms.emplace_back (std::make_unique<PropertyForm> ());

	form->takeContext (*m_form);
	form->setLeftOut (rowsLeftOut (*object));
	form->setObject (id, object, nullptr);
	others.push_back (form.get ());
	sameKind = sameKind && layerKind (*object) == kind;
    }

    m_form->share (others, sameKind);
}

bool EditorWindow::setEmitterConnection (int index, int layerId) {
    return setLayerConnection ("emitterimage", index, layerId);
}

bool EditorWindow::setCollisionConnection (int index, int layerId) {
    return setLayerConnection ("collisionmodel", index, layerId);
}

bool EditorWindow::setLayerConnection (const std::string& type, int index, int layerId) {
    const json* object = selectedLayer ();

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
}

QString EditorWindow::scriptTemplate (const QString& key, const json& value) {
    return QString::fromStdString (
	WallpaperEngine::Editor::ScriptSnippets::start (scriptTypeOf (value).toStdString (), key.toStdString ())
    );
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
    json content = source.trimmed ().isEmpty () ? json () : json (source.toStdString ());

    m_project->scene ().setProperty (
	id, key.toStdString (),
	WallpaperEngine::Editor::PropertyBinding::withPart (current, "script", std::move (content))
    );
    rebuildObjects ();

    return true;
}

bool EditorWindow::setPropertyAnimation (int id, const QString& key, json animation) {
    if (m_project == nullptr) {
	return false;
    }

    const json* object = m_project->scene ().object (id);

    if (object == nullptr || !object->contains (key.toStdString ())) {
	return false;
    }

    const json current = (*object)[key.toStdString ()];
    const UndoStep step (m_project->scene ());

    if (WallpaperEngine::Editor::TimelineEdit::isGlobal (animation)) {
	animation["globalanimation"] = ensureGlobalTimeline ();
    }

    m_project->scene ().setProperty (
	id, key.toStdString (),
	WallpaperEngine::Editor::PropertyBinding::withPart (current, "animation", std::move (animation))
    );
    rebuildObjects ();

    return true;
}

void EditorWindow::bindAnimation (const WallpaperEngine::Editor::PropertyBinding::Target& target) {
    using namespace WallpaperEngine::Editor;

    const json current = bindableValue (target);
    const json plain = PropertyBinding::plain (current);

    if (m_project == nullptr || current.is_null ()) {
	return;
    }

    if (TimelineDialog::componentsOf (plain) == 0) {
	QMessageBox::information (
	    this, "Timeline Animation", "Only numbers and vectors (positions, scales, colours) can be animated."
	);

	return;
    }

    QString label = QString::fromStdString (target.key);

    label[0] = label[0].toUpper ();

    const json existing = PropertyBinding::has (current, "animation") ? current["animation"] : json ();
    const json* global = TimelineEdit::globalTimeline (m_project->scene ().root ());

    if (const auto made = TimelineDialog::ask (this, label, plain, existing, global != nullptr ? *global : json ())) {
	setBoundAnimation (target, *made);
    }
}

bool EditorWindow::setBoundAnimation (const WallpaperEngine::Editor::PropertyBinding::Target& target, json animation) {
    using namespace WallpaperEngine::Editor;

    if (m_project == nullptr) {
	return false;
    }

    const json current = bindableValue (target);
    const UndoStep step (m_project->scene ());

    if (!animation.is_null () && TimelineEdit::isGlobal (animation)) {
	animation["globalanimation"] = ensureGlobalTimeline ();
    }

    return !current.is_null ()
	&& storeBound (target, PropertyBinding::withPart (current, "animation", std::move (animation)));
}

namespace {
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

	if (!check.waitForStarted ()) {
	    result->setText ("Node.js could not be started, the script cannot be checked here.");
	    return;
	}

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

    void commentLines (QPlainTextEdit* edit, bool comment) {
	QTextCursor cursor = edit->textCursor ();
	const int first = edit->document ()->findBlock (cursor.selectionStart ()).blockNumber ();
	int last = edit->document ()->findBlock (cursor.selectionEnd ()).blockNumber ();

	if (last > first
	    && edit->document ()->findBlock (cursor.selectionEnd ()).position () == cursor.selectionEnd ()) {
	    last--;
	}

	cursor.beginEditBlock ();

	for (int line = first; line <= last; line++) {
	    const QTextBlock block = edit->document ()->findBlockByNumber (line);
	    const QString text = block.text ();
	    const auto indent = static_cast<int> (text.size () - QStringView (text).trimmed ().size ());
	    int at = 0;

	    while (at < text.size () && text[at].isSpace ()) {
		at++;
	    }

	    if (indent == text.size ()) {
		continue;
	    }

	    cursor.setPosition (block.position () + at);

	    if (comment) {
		cursor.insertText ("// ");
	    } else if (text.mid (at, 2) == "//") {
		cursor.movePosition (QTextCursor::Right, QTextCursor::KeepAnchor, text.mid (at, 3) == "// " ? 3 : 2);
		cursor.removeSelectedText ();
	    }
	}

	cursor.endEditBlock ();
    }

    // the original's own snippets, from its installation
    QString installedSnippet (const QString& assets, const QString& name) {
	return snippetFile (QDir (assets).filePath ("../ui/dist/monaco/snippets/" + name + ".js"));
    }

    void addScriptSnippetMenu (
	QDialogButtonBox* buttons, QPlainTextEdit* edit, const QString& assets, const QString& type, const QString& key,
	bool camera
    ) {
	namespace Snippets = WallpaperEngine::Editor::ScriptSnippets;

	auto* button = buttons->addButton ("Snippets", QDialogButtonBox::ActionRole);
	auto* menu = new QMenu (button);
	const auto change = [edit] (const std::string& text) { replaceText (edit, text); };
	const auto text = [edit] { return edit->toPlainText ().toStdString (); };

	auto* functions = menu->addMenu ("Insert Function");

	for (const auto& function : Snippets::functions ()) {
	    if (function.divided) {
		functions->addSeparator ();
	    }

	    functions
		->addAction (
		    QString::fromStdString (function.name), edit,
		    [=, name = function.name] {
			change (Snippets::addFunction (text (), name, type.toStdString (), key.toStdString ()));
			edit->moveCursor (QTextCursor::End);
		    }
		)
		->setEnabled (camera || !function.cameraOnly);
	}

	const auto fill = [&] (QMenu* to, const std::vector<std::pair<const char*, const char*>>& entries, auto apply) {
	    for (const auto& [label, file] : entries) {
		const QString snippet = installedSnippet (assets, file);

		to->addAction (label, edit, [apply, snippet] {
		      apply (snippet.toStdString ());
		  })->setEnabled (!snippet.isEmpty ());
	    }
	};

	fill (
	    menu->addMenu ("Insert Property"),
	    { { "Slider", "scriptproperty_slider" },
	      { "Checkbox", "scriptproperty_checkbox" },
	      { "Text", "scriptproperty_text" },
	      { "Color", "scriptproperty_color" },
	      { "Combo", "scriptproperty_combo" } },
	    [=] (const std::string& snippet) { change (Snippets::addProperty (text (), snippet)); }
	);

	auto* modules = menu->addMenu ("Import Base Module");

	for (const auto& [label, module] :
	     { std::pair { "Color Utilities", "WEColor" }, std::pair { "Math Utilities", "WEMath" },
	       std::pair { "Vector Utilities", "WEVector" } }) {
	    modules->addAction (label, edit, [=] { change (Snippets::addImport (text (), module)); });
	}

	fill (
	    menu->addMenu ("Replace Script"),
	    { { "Rainbow Color", "script_vec3_color_rainbow" },
	      { "Flicker", "script_flicker_value" },
	      { "Drag && Drop", "script_origin_drag_drop" },
	      { "Click Play Sound", "script_layer_click_to_play" },
	      { "Rotation", "script_angles_rotation" },
	      { "Rotation Pivot", "script_angles_rotation_pivot" },
	      { "Screen Bounce", "script_origin_reflect" },
	      { "Audio Factor", "script_factor_audio_response" } },
	    change
	);

	button->setMenu (menu);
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

void EditorWindow::bindScript (const WallpaperEngine::Editor::PropertyBinding::Target& target) {
    const json current = bindableValue (target);
    const json* object = m_project != nullptr ? m_project->scene ().object (m_selected) : nullptr;

    if (m_project == nullptr || (object == nullptr && target.section != "general") || current.is_null ()) {
	return;
    }

    const QString key = QString::fromStdString (target.key);
    const json plain = WallpaperEngine::Editor::PropertyBinding::plain (current);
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

    auto* editMenu = new QMenu (&dialog);
    auto* editButton = buttons->addButton ("Edit", QDialogButtonBox::ActionRole);

    editMenu->addAction ("Comment Selection", QKeySequence ("Ctrl+K, Ctrl+C"), edit, [edit] {
	commentLines (edit, true);
    });
    editMenu->addAction ("Uncomment Selection", QKeySequence ("Ctrl+K, Ctrl+U"), edit, [edit] {
	commentLines (edit, false);
    });
    editMenu->addAction ("Documentation", edit, [] {
	QDesktopServices::openUrl (QUrl ("https://docs.wallpaperengine.io/scene/scenescript/introduction.html"));
    });
    edit->addActions (editMenu->actions ());
    editButton->setMenu (editMenu);
    addScriptSnippetMenu (
	buttons, edit, m_assets, scriptTypeOf (plain), key, object != nullptr && object->contains ("camera")
    );
    addScriptWorkshopMenu (*this, dialog, buttons, edit, scriptTypeOf (plain));
    connect (compile, &QPushButton::clicked, &dialog, [edit, result] { checkScriptSyntax (edit, result); });
    askBeforeLosing (&dialog, [edit] { return edit->toPlainText (); });

    if (dialog.exec () != QDialog::Accepted) {
	return;
    }

    const QString text = edit->toPlainText ();

    const bool none = text.trimmed ().isEmpty () || (source.isEmpty () && text == scriptTemplate (key, plain));

    storeBound (
	target,
	WallpaperEngine::Editor::PropertyBinding::withPart (
	    current, "script", none ? json () : json (text.toStdString ())
	)
    );
}

void EditorWindow::updateActions () {
    const bool has = m_project != nullptr;

    m_discarded = false;

    refreshGlobalTimeline ();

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
    details.violence = QString::fromStdString (stringField (project, "ratingviolence", ""));
    details.sexualContent = QString::fromStdString (stringField (project, "ratingsex", ""));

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

    if (details.violence != before.violence) {
	m_project->setProjectValue ("ratingviolence", details.violence.toStdString ());
    }

    if (details.sexualContent != before.sexualContent) {
	m_project->setProjectValue ("ratingsex", details.sexualContent.toStdString ());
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

    if (!writePreview (
	    *m_folder / "preview.jpg",
	    picture.scaledToWidth (std::min (picture.width (), 640), Qt::SmoothTransformation)
	)) {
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

    // a perspective camera has no size, writing one would make the scene flat
    if (scenePerspective () || sceneSize () == QSize (width, height)) {
	return true;
    }

    m_project->scene ().setGeneral ("orthogonalprojection", json { { "width", width }, { "height", height } });
    rebuildObjects ();

    return true;
}

bool EditorWindow::autosaveNow () {
    // what was to be discarded is not saved after all while the next wallpaper is chosen
    if (!m_autosave || !m_folder || m_discarded || !hasUnsavedChanges ()) {
	return false;
    }

    QString error;

    if (!save (&error)) {
	statusBar ()->showMessage ("autosave: " + error, 20000);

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
    takeTyped ();

    if (m_painter != nullptr) {
	endPaintOverPreview (m_painter->painted ());
    }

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

    // a new wallpaper has no folder yet, Save As gives it one
    if (answer == QMessageBox::Save && !m_folder) {
	saveAsClicked ();

	return !hasUnsavedChanges ();
    }

    if (answer == QMessageBox::Save) {
	QString error;

	if (!mayOverwrite ()) {
	    return false;
	}

	if (!save (&error)) {
	    QMessageBox::warning (this, "Save", error);

	    return false;
	}
    }

    m_discarded = answer == QMessageBox::Discard;

    return true;
}

bool EditorWindow::eventFilter (QObject* watched, QEvent* event) {
    // Ctrl+C there is for the text that is marked, not for the layer
    if (m_log != nullptr && watched == m_log && event->type () == QEvent::ShortcutOverride
	&& static_cast<QKeyEvent*> (event)->matches (QKeySequence::Copy)) {
	event->accept ();

	return true;
    }

    if (m_objects != nullptr && watched == m_objects->viewport () && event->type () == QEvent::Leave) {
	refreshRowIcons (nullptr);
    }

    if (m_objects != nullptr && watched == m_objects->viewport () && event->type () == QEvent::MouseButtonPress) {
	const auto* press = static_cast<QMouseEvent*> (event);
	QTreeWidgetItem* item = m_objects->itemAt (press->pos ());
	const int left = item != nullptr ? m_objects->visualItemRect (item).left () : 0;

	if (item != nullptr && press->button () == Qt::LeftButton && press->pos ().x () >= left
	    && press->pos ().x () < left + m_objects->iconSize ().width () + 4
	    && m_objects->columnAt (press->pos ().x ()) == 0) {
	    toggleLayerLock (item->data (0, ID_ROLE).toInt ());

	    return true;
	}
    }

    return QMainWindow::eventFilter (watched, event);
}

void EditorWindow::dragEnterEvent (QDragEnterEvent* event) {
    if (event->mimeData ()->hasUrls () && event->mimeData ()->urls ().size () == 1
	&& event->mimeData ()->urls ().front ().isLocalFile ()) {
	event->acceptProposedAction ();
    } else if (event->mimeData ()->hasFormat (ASSET_MIME)) {
	event->accept ();
    }
}

void EditorWindow::dragMoveEvent (QDragMoveEvent* event) {
    if (!event->mimeData ()->hasFormat (ASSET_MIME)) {
	return;
    }

    const QPointF at = m_viewport->mapFrom (this, event->position ());
    const bool over = m_project != nullptr && !m_video && m_painter == nullptr && m_viewport->isVisibleTo (this)
	&& QRectF (m_viewport->rect ()).contains (at);

    event->setAccepted (over);

    if (!over) {
	m_viewport->setGhost (std::nullopt);

	return;
    }

    const std::string path = event->mimeData ()->data (ASSET_MIME).toStdString ();

    if (m_ghostPath != path) {
	const json layer = assetLayer (path);
	const bool image = hasString (layer, "image");
	const json model = image ? modelOf (layer) : json ();

	m_ghostPath = path;
	m_ghostSize = image && !scenePerspective () ? modelPictureSize (path) : QSize ();
	m_ghostPicture = image ? texturePixmap (QString::fromStdString (modelTexture (model))) : QPixmap ();
    }

    m_viewport->setGhost (ViewportWidget::Ghost { at, m_ghostSize, m_ghostPicture });
}

void EditorWindow::dragLeaveEvent (QDragLeaveEvent* event) {
    m_viewport->setGhost (std::nullopt);
    m_ghostPath.clear ();
    QMainWindow::dragLeaveEvent (event);
}

std::optional<glm::dvec3> EditorWindow::placeUnder (QPointF viewportPoint) const {
    const QPointF point = m_viewport->toScene (viewportPoint);

    if (!scenePerspective ()) {
	return glm::dvec3 (point.x (), point.y (), 0.0);
    }

    const auto ray = rayUnder (point);

    if (!ray) {
	return std::nullopt;
    }

    std::vector<glm::dvec3> corners;

    for (const json& object : m_project->scene ().root ().value ("objects", json::array ())) {
	if (!hasString (object, "model") || !shownOf (object)) {
	    continue;
	}

	const auto file = currentFile (object["model"].get<std::string> ());
	const glm::dmat4 place = worldMatrix (intField (object, "id", -1));

	if (file) {
	    for (const glm::vec3& corner : WallpaperEngine::Editor::modelCorners ({ file->begin (), file->end () })) {
		corners.emplace_back (place * glm::dvec4 (corner, 1.0));
	    }
	}
    }

    return WallpaperEngine::Editor::dropPlace (ray->from, ray->along, corners);
}

namespace {
    // the picture in a .tex, without what pads it to the size of the texture
    QSize texturePixels (const std::vector<uint8_t>& tex) {
	constexpr size_t PICTURE = 34;
	uint32_t size[2] = {};

	if (tex.size () < PICTURE + sizeof (size) || std::memcmp (tex.data (), "TEXV0005", 8) != 0) {
	    return {};
	}

	std::memcpy (size, tex.data () + PICTURE, sizeof (size));

	return { static_cast<int> (size[0]), static_cast<int> (size[1]) };
    }
}

QSize EditorWindow::modelPictureSize (const std::string& file) const {
    const json model = projectJson (file);

    if (!model.is_object ()) {
	return {};
    }

    if (hasNumber (model, "width") && hasNumber (model, "height")) {
	return { static_cast<int> (model["width"].get<double> ()), static_cast<int> (model["height"].get<double> ()) };
    }

    const auto texture = currentFile ("materials/" + modelTexture (model) + ".tex");

    return texture ? texturePixels (*texture) : QSize ();
}

std::string EditorWindow::modelTexture (const json& model) const {
    const json material = projectJson (stringField (model, "material", ""));
    const json* pass = firstPass (material);

    if (pass == nullptr) {
	return {};
    }

    const json& textures = listField (*pass, "textures");

    return !textures.empty () && textures[0].is_string () ? textures[0].get<std::string> () : std::string ();
}

json EditorWindow::assetLayer (const std::string& path) const {
    using namespace WallpaperEngine::Editor;

    const std::string name = std::filesystem::path (path).stem ().string ();
    json layer { { "name", name } };

    if (path.starts_with ("particles/")) {
	layer["particle"] = path;
    } else if (path.starts_with ("materials/") && path.ends_with (".json")) {
	layer["sprite"] = path;
    } else if (path.starts_with ("sounds/")) {
	layer = ObjectTemplates::sound (name, { path });
    } else if (path.starts_with ("models/") && path.ends_with (".mdl")) {
	const auto file = currentFile (path);
	float low = 0.0f, high = 0.0f;

	layer["model"] = path;

	for (const glm::vec3& corner :
	     file ? modelCorners ({ file->begin (), file->end () }) : std::vector<glm::vec3> {}) {
	    low = std::min (low, corner.y);
	    high = std::max (high, corner.y);
	}

	if (scenePerspective ()) {
	    layer["scale"] = ObjectTemplates::autoScaleVector (high - low);
	}
    } else if (path.starts_with ("models/") && path.ends_with (".json")) {
	const QSize size = modelPictureSize (path);

	if (size.isEmpty ()) {
	    return {};
	}

	layer["image"] = path;
	layer["size"] = PropertyEditors::formatVector ({ double (size.width ()), double (size.height ()) });

	if (scenePerspective ()) {
	    layer["scale"] = ObjectTemplates::autoScaleVector (static_cast<float> (size.height ()));
	}
    } else {
	return {};
    }

    return layer;
}

int EditorWindow::dropAsset (const std::string& path, QPointF viewportPoint) {
    json layer = m_project != nullptr ? assetLayer (path) : json ();
    const auto place = !layer.is_null () ? placeUnder (viewportPoint) : std::nullopt;

    if (!place) {
	return -1;
    }

    layer["origin"] = PropertyEditors::formatVector ({ place->x, place->y, place->z });

    return addObject (std::move (layer));
}

bool EditorWindow::sceneIsStill () const {
    return m_project != nullptr
	&& !WallpaperEngine::Editor::sceneMoves (
	       m_project->scene ().root (), m_project->project (), [this] (const std::string& model) {
		   const json parsed = projectJson (model);
		   const auto texture = parsed.is_object ()
		       ? currentFile ("materials/" + modelTexture (parsed) + ".tex")
		       : std::nullopt;

		   return texture && WallpaperEngine::Editor::textureMoves (*texture);
	       }
	);
}

void EditorWindow::dropEvent (QDropEvent* event) {
    if (event->mimeData ()->hasFormat (ASSET_MIME)) {
	const QPointF at = m_viewport->mapFrom (this, event->position ());

	m_viewport->setGhost (std::nullopt);
	m_ghostPath.clear ();

	if (dropAsset (event->mimeData ()->data (ASSET_MIME).toStdString (), at) >= 0) {
	    event->accept ();
	}

	return;
    }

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
	m_sceneSizes = main;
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

    // a "/" in a name makes a group of it
    return settings.allKeys ();
}

QVariantMap EditorWindow::layoutState () const {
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

    // a simple layout (video, page) has its own sizes that would not suit a scene
    if (!m_video) {
	state["main"] = main;
	state["centre"] = centre;
    }

    state["closed"] = closed;

    return state;
}

void EditorWindow::saveNamedLayout (const QString& name) {
    const QVariantMap state = layoutState ();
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
	m_sceneSizes = main;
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
	    const QVariantMap state = layoutState ();

	    settings.setValue ("layout/geometry", saveGeometry ());

	    if (!m_video) {
		settings.setValue ("layout/main", state["main"]);
		settings.setValue ("layout/centre", state["centre"]);
	    }

	    settings.setValue ("layout/closedTabs", state["closed"]);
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
	leaveVideoMode ();
	takeProject (
	    scene3d ? ProjectBuilder::create3D (name.trimmed ().toStdString ())
		    : ProjectBuilder::create2D (name.trimmed ().toStdString (), width, height)
	);
	m_folder = folder;
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    const bool saved = save (error);

    rebuildObjects ();

    if (!saved) {
	return false;
    }

    rememberProject (*m_folder);
    const QString where = QString::fromStdString (m_folder->string ());

    statusBar ()->showMessage (
	scene3d ? QString ("new 3D wallpaper in %1").arg (where)
		: QString ("new %1 x %2 wallpaper in %3").arg (width).arg (height).arg (where)
    );

    return true;
}

bool EditorWindow::newQuickEffects (
    const QString& picture, const std::vector<std::string>& effects, const QString& depth, const QString& water,
    QString* error
) {
    namespace QuickEffects = WallpaperEngine::Editor::QuickEffects;

    const auto read = [] (const QString& path) -> std::optional<WallpaperEngine::Editor::TextureImage> {
	if (path.isEmpty ()) {
	    return std::nullopt;
	}

	const QImage image = readPicture (path);

	if (image.isNull ()) {
	    throw std::runtime_error ("cannot read " + path.toStdString ());
	}

	return textureFromImage (image);
    };

    try {
	const auto image = read (picture);

	if (!image) {
	    throw std::runtime_error ("no picture was chosen");
	}

	const std::string title = QFileInfo (picture).completeBaseName ().toStdString ();
	QuickEffects::Maps maps { .depth = read (depth), .water = read (water), .sky = std::nullopt };

	if (WallpaperEngine::Editor::PictureMaps::available (m_assets.toStdString ())) {
	    maps = QuickEffects::makeMaps (m_assets.toStdString (), *image, effects, std::move (maps));
	}

	const auto made
	    = QuickEffects::build (m_assets.toStdString (), title, *image, effects, maps, fileBytes (picture));

	std::filesystem::create_directories (m_workspace);

	const auto folder = WallpaperEngine::Editor::WallpaperSource::newProjectPath (title, m_workspace);
	auto unfinished = qScopeGuard ([&folder] {
	    std::error_code ignored;

	    std::filesystem::remove_all (folder, ignored);
	});
	auto files = made.files;

	for (const auto& [path, text] :
	     { std::pair { "scene.json", WallpaperEngine::Editor::writeStyled (made.scene) },
	       std::pair { "project.json", WallpaperEngine::Editor::writeStyled (made.project) } }) {
	    files[path] = bytesOf (text);
	}

	for (const auto& [path, bytes] : files) {
	    std::filesystem::create_directories ((folder / path).parent_path ());

	    if (!WallpaperEngine::Editor::writeBytes (folder / path, bytes)) {
		throw std::runtime_error ("cannot write " + (folder / path).string ());
	    }
	}

	unfinished.dismiss ();

	return openFolder (folder, error);
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }
}

void EditorWindow::chooseQuickEffects () {
    if (!maybeSave ()) {
	return;
    }

    try {
	QuickEffectsDialog window (
	    WallpaperEngine::Editor::QuickEffects::catalogue (m_assets.toStdString ()), assetLocale (m_assets),
	    WallpaperEngine::Editor::PictureMaps::available (m_assets.toStdString ()), this
	);

	if (window.exec () != QDialog::Accepted) {
	    return;
	}

	const auto choice = window.choice ();
	QString error;

	QApplication::setOverrideCursor (Qt::WaitCursor);

	const bool made = newQuickEffects (choice.picture, choice.effects, choice.depth, choice.water, &error);

	QApplication::restoreOverrideCursor ();

	if (!made) {
	    QMessageBox::warning (this, "Quick Effects", error);
	}
    } catch (const std::exception& failure) {
	QMessageBox::warning (this, "Quick Effects", failure.what ());
    }
}

void EditorWindow::enterVideoMode () {
    m_videoSaved = *m_video;
    replaceProject (nullptr);
    rebuildObjects ();

    setSimpleLayout (true);
    showLivePreview ();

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
    showLivePreview ();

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

    if (!writePreview (*m_folder / name, m_image)) {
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
	const std::string name
	    = WallpaperEngine::Editor::shortName (source.stem ().string ()) + source.extension ().string ();

	const BusyCopy busy (statusBar (), "copying the video into the project...");

	VW::copyFile (source, *m_folder / name);

	const std::string old = std::exchange (m_video->file, name);
	const bool wasDirty = std::exchange (m_videoDirty, true);

	// the old video goes when project.json no longer names it
	if (!save (error)) {
	    m_video->file = old;
	    m_videoDirty = wasDirty;

	    return false;
	}

	// project.json may name a file elsewhere, which is not the project's to delete
	if (name != old && WallpaperEngine::Editor::staysInside (old)) {
	    std::error_code ignored;

	    std::filesystem::remove (*m_folder / old, ignored);
	}
    } catch (const std::exception& failure) {
	if (error != nullptr) {
	    *error = failure.what ();
	}

	return false;
    }

    return reloadVideo (error);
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

    if (!writePreview (*m_folder / name, picture)) {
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
	    m_video->schemeColor = m_videoSaved.schemeColor = fresh->schemeColor;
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
    askBeforeLosing (&dialog, [edit] { return edit->toPlainText (); });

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

    const auto goOnIn = [this, error] (const fs::path& made) {
	std::error_code ignored;
	const auto before = std::exchange (m_folder, made);
	const auto known = m_known;

	// the copy is written over, whoever changed the files it was made of
	takeOverDisk ();

	if (!save (error)) {
	    m_folder = before;
	    m_known = known;
	    fs::remove_all (made, ignored);

	    return false;
	}

	rememberProject (made);

	return true;
    };

    // what changed since the last save goes into the copy only, the project it was made from stays as it was saved
    if (m_video && m_folder) {
	bool copied = false;

	try {
	    const BusyCopy busy (statusBar (), "copying the project...");
	    const std::string& preview = m_video->preview;

	    if (isWebProject ()) {
		WallpaperEngine::Editor::WebWallpaper::exportFolder (*m_folder, folder);
	    } else {
		WallpaperEngine::Editor::VideoWallpaper::exportFolder (*m_folder, folder);
	    }

	    copied = true;

	    // chosen since then, so project.json did not name it
	    if (WallpaperEngine::Editor::staysInside (preview) && !fs::exists (folder / preview)
		&& fs::is_regular_file (*m_folder / preview)) {
		WallpaperEngine::Editor::VideoWallpaper::copyFile (*m_folder / preview, folder / preview);
	    }
	} catch (const std::exception& problem) {
	    if (std::error_code ignored; copied) {
		fs::remove_all (folder, ignored);
	    }

	    if (error != nullptr) {
		*error = problem.what ();
	    }

	    return false;
	}

	if (!goOnIn (folder)) {
	    return false;
	}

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
	    // listed first: a copy inside the project must not take itself along
	    const std::vector<fs::directory_entry> entries {
		fs::recursive_directory_iterator (*m_folder, fs::directory_options::follow_directory_symlink),
		fs::recursive_directory_iterator ()
	    };

	    fs::create_directories (folder);

	    for (const auto& entry : entries) {
		const fs::path target = folder / entry.path ().lexically_relative (*m_folder);

		if (entry.is_directory ()) {
		    fs::create_directory (target, entry.path ());
		} else if (entry.is_regular_file ()) {
		    fs::copy_file (entry.path (), target);
		}
	    }

	    fs::remove (folder / ".lwe-origin", failure);
	} else {
	    fs::create_directories (folder);
	}
    } catch (const std::exception& problem) {
	fs::remove_all (folder, failure);

	if (error != nullptr) {
	    *error = problem.what ();
	}

	return false;
    }

    return goOnIn (folder);
}

void EditorWindow::ensurePreviewFile () {
    if (m_project == nullptr || !m_folder || previewPicture ().isNull ()) {
	return;
    }

    const std::string current = stringField (m_project->project (), "preview", "");

    if (!current.empty () && std::filesystem::exists (*m_folder / current)) {
	return;
    }

    setPreviewImage (wallpaperPicture ());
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

    OpenProjectDialog dialog (m_workspace, this, m_folder.value_or (std::filesystem::path ()));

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
	    runTemplateWizard ();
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

    const auto folder
	= WallpaperEngine::Editor::WallpaperSource::newProjectPath (name.trimmed ().toStdString (), m_workspace);
    std::error_code ignored;
    auto unfinished = qScopeGuard ([&folder, &ignored] { std::filesystem::remove_all (folder, ignored); });

    if (!copyTree (templateFolder.toStdString (), folder, error)) {
	return false;
    }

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

	try {
	    const auto bytes = WallpaperEngine::Editor::compileTexture (
		*image,
		WallpaperEngine::Editor::withSource (
		    WallpaperEngine::Editor::textureOptionsFromJson (
			settings.is_object () ? settings : json::object ()
		    ),
		    fileBytes (QString::fromStdString (source.string ()))
		)
	    );

	    if (!WallpaperEngine::Editor::writeBytes (target, bytes)) {
		throw std::runtime_error ("cannot write " + target.string ());
	    }
	} catch (const std::exception& problem) {
	    if (error != nullptr) {
		*error = problem.what ();
	    }

	    return false;
	}
    }

    if (!openFolder (folder, error)) {
	return false;
    }

    unfinished.dismiss ();
    setProjectTitle (name);

    {
	const json description = json::parse (
	    readFile (std::filesystem::path (templateFolder.toStdString ()) / "template.json"), nullptr, false, true
	);
	const std::string preview = stringField (description, "preview");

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

    const json settings = projectJson (options.generic_string ());
    const auto textureOptions = WallpaperEngine::Editor::withSource (
	WallpaperEngine::Editor::textureOptionsFromJson (settings.is_object () ? settings : json::object ()),
	fileBytes (picture)
    );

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

	    // a place with a script or keys keeps them
	    m_project->scene ().setValue (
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

    const UndoStep step (m_project->scene ());
    std::filesystem::path settingsPath = destination;

    settingsPath.replace_extension (".tex-json");

    json settings = projectJson (settingsPath.generic_string ());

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

	editProjectFile (settingsPath.generic_string (), bytesOf (text));
    }

    if (!replaceTemplateTexture (
	    QString::fromStdString (destination), picture, option.value ("adjustprojection", false), &error
	)) {
	rollBackTo (step.depth ());
	QMessageBox::warning (this, "Template Wizard", error);

	return false;
    }

    json written = m_project->project ().value ("templateoptions", json::array ());

    for (json& entry : written) {
	if (entry.is_object () && entry.value ("destination", std::string ()) == destination) {
	    entry["last"] = QFileInfo (picture).fileName ().toStdString ();
	}
    }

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
    const QSize cover = chosen.resizeImage ? chosen.resolution : QSize ();

    if (!newWallpaper (chosen.name, chosen.resolution.width (), chosen.resolution.height (), error)
	|| addImageFile (path, error, cover) < 0) {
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

	const auto chosen = ok && !name.trimmed ().isEmpty () ? askModelOptions (path, true) : std::nullopt;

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

void EditorWindow::reportFailure (const QString& what) const {
    statusBar ()->showMessage ("an action failed on damaged data: " + what, 8000);
    log ("an action failed on damaged data and was dropped: " + what);
}

bool EditorWindow::closeProject () {
    if (!maybeSave ()) {
	return false;
    }

    leaveVideoMode ();
    replaceProject (nullptr);
    m_folder.reset ();
    rebuildObjects ();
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

    takeTyped ();

    bool ok = false;
    const QString name = QInputDialog::getText (
	this, "Save As", "Choose a new project name:", QLineEdit::Normal, projectTitle (), &ok
    );

    if (!ok || name.trimmed ().isEmpty ()) {
	return;
    }

    QString error;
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

namespace {
    const QString EXPORTS = "exports";

    QString exportKey (const std::filesystem::path& target) {
	return QString::fromLatin1 (QUrl::toPercentEncoding (QString::fromStdString (target.string ())));
    }

    QString ownerName (const std::filesystem::path& project) {
	std::error_code ignored;

	return QString::fromStdString (std::filesystem::weakly_canonical (project, ignored).string ());
    }
}

// exports are named after the title: another project of the same title gets a folder of its own, else it would take the
// first one's place and its Workshop item
std::filesystem::path EditorWindow::exportPlace (const std::filesystem::path& wanted) const {
    const QSettings settings = editorSettings ();
    const QString own = m_folder ? ownerName (*m_folder) : QString ();
    const auto taken = [&settings, &own] (const std::filesystem::path& place) {
	const QString owner = settings.value (EXPORTS + "/" + exportKey (place)).toString ();

	return !owner.isEmpty () && owner != own && QFileInfo::exists (owner + "/project.json");
    };
    std::filesystem::path place = wanted;

    for (int n = 2; taken (place); n++) {
	place = wanted.parent_path () / (wanted.filename ().string () + " (" + std::to_string (n) + ")");
    }

    return place;
}

void EditorWindow::ownExport (const std::filesystem::path& place) const {
    if (m_folder) {
	editorSettings ().setValue (EXPORTS + "/" + exportKey (place), ownerName (*m_folder));
    }
}

// the number an upload left in an export this project had under another title, the last one made when there are several
std::optional<WallpaperEngine::Editor::PublishFolder::ItemId> EditorWindow::itemOfOtherTitle () const {
    QSettings settings = editorSettings ();
    std::optional<WallpaperEngine::Editor::PublishFolder::ItemId> last;
    std::filesystem::file_time_type made = std::filesystem::file_time_type::min ();

    settings.beginGroup (EXPORTS);

    for (const QString& key : settings.childKeys ()) {
	const std::filesystem::path place = QUrl::fromPercentEncoding (key.toLatin1 ()).toStdString ();

	if (place.parent_path ().filename () != ".publish"
	    || settings.value (key).toString () != ownerName (*m_folder)) {
	    continue;
	}

	std::error_code ignored;
	const auto written = std::filesystem::last_write_time (place / "project.json", ignored);

	if (auto item = WallpaperEngine::Editor::PublishFolder::readItemId (place); item && (!last || written > made)) {
	    last = std::move (item);
	    made = written;
	}
    }

    return last;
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

    if (auto earlier = readItemId (exportPlace (pathFor (m_workspace, projectTitle ().toStdString ())))) {
	return earlier;
    }

    if (auto renamed = itemOfOtherTitle ()) {
	return renamed;
    }

    return own;
}

QString EditorWindow::uploadedItemId () const {
    const auto item = itemToUpdate ();

    return item ? QString::fromStdString (item->id) : QString ();
}

json EditorWindow::publishedProject () const {
    return m_project != nullptr ? m_project->project ()
	: m_video               ? WallpaperEngine::Editor::VideoWallpaper::projectJson (m_videoPanel->settings ())
				: json::object ();
}

// Only ever replaces a folder that holds a wallpaper, and not before the new export is whole: the number of the
// Workshop item can be in the old one alone. `finish` returns what went wrong
bool EditorWindow::exportOver (
    const std::filesystem::path& target, QString* error,
    const std::function<QString (const std::filesystem::path& made)>& finish
) {
    namespace fs = std::filesystem;

    std::error_code failure;
    const std::string name = target.filename ().string ();
    const fs::path made = target.parent_path () / ("." + name + ".partial");
    const fs::path old = target.parent_path () / ("." + name + ".old");
    const auto fail = [&] (const QString& what) {
	std::error_code ignored;

	fs::remove_all (made, ignored);

	if (error != nullptr) {
	    *error = what;
	}

	return false;
    };

    if (fs::exists (target, failure) && !fs::is_regular_file (target / "project.json", failure)) {
	return fail (
	    "the folder " + QString::fromStdString (target.string ()) + " exists and is not an earlier export"
	);
    }

    fs::remove_all (made, failure);

    QString problem;

    if (!exportWallpaperFolder (made, &problem)) {
	return fail (problem);
    }

    if (const QString unfinished = finish (made); !unfinished.isEmpty ()) {
	return fail (unfinished);
    }

    fs::remove_all (old, failure);

    if (fs::exists (target, failure)) {
	fs::rename (target, old, failure);
    }

    fs::rename (made, target, failure);

    if (failure) {
	std::error_code ignored;
	const QString what = QString::fromStdString (failure.message ());

	fs::rename (old, target, ignored);

	return fail ("the export could not be put in place: " + what);
    }

    fs::remove_all (old, failure);
    statusBar ()->showMessage ("exported " + QString::fromStdString (target.string ()), 5000);

    return true;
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

    if (const auto refused = WallpaperEngine::Editor::PublishFolder::refusedRating (publishedProject ())) {
	if (error != nullptr) {
	    *error = "Invalid or missing tag: " + QString::fromStdString (*refused);
	}

	return false;
    }

    const auto target = exportPlace (pathFor (m_workspace, projectTitle ().toStdString ()));
    const auto earlier = itemToUpdate ();
    const auto numbered = [&] (const std::filesystem::path& made) {
	if (asNewItem) {
	    return dropItemId (made) ? QString () : "the item id could not be taken out of the new export";
	}

	return !earlier || carryItemId (made, *earlier)
	    ? QString ()
	    : "the earlier item id could not be written into the new export";
    };

    if (!exportOver (target, error, numbered)) {
	return false;
    }

    ownExport (target);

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

    const auto target = exportPlace (
	WallpaperEngine::Editor::PublishFolder::applyPathFor (applyLibrary (), projectTitle ().toStdString ())
    );

    if (!exportOver (target, error, [] (const std::filesystem::path&) { return QString (); })) {
	return false;
    }

    ownExport (target);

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

    if (!WallpaperEngine::Editor::PublishFolder::hasGenre (publishedProject ())) {
	QMessageBox::warning (
	    this, "Publish",
	    "The wallpaper has no genre. Add at least one of these tags in the project settings:\n\n"
		+ QString::fromStdString (WallpaperEngine::Editor::PublishFolder::genreList ())
	);

	return;
    }

    if (!uploadedItemId ().isEmpty () || !sceneIsStill ()) {
	// an item that is there already was asked about when it was new
    } else if (
	QMessageBox::question (
	    this, "Wallpaper Not Animated",
	    "This scene has no animation, which is not recommended: Wallpaper Engine is made for animated "
	    "wallpapers.\n\n"
	    "Do you want to continue anyway?"
	)
	!= QMessageBox::Yes
    ) {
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

QImage EditorWindow::projectSettingsPicture () {
    QImage picture;

    askProjectDetails (&picture);

    return picture;
}

// the original's Project Settings window: title, scheme colour, preview picture (capture the preview or import a file),
// the scene's resolution, then what the Workshop page needs (description, genre tags, content rating)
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
    const RatingBoxes ratings (&dialog);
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
	chosenPreview = wallpaperPicture ();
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

    width->setRange (1, std::max (16384, sceneSize ().width ()));
    height->setRange (1, std::max (16384, sceneSize ().height ()));
    width->setValue (sceneSize ().width ());
    height->setValue (sceneSize ().height ());
    description->setMinimumHeight (110);
    tags->setPlaceholderText ("Anime, Nature, Abstract");
    ratings.set (now.rating, now.violence, now.sexualContent);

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
    form->addRow ("Violence", ratings.violence);
    form->addRow ("Sexual content", ratings.sexualContent);
    form->addRow ("Content rating", ratings.age);

    auto* buttons = okCancelBox (&dialog);

    form->addRow (buttons);

    if (grabInstead != nullptr) {
	dialog.show ();
	QApplication::processEvents ();
	*grabInstead = dialog.grab ().toImage ();

	return;
    }

    askBeforeLosing (&dialog, [&] {
	return QStringList { title->text (),
			     description->toPlainText (),
			     tags->text (),
			     chosenColour.name (),
			     QString::number (chosenPreview.cacheKey ()),
			     width->text (),
			     height->text (),
			     ratings.age->currentText (),
			     ratings.violenceValue (),
			     ratings.sexualContentValue () };
    });

    if (dialog.exec () == QDialog::Accepted) {
	Details chosen;

	chosen.description = description->toPlainText ();
	chosen.rating = ratings.age->currentText ();
	chosen.violence = ratings.violenceValue ();
	chosen.sexualContent = ratings.sexualContentValue ();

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

// a field keeps what is typed until it loses the focus, which neither a shortcut nor the window's close button takes
void EditorWindow::takeTyped () {
    const QPointer<QWidget> field = focusWidget ();

    if (field == nullptr || !field->hasFocus ()
	|| !(
	    qobject_cast<QLineEdit*> (field.data ()) || qobject_cast<QPlainTextEdit*> (field.data ())
	    || qobject_cast<QAbstractSpinBox*> (field.data ())
	)) {
	return;
    }

    field->clearFocus ();

    if (field != nullptr) {
	field->setFocus ();
    }
}

void EditorWindow::saveClicked () {
    QString error;

    takeTyped ();

    if (!mayOverwrite ()) {
	return;
    }

    if (!save (&error)) {
	QMessageBox::warning (this, "Save", error);
    }
}
}
