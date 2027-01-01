#pragma once

#include "WallpaperEngine/Audio/AudioStream.h"
#include "WallpaperEngine/Led/VideoFeed.h"
#include "WallpaperEngine/Render/CWallpaper.h"
#include "WallpaperEngine/VideoPlayback/MPV/GLPlayer.h"

#include <chrono>
#include <filesystem>
#include <unordered_map>
#include <vector>

namespace WallpaperEngine::Render::Wallpapers {
using namespace WallpaperEngine::VideoPlayback::MPV;

class CVideo final : public CWallpaper {
public:
    CVideo (
	const Wallpaper& wallpaper, RenderContext& context, AudioContext& audioContext,
	const WallpaperState::TextureUVsScaling& scalingMode, const uint32_t& clampMode
    );

    ~CVideo () override;

    const Data::Model::Video& getVideo () const;

    [[nodiscard]] int getWidth () const override;
    [[nodiscard]] int getHeight () const override;

    void setPause (bool newState) override;

    // 0-100 like GLPlayer, live
    void setVolume (double volume);

    void setSpeed (double speed);
    void applyPlaybackSettings () override;

    /** a playlist with videosequence plays its videos to the end instead of looping them */
    void setLoop (bool loop);
    [[nodiscard]] bool hasEnded () const;
    [[nodiscard]] bool hasFailed () const;
    /** the first decoded frame is there, or none will come: the picture before it is black */
    [[nodiscard]] bool hasContent () const override;

    void setSegments (const VideoPlayback::VideoSegments& segments);

    void seek (double seconds);

    static std::optional<double> parseTime (const std::string& value);
    static std::optional<VideoPlayback::VideoSegments> parseSegments (const std::string& value);
    static VideoPlayback::VideoSegments normalizeSegments (VideoPlayback::VideoSegments segments);

    /** ambientVolume is ignored - video wallpapers always use --volume, only muted matters here */
    void setAudioPolicy (bool muted, std::optional<int> ambientVolume) override;
    void setAudioHushed (bool hushed) override;

    /** WE 2.8 plays videos in its scene renderer, --hdr has no WE counterpart */
    [[nodiscard]] bool drawsImageAdjustments () const override { return !this->m_hdr; }

protected:
    void renderFrame (const glm::ivec4& viewport) override;

    friend class CWallpaper;

private:
    void updateMuteState ();
    CVideo& root () { return this->m_source != nullptr ? *this->m_source : *this; }
    [[nodiscard]] const CVideo& root () const { return this->m_source != nullptr ? *this->m_source : *this; }
    void drivePlayer ();
    void unshare ();
    void createPlayer ();
    void applyPause ();
    void reconcileSharers ();
    void copyFromSource ();
    void feedLeds ();

    GLPlayerUniquePtr m_player;
    std::chrono::steady_clock::time_point m_created = std::chrono::steady_clock::now ();
    Led::VideoFeed m_ledFeed;
    std::filesystem::path m_path;
    CVideo* m_source = nullptr;
    std::vector<CVideo*> m_sharers;
    bool m_loop = true;
    bool m_wantsPause = false;
    VideoPlayback::VideoSegments m_segments;

    static std::unordered_map<std::filesystem::path, CVideo*> s_sources;

    bool m_hdr = false;
    bool m_muted = false;
    bool m_forceMuted = false;
    bool m_hushed = false;
};
}
