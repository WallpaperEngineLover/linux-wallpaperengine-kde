#pragma once

#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <array>
#include <filesystem>
#include <limits>
#include <optional>

#include "WallpaperEngine/Audio/AudioContext.h"
#include "WallpaperEngine/Input/MouseInput.h"

#include "WallpaperEngine/Render/CFBO.h"
#include "WallpaperEngine/Render/Helpers/ContextAware.h"
#include "WallpaperEngine/Render/RenderContext.h"

#include "WallpaperEngine/Data/Model/ImageAdjustments.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Media/MediaSource.h"

#include "FBOProvider.h"
#include "OutputWrap.h"
#include "SoundStart.h"
#include "WallpaperState.h"

namespace WallpaperEngine::Application {
class WallpaperApplication;
}

namespace WallpaperEngine::Render {
class FrameMaterial;

namespace Helpers {
    class ContextAware;
}

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Audio;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::FileSystem;

class CWallpaper : public Helpers::ContextAware, public FBOProvider, public TypeCaster {
    friend class WallpaperEngine::Application::WallpaperApplication;

public:
    struct SpanInfo {
	std::vector<std::string> screens;
	glm::ivec4 totalBounds;
	double scale = 1.0;
    };

    ~CWallpaper () override;

    void render (
	const glm::ivec4& viewport, bool vflip, const glm::ivec2& globalPosition = { 0, 0 },
	const glm::ivec2& logicalSize = { 0, 0 }
    );

    void present (
	const glm::ivec4& viewport, const glm::ivec2& globalPosition = { 0, 0 },
	const glm::ivec2& logicalSize = { 0, 0 }
    );

    [[nodiscard]] virtual bool hasContent () const { return true; }
    [[nodiscard]] bool wasDrawn () const { return this->m_lastRenderedFrame != UINT32_MAX; }

    virtual void setPause (bool newState);
    /** Built ahead by prepare= and not on screen: nothing it plays may move on until it's shown */
    virtual void setStaged (bool staged) { this->setPause (staged); }

    virtual void setAudioPolicy (bool muted, std::optional<int> ambientVolume);

    virtual void setAudioHushed (bool hushed);
    virtual void applyPlaybackSettings () { }

    [[nodiscard]] const AssetLocator& getAssetLocator () const;
    AudioContext& getAudioContext () const;
    [[nodiscard]] const WallpaperState& getState () const;

    void setScalingMode (WallpaperState::TextureUVsScaling mode);

    void setZoom (float zoom);

    void setOffset (float offsetX, float offsetY);
    [[nodiscard]] glm::vec4 getCornerColor () const {
	return this->m_cornerColor ? *this->m_cornerColor : this->defaultCornerColor ();
    }
    [[nodiscard]] OutputWrap getOutputWrap () const { return outputWrapOf (this->m_state.getClampingMode ()); }
    // the corner colour rounded to bytes, as the CPU paths fill with it
    [[nodiscard]] std::array<uint8_t, 3> getCornerColorBytes () const;
    void setAlignment (const WallpaperState::Alignment& alignment);

    void setCornerColor (const std::optional<glm::vec4>& color);

    void setImageAdjustments (const ImageAdjustments& adjustments);
    [[nodiscard]] const ImageAdjustments& getImageAdjustments () const { return this->m_imageAdjustments; }
    [[nodiscard]] bool isFlippedHorizontally () const { return this->m_flipHorizontal; }
    [[nodiscard]] bool hasImageAdjustments () const;
    void setOutputHDR (bool hdr, const glm::vec2& luminance = glm::vec2 (0.0f)) {
	this->m_outputHDR = hdr;
	this->m_outputLuminance = luminance;
    }
    [[nodiscard]] bool isOutputHDR () const { return this->m_outputHDR; }
    [[nodiscard]] const glm::vec2& getOutputLuminance () const { return this->m_outputLuminance; }
    [[nodiscard]] GLuint renderAdjustedFramebuffer ();

    [[nodiscard]] virtual GLuint getWallpaperFramebuffer () const;
    [[nodiscard]] virtual GLuint getWallpaperTexture () const;
    [[nodiscard]] std::shared_ptr<const CFBO> findFBO (const std::string& name) const;
    [[nodiscard]] std::shared_ptr<const CFBO> getFBO () const;

