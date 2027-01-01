#pragma once

#include <array>
#include <optional>
#include <vector>

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QPointF>

class QPushButton;
class QSlider;
class QWidget;

namespace Editor {
// The Paint button of an emitter's Opacity mask: the layer's picture with a grey scale mask over it, painted with a
// round brush. The controls are the original's brush panel: OK and Cancel, Undo and Repeat, Clear (fills the mask with
// the amount), Type Draw or Smooth, Amount (0 to 255, the grey the brush lays down), Size, Opacity (of one dab) and
// Hardness (how soft the brush's edge is), Show mask with its own opacity. The mask is an 8 bit picture, the engine
// reads its red channel.
class MaskPaintDialog : public QDialog {
    Q_OBJECT

public:
    // an emitter's mask is always this square, like the original's (a 256 x 256 R8 texture laid over the layer's
    // picture), brush sizes are in its pixels
    static constexpr int MASK_SIZE = 256;

    enum class Kind { Grey, Colour, Flow };

    // the brush types of the original's panel (each one is a variant of its editorpaintbrush shader): Draw lays the
    // amount / colour (a flow mask: the way the stroke went), Smooth blurs what is there, Spin turns the flow around
    // the brush's middle, Spread and Pinch push it away from / towards the middle, FixedDirection lays one angle down
    enum class BrushType { Draw, Smooth, Spin, Spread, Pinch, FixedDirection };

    MaskPaintDialog (const QImage& picture, const QImage& mask, QWidget* parent = nullptr);
    // a mask of an effect's texture slot: RGBA8888 for the colour and flow kinds, grey otherwise; a null `mask` is an
    // empty one of the kind (black, or no flow)
    MaskPaintDialog (
	const QImage& picture, const QImage& mask, Kind kind, QSize size, QWidget* parent = nullptr,
	bool embedded = false
    );

    [[nodiscard]] QWidget* panel () const { return m_panel; }

    [[nodiscard]] QImage mask () const { return m_mask; }
    [[nodiscard]] bool painted () const { return m_forgotten || !m_undo.empty (); }
    // the mask it was opened with stays as it is when nothing was painted
    [[nodiscard]] bool toStore () const { return m_newMask || painted (); }
    [[nodiscard]] const QImage& picture () const { return m_picture; }
    [[nodiscard]] int brushSize () const { return m_size; }
    [[nodiscard]] bool showsMask () const { return m_showMask; }
    [[nodiscard]] int maskOpacity () const { return m_maskOpacity; }
    [[nodiscard]] bool coloured () const { return m_kind != Kind::Grey; }
    void setScreenScale (double pixels) { m_screenScale = pixels; }
    void strokeBegin (QPointF maskPoint, Qt::KeyboardModifiers modifiers, QPointF screenPoint);
    void strokeMove (QPointF maskPoint, Qt::KeyboardModifiers modifiers, QPointF screenPoint);
    void strokeEnd ();
    void dab (QPointF point);
    bool brushColour (QPointF point, double (&colour)[3], BrushType& type);
    void beginStroke ();
    void undo ();
    void repeat ();
    void clear ();
    void setAmount (int value) { m_amount = qBound (0, value, 255); }
    void setBrushType (BrushType type) { m_type = type; }
    void setAngle (int degrees) { m_angle = degrees; }
    [[nodiscard]] int amount () const { return m_amount; }
    bool takeAmountAt (QPointF point);
    [[nodiscard]] Kind kind () const { return m_kind; }
    void setBrush (int size, int opacity, int hardness);

signals:
    void changed ();

private:
    bool pickAt (QPointF maskPoint);
    void build ();
    void applyBrush (int size, int opacity, int hardness);
    void remember ();
    void refresh ();

    QWidget* m_canvas = nullptr;
    QImage m_picture;
    QImage m_mask;
    std::vector<QImage> m_undo;
    // the first strokes can not be undone any more
    bool m_forgotten = false;
    bool m_newMask = false;
    std::vector<QImage> m_redo;
    QWidget* m_panel = nullptr;
    bool m_embedded = false;
    double m_screenScale = 0.0;
    std::optional<QPointF> m_strokeLast;
    std::optional<QPointF> m_adjustFrom;
    std::array<int, 3> m_adjustValues {};
    BrushType m_type = BrushType::Draw;
    int m_angle = 0;
    QPointF m_flowSmooth;
    QPushButton* m_dropper = nullptr;
    QPushButton* m_swatch = nullptr;
    QSlider* m_amountSlider = nullptr;
    QSlider* m_sizeSlider = nullptr;
    QSlider* m_opacitySlider = nullptr;
    QSlider* m_hardnessSlider = nullptr;
    bool m_showMask = true;
    int m_maskOpacity = 60;
    int m_amount = 255;
    Kind m_kind = Kind::Grey;
    QColor m_colour = Qt::white;
    std::optional<QPointF> m_lastDab;
    int m_size = 40;
    int m_opacity = 100;
    int m_hardness = 50;
    QPushButton* m_undoButton = nullptr;
    QPushButton* m_repeatButton = nullptr;
};
}
