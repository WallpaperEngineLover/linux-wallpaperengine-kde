#pragma once

#include <functional>
#include <optional>
#include <set>
#include <vector>

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QStringList>
#include <QTimer>
#include <QVector3D>
#include <QWidget>

class QPainter;

namespace Editor {
class ViewportWidget : public QWidget {
    Q_OBJECT

public:
    enum class Gizmo { Multi, Translate, Rotate, Scale };

    // what is shown instead of a picture ("no preview" by default)
    void setEmptyText (const QString& text) {
	m_emptyText = text;
	update ();
    }

    explicit ViewportWidget (QWidget* parent = nullptr);

    void setImage (const QImage& image);
    void setSceneSize (QSize size);
    void setSelection (const std::optional<QRectF>& bounds);
    void setDragOffset (QPointF offset);
    void setSelectionAngle (double radians);
    void setGizmo (Gizmo gizmo);
    [[nodiscard]] Gizmo gizmo () const { return m_gizmo; }
    void setShowGrid (bool on);
    void setShowAxis (bool on);
    void setShowSelectionBox (bool on);
    void setShowStats (bool on);
    void setHitboxes (const std::vector<QRectF>& boxes);
    void setControlPoints (const std::vector<std::pair<QPointF, int>>& points);
    [[nodiscard]] size_t controlPointCount () const { return m_controlPoints.size (); }
    [[nodiscard]] size_t hitboxCount () const { return m_hitboxes.size (); }
    [[nodiscard]] bool showsStats () const { return m_stats; }
    // the rows of the stats overlay (label, value) in the original's look (its stylesheet: white at 30 % with black
    // text in the top right corner, a row past its warning limit on red); `danger` names the labels of the warning
    // rows, and with `autoOnly` (View > Show Stats > Automatically) only those rows are drawn
    void setStatsRows (std::vector<std::pair<QString, QString>> rows, QStringList danger = {});
    void setStatsAutoOnly (bool on);
    [[nodiscard]] const std::vector<std::pair<QString, QString>>& statsRows () const { return m_statsRows; }
    struct CollisionShape {
	bool circle = false;
	QPointF a;
	QPointF b;
	double radius = 0.0;
	bool capsule = false;
	bool mesh = false;
	bool bone = false;
	bool cone = false;
    };
    void setCollisionShapes (const std::vector<CollisionShape>& shapes);
    [[nodiscard]] size_t collisionShapeCount () const { return m_collisionShapes.size (); }
    void setPreviewFrames (bool desktop, bool phone);
    void setDesktopAspect (double ratio);
    [[nodiscard]] std::optional<QPointF> translateHandle (int axis) const;
    [[nodiscard]] std::optional<QPointF> rotationHandle () const;

    void resetView ();
    [[nodiscard]] double zoom () const { return m_zoom; }

    // the keys that move the view while they are held, like the original's `sceneKey`, speeds measured on the real
    // editor (Windows VM, 2026-11-26): W / Up, S / Down, A / Left and D / Right; Shift is 2.0 times the speed and Ctrl
    // 0.3 times. 2D: 900 scene units a second at the fit zoom of a 1080 unit tall scene, in general 900 * speed *
    // (scene height / 1080) / zoom^2 (a hold of 2 s moved the view 1798 units, 669 with the wheel 5 notches in), which
    // is 900 * speed * (picture height in pixels / 1080) / zoom pixels a second on the screen, 60 steps a second. 3D (a
    // perspective scene, `setFlyMode`): 3 * speed units a second along the view (W / S), to its right (D / A, forward x
    // up) and along its up axis (Q up, E down), eye and centre alike
    static bool isMovementKey (int key);
    static double keySpeed (Qt::KeyboardModifiers modifiers);
    static QPointF keyDirection (const std::set<int>& keys);
    static QVector3D flyDirection (const std::set<int>& keys);
    // moves the view by the held keys for `seconds` (the timer passes the time since the last step, a key press the
    // 60th of a second the original steps by); the checks call it directly
    void panByHeldKeys (double seconds = 1.0 / 60.0);

