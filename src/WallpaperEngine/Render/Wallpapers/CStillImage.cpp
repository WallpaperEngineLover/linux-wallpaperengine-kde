#include "CStillImage.h"

#include "StillImageFrame.h"

#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/ImageDecoder.h"

#include <algorithm>
#include <memory>

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Wallpapers;

namespace {
// the picture bottom row first: WE scales in a Windows DIB, which starts at the bottom row
std::vector<uint8_t> decodeBottomUp (const std::string& contents, int& width, int& height) {
    const std::unique_ptr<unsigned char, decltype (&stbi_image_free)> decoded (
	decodeImageRGBA (contents.data (), contents.size (), width, height), stbi_image_free
    );

    if (decoded == nullptr || width <= 0 || height <= 0) {
	return {};
    }

    const size_t rowBytes = static_cast<size_t> (width) * 4;
    std::vector<uint8_t> pixels (rowBytes * height);

    for (int row = 0; row < height; row++) {
	std::copy_n (decoded.get () + rowBytes * (height - 1 - row), rowBytes, pixels.data () + rowBytes * row);
    }

    StillImageFrame::correctGamma (pixels, StillImageFrame::pngFileGamma (contents));
    return pixels;
}
}

CStillImage::CStillImage (
    const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
    const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
) :
    CWallpaper (wallpaper, context, audioContext, scalingMode, clampMode),
    m_encoded (wallpaper.project.assetLocator->readString (wallpaper.filename)) {
    this->m_firstDecode = decodeBottomUp (this->m_encoded, this->m_width, this->m_height);

    if (this->m_firstDecode.empty ()) {
	sLog.exception ("Cannot load the picture ", wallpaper.filename);
    }

    this->setupFramebuffers (false, TextureFormat_ARGB8888);
}

glm::vec4 CStillImage::defaultCornerColor () const {
    const auto& properties = this->getWallpaperData ().project.properties;
    const auto scheme = properties.find ("schemecolor");

    if (scheme == properties.end () || scheme->second == nullptr) {
	return { 0.0f, 0.0f, 0.0f, 1.0f };
    }

    const glm::vec3 color = scheme->second->getVec3 ();
    const auto toByte = [] (float value) {
	return static_cast<float> (std::clamp (static_cast<int> (value * 255.0f), 0, 255)) / 255.0f;
    };

    return { toByte (color.r), toByte (color.g), toByte (color.b), 1.0f };
}

int CStillImage::alignmentMode () const {
    switch (this->getState ().getTextureUVsScaling ()) {
	case WallpaperState::TextureUVsScaling::ZoomFitUVs:
	    return 1;
	case WallpaperState::TextureUVsScaling::StretchUVs:
	    return 2;
	case WallpaperState::TextureUVsScaling::CenterUVs:
	    return 3;
	case WallpaperState::TextureUVsScaling::FreeUVs:
	    return 4;
	default:
	    return 0;
    }
}

void CStillImage::renderFrame (const glm::ivec4& viewport) {
    this->m_presentBackBuffer = false;

    const auto& alignment = this->getState ().getAlignment ();
    const Painted wanted {
	.width = viewport.z,
	.height = viewport.w,
	.mode = this->alignmentMode (),
	.alignment = { alignment.x, alignment.y, alignment.zoom, alignment.position },
	.fill = this->getCornerColorBytes (),
    };

    if (wanted == this->m_painted || wanted.width <= 0 || wanted.height <= 0) {
	return;
    }

    int width = this->m_width;
    int height = this->m_height;
    const std::vector<uint8_t> bottomUp = this->m_firstDecode.empty () ? decodeBottomUp (this->m_encoded, width, height)
								       : std::move (this->m_firstDecode);

    this->m_firstDecode = {};

    if (bottomUp.empty ()) {
	return;
    }

    auto frame = StillImageFrame::paint (
	bottomUp, width, height, wanted.width, wanted.height, wanted.mode, wanted.alignment, wanted.fill
    );

    // the frame buffer keeps the top row first like a scene's, the output's UVs turn it the right way
    const size_t frameRow = static_cast<size_t> (wanted.width) * 4;

    for (int row = 0; row < wanted.height / 2; row++) {
	std::swap_ranges (
	    frame.begin () + static_cast<std::ptrdiff_t> (frameRow * row),
	    frame.begin () + static_cast<std::ptrdiff_t> (frameRow * (row + 1)),
	    frame.begin () + static_cast<std::ptrdiff_t> (frameRow * (wanted.height - 1 - row))
	);
    }

    this->find ("_rt_FullFrameBuffer")->resize (wanted.width, wanted.height);

    GLint previousAlignment = 4;
    GLint previousTexture = 0;

    glGetIntegerv (GL_UNPACK_ALIGNMENT, &previousAlignment);
    glGetIntegerv (GL_TEXTURE_BINDING_2D, &previousTexture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
    glBindTexture (GL_TEXTURE_2D, this->CWallpaper::getWallpaperTexture ());
    glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, wanted.width, wanted.height, GL_RGBA, GL_UNSIGNED_BYTE, frame.data ());
    glBindTexture (GL_TEXTURE_2D, previousTexture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, previousAlignment);
    this->m_painted = wanted;
}
