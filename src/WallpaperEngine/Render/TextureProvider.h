#pragma once

#include <memory>
#include <vector>

#include <GL/glew.h>
#include <glm/vec4.hpp>

#include "WallpaperEngine/Data/Assets/Texture.h"
#include "WallpaperEngine/Data/Model/Types.h"

namespace WallpaperEngine::VideoPlayback::MPV {
class GLPlayer;
}

namespace WallpaperEngine::Render {
using namespace WallpaperEngine::Data::Assets;
class TextureProvider {
public:
    virtual ~TextureProvider () = default;

    [[nodiscard]] virtual GLuint getTextureID (uint32_t imageIndex) const = 0;
    [[nodiscard]] virtual uint32_t getTextureWidth (uint32_t imageIndex) const = 0;
    [[nodiscard]] virtual uint32_t getTextureHeight (uint32_t imageIndex) const = 0;
    [[nodiscard]] virtual uint32_t getRealWidth () const = 0;
    [[nodiscard]] virtual uint32_t getRealHeight () const = 0;
    [[nodiscard]] virtual TextureFormat getFormat () const = 0;
    [[nodiscard]] virtual uint32_t getFlags () const = 0;
    [[nodiscard]] virtual const std::vector<FrameSharedPtr>& getFrames () const = 0;
    [[nodiscard]] virtual const glm::vec4* getResolution () const = 0;
    [[nodiscard]] virtual bool isAnimated () const = 0;
    [[nodiscard]] virtual bool isReady () const = 0;
    [[nodiscard]] virtual uint64_t getContentVersion () const { return 0; }

    virtual void incrementUsageCount () const = 0;
    virtual void decrementUsageCount () const = 0;
    virtual void update () const = 0;
    [[nodiscard]] virtual VideoPlayback::MPV::GLPlayer* getPlayer () const { return nullptr; }
};
}