#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace WallpaperEngine::Audio {
// How Wallpaper Engine 2.9 places a sound on two speakers: SFML 3 on miniaudio 0.11, whose engine output is labelled
// side left / side right. Every sound goes through miniaudio's spatializer: the inverse distance gain (clamped to
// 0..1), then per speaker max ((dot (direction, speaker) + 1) / 2, 0.2) once the sound is more than 0.001 away from
// the listener. The file's channels reach the two speakers through miniaudio's rectangular channel mix first: mono is
// copied to both, front left / right (wav, ogg, flac) count half on the side speakers, mp3's side left / right
// (SFML's mp3 reader) count fully.

// the share of each channel of a two channel file on its speaker; 1 for mono
float layoutGain (int channels, bool sideStereo);

// what a file of more than two channels sends to the left and the right speaker, two rows of `channels` weights: front
// and back pairs count half, side pairs whole, the rest is dropped. A WAV file's own speaker positions are not looked
// at
std::vector<double> downmixMatrix (int channels, bool wav);

// gains of the left and right speaker for a sound at `position` (listener space, the listener looks down -z)
glm::vec2 spatialGains (const glm::vec3& position, float minDistance, float rolloff);

// miniaudio 0.11.22's spatializer gainer as WE 2.9 runs it (engine default smoothing 8 ms, volume is its master volume
// and applies at once). Every processing chunk calls ma_gainer_set_gains, which starts the ramp over from the gain the
// gainer thinks it reached; the processing ramps over the whole chunk, and its SSE2 two channel loop steps once per
// pair of frames, so the output only gets half way there and jumps at the next chunk. The very first set has no ramp
class SpatialGainer {
public:
    SpatialGainer () = default;
    explicit SpatialGainer (int sampleRate);

    // ma_gainer_set_gains (target), then the start of ma_gainer_process_pcm_frames over `frames` frames
    void begin (glm::vec2 target, float master, int frames);
    [[nodiscard]] glm::vec2 next ();

private:
    uint32_t m_smooth = 384;
    std::array<float, 2> m_old { 1.0f, 1.0f };
    std::array<float, 2> m_new { 1.0f, 1.0f };
    uint32_t m_time = UINT32_MAX;

    bool m_interpolating = false;
    int m_frames = 0;
    int m_index = 0;
    glm::vec2 m_flat { 0.0f };
    glm::vec2 m_first { 0.0f };
    glm::vec2 m_even { 0.0f };
    glm::vec2 m_odd { 0.0f };
    glm::vec2 m_delta { 0.0f };
};
}
