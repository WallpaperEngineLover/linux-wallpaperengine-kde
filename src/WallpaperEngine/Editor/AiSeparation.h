#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

#include "WallpaperEngine/Editor/ForegroundSeparation.h"
#include "WallpaperEngine/Editor/ImageOps.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

namespace WallpaperEngine::Editor {
// Foreground Separation of Wallpaper Engine 2.9 (resourcecompiler64 -foregroundSeparation): SAM 2 (hiera tiny) cuts the
// object out of the picture from prompt points, a box and the painted marks, WE's own steps clean the mask (tolerance,
// smoothing, filling gaps and holes, detail along the edges), and LaMa paints the picture where the object was. The
// models are the ones in WE's assets/datasets, run with the system's ONNX Runtime.
struct SeparationPoint {
    // 0 to 1 across the picture, y from the top
    float x = 0.0f;
    float y = 0.0f;
    bool foreground = true;
};

struct SeparationBox {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
};

struct AiSeparationSettings {
    // "Mask tolerance", -20 to 20: grows (or with a negative value shrinks) the cut by that many pixels
    int maskBias = -1;
    // 0 to 5: median filter of 2n + 1 pixels (at most 9)
    int smoothing = 1;
    // 0 to 100: closes gaps up to the picture's shorter side * value / 1000
    int fillGaps = 10;
    // 0 to 100: how closely the cut follows the painted marks
    int maskInfluence = 50;
    // -10 to 10: edges of the picture may move the cut by up to shorter side * 16 (value / 10)^2 / 1024 pixels
    int detail = 0;
    // 0 to 100: how weak an edge still counts
    int detailSensitivity = 50;
    bool automaticPrompts = true;
    // false: the foreground marks are the mask, without the model
    bool segment = true;
    // Puppet Sheet Creation (WE's transparentBackground): small closed holes of the cut are filled as well
    bool sheet = false;
};

struct SheetSettings {
    // "Underlap amount", 0 to 100: how far the hidden part of the other layer is rebuilt; 50 measures it
    int underlapAmount = 50;
    // the background is a limb in front: the foreground is rebuilt where the background covers it
    bool backgroundLimb = false;
    bool inpaint = true;
};

struct SheetLayers {
    TextureImage foreground;
    TextureImage background;
    // 0 to 255 per pixel, how much of the layer behind was rebuilt there (WE's depthFillMask alpha); all 0 without
    // inpainting
    std::vector<uint8_t> fill;
};

class AiSeparation {
public:
    AiSeparation (std::filesystem::path assets, TextureImage image);
    ~AiSeparation ();

    AiSeparation (const AiSeparation&) = delete;
    AiSeparation& operator= (const AiSeparation&) = delete;

    [[nodiscard]] const TextureImage& image () const { return m_image; }

    static bool available (const std::filesystem::path& assets);

    // `marks` has one SeparationMark per pixel (empty: none); without any prompt (a foreground point, the box or a
    // foreground mark with automatic prompts) the mask is empty
    SeparationMask separate (
	const std::vector<uint8_t>& marks, const std::vector<SeparationPoint>& points,
	const std::optional<SeparationBox>& box, const AiSeparationSettings& settings
    );

    [[nodiscard]] TextureImage background (const SeparationMask& mask) const;

    // the sheet's layers from a cut made with `sheet` set; `underlap` is the painted underlap mask (one value per
    // pixel, may be empty), its value is the least share of the rebuilt layer there
    [[nodiscard]] SheetLayers
    sheetLayers (const SeparationMask& mask, const std::vector<uint8_t>& underlap, const SheetSettings& settings) const;

private:
    struct Models;

    [[nodiscard]] bool paintOver (TextureImage& into, const ImageOps::Gray& removed, const ImageOps::Gray* share) const;

    std::filesystem::path m_assets;
    TextureImage m_image;
    std::unique_ptr<Models> m_models;
};
}
