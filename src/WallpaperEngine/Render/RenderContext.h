#pragma once

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <vector>

#include "TextureCache.h"
#include "WallpaperEngine/Application/WallpaperApplication.h"
#include "WallpaperEngine/Input/InputContext.h"
#include "WallpaperEngine/Input/MouseInput.h"
#include "WallpaperEngine/Render/Drivers/Output/Output.h"
#include "WallpaperEngine/Render/Drivers/Output/OutputViewport.h"
#include "WallpaperEngine/Render/Drivers/VideoDriver.h"

namespace WallpaperEngine {
namespace Application {
    class WallpaperApplication;
}
namespace Media {
    class MediaSource;
}

namespace Render {
    namespace Drivers {
	class VideoDriver;

	namespace Output {
	    class Output;
	    class OutputViewport;
	}
    }

    class CWallpaper;
    class TextureCache;

    class RenderContext {
    public:
	RenderContext (Drivers::VideoDriver& driver, WallpaperApplication& app, Media::MediaSource& mediaSource);

	void render (Drivers::Output::OutputViewport* viewport);
	void setWallpaper (
	    const std::string& display, std::shared_ptr<CWallpaper> wallpaper, bool holdPrevious = false,
	    bool animate = false
	);
	void overrideTransition (const std::string& display, const std::string& transition, int milliseconds);
	void setPause (bool newState);
	/** Nothing draws the wallpaper of an unplugged monitor, it would play its sound and decode its video on */
	void holdUnplugged ();
	[[nodiscard]] bool isUnplugged (const std::shared_ptr<CWallpaper>& wallpaper) const;
	[[nodiscard]] bool settled () const;
	[[nodiscard]] bool inTransition () const;
	// a newly set wallpaper plays for a few seconds of settled frames before a user pause holds it: a transition
	// or a page still loading would otherwise stay on screen half done
	[[nodiscard]] bool playingIn () const { return this->m_playInLeft > 0.0f; }
	void countPlayIn (float delta);
	void endPlayIn () { this->m_playInLeft = 0.0f; }
	void pruneTextures () const;
	void beginTexturePrefetch (
	    const Data::Model::Project& project,
	    std::function<void (const std::function<bool (std::vector<std::string>)>& found)> names
	) const;
	void endTexturePrefetch () const;
	void queueBackgroundTask (std::function<void ()> task) const;
	[[nodiscard]] Input::InputContext& getInputContext () const;
	[[nodiscard]] const WallpaperApplication& getApp () const;
	[[nodiscard]] const Drivers::VideoDriver& getDriver () const;
	[[nodiscard]] const Drivers::Output::Output& getOutput () const;
	[[nodiscard]] std::shared_ptr<const TextureProvider>
	resolveTexture (const std::string& name, const Data::Model::Project& project) const;
	/** The project's scene renders at half or quarter resolution: its textures load one level smaller (scale 2) */
	void setTextureReduction (const Data::Model::Project& project, int scale) const;
	[[nodiscard]] std::string iconTextureName (const std::filesystem::path& icon) const;
	[[nodiscard]] std::shared_ptr<const TextureProvider>
	findLoadedTexture (const std::string& name, const Data::Model::Project& project) const;
	[[nodiscard]] const std::map<std::string, std::shared_ptr<CWallpaper>>& getWallpapers () const;
	[[nodiscard]] Media::MediaSource& getMediaSource () const;
	[[nodiscard]] std::optional<glm::ivec4> getSlotRect (const std::string& slot) const;

    private:
	void renderWithStats (Drivers::Output::OutputViewport* viewport);
	void beginProfiledFrame ();
	void drawWallpapers (Drivers::Output::OutputViewport& viewport);
	void drawSplitScreen (
	    Drivers::Output::OutputViewport& viewport, const Application::ApplicationContext::SplitScreen& split
	);
	void holdFrame (const std::string& display, bool animate);
	void releaseHeldFrame (const std::string& display);
	void drawHeldFrame (const std::string& display, const glm::ivec4& rect, const CWallpaper& wallpaper);