    void updateUVs (const glm::ivec4& viewport, bool vflip);
    void setDestinationFramebuffer (GLuint framebuffer);
    void setSpanInfo (const SpanInfo& spanInfo);
    [[nodiscard]] const std::vector<std::string>& getSpanScreens () const;
    [[nodiscard]] bool acceptsLedFeed (bool kindEnabled) const;
    [[nodiscard]] glm::dvec2 cursorPosition () const;
    [[nodiscard]] Input::MouseClickStatus cursorLeftClick () const;
    [[nodiscard]] Input::MouseClickStatus cursorRightClick () const;
    void setPointerRegion (const std::optional<glm::ivec4>& region) { this->m_pointerRegion = region; }
    [[nodiscard]] bool pointerInRegion () const;
    [[nodiscard]] const glm::ivec4& cursorViewport () const { return this->m_cursorViewport; }

    [[nodiscard]] virtual int getWidth () const = 0;
    [[nodiscard]] virtual int getHeight () const = 0;
    [[nodiscard]] virtual int getCanvasWidth () const { return this->getWidth (); }
    [[nodiscard]] virtual int getCanvasHeight () const { return this->getHeight (); }
    /** 0 when any size fits (web pages); sizes split slots */
    [[nodiscard]] virtual float getAspectRatio () const {
	return this->getHeight () > 0 ? static_cast<float> (this->getWidth ()) / static_cast<float> (this->getHeight ())
				      : 0.0f;
    }
    [[nodiscard]] virtual bool rendersAtOutputSize () const { return false; }
    [[nodiscard]] virtual bool supersamples () const { return false; }
    // a frame drawn at output size is moved by the hotswap zoom and offset unless the wallpaper takes them itself
    [[nodiscard]] virtual bool zoomsOutputFrame () const { return true; }
    [[nodiscard]] virtual bool wantsPointerButtons () const { return false; }
    [[nodiscard]] glm::vec4 getOutputUVs () const;
    [[nodiscard]] int getFramebufferWidth () const;
    [[nodiscard]] int getFramebufferHeight () const;
    [[nodiscard]] const glm::ivec2& getScreenSize () const { return this->m_screenSize; }
    void setStorageScreen (std::string screen) { this->m_storageScreen = std::move (screen); }
    [[nodiscard]] const std::string& getStorageScreen () const { return this->m_storageScreen; }
    [[nodiscard]] const std::filesystem::path& getSceneFile () const;
    [[nodiscard]] int getSupersampling () const { return this->m_supersampling; }

    static std::unique_ptr<CWallpaper> fromWallpaper (
	const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
	const std::filesystem::path& resolvedBackgroundPath, const WallpaperState::TextureUVsScaling& scalingMode,
	const uint32_t& clampMode, const glm::ivec2& maxRenderSize, const SoundStart& sounds
    );

protected:
    [[nodiscard]] virtual glm::vec4 defaultCornerColor () const { return { 0.0f, 0.0f, 0.0f, 1.0f }; }
    CWallpaper (
	const Wallpaper& wallpaperData, RenderContext& context, AudioContext& audioContext,
	const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
    );

    virtual void renderFrame (const glm::ivec4& viewport) = 0;

    void setupFramebuffers (bool depth = false, TextureFormat format = TextureFormat_ARGB8888);
    /** The framebuffer holds linear light with BT.2020 primaries, 1.0 being reference white (HDR video) */
    void setLinearInput (bool linear) { this->m_linearInput = linear; }
    /** FP16 scRGB like WE's HDR swapchain, clipped and sRGB encoded on SDR outputs */
    void setScRGBInput (bool scRGB) { this->m_scRGBInput = scRGB; }
    [[nodiscard]] virtual bool drawsImageAdjustments () const { return false; }
    /** RGBA8 or RGBA16F like WE's swapchain */
    void prepareBackBuffer (const glm::ivec2& size, GLenum format);
    /** ccsimple.json color options and image filter */
    void renderImageAdjustments (const glm::ivec2& size, GLenum format);

