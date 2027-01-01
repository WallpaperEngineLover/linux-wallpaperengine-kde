#pragma once

#include "MemoryStreamProtocol.h"
#include "WallpaperEngine/Render/RenderContext.h"
#include "WallpaperEngine/VideoPlayback/VideoSegment.h"

#include <GL/glew.h>
#include <chrono>
#include <mpv/client.h>
#include <mpv/render.h>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace WallpaperEngine::VideoPlayback::MPV {
class GLPlayer : public Helpers::ContextAware {
    friend struct MemoryStreamProtocol;

public:
    GLPlayer (
	RenderContext& context, GLuint outputTexture, const std::filesystem::path& file, int64_t baseWidth,
	int64_t baseHeight, GLuint fbo = GL_NONE
    );
    GLPlayer (
	RenderContext& context, GLuint outputTexture, MemoryStreamProtocolUniquePtr stream, int64_t baseWidth,
	int64_t baseHeight, GLuint fbo = GL_NONE
    );
    ~GLPlayer () override;

    void incrementUsageCount ();
    void decrementUsageCount ();

    /** For videos that are only ever a texture. Must be called before playback starts */
    void disableAudio ();
    /**
     * Decodes into a half float texture as linear light with BT.2020 primaries (1.0 = reference white) and no
     * tone mapping, so HDR videos keep their highlights for an HDR output. Must be called before playback starts
     */
    void setLinearOutput ();
    void setMuted ();
    void clearMuted ();
    void setVolume (double volume);
    void setSpeed (double speed);
    void setPaused ();
    void clearPaused ();
    void setLoop (bool loop);
    void setSegments (const VideoSegments& segments);
    void seek (double seconds);
    [[nodiscard]] bool hasEnded () const { return this->m_ended; }
    /** mpv could not open or decode the file, no frame and no end will come */
    [[nodiscard]] bool hasFailed () const { return this->m_failed; }
    /** a decoded frame was there to draw, what is drawn before it is black */
    [[nodiscard]] bool hasFrame () const { return this->m_hasFrame; }
    [[nodiscard]] bool isPaused () const { return this->m_paused; }
    [[nodiscard]] bool isLooping () const { return this->m_loop; }
    double getDuration () const;

    void render () const;
    void requestRedraw () const { this->m_needsRedraw = true; }
    /** several outputs drive this player: a call that finds no new frame must not draw again, nor wait for one */
    void setRenderOnlyNew (bool value) { this->m_renderOnlyNew = value; }
    /** The texture was bound for a draw this frame, keeps playback running (WE's transfer on bind) */
    void markUsed () const;
    /** Paused like a texture that went unused, until the next markUsed */
    void setIdle () const;
    /**
     * Once per scene frame, like the counter WE bumps. A video whose texture went
     * unused for 30 of them is paused until it's drawn again
     */
    static void advanceFrame ();
    static void setGlobalPause (bool paused);

    int getWidth () const;
    int getHeight () const;

    double getPlaybackPosition () const { return this->m_position; }

    /** Comma separated backend names only, so no other mpv option gets injected */
    static bool isValidHwdec (const std::string& value);
    static void setHwdecForAll (const std::string& value);

    static double s_statsMillis;

private:
    void prepareGL ();
    void adoptFramebuffer (GLuint fbo);
    void allocateOutputTexture () const;
    void clearTexture () const;
    /** mpv keeps seeking back to an A past the end, so those parts are dropped once the length is known */
    bool dropSegmentsPastEnd () const;
    void observePosition () const;
    void applyLoopPoints () const;
    std::optional<double> skipTarget (double position) const;
    void init ();
    /** seeks to this scene frame's video time and waits for mpv's frame, the flags mpv_render_context_update gave
     * meanwhile */
    uint64_t stepToFrame () const;
    bool frameWanted (uint64_t updateFlags) const;
    /** false while mpv only has redraws of nothing, which are taken from it without being drawn */
    bool firstFrameReady () const;
    void drawQueuedFrames (mpv_render_param* params) const;
    /** the frame mpv would draw next is a decoded one and no redraw of the last */
    [[nodiscard]] bool newFrameQueued () const;
    bool pumpEvents (double timeout) const;
    void onPropertyChange (const mpv_event& event) const;
    void onTimePosition (const mpv_event_property& property) const;
    void onFileLoaded () const;
    void applyPause () const;
    void retryAudio () const;
    void play ();
    void setSource (MemoryStreamProtocolUniquePtr source);
    void setSource (const std::filesystem::path& file);
    void stop ();

protected:
    void applyDisplaySize () const;
    bool m_doWeOwnFramebuffer {};
    GLuint m_outputTexture;
    GLuint m_fbo = GL_NONE;
    mutable int64_t m_width;
    mutable int64_t m_height;
    mpv_handle* m_handle = nullptr;
    mpv_render_context* m_renderContext = nullptr;
    double m_volume = 0.0f;
    double m_speed = 1.0;
    bool m_muted = false;
    bool m_paused = false;
    mutable bool m_enginePaused = false;
    mutable uint64_t m_lastUsedFrame = 0;
    mutable bool m_idle = false;
    mutable double m_position = 0.0;
    mutable int64_t m_displayWidth = 0;
    mutable int64_t m_displayHeight = 0;
    bool m_loop = true;
    bool m_audio = true;
    bool m_linearOutput = false;
    bool m_renderOnlyNew = false;
    mutable bool m_needsRedraw = true;
    mutable bool m_fileLoaded = false;
    /** mpv drew a decoded frame since init, before that its redraws are an empty black picture */
    mutable bool m_hasFrame = false;
    mutable bool m_ended = false;
    mutable bool m_failed = false;
    mutable bool m_audioOpen = false;
    mutable int64_t m_audioTrack = 1;
    mutable std::chrono::steady_clock::time_point m_nextAudioTry {};
    mutable std::chrono::seconds m_audioRetryDelay { 2 };
    mutable std::optional<double> m_pendingSeek;
    mutable VideoSegments m_segments;
    mutable bool m_skipping = false;
    uint64_t m_stepOrigin = 0;
    mutable double m_steppedTo = -1.0;
    mutable int m_stepCount = 0;
    mutable int m_stalledSteps = 0;
    mutable double m_frameDuration = 0.0;
    mutable std::chrono::steady_clock::time_point m_lastSharedFrame {};
    std::optional<std::filesystem::path> m_file;
    std::optional<MemoryStreamProtocolUniquePtr> m_stream;
    uint32_t m_usageCount = 0;

    static std::unordered_map<std::filesystem::path, GLPlayer*> s_activePlayers;
    static std::unordered_set<GLPlayer*> s_players;
    static uint64_t s_frame;
    static bool s_globalPause;
};

using GLPlayerUniquePtr = std::unique_ptr<GLPlayer>;
using GLPlayerSharedPtr = std::shared_ptr<GLPlayer>;
};
