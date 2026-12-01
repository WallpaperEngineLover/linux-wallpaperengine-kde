#include "CStillImage.h"

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/ImageDecoder.h"

#include <memory>

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Wallpapers;

CStillImage::CStillImage (
    const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
    const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
) : CWallpaper (wallpaper, context, audioContext, scalingMode, clampMode) {
    const auto contents = wallpaper.project.assetLocator->readString (wallpaper.filename);
    const std::unique_ptr<unsigned char, decltype (&stbi_image_free)> decoded (
	decodeImageRGBA (contents.data (), contents.size (), this->m_width, this->m_height), stbi_image_free
    );

    if (decoded == nullptr || this->m_width <= 0 || this->m_height <= 0) {
	sLog.exception ("Cannot load the picture ", wallpaper.filename);
    }

    this->m_pixels.assign (decoded.get (), decoded.get () + static_cast<size_t> (this->m_width) * this->m_height * 4);
    this->setupFramebuffers (false, TextureFormat_ARGB8888);
}

void CStillImage::upload () {
    GLint previousAlignment = 4;
    GLint previousTexture = 0;

    glGetIntegerv (GL_UNPACK_ALIGNMENT, &previousAlignment);
    glGetIntegerv (GL_TEXTURE_BINDING_2D, &previousTexture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
    glBindTexture (GL_TEXTURE_2D, this->CWallpaper::getWallpaperTexture ());
    glTexSubImage2D (
	GL_TEXTURE_2D, 0, 0, 0, this->m_width, this->m_height, GL_RGBA, GL_UNSIGNED_BYTE, this->m_pixels.data ()
    );
    glBindTexture (GL_TEXTURE_2D, previousTexture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, previousAlignment);
    std::vector<unsigned char> ().swap (this->m_pixels);
}

void CStillImage::renderFrame (const glm::ivec4& viewport) {
    this->m_presentBackBuffer = false;

    if (!this->m_pixels.empty ()) {
	this->upload ();
    }
}