    void setFlyMode (bool on) { m_fly = on; }
    [[nodiscard]] double flySpeed () const { return m_flySpeed; }
    void resetFlySpeed () { m_flySpeed = 1.0; }
    // whether the press that was just reported took hold of something: if not, dragging looks around in a 3D scene
    void setGrabbed (bool on) { m_grabbed = on; }

    // the gizmo of a layer in a 3D scene as it appears in the picture (scene coordinates)
    enum class SpacePart { Move, Turn, Scale };
    struct SpaceGizmo {
	struct Part {
	    SpacePart kind = SpacePart::Move;
	    int axis {};
	    QPolygonF line;
	};
	std::vector<std::pair<QPointF, QPointF>> box;
	std::vector<Part> parts;
    };
    void setSpaceGizmo (std::optional<SpaceGizmo> gizmo);
    [[nodiscard]] const std::optional<SpaceGizmo>& shownSpaceGizmo () const { return m_space; }
    // the part of it under a place of the widget, -1 without one
    [[nodiscard]] int spacePartAt (QPointF widgetPoint) const;
    // how far the 2D view keys moved the view, in scene units with y up: where the original puts a new light or camera
    [[nodiscard]] QPointF eye () const { return m_eye; }

    // the gizmo's handle states: hovered (1, 1, 0), active while dragged (0.77, 0.5, 0.06), else
    // grey 0.37
    enum class HandleState { Resting, Hovered, Active };
    static QColor handleColour (HandleState state);
    [[nodiscard]] int handleAt (QPointF widgetPoint) const;
    [[nodiscard]] int hoveredHandle () const { return m_hoverHandle; }

    void setPointOfView (bool on);
    [[nodiscard]] bool pointOfView () const { return m_pointOfView; }

    // painting over the picture (the brush panel of the left tab, like the original's): the mask of the layer being
    // painted drawn over the layer's box, a left press, drag and release reported as positions in the mask (fractions
    // of it from its top left, y down) instead of picking and moving, and the brush's circle under the pointer. The box
    // is in scene coordinates (y up) turned about its middle counter clockwise by `angle` like a layer's; a mask of
    // three channels is drawn as it is, a grey one in red
    struct PaintView {
	QImage mask;
	bool coloured = false;
	QRectF box;
	double angle = 0.0;
	// a layer with a negative scale shows its picture mirrored
	bool flippedX = false;
	bool flippedY = false;
	int opacity = 60;
	bool showMask = true;
    };
    // a path object's curve over the picture (scene coordinates); `handles` are lines from a point to its handles
    struct PathView {
	std::vector<QPointF> curve;
	std::vector<QPointF> points;
	std::vector<std::pair<QPointF, QPointF>> handles;
	int selected = -1;
	bool editing = false;
    };
    void setPathViews (std::vector<PathView> views);
    [[nodiscard]] const std::vector<PathView>& pathViews () const { return m_paths; }

    void setPaintView (const std::optional<PaintView>& view);
    [[nodiscard]] bool painting () const { return m_paint.has_value (); }
    void setPaintBrushSource (std::function<double ()> maskPixels) { m_paintBrushOf = std::move (maskPixels); }
    [[nodiscard]] bool hasImage () const { return !m_image.isNull () || m_glBacked; }
    // the picture is drawn by a GL widget under this one (the dma-buf live preview): this widget then paints only what
    // goes over it and leaves its background alone
    void setGlBacked (bool on);
    [[nodiscard]] bool glBacked () const { return m_glBacked; }
    [[nodiscard]] std::optional<QPointF> maskFraction (QPointF widgetPoint) const;
    [[nodiscard]] double maskScale () const;

    struct Ghost {
	QPointF at;
	QSizeF size;
	QPixmap picture;
    };