    struct BackBuffer {
	GLuint texture = GL_NONE;
	GLuint framebuffer = GL_NONE;
	glm::ivec2 size {};
	GLenum format = GL_NONE;
    };
    BackBuffer m_backBuffer;
    bool m_presentBackBuffer = false;
    /** WE's COL combo */

    const Wallpaper& m_wallpaperData;

    [[nodiscard]] const Wallpaper& getWallpaperData () const;

    std::shared_ptr<const CFBO> m_sceneFBO = nullptr;

    GLuint m_vaoBuffer = GL_NONE;

private:
    GLuint m_texCoordBuffer = GL_NONE;
    GLuint m_positionBuffer = GL_NONE;
    GLuint m_shader = GL_NONE;
    GLint g_Texture0 = GL_NONE;
    GLint g_Texture1 = GL_NONE;
    GLint g_Params = GL_NONE;
    GLint g_LutParams = GL_NONE;
    GLint u_ColorEnabled = GL_NONE;
    GLint u_LutEnabled = GL_NONE;
    GLint a_Position = GL_NONE;
    GLint a_TexCoord = GL_NONE;
    GLuint m_destFramebuffer = GL_NONE;
    void setupShaders ();
    float m_uploadedUstart = std::numeric_limits<float>::quiet_NaN ();
    float m_uploadedUend = std::numeric_limits<float>::quiet_NaN ();
    float m_uploadedVstart = std::numeric_limits<float>::quiet_NaN ();
    float m_uploadedVend = std::numeric_limits<float>::quiet_NaN ();
    std::map<std::string, std::shared_ptr<const CFBO>> m_fbos = {};
    AudioContext& m_audioContext;
    WallpaperState m_state;
    std::optional<glm::vec4> m_cornerColor;
    glm::vec4 m_colorParams = { 1.0f, 1.0f, 1.0f, 0.0f };
    ImageAdjustments m_imageAdjustments;
    bool m_colorEnabled = false;
    float m_lutStrength = 0.0f;
    std::string m_lutName;
    GLuint m_lutTexture = GL_NONE;
    std::unique_ptr<FrameMaterial> m_imageAdjustmentsMaterial;
    std::pair<bool, bool> m_imageAdjustmentsCombos { false, false };
    GLuint m_outputSampler = GL_NONE;
    std::unique_ptr<CFBO> m_adjustedFBO;
    bool m_flipHorizontal = false;
    bool m_outputHDR = false;
    glm::vec2 m_outputLuminance = glm::vec2 (0.0f);
    bool m_linearInput = false;
    bool m_scRGBInput = false;
    GLint u_InputLinear = GL_NONE;
    GLint u_InputScRGB = GL_NONE;
    GLint u_OutputPQ = GL_NONE;
    GLint u_Supersample = GL_NONE;
    void loadLut (const std::string& name);
    void drawOutputQuad (int supersample);
    [[nodiscard]] int supersamplingFor (const glm::ivec2& outputSize);
    int m_supersampling = 1;
    int m_supersamplingLogged = 0;
    std::optional<SpanInfo> m_spanInfo = std::nullopt;
    /** the cursor in the group's buffer pixels, y up */
    glm::dvec2 m_spanCursor = { 0, 0 };
    void updateSpanBounds ();
    void updateSpanCursor (const glm::ivec4& viewport, const glm::ivec2& globalPosition, const glm::ivec2& logicalSize);
    uint32_t m_lastRenderedFrame = UINT32_MAX;
    glm::ivec2 m_screenSize = { 0, 0 };
    std::string m_storageScreen;
    std::optional<glm::ivec4> m_pointerRegion = std::nullopt;
    glm::ivec4 m_cursorViewport = { 0, 0, 0, 0 };
    /** Set when rects count y from the top (X11) but the cursor from the bottom */
    std::optional<int> m_cursorMirrorHeight = std::nullopt;
    [[nodiscard]] glm::ivec4 toCursorSpace (const glm::ivec4& rect) const;
    struct PointerPress {
	bool held = false;
	bool owned = false;
    };
    [[nodiscard]] Input::MouseClickStatus regionButton (Input::MouseClickStatus status, PointerPress& press) const;
    mutable PointerPress m_leftPress;
    mutable PointerPress m_rightPress;
};
}
