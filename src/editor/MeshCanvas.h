#pragma once

#include <functional>
#include <set>
#include <vector>

#include <QImage>
#include <QPointF>
#include <QWidget>

#include "WallpaperEngine/Editor/PuppetMesh.h"

namespace Editor {
// A picture with a puppet's mesh on it: selects points, edges and faces (a click, Shift adds, a drag over empty space
// takes what is inside), drags the selected points and draws new faces. The wheel zooms, the right button moves the
// view
class MeshCanvas : public QWidget {
    Q_OBJECT

public:
    using Mesh = WallpaperEngine::Editor::PuppetMesh::Mesh;
    using Edge = WallpaperEngine::Editor::PuppetMesh::Edge;

    enum class Mode { Points, Edges, Faces, Cut, Draw, Joints };

    struct Corner {
	int point = -1;
	QPointF at;
    };

    explicit MeshCanvas (QImage picture);

    void setMesh (const Mesh& mesh);
    void setMode (Mode mode);
    [[nodiscard]] Mode mode () const { return m_mode; }
    void clearSelection ();
    // where the points are drawn (pixels of the picture), the picture goes along; empty for where they lie
    void setMoved (std::vector<QPointF> moved);
    [[nodiscard]] QPointF pixelOf (std::array<float, 2> point) const;

    std::set<uint32_t> points;
    std::set<Edge> edges;
    std::set<size_t> faces;

    // Mode::Joints: a click on a joint selects it, a drag anywhere moves or turns the selected one
    std::vector<QPointF> joints;
    std::vector<int> jointParents;
    int joint = -1;
    // pixels of the picture: where the drag started and where it is
    std::function<void (QPointF, QPointF)> jointDragged;

    std::function<void ()> selectionChanged;
    std::function<void ()> dragStarted;
    // pixels since the drag started
    std::function<void (QPointF)> dragged;
    std::function<void (const std::vector<Corner>&)> faceDrawn;

protected:
    void paintEvent (QPaintEvent* event) override;
    void mousePressEvent (QMouseEvent* event) override;
    void mouseMoveEvent (QMouseEvent* event) override;
    void mouseReleaseEvent (QMouseEvent* event) override;
    void mouseDoubleClickEvent (QMouseEvent* event) override;
    void keyPressEvent (QKeyEvent* event) override;
    void wheelEvent (QWheelEvent* event) override;

private:
    [[nodiscard]] double scale () const;
    [[nodiscard]] QPointF origin () const;
    [[nodiscard]] QPointF toWidget (QPointF pixel) const { return origin () + pixel * scale (); }
    [[nodiscard]] QPointF toPicture (QPointF at) const { return (at - origin ()) / scale (); }
    [[nodiscard]] QPointF shown (uint32_t point) const;
    [[nodiscard]] int pointNear (QPointF at) const;
    void select (QPointF at, bool add);
    void selectInside (const QRectF& area, bool add);
    void addCorner (QPointF at);
    void finishFace ();
    void drawPicture (QPainter& painter) const;
    [[nodiscard]] QPolygonF outlineOf (size_t face) const;
    void drawSelection (QPainter& painter) const;
    void drawJoints (QPainter& painter) const;

    QImage m_picture;
    Mesh m_mesh;
    std::vector<std::array<uint32_t, 3>> m_triangles;
    std::vector<Edge> m_edges;
    std::vector<QPointF> m_moved;
    Mode m_mode = Mode::Points;
    std::vector<Corner> m_corners;
    double m_zoom = 1.0;
    QPointF m_pan;
    QPointF m_from;
    QPointF m_startPan;
    QPointF m_now;
    bool m_dragging = false;
    enum class Action { None, Move, Area, Joint } m_action = Action::None;
};
}
