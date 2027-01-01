#pragma once

#include <set>
#include <vector>

#include <QPointF>
#include <QRectF>
#include <QWidget>

#include "WallpaperEngine/Editor/BlendPlane.h"

namespace Editor {
// The samples of a blend animation on their parameters: a line for a 1D blend, a plane for a 2D one. Dragging a sample
// moves it, dragging anywhere else moves the values the preview plays with
class BlendPlaneCanvas : public QWidget {
    Q_OBJECT

public:
    using Range = WallpaperEngine::Editor::BlendRange;

    struct Axis {
	Range range;
	QString name;
	double value = 0.0;
    };

    struct Sample {
	double x = 0.0;
	double y = 0.0;
	QString name;
    };

    explicit BlendPlaneCanvas (QWidget* parent = nullptr);

    // one axis is a line, two are a plane, none is empty
    void setSamples (std::vector<Axis> axes, std::vector<Sample> samples);
    void setSelected (int sample);
    void setValue (size_t axis, double value);
    void setActive (std::set<int> samples);

    [[nodiscard]] QPointF position (int sample) const;
    [[nodiscard]] QPointF cursorPosition () const;
    [[nodiscard]] const std::set<int>& active () const { return m_active; }
    [[nodiscard]] QSize sizeHint () const override;

signals:
    void picked (int sample);
    void moved (int sample, double x, double y);
    void dropped ();
    void valueDragged (int axis, double value);

protected:
    void paintEvent (QPaintEvent* event) override;
    void mousePressEvent (QMouseEvent* event) override;
    void mouseMoveEvent (QMouseEvent* event) override;
    void mouseReleaseEvent (QMouseEvent* event) override;
    void keyPressEvent (QKeyEvent* event) override;
    void keyReleaseEvent (QKeyEvent* event) override;
    void focusOutEvent (QFocusEvent* event) override;
    bool event (QEvent* event) override;

private:
    enum class Drag { None, Sample, Value };

    std::vector<Axis> m_axes;
    std::vector<Sample> m_samples;
    std::set<int> m_active;
    int m_selected = -1;
    Drag m_drag = Drag::None;
    int m_dragged = -1;
    bool m_changed = false;
    bool m_far = false;
    QPointF m_pointer;
    QPointF m_pressed;

    [[nodiscard]] bool plane () const { return m_axes.size () == 2; }
    [[nodiscard]] QRectF area () const;
    [[nodiscard]] QPointF placeOf (double x, double y) const;
    [[nodiscard]] int sampleAt (const QPointF& point) const;
    [[nodiscard]] double pointedValue (size_t axis) const;
    void dragSample (bool grid);
    void dragValue ();
    void endDrag ();
    void gridKey (QKeyEvent* event, bool down);
};
}
