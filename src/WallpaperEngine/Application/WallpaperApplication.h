#pragma once

#include <atomic>
#include <chrono>
#include <future>
#include <random>

#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Application/FramePacer.h"
#include "WallpaperEngine/Assets/AssetLocator.h"

#include "WallpaperEngine/Render/CWallpaper.h"
#include "WallpaperEngine/Render/Drivers/Detectors/FullScreenDetector.h"
#include "WallpaperEngine/Render/Drivers/GLFWOpenGLDriver.h"
#include "WallpaperEngine/Render/Drivers/Output/GLFWWindowOutput.h"
#include "WallpaperEngine/Render/FrameDmabufExporter.h"
#include "WallpaperEngine/Render/FrameMailbox.h"
#include "WallpaperEngine/Render/RenderContext.h"
#include "WallpaperEngine/Render/SoundStart.h"

#include "WallpaperEngine/Audio/AudioInput.h"
#include "WallpaperEngine/Audio/Drivers/SDLAudioDriver.h"

#include "WallpaperEngine/Input/InputContext.h"
#include "WallpaperEngine/WebBrowser/WebBrowserContext.h"

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Types.h"
#include "WallpaperEngine/Desktop/PowerMonitor.h"
#include "WallpaperEngine/Desktop/SessionMonitor.h"
#include "WallpaperEngine/Media/MediaSource.h"

#include <set>
#include <thread>

namespace WallpaperEngine::Render {
class CWallpaper;
}

namespace WallpaperEngine::Application {
struct HotswapRequest;

using namespace WallpaperEngine::Assets;
using namespace WallpaperEngine::Data::Model;
class WallpaperApplication {
public:
    explicit WallpaperApplication (ApplicationContext& context);

    void setup ();
    void render ();
    static void cleanup ();
    void show ();
    void signal (int signal);

    void runWebHost ();

    [[nodiscard]] const std::map<std::string, ProjectUniquePtr>& getBackgrounds () const;
    [[nodiscard]] bool isProjectLoaded (uint64_t projectId) const;
    [[nodiscard]] ApplicationContext& getContext () const;
    void update (Render::Drivers::Output::OutputViewport* viewport);
    [[nodiscard]] const WallpaperEngine::Render::Drivers::Output::Output& getOutput () const;

    void setDestinationFramebuffer (GLuint framebuffer);

    [[nodiscard]] GLuint getDestinationFramebuffer () const;

private:
    using HotswapTarget = std::optional<std::string>;
    static constexpr float SHOW_WHILE_PAUSED_SECONDS = 10.0f;

    struct ProjectSource {
	AssetLocatorUniquePtr container;
	WallpaperEngine::Data::JSON::JSON json;
	std::optional<WallpaperEngine::Data::JSON::JSON> preset;
	std::filesystem::path directory;
    };

    AssetLocatorUniquePtr setupAssetLocator (const std::string& bg, const std::filesystem::path& overlay = {}) const;
    ProjectSource openProjectSource (const std::string& path) const;
    static void applyPreset (
	Project& project, const WallpaperEngine::Data::JSON::JSON& preset, const std::filesystem::path& presetDir,
	bool confineFiles = true
    );
    void initializeSubsystems ();
    void loadBackgrounds ();
    [[nodiscard]] ProjectUniquePtr
    loadBackground (const std::string& bg, const WallpaperEngine::Data::JSON::JSON* userPreset = nullptr);
    void armScreenshot ();
    [[nodiscard]] const WallpaperEngine::Data::JSON::JSON*
    playlistItemPreset (const std::string& screen, const std::filesystem::path& path) const;
    void setupPropertiesForProject (const Project& project) const;

    void listObjects () const;
    static void listObjectsForProject (const std::string& background, const Project& project);

    void listEffects () const;
    void listFonts () const;
    static void listFontsForProject (const std::string& background, const Project& project);
    static void listEffectsForProject (const std::string& background, const Project& project);

    static void setupAudioSensitivityForProject (const Project& project);

    void listAudioObjects () const;
    static void listAudioObjectsForProject (const std::string& background, const Project& project);

    static void setupSoundVolumeForProject (const Project& project);

