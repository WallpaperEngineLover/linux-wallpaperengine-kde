#pragma once

#include "WallpaperEngine/Render/CWallpaper.h"

#include <array>
#include <string>
#include <vector>

namespace WallpaperEngine::Render::Wallpapers {
/**
 * A project whose main file is a picture (wallpaper64 project type 5, window class WPEImageWallpaper). WE paints it
 * with GDI from a CPU scaled copy of the window's size, so this does the same (StillImageFrame) and shows the result
 * one to one: the alignment mode and values, the integer rectangles, the scaler and the bars are WE's
 */
class CStillImage final : public CWallpaper {
public:
    CStillImage (
	const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
	const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
    );

    [[nodiscard]] int getWidth () const override { return this->m_width; }
    [[nodiscard]] int getHeight () const override { return this->m_height; }
    [[nodiscard]] bool rendersAtOutputSize () const override { return true; }

protected:
    void renderFrame (const glm::ivec4& viewport) override;
    // WE paints the window in the project's schemecolor first (black without one), cut to bytes like WE
    [[nodiscard]] glm::vec4 defaultCornerColor () const override;

private:
    struct Painted {
	int width = 0;
	int height = 0;
	int mode = -1;
	std::array<float, 4> alignment {};
	std::array<uint8_t, 3> fill {};

	bool operator== (const Painted&) const = default;
    };

    [[nodiscard]] int alignmentMode () const;

    // the file as read, decoded again whenever the window changes (WE also drops its decoded copy after 5 s)
    std::string m_encoded;
    // the constructor's decode, kept for the first paint only
    std::vector<uint8_t> m_firstDecode;
    int m_width = 0;
    int m_height = 0;
    Painted m_painted;
};
}
