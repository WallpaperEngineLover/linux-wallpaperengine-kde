#pragma once

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include <QDialog>
#include <QImage>

#include <nlohmann/json.hpp>

#include "WallpaperEngine/Editor/AiSeparation.h"
#include "WallpaperEngine/Editor/ForegroundSeparation.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QComboBox;
class QRadioButton;
class QSlider;

namespace Editor {
class MaskCanvas;

// Image Editing > Foreground Separation. With ONNX Runtime and WE's models (assets/datasets) it works like WE 2.9:
// a bounding box, prompt points and painted marks steer SAM 2, the fine-tuning settings clean the cut and LaMa paints
// the picture where the foreground was. Without them the colour mixture cut of ForegroundSeparation.h decides from
// the painted marks alone.
class ForegroundSeparationDialog : public QDialog {
    Q_OBJECT

public:
    struct Result {
	WallpaperEngine::Editor::TextureImage foreground;
	WallpaperEngine::Editor::TextureImage background;
    };

    explicit ForegroundSeparationDialog (
	const WallpaperEngine::Editor::TextureImage& image, QWidget* parent = nullptr, const QString& assets = {}
    );
    ~ForegroundSeparationDialog () override;

    [[nodiscard]] std::optional<Result> result () const;

    // Puppet Sheet Creation (WE's transparentBackground): the cut fills small closed holes, the layer behind is grown
    // under the other one ("Underlap amount") and painted where it was hidden. Only with the models
    void setSheet (bool backgroundLimb);
    // the cut as sheet layers (with the depth fill mask); nullopt without the models or outside sheet mode
    [[nodiscard]] std::optional<WallpaperEngine::Editor::SheetLayers> sheetResult () const;
    void setUnderlapAmount (int amount);
    [[nodiscard]] int underlapAmount () const;
    // the painted underlap mask (0 or 255 per pixel)
    [[nodiscard]] std::vector<uint8_t> underlapMarks () const;
    [[nodiscard]] bool usesModels () const { return m_models != nullptr; }
    // WE's limb state (the document's "state" without the bitmaps): {"editMode": "brush" | "polygon" | "rectangle" |
    // "points", "box": {"x0", "y0", "x1", "y1"}, "points": [{"x", "y", "foreground"}]}, fractions of the picture; a
    // polygon one has "polys" and "grabCut": false
    [[nodiscard]] nlohmann::json state () const;
    // a limb opened again: its prompts, its cut as the starting mask and its painted underlap
    void loadState (
	const nlohmann::json& state, const WallpaperEngine::Editor::SeparationMask& mask,
	const std::vector<uint8_t>& underlap, const std::vector<uint8_t>& marks = {}
    );
    // one SeparationMark per pixel
    [[nodiscard]] std::vector<uint8_t> marks () const;

    void markDisc (QPointF centre, double radius, WallpaperEngine::Editor::SeparationMark mark);
    void markPolygon (const std::vector<QPointF>& corners, WallpaperEngine::Editor::SeparationMark mark);
    // picture pixels
    void addPoint (QPointF at, bool foreground);
    void setBox (const QRectF& box);
    void setSettings (const WallpaperEngine::Editor::SeparationSettings& settings);
    void setModelSettings (const WallpaperEngine::Editor::AiSeparationSettings& settings);
    void recalculate ();
    [[nodiscard]] const WallpaperEngine::Editor::SeparationMask& mask () const { return m_mask; }
    [[nodiscard]] QImage picture (int mode) const;
    void showPicture ();

    // only with the models
    [[nodiscard]] WallpaperEngine::Editor::AiSeparationSettings modelSettings () const;

private:
    WallpaperEngine::Editor::TextureImage m_image;
    WallpaperEngine::Editor::SeparationMask m_mask;
    std::unique_ptr<WallpaperEngine::Editor::AiSeparation> m_models;
    MaskCanvas* m_canvas = nullptr;
    QComboBox* m_view = nullptr;
    QSlider* m_brushSize = nullptr;
    QSlider* m_maskOpacity = nullptr;
    QSlider* m_tolerance = nullptr;
    QSlider* m_quality = nullptr;
    QSlider* m_fillGaps = nullptr;
    QSlider* m_smoothing = nullptr;
    QSlider* m_influence = nullptr;
    QSlider* m_detail = nullptr;
    QSlider* m_sensitivity = nullptr;
    QCheckBox* m_paintPrompts = nullptr;
    QCheckBox* m_auto = nullptr;
    QCheckBox* m_transparent = nullptr;
    QSlider* m_underlap = nullptr;
    QRadioButton* m_underlapPaint = nullptr;
    QRadioButton* m_underlapErase = nullptr;
    QWidget* m_underlapRow = nullptr;
    std::optional<WallpaperEngine::Editor::SheetSettings> m_sheet;
    // the cut goes into a sheet, no layer is replaced
    bool m_limb = false;
    // by MaskCanvas::Mode: brush, polygon, box, points
    std::array<QRadioButton*, 4> m_modes {};
};
}
