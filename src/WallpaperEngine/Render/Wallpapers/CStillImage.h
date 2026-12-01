#pragma once

#include "WallpaperEngine/Render/CWallpaper.h"

#include <vector>

namespace WallpaperEngine::Render::Wallpapers {
/**
 * A project whose main file is a picture (wallpaper64 project type 5, window class WPEImageWallpaper): the picture is
 * decoded once and goes to the output through the same scaling modes, alignment and corner color as a video
 */
class CStillImage final : public CWallpaper {
public:
    CStillImage (
	const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
	const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
    );

    [[nodiscard]] int getWidth () const override { return this->m_width; }
    [[nodiscard]] int getHeight () const override { return this->m_height; }

protected:
    void renderFrame (const glm::ivec4& viewport) override;

private:
    void upload ();

    int m_width = 0;
    int m_height = 0;
    std::vector<unsigned char> m_pixels;
};
}
