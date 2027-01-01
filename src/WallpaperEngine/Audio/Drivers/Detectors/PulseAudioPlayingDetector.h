#pragma once

#include "AudioPlayingDetector.h"
#include <chrono>
#include <pulse/pulseaudio.h>

namespace WallpaperEngine::Audio::Drivers::Detectors {
class PulseAudioPlayingDetector final : public AudioPlayingDetector {
public:
    explicit PulseAudioPlayingDetector (
	Application::ApplicationContext& appContext, const Render::Drivers::Detectors::FullScreenDetector&
    );
    ~PulseAudioPlayingDetector () override;

    void update () override;
    void markPlaying ();
    void markDirty ();
    void finishQuery ();

private:
    void connect (pa_context_flags_t flags);
    void disconnect ();

    pa_mainloop* m_mainloop = nullptr;
    pa_mainloop_api* m_mainloopApi = nullptr;
    pa_context* m_context = nullptr;
    bool m_found = false;
    bool m_dirty = true;
    bool m_querying = false;
    std::chrono::steady_clock::time_point m_retryAt {};
};
}