    void setupBrowser ();
    void setupOutput ();
    void setupAudio ();
    void ensureAudioCapture (const Project& project);
    void applyOverrides (const std::string& background, Project& project);
    void prepareOutputs ();
    static void setupOpenGLDebugging ();
    void takeScreenshot (const std::filesystem::path& filename) const;
    bool exportFrameDmabuf () const;
    [[nodiscard]] bool updatePausedFrame ();
    [[nodiscard]] bool advanceFrame ();
    struct FrameClock {
	float fixedTimestep;
	float rawDelta;
    };
    FrameClock stepClocks ();
    void waitForSpriteSheets ();
    void limitFrameRate ();
    void logFramePace (std::chrono::steady_clock::time_point windowStart);
    void recordDemoFrame ();
    [[nodiscard]] bool enterPauseIfNeeded ();
    void stopWithDriver ();
    void takeScheduledScreenshot ();
    void writeScreenshotStats (const std::string& target);

    struct ActivePlaylist {
	ApplicationContext::PlaylistDefinition definition;
	std::vector<std::size_t> order;
	std::size_t orderIndex = 0;
	std::chrono::steady_clock::time_point nextSwitch;
	std::chrono::steady_clock::time_point lastUpdate;
	std::set<std::size_t> failedIndices;
	bool introPlaying = false;
	std::vector<float> scheduleEnds;
	std::optional<std::size_t> scheduledItem;
	std::optional<std::size_t> scheduleFailed;
	std::chrono::steady_clock::time_point scheduleRetry;
	std::chrono::steady_clock::time_point nextScheduleCheck;
	/** items that failed in a row since a video ended, and when to try again once that was all of them */
	std::size_t failedInARow = 0;
	std::chrono::steady_clock::time_point retryAfter;
	long dayNightMinute = -1;
	std::shared_future<std::optional<bool>> darkTheme;
    };

    void initializePlaylists ();
    void updatePlaylists ();
    void updateDayNightPlaylist (
	const std::string& screen, ActivePlaylist& playlist, const std::chrono::steady_clock::time_point& now
    );
    void checkHotswapRequest ();
    void checkPauseFile ();
    void setUserPause (bool paused, bool cutPlayIn);
    using Overrides = std::map<std::string, Data::Model::WallpaperOverrides>;
    [[nodiscard]] std::optional<std::filesystem::path> hotswapControlFile () const;
    [[nodiscard]] Data::Model::WallpaperOverrides& overridesOf (const std::string& background);
    [[nodiscard]] std::vector<std::string> reachedBackgrounds (const HotswapTarget& target) const;
    void restoreOverrides (const std::string& background, const Overrides& previous);
    void applyTransitionHotswap (const HotswapRequest& request);
    void applyPlaybackHotswap (const HotswapRequest& request);
    void applyLiveHotswapSettings (const HotswapRequest& request, const HotswapTarget& target);
    bool applySceneHotswapSettings (
	const HotswapRequest& request, const HotswapTarget& target, std::vector<std::string>& changedProperties
    );
    /** the backgrounds that could not be loaded and keep the wallpaper they had */
    std::vector<std::string> swapBackgrounds (const HotswapRequest& request, const HotswapTarget& target);
    bool advancePlaylist (
	const std::string& screen, ActivePlaylist& playlist, const std::chrono::steady_clock::time_point& now
    );
    static bool selectNextCandidate (ActivePlaylist& playlist, std::size_t& outOrderIndex);
    bool loadPlaylistItem (const std::string& screen, ActivePlaylist& playlist, std::size_t itemIndex);
    void updateScheduledPlaylist (
	const std::string& screen, ActivePlaylist& playlist, const std::chrono::steady_clock::time_point& now
    );
    bool preflightWallpaper (const std::string& path);
    std::vector<std::size_t> buildPlaylistOrder (const ApplicationContext::PlaylistDefinition& definition);
    /** no monitor at all (every one unplugged, or switched off where that takes the output away): nothing can load */
    [[nodiscard]] bool hasViewport () const;
    /** whether the monitor of a screen, a split slot or one of a span group is there */
    [[nodiscard]] bool hasViewport (const std::string& screen) const;
    bool makeAnyViewportCurrent () const;
    [[nodiscard]] WallpaperEngine::Render::CWallpaper* shownWallpaper (const std::string& screen) const;

    [[nodiscard]] WallpaperEngine::Audio::AudioInput audioInput () const;
    void applyAudioInputHotswap (
	const std::optional<std::string>& device, const std::optional<std::string>& volume,
	const std::optional<std::string>& threshold
    );
    void applyVolumeHotswap (int volume);
    std::optional<int> m_mutedVolume;
    void applyFpsHotswap (int fps);
    void applyWindowSizeHotswap (const std::string& value);
    void applyBatteryFpsHotswap (const std::string& value);
    void applyIdlePauseHotswap (const std::string& value);
    void applyLockPauseHotswap (bool enable);
    void updateSessionMonitor ();
    void updatePowerMonitor ();
    [[nodiscard]] int frameRateLimit () const;
    [[nodiscard]] uint32_t pauseReasons () const;
    void logPauseReasons (uint32_t reasons);

