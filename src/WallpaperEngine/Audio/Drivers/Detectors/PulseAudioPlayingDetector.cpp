#include "PulseAudioPlayingDetector.h"
#include "WallpaperEngine/Audio/Drivers/PulseProcessVolume.h"
#include "WallpaperEngine/Logging/Log.h"

#include <unistd.h>

namespace WallpaperEngine::Audio::Drivers::Detectors {
constexpr auto RETRY_DELAY = std::chrono::seconds (2);
constexpr auto START_WAIT = std::chrono::seconds (2);
constexpr int MAX_ITERATIONS = 64;

static void sinkInputInfoCallback (pa_context* context, const pa_sink_input_info* info, int eol, void* userdata) {
    auto* detector = static_cast<PulseAudioPlayingDetector*> (userdata);

    if (eol != 0 || info == nullptr) {
	detector->finishQuery ();
	return;
    }

    if (info->proplist == nullptr) {
	return;
    }

    const char* value = pa_proplist_gets (info->proplist, PA_PROP_APPLICATION_PROCESS_ID);

    // web wallpapers play from child processes of ours
    if (value && !info->corked && !info->mute && pa_cvolume_avg (&info->volume) != PA_VOLUME_MUTED
	&& !PulseProcessVolume::descendsFrom (static_cast<pid_t> (strtol (value, nullptr, 10)), getpid ())) {
	detector->markPlaying ();
    }
}

static void subscriptionCallback (pa_context*, pa_subscription_event_type_t, uint32_t, void* userdata) {
    static_cast<PulseAudioPlayingDetector*> (userdata)->markDirty ();
}

static void contextStateCallback (pa_context* context, void* userdata) {
    if (pa_context_get_state (context) != PA_CONTEXT_READY) {
	return;
    }

    pa_context_set_subscribe_callback (context, subscriptionCallback, userdata);

    if (pa_operation* op = pa_context_subscribe (context, PA_SUBSCRIPTION_MASK_SINK_INPUT, nullptr, nullptr)) {
	pa_operation_unref (op);
    }
}

PulseAudioPlayingDetector::PulseAudioPlayingDetector (
    Application::ApplicationContext& appContext,
    const Render::Drivers::Detectors::FullScreenDetector& fullscreenDetector
) : AudioPlayingDetector (appContext, fullscreenDetector) {
    this->m_mainloop = pa_mainloop_new ();
    this->m_mainloopApi = pa_mainloop_get_api (this->m_mainloop);
    this->connect (PA_CONTEXT_NOFLAGS);

    pa_context_state_t state;

    const auto deadline = std::chrono::steady_clock::now () + START_WAIT;

    // a server that hangs takes the connection and never answers, update () goes on with it
    while ((state = pa_context_get_state (this->m_context)) != PA_CONTEXT_READY && PA_CONTEXT_IS_GOOD (state)
	   && std::chrono::steady_clock::now () < deadline) {
	if (pa_mainloop_prepare (this->m_mainloop, 50000) < 0 || pa_mainloop_poll (this->m_mainloop) < 0
	    || pa_mainloop_dispatch (this->m_mainloop) < 0) {
	    break;
	}
    }

    if (state != PA_CONTEXT_READY) {
	sLog.error ("Automute: cannot reach the sound server, other apps' sound is not detected until it is back");
    }
}

PulseAudioPlayingDetector::~PulseAudioPlayingDetector () {
    this->disconnect ();

    if (this->m_mainloop) {
	pa_mainloop_free (this->m_mainloop);
    }
}

void PulseAudioPlayingDetector::connect (const pa_context_flags_t flags) {
    this->m_context = pa_context_new (this->m_mainloopApi, "wallpaperengine");
    this->m_querying = false;
    this->m_dirty = true;

    pa_context_set_state_callback (this->m_context, contextStateCallback, this);
    pa_context_connect (this->m_context, nullptr, flags, nullptr);
}

void PulseAudioPlayingDetector::disconnect () {
    if (this->m_context == nullptr) {
	return;
    }

    pa_context_set_state_callback (this->m_context, nullptr, nullptr);
    pa_context_set_subscribe_callback (this->m_context, nullptr, nullptr);
    pa_context_disconnect (this->m_context);
    pa_context_unref (this->m_context);
    this->m_context = nullptr;
}

void PulseAudioPlayingDetector::update () {
    if (!this->getApplicationContext ().settings.audio.automute) {
	this->m_dirty = true;
	return this->setIsPlaying (false);
    }

    // an iteration takes half a message at most: one per frame falls behind, and the events of a long fullscreen game
    // would wait in front of the answer that ends the mute
    for (int i = 0; i < MAX_ITERATIONS && pa_mainloop_iterate (this->m_mainloop, 0, nullptr) > 0; i++) { }

    if (this->getFullscreenDetector ().anythingFullscreen ()) {
	this->m_dirty = true;
	return this->setIsPlaying (true);
    }

    const auto state = pa_context_get_state (this->m_context);

    if (!PA_CONTEXT_IS_GOOD (state)) {
	const auto now = std::chrono::steady_clock::now ();

	this->setIsPlaying (false);

	if (now >= this->m_retryAt) {
	    this->m_retryAt = now + RETRY_DELAY;
	    this->disconnect ();
	    this->connect (PA_CONTEXT_NOAUTOSPAWN);
	}

	return;
    }

    if (state != PA_CONTEXT_READY || !this->m_dirty || this->m_querying) {
	return;
    }

    this->m_found = false;
    this->m_dirty = false;

    pa_operation* op = pa_context_get_sink_input_info_list (this->m_context, sinkInputInfoCallback, this);
    if (op == nullptr) {
	this->m_dirty = true;
	return;
    }

    pa_operation_unref (op);
    this->m_querying = true;
}

void PulseAudioPlayingDetector::markPlaying () { this->m_found = true; }

void PulseAudioPlayingDetector::markDirty () { this->m_dirty = true; }

void PulseAudioPlayingDetector::finishQuery () {
    if (!this->m_querying) {
	return;
    }

    this->m_querying = false;
    this->setIsPlaying (this->m_found);
}
}