	struct DrawTarget {
	    Drivers::Output::OutputViewport* viewport = nullptr;
	    glm::ivec4 rect {};
	};

	[[nodiscard]] std::optional<DrawTarget> findDrawTarget (const std::string& display) const;

	struct HeldFrame {
	    GLuint framebuffer = GL_NONE;
	    GLuint texture = GL_NONE;
	    glm::ivec4 viewport {};
	    bool animate = false;
	    std::string transition = {};
	    int transitionMs = 0;
	    /** g_RealTime of the first frame the new wallpaper had content, negative before that */
	    double transitionStart = -1.0;
	};
	static bool allocateHeldFrame (HeldFrame& held);
	void drawTransition (const HeldFrame& held, const glm::ivec4& rect, float progress);
	bool ensureTransitionProgram ();

	struct WeTransitionState {
	    int effect = 0;
	    float hash = 0.0f;
	    float hash2 = 0.0f;
	    bool mipmapped = false;
	    bool sampled = false;
	    GLuint mesh = GL_NONE;
	    GLsizei meshVertices = 0;
	    GLuint shardColor = GL_NONE;
	    GLuint shardDepth = GL_NONE;
	    glm::ivec2 shardSize {};
	    GLuint vao = GL_NONE;
	    GLuint framebuffer = GL_NONE;
	    bool framebufferAttached = false;
	};
	bool drawWeTransition (
	    const std::string& display, const HeldFrame& held, const glm::ivec4& rect, float progress, int effect
	);
	void releaseWeTransition (const std::string& display);
	WeTransitionState& weTransitionState (const std::string& display, int effect, float aspect);
	void prepareOldFrame (const HeldFrame& held, int effect, WeTransitionState& transition) const;
	void bindWeDestination (const glm::ivec4& rect);
	static bool prepareShardTarget (WeTransitionState& transition, const glm::ivec4& rect);
	struct WeProgram;
	void drawWeGeometry (
	    const WeProgram& program, WeTransitionState& transition, int effect, float progress, float aspect,
	    const glm::ivec4& rect
	);
	bool compositeShards (const WeTransitionState& transition, const glm::ivec4& rect);
	struct WeProgram {
	    GLuint id = GL_NONE;
	    GLint old = -1;
	    GLint noise = -1;
	    GLint clouds = -1;
	    GLint progress = -1;
	    GLint hash = -1;
	    GLint hash2 = -1;
	    GLint random = -1;
	    GLint aspectRatio = -1;
	    GLint width = -1;
	    GLint height = -1;
	    GLint viewProjection = -1;
	};
	const WeProgram& ensureWeProgram (int effect);
	bool ensureWeTextures ();
	int weRand ();

	Drivers::VideoDriver& m_driver;
	std::map<std::string, std::shared_ptr<CWallpaper>> m_wallpapers = {};
	// weak: a wallpaper refers to its project, which goes right after it
	std::set<std::weak_ptr<CWallpaper>, std::owner_less<>> m_unplugged = {};
	WallpaperApplication& m_app;
	Media::MediaSource& m_mediaSource;
	std::unique_ptr<TextureCache> m_textureCache = nullptr;
	std::map<std::string, HeldFrame> m_heldFrames = {};
	float m_playInLeft = 0.0f;
	std::map<std::string, glm::ivec4> m_slotRects = {};
	GLuint m_transitionProgram = GL_NONE;
	bool m_transitionProgramFailed = false;
	std::map<std::string, WeTransitionState> m_weTransitions = {};
	std::map<int, WeProgram> m_wePrograms = {};
	GLuint m_weCompositeProgram = GL_NONE;
	GLint m_weCompositeShards = -1;
	GLint m_weCompositeOffset = -1;
	GLuint m_weNoise = GL_NONE;
	GLuint m_weClouds = GL_NONE;
	bool m_weTexturesTried = false;
	std::mt19937 m_weRandom { std::random_device {}() };
    };
}
}