    void applyXrayHotswap (const std::string& value);

    void applyScalingHotswap (const HotswapTarget& target, const std::string& value);

    // `running`: the values are for the wallpaper on screen too, not only for the next one
    void applyZoomHotswap (const HotswapTarget& target, const std::string& value, bool running);

    void applyOffsetHotswap (const HotswapTarget& target, const std::string& value, bool running);
    void applyAlignmentHotswap (const HotswapTarget& target, const std::string& value);

    void applyParallaxHotswap (bool newState);

    void applyCornerColorHotswap (const HotswapTarget& target, const std::string& value, bool running);
    void applyImageAdjustmentsHotswap (const HotswapTarget& target, const ImageAdjustments& request, bool running);
    template <typename T, typename Update>
    void updateScreenSetting (
	const HotswapTarget& target, std::map<std::string, T>& screens, T& window,
	T ApplicationContext::SpanGroup::* spanField, Update update
    );
    template <typename Apply> void forEachTargetWallpaper (const HotswapTarget& target, Apply apply) const;

    void applySpeedHotswap (const std::string& value);

    void applyVideoSegmentsHotswap (
	const HotswapTarget& target, const std::optional<std::string>& start, const std::optional<std::string>& end,
	const std::optional<std::string>& segments, bool running
    );
    void applyVideoSeekHotswap (const HotswapTarget& target, const std::string& value);
    void applyHwdecHotswap (const std::string& value);

    void applyAudioScreenHotswap (const std::string& value);

    void applyAmbientVolumeHotswap (const std::string& value);

    void applySoundVolumeHotswap (
	const HotswapTarget& target, const std::map<std::string, std::string>& volumes, bool running
    );
    bool applyPropertiesLive (const HotswapTarget& target, const std::vector<std::string>& names);
    Overrides m_overrides;

    void applyAudioPolicy ();
    [[nodiscard]] bool screenMuted (const std::string& screen) const;
    [[nodiscard]] std::optional<int> ambientVolume () const;

    [[nodiscard]] std::string resolveScreenBackgroundPath (const std::string& screen) const;
    [[nodiscard]] std::string storageScreen (const std::string& screen) const;
    [[nodiscard]] float resolveScreenZoom (const std::string& screen) const;
    [[nodiscard]] glm::vec2 resolveScreenOffset (const std::string& screen) const;
    [[nodiscard]] WallpaperEngine::Render::WallpaperState::Alignment
    resolveScreenAlignment (const std::string& screen) const;
    [[nodiscard]] std::optional<glm::vec4> resolveScreenCornerColor (const std::string& screen) const;
    [[nodiscard]] WallpaperEngine::Render::WallpaperState::TextureUVsScaling
    resolveScreenScaling (const std::string& screen) const;
    [[nodiscard]] glm::ivec2 resolveScreenRenderSize (const std::string& screen) const;
    [[nodiscard]] const ApplicationContext::SpanGroup* findSpanGroup (const std::string& screen) const;
    [[nodiscard]] ApplicationContext::SpanGroup* findSpanGroup (const std::string& screen);
    void installWallpaper (
	const std::string& screen, const Project& project, const std::filesystem::path& path, bool holdPrevious,
	bool animate = false, std::shared_ptr<::WallpaperEngine::Render::CWallpaper> prebuilt = nullptr
    );
    [[nodiscard]] std::shared_ptr<::WallpaperEngine::Render::CWallpaper> buildScreenWallpaper (
	const std::string& screen, const Project& project, const std::filesystem::path& path,
	const ::WallpaperEngine::Render::SoundStart& sounds
    );
    void prepareBackgrounds (const HotswapTarget& target, const std::string& path);
    void runPendingPrepare ();
    [[nodiscard]] std::optional<std::filesystem::path> prepareReadyFile () const;
    void reportPrepare (bool built, const std::string& path);
    static void warmWallpaper (WallpaperEngine::Render::CWallpaper& wallpaper, const glm::ivec2& size);
    [[nodiscard]] std::optional<std::string> resolveHotswapScreen (const std::string& name) const;
    [[nodiscard]] bool hotswapReaches (const HotswapTarget& target, const std::string& screen) const;