    void setGhost (std::optional<Ghost> ghost);
    [[nodiscard]] QRectF sceneRect () const;
    [[nodiscard]] QPointF toScene (QPointF widgetPoint) const;
    [[nodiscard]] QPointF toWidget (QPointF scenePoint) const;

signals:
    void paintPressed (QPointF fraction, Qt::KeyboardModifiers modifiers, QPointF widgetPoint);
    void paintMoved (QPointF fraction, Qt::KeyboardModifiers modifiers, QPointF widgetPoint);
    void paintReleased ();
    void pressed (QPointF scenePoint, Qt::KeyboardModifiers modifiers);
    void moved (QPointF scenePoint);
    void released (QPointF scenePoint);
    void pointer (QPointF fraction, bool leftDown);
    void pointOfViewDragged (QPointF pixels, bool finished);
    void flyMoved (QVector3D distance);
    void viewTurned (QPointF pixels, bool roll);
    void flySpeedChanged (double speed);
    void viewReset ();
    void shownSizeChanged ();

protected:
    void wheelEvent (QWheelEvent* event) override;
    void resizeEvent (QResizeEvent* event) override;
    bool event (QEvent* event) override;
    void keyPressEvent (QKeyEvent* event) override;
    void keyReleaseEvent (QKeyEvent* event) override;
    void focusOutEvent (QFocusEvent* event) override;
    void leaveEvent (QEvent* event) override;
    void paintEvent (QPaintEvent* event) override;
    void mousePressEvent (QMouseEvent* event) override;
    void mouseMoveEvent (QMouseEvent* event) override;
    void mouseReleaseEvent (QMouseEvent* event) override;
    [[nodiscard]] QSize sizeHint () const override { return { 960, 540 }; }

private:
    bool m_glBacked = false;
    void drawGhost (QPainter& painter) const;
    void drawGrid (QPainter& painter);
    void drawAxis (QPainter& painter);
    void drawGuides (QPainter& painter);
    void drawScreenFrames (QPainter& painter);
    void drawSelection (QPainter& painter);
    void drawPaths (QPainter& painter);
    void drawStats (QPainter& painter, const QRectF& area);
    QImage m_image;
    QString m_emptyText = "no preview";
    QSize m_scene { 1920, 1080 };
    std::optional<QRectF> m_selection;
    QPointF m_dragOffset;
    double m_angle = 0.0;
    Gizmo m_gizmo = Gizmo::Multi;
    std::optional<Ghost> m_ghost;
    bool m_grid = true;
    bool m_axis = false;
    bool m_selectionBox = true;
    std::vector<CollisionShape> m_collisionShapes;
    bool m_stats = false;
    std::vector<std::pair<QString, QString>> m_statsRows;
    QStringList m_statsDanger;
    bool m_statsAutoOnly = false;
    std::vector<QRectF> m_hitboxes;
    std::vector<PathView> m_paths;
    std::vector<std::pair<QPointF, int>> m_controlPoints;
    bool m_desktopFrame = false;
    double m_desktopAspect = 16.0 / 9.0;
    bool m_phoneFrame = false;
    bool m_dragging = false;
    bool m_pointOfView = false;
    std::optional<QPointF> m_viewFrom;
    double m_zoom = 1.0;
    QPointF m_pan;
    std::optional<QPointF> m_panFrom;
    // the pointer's last place with a button down
    QPointF m_heldAt;
    std::set<int> m_heldKeys;
    enum class Turning { None, Look, Roll };
    void drawSpaceGizmo (QPainter& painter);
    std::optional<SpaceGizmo> m_space;
    int m_hoverPart = -1;
    bool m_grabbed = false;
    Turning m_turning = Turning::None;
    QPointF m_turnedFrom;
    double m_flySpeed = 1.0;
    bool m_fly = false;
    QPointF m_eye;
    QElapsedTimer m_keyClock;
    Qt::KeyboardModifiers m_heldModifiers;
    QTimer m_keyTimer;
    int m_hoverHandle = -1;
    std::optional<PaintView> m_paint;
    double m_paintBrush = 40.0;
    std::function<double ()> m_paintBrushOf;
    std::optional<QPointF> m_paintHover;
    bool m_paintDown = false;
    QImage m_paintOverlay;
    qint64 m_paintOverlayKey = 0;
};
}
