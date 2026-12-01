#pragma once

#include "GifAnimation.h"
#include "Helpers/ContextAware.h"
#include "TextureProvider.h"
#include "WallpaperEngine/Data/Assets/Texture.h"
#include "WallpaperEngine/VideoPlayback/MPV/GLPlayer.h"

#include <GL/glew.h>
#include <glm/vec4.hpp>
#include <memory>
#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>
#include <string>
#include <vector>

namespace WallpaperEngine::Render {
class RenderContext;
using namespace WallpaperEngine::Data::Assets;
using namespace WallpaperEngine::VideoPlayback::MPV;
class CTexture final : public TextureProvider, public Helpers::ContextAware {
public:
    explicit CTexture (RenderContext& context, TextureUniquePtr header);
    ~CTexture () override;

    [[nodiscard]] GLuint getTextureID (uint32_t imageIndex) const override;
    [[nodiscard]] uint32_t getTextureWidth (uint32_t imageIndex) const override;
    [[nodiscard]] uint32_t getTextureHeight (uint32_t imageIndex) const override;
    [[nodiscard]] uint32_t getRealWidth () const override;
    [[nodiscard]] uint32_t getRealHeight () const override;
    /** header image size over header texture size, what wallpaper64 puts at a layer quad's far corner
     *  (sub_1402091E0); a gif or sprite sheet atlas can be much wider than the header's texture size says */
    [[nodiscard]] glm::vec2 getHeaderUvScale () const;
    [[nodiscard]] TextureFormat getFormat () const override;
    [[nodiscard]] uint32_t getFlags () const override;
    [[nodiscard]] const glm::vec4* getResolution () const override;
    [[nodiscard]] const std::vector<FrameSharedPtr>& getFrames () const override;
    [[nodiscard]] bool isAnimated () const override;

    void incrementUsageCount () const override;
    void decrementUsageCount () const override;
    void update () const override;
    bool isReady () const override;
    [[nodiscard]] GLPlayer* getPlayer () const override { return this->m_player.get (); }
    void label (const std::string& name) const;
    bool repaint (TextureUniquePtr header);
    [[nodiscard]] uint64_t getContentVersion () const override { return this->m_contentVersion; }

    void publishUpload ();
    void acquireUpload ();

private:
    struct UploadFormat {
	GLint internalFormat;
	GLenum format;
	GLenum type;
	uint32_t bytesPerPixel;
	bool compressed;
    };

    [[nodiscard]] const Texture& getHeader () const;

    void setupResolution ();
    [[nodiscard]] UploadFormat uploadFormat () const;
    void setupOpenGLParameters (uint32_t textureID) const;
    void uploadImages (const UploadFormat& upload) const;
    void releaseMipmapData ();

    uint64_t m_contentVersion = 0;
    TextureUniquePtr m_header;
    GLuint* m_textureID = nullptr;
    GLsync m_uploadFence = nullptr;
    glm::vec4 m_resolution {};
    GLPlayerUniquePtr m_player;
    std::unique_ptr<GifAnimation> m_gif;
    /** g_Time of the last GIF step, a texture shared by several layers steps once per frame */
    mutable float m_gifTime = 0.0f;
};
}