    ApplicationContext& m_context;
    std::map<std::string, ProjectUniquePtr> m_backgrounds {};
    std::map<std::string, ActivePlaylist> m_activePlaylists {};

    std::unique_ptr<WallpaperEngine::Audio::Drivers::Detectors::AudioPlayingDetector> m_audioDetector = nullptr;
    std::unique_ptr<WallpaperEngine::Audio::AudioContext> m_audioContext = nullptr;
    std::unique_ptr<WallpaperEngine::Audio::Drivers::SDLAudioDriver> m_audioDriver = nullptr;
    std::unique_ptr<WallpaperEngine::Audio::Drivers::Recorders::PlaybackRecorder> m_audioRecorder = nullptr;
    // the driver goes last: the render context's upload threads hold GL contexts of its display
    std::unique_ptr<WallpaperEngine::Render::Drivers::VideoDriver> m_videoDriver = nullptr;
    std::unique_ptr<WallpaperEngine::Render::RenderContext> m_renderContext = nullptr;
    std::unique_ptr<WallpaperEngine::Render::Drivers::Detectors::FullScreenDetector> m_fullScreenDetector = nullptr;
    std::unique_ptr<WallpaperEngine::WebBrowser::WebBrowserContext> m_browserContext = nullptr;
    std::unique_ptr<WallpaperEngine::Media::MediaSource> m_mediaSource = nullptr;
    std::mt19937 m_playlistRng { std::random_device {}() };
    std::atomic<bool> m_hotswapRequested { false };
    // what a wallpaper's build reads and nothing changes afterwards: a prepared one built with others is not shown
    struct BuildInputs {
	bool expandCanvas = false;
	bool repairAssets = false;
	Data::Assets::TextureFlags clamp = {};
	glm::ivec2 renderSize {};

	bool operator== (const BuildInputs&) const = default;
    };
    [[nodiscard]] BuildInputs buildInputs (const std::string& screen) const;
    struct StagedBackground {
	std::string path;
	ProjectUniquePtr project;
	// declared after the project it refers to, so it is destroyed first
	std::shared_ptr<::WallpaperEngine::Render::CWallpaper> wallpaper;
	BuildInputs inputs;
    };
    [[nodiscard]] bool
    canShowStaged (const std::string& screen, const StagedBackground& staged, const HotswapRequest& request) const;
    std::map<std::string, StagedBackground> m_staged;
    std::vector<std::pair<HotswapTarget, std::string>> m_pendingPrepares;
    std::atomic<bool> m_pauseFileChanged { true };
    bool m_pauseFileRead = false;
    bool m_isPaused = false;
    bool m_inputSuspended = false;
    enum PauseReason : uint32_t {
	PauseWindows = 1,
	PauseBattery = 2,
	PauseIdle = 4,
	PauseLocked = 8,
	PauseDisplayOff = 16,
	PauseUser = 32,
    };
    uint32_t m_pauseReasons = 0;
    std::string m_pauseCauseLogged;
    // a paused engine draws on until what it just loaded is on screen: a held frame or a transition, a video or a page
    // without a picture yet would otherwise stay there for the whole pause
    bool m_showFrameWhilePaused = true;
    float m_showTimeLeft = SHOW_WHILE_PAUSED_SECONDS;
    std::unique_ptr<WallpaperEngine::Desktop::PowerMonitor> m_powerMonitor = nullptr;
    std::unique_ptr<WallpaperEngine::Desktop::SessionMonitor> m_sessionMonitor = nullptr;
    bool m_screenShotTaken = false;
    mutable std::jthread m_screenshotWriter;
    mutable std::shared_ptr<Render::FrameMailboxWriter> m_frameMailbox;
    mutable std::unique_ptr<Render::FrameDmabufExporter> m_dmabufExporter;

#if DEMOMODE
    struct {
	int width = 0;
	int height = 0;
	std::vector<uint8_t> pixels;
	bool initialized = false;
	int frame = 0;
    } m_demo;
#endif
    uint32_t m_nextFrameScreenshot = 0;
    uint32_t m_screenshotNumber = 0;
    uint32_t m_statsFrame = 0;
    std::chrono::steady_clock::time_point m_pauseStart {};
    FramePacer m_framePacer;
    std::chrono::steady_clock::time_point m_frameEnd = std::chrono::steady_clock::now ();
    GLuint m_destinationFramebuffer = 0;
};
}
