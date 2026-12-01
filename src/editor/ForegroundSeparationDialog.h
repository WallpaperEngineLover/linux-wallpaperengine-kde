#pragma once

#include <optional>
#include <vector>

#include <QDialog>
#include <QImage>

#include "WallpaperEngine/Editor/ForegroundSeparation.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

class QCheckBox;
class QComboBox;
class QRadioButton;
class QSlider;

namespace Editor {
class MaskCanvas;

// Image Editing > Foreground Separation: mark foreground and background with a brush, recalculate the mask, look at it
// in the original's view modes, and take the foreground layer and the picture without it
class ForegroundSeparationDialog : public QDialog {
    Q_OBJECT

public:
    struct Result {
	WallpaperEngine::Editor::TextureImage foreground;
	WallpaperEngine::Editor::TextureImage background;
    };

    explicit ForegroundSeparationDialog (const WallpaperEngine::Editor::TextureImage& image, QWidget* parent = nullptr);

    [[nodiscard]] std::optional<Result> result () const;

    void markDisc (QPointF centre, double radius, WallpaperEngine::Editor::SeparationMark mark);
    void markPolygon (const std::vector<QPointF>& corners, WallpaperEngine::Editor::SeparationMark mark);
    void setSettings (const WallpaperEngine::Editor::SeparationSettings& settings);
    void recalculate ();
    [[nodiscard]] const WallpaperEngine::Editor::SeparationMask& mask () const { return m_mask; }
    [[nodiscard]] QImage picture (int mode) const;

private:
    WallpaperEngine::Editor::TextureImage m_image;
    WallpaperEngine::Editor::SeparationMask m_mask;
    MaskCanvas* m_canvas = nullptr;
    QComboBox* m_view = nullptr;
    QSlider* m_brushSize = nullptr;
    QSlider* m_maskOpacity = nullptr;
    QSlider* m_tolerance = nullptr;
    QSlider* m_quality = nullptr;
    QSlider* m_fillGaps = nullptr;
    QSlider* m_smoothing = nullptr;
    QCheckBox* m_auto = nullptr;
    QCheckBox* m_transparent = nullptr;
};
}
