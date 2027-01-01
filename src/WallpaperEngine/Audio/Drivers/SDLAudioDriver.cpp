#include "SDLAudioDriver.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Logging/ThreadGuard.h"

#include <algorithm>
#include <cstring>

#define SDL_AUDIO_BUFFER_SIZE 1024

using namespace WallpaperEngine::Audio;
using namespace WallpaperEngine::Audio::Drivers;

namespace {
/** a stopping voice without a buffer fades over at most this many samples (voice.cpp Voice::mix) */
constexpr unsigned StopFadeSamples = 64;

/**
 * WE 2.9 sets the speaker gains of a moving sound every 64 frames (the steps of its gain in captures under Wine and on
 * Windows 11 alike)
 */
constexpr int GainerChunkFrames = 64;

constexpr auto DEVICE_CHECK_INTERVAL = std::chrono::seconds (2);
constexpr auto LONGEST_DEVICE_RETRY = std::chrono::seconds (30);

/** a sound server that works answers within this, one that hangs must not keep the wallpaper waiting */
constexpr auto DEVICE_START_WAIT = std::chrono::seconds (2);
constexpr auto DEVICE_CLOSE_WAIT = std::chrono::seconds (2);

/** calls into the sound server that were left behind */
std::atomic<int> s_leftBehind { 0 };

void audio_callback (void* userdata, uint8_t* streamData, int length) {
    auto* device = static_cast<SDLDevice*> (userdata);

    memset (streamData, 0, length);

    const std::lock_guard lock (device->callbackMutex);
    auto* driver = device->driver;

    if (driver == nullptr || driver->getAudioDetector ().anythingPlaying ()) {
	return;
    }

    driver->render (
	reinterpret_cast<float*> (streamData), length / static_cast<int> (sizeof (float)) / driver->getChannels ()
    );
}

void closeDevice (const SDL_AudioDeviceID id) {
    if (id != 0) {
	SDL_CloseAudioDevice (id);
    }

    // without it this would only take the events away
    if (SDL_WasInit (SDL_INIT_AUDIO) != 0) {
	SDL_QuitSubSystem (SDL_INIT_AUDIO);
    }
}

/** SDL keeps its error per thread */
SDL_AudioDeviceID openDevice (const SDL_AudioSpec& wanted, SDL_AudioSpec& got, const int changes, std::string& error) {
    const SDL_AudioDeviceID id = SDL_OpenAudioDevice (nullptr, 0, &wanted, &got, changes);

    if (id == 0) {
	error = std::string ("SDL_OpenAudioDevice: ") + SDL_GetError ();
    }

    return id;
}
}

void SDLAudioDriver::render (float* out, int frames) {
    const int channels = this->m_audioSpec.channels;
    const size_t wanted = static_cast<size_t> (frames) * channels;

    SDL_LockMutex (this->m_streamListMutex);

    // the WASAPI mixer thread renders an update once that much buffer is free, in chunks of at most BufferLineSize
    while (this->m_pending.size () < wanted && this->getApplicationContext ().state.general.keepRunning) {
	for (int done = 0; done < this->m_updateFrames;) {
	    const int count = std::min (this->m_updateFrames - done, static_cast<int> (Hrtf::BufferLineSize));
	    const size_t offset = this->m_pending.size ();

	    this->m_pending.resize (offset + static_cast<size_t> (count) * channels, 0.0f);
	    this->mixUpdate (this->m_pending.data () + offset, count);
	    done += count;
	}
    }

    const size_t available = std::min (wanted, this->m_pending.size ());

    for (size_t i = 0; i < available; i++) {
	out[i] = std::clamp (this->m_pending[i], -1.0f, 1.0f);
    }

    this->m_pending.erase (this->m_pending.begin (), this->m_pending.begin () + static_cast<long> (available));

    SDL_UnlockMutex (this->m_streamListMutex);
}

void SDLAudioDriver::fillVoiceUpdate (
    SDLAudioBuffer* buffer, const int frames, const int channels, const bool detached, const bool pausing,
    const bool viaHrtf
) {
    auto& update = this->m_update;

    update.assign (static_cast<size_t> (frames) * channels, 0.0f);

    // a resumed voice replays audio it already read, its passes are not known any more
    if (viaHrtf) {
	buffer->hrtfPasses
	    = !detached && !buffer->replay.empty () ? std::vector { frames } : buffer->stream->passes (frames);
    }

    if (detached) {
	// alSourceStop detaches the buffer before the update (ProcessVoiceChanges), so the voice plays out what it
	// loaded last time instead
	buffer->stream->stopTail (update.data (), frames);
    } else {
	const size_t replayed = std::min (buffer->replay.size (), update.size ());

	std::copy_n (buffer->replay.begin (), replayed, update.begin ());
	buffer->replay.erase (buffer->replay.begin (), buffer->replay.begin () + static_cast<long> (replayed));

	int filled = static_cast<int> (replayed) / channels;

	while (filled < frames && this->getApplicationContext ().state.general.keepRunning) {
	    const int read
		= buffer->stream->read (update.data () + static_cast<size_t> (filled) * channels, frames - filled);

	    if (read <= 0) {
		if (read == 0) {
		    SDL_CondSignal (buffer->stream->getWaitCondition ());
		}

		break;
	    }

	    filled += read;
	}

	// a stopping voice doesn't advance, a resumed one plays this update again
	if (pausing) {
	    buffer->replay.insert (
		buffer->replay.begin (), update.begin (), update.begin () + static_cast<long> (filled) * channels
	    );
	}
    }
}

void SDLAudioDriver::deliverVoice (
    SDLAudioBuffer* buffer, float* out, const int frames, const int channels, const bool ending, const bool detached,
    const bool viaHrtf
) {
    const auto& update = this->m_update;

    const int streamVolume = buffer->volume.load (std::memory_order_relaxed);
    const int volume = streamVolume >= 0 ? streamVolume : this->getApplicationContext ().state.audio.volume;
    const float scale = static_cast<float> (volume) / static_cast<float> (SDL_MIX_MAXVOLUME);
    const int counter = detached ? std::min (frames, static_cast<int> (StopFadeSamples)) : frames;

    if (viaHrtf) {
	for (int channel = 0; channel < buffer->hrtfMixing.channels; channel++) {
	    auto& samples = buffer->hrtfSamples[channel];

	    samples.resize (frames);

	    for (int i = 0; i < frames; i++) {
		samples[i] = update[static_cast<size_t> (i) * channels + channel] * scale;
	    }

	    if (ending) {
		buffer->hrtfMixing.filters[channel].gain = 0.0f;
	    }
	}

	buffer->hrtfCounter = counter;
	this->m_hrtfVoices.push_back (buffer);
    } else {
	const float level = buffer->level.load (std::memory_order_relaxed);
	const glm::vec2 target (
	    buffer->gainLeft.load (std::memory_order_relaxed), buffer->gainRight.load (std::memory_order_relaxed)
	);

	for (int i = 0; i < frames; i++) {
	    if (buffer->gainerLeft == 0) {
		buffer->gainerLeft
		    = GainerChunkFrames - static_cast<int> ((this->m_mixedFrames + i) % GainerChunkFrames);
		buffer->gainer.begin (target, level, buffer->gainerLeft);
	    }

	    const glm::vec2 gain = buffer->gainer.next ();

	    buffer->gainerLeft--;

	    for (int channel = 0; channel < channels; channel++) {
		const size_t index = static_cast<size_t> (i) * channels + channel;
		const float share = channel > 1 ? (gain.x + gain.y) * 0.5f : gain[channel];

		out[index] += update[index] * share * scale;
	    }
	}
    }
}

void SDLAudioDriver::mixVoice (SDLAudioBuffer* buffer, float* out, const int frames, Hrtf::Mixer* hrtf) {
    const int channels = this->m_audioSpec.channels;

    if (!buffer->stream->isInitialized () || buffer->finished.load (std::memory_order_relaxed)) {
	return;
    }

    // OpenAL's Stopping state: alSourceStop and alSourcePause both mix one more update with the gain going to 0,
    // and so does a voice whose file ran out in the last update
    const bool stopping = buffer->stopping.load (std::memory_order_acquire);
    const bool pausing = !stopping && buffer->paused.load (std::memory_order_relaxed);
    const bool runOut = !stopping && !pausing && buffer->stream->ended ();

    if (buffer->over || (stopping && buffer->pauseFaded)) {
	if (stopping) {
	    buffer->finished.store (true, std::memory_order_release);
	}

	return;
    }

    if (pausing && buffer->pauseFaded) {
	return;
    }

    buffer->pauseFaded = false;

    // a stopping voice that never mixed has no gains to fade from (Counter 0), it goes silent right away
    if ((stopping || runOut) && !buffer->mixed) {
	if (stopping) {
	    buffer->finished.store (true, std::memory_order_release);
	} else {
	    buffer->over = true;
	}

	return;
    }

    bool viaHrtf = false;

    if (hrtf != nullptr) {
	Debugging::LockGuard lock (buffer->hrtfMutex);

	if (buffer->hrtfSet) {
	    buffer->hrtfMixing = buffer->hrtf;
	    viaHrtf = true;
	}
    }

    // WE 2.9 (miniaudio's ma_sound_stop) pauses and stops on the spot, so a resumed voice also starts at full gain,
    // and a sound whose file ran out has nothing left to play
    if (!viaHrtf && (stopping || pausing || runOut)) {
	if (pausing) {
	    buffer->pauseFaded = true;
	} else if (stopping) {
	    buffer->finished.store (true, std::memory_order_release);
	} else {
	    buffer->over = true;
	}

	return;
    }

    const bool ending = stopping || pausing || runOut;
    // without a buffer the fade is cut short, a paused voice keeps its buffer and fades over the whole update
    const bool detached = stopping || runOut;

    this->fillVoiceUpdate (buffer, frames, channels, detached, pausing, viaHrtf);
    this->deliverVoice (buffer, out, frames, channels, ending, detached, viaHrtf);

    buffer->mixed = true;

    if (pausing) {
	buffer->pauseFaded = true;
    } else if (stopping) {
	buffer->finished.store (true, std::memory_order_release);
    } else if (runOut) {
	buffer->over = true;
    }
}

void SDLAudioDriver::mixUpdate (float* out, int frames) {
    const int channels = this->m_audioSpec.channels;
    Hrtf::Mixer* hrtf = channels >= 2 ? this->getHrtfMixer () : nullptr;

    this->m_hrtfVoices.clear ();

    for (auto* buffer : this->m_streams | std::views::values) {
	this->mixVoice (buffer, out, frames, hrtf);
    }

    // the accumulator carries the tail of the last updates, so it runs even with no voice left
    if (hrtf != nullptr) {
	this->mixHrtf (this->m_hrtfVoices, out, frames);
    }

    this->m_mixedFrames += static_cast<uint64_t> (frames);
}

void SDLAudioDriver::mixHrtf (const std::vector<SDLAudioBuffer*>& voices, float* out, int frames) {
    Hrtf::Mixer& mixer = *this->m_hrtfMixer;
    const unsigned generation = this->getHrtfGeneration ();
    const int channels = this->m_audioSpec.channels;

    if (this->m_hrtfMixerGeneration != generation) {
	this->m_hrtfMixerGeneration = generation;
	mixer.clear ();
    }

    auto& [left, right] = this->m_hrtfOutput;

    left.assign (frames, 0.0f);
    right.assign (frames, 0.0f);

    for (auto* voice : voices) {
	if (voice->hrtfGeneration != generation) {
	    voice->hrtfGeneration = generation;
	    voice->hrtfChannels = {};
	    voice->hrtfFading = false;
	}

	unsigned counter = voice->hrtfFading ? static_cast<unsigned> (voice->hrtfCounter) : 0;
	unsigned outPos = 0;

	for (const int pass : voice->hrtfPasses) {
	    const auto count = static_cast<unsigned> (pass);

	    for (int channel = 0; channel < voice->hrtfMixing.channels; channel++) {
		mixer.mix (
		    voice->hrtfChannels[channel], voice->hrtfMixing.filters[channel],
		    voice->hrtfSamples[channel].data () + outPos, count, counter, outPos
		);
	    }

	    outPos += count;
	    counter = std::max (count, counter) - count;
	}

	voice->hrtfFading = true;
    }

    mixer.finish (left.data (), right.data (), static_cast<unsigned> (frames));

    for (int i = 0; i < frames; i++) {
	out[static_cast<size_t> (i) * channels] += left[i];
	out[static_cast<size_t> (i) * channels + 1] += right[i];
    }
}

SDLAudioDriver::SDLAudioDriver (
    Application::ApplicationContext& applicationContext, Detectors::AudioPlayingDetector& detector,
    Recorders::PlaybackRecorder& recorder
) : AudioDriver (applicationContext, detector, recorder), m_audioSpec () {
    this->m_streamListMutex = SDL_CreateMutex ();

    if (!applicationContext.settings.audio.enabled) {
	sLog.out ("Audio is disabled, not opening any audio device");
	return;
    }

    const SDL_AudioSpec requestedSpec
	= { .freq = 48000, .format = AUDIO_F32, .channels = 2, .samples = SDL_AUDIO_BUFFER_SIZE };

    // on this thread, the one that reads the events: SDL takes the first that starts it for the main thread
    SDL_InitSubSystem (SDL_INIT_EVENTS);

    this->m_initialized = true;
    this->m_audioSpec = requestedSpec;
    this->m_device = std::make_shared<SDLDevice> ();
    this->m_device->driver = this;
    this->startDevice (
	requestedSpec,
	SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_CHANNELS_CHANGE | SDL_AUDIO_ALLOW_SAMPLES_CHANGE, true
    );

    if (!this->finishDevice (DEVICE_START_WAIT)) {
	sLog.error ("The sound server does not answer");
    } else if (this->m_deviceID != 0) {
	this->m_audioSpec = this->m_device->spec;
    } else {
	sLog.error (this->m_device->error);
    }

    // at login the engine can be there before the sound server or its outputs: the sounds load for this format and
    // play once a device opens
    if (this->m_deviceID == 0) {
	sLog.error ("Continuing without sound until there is an audio device");
    }

    // WasapiPlayback::resetProxy: OpenAL's 20 ms default update in 100 ns units, rounded to a multiple of the
    // endpoint's default period (Windows' shared mode default, 10 ms), in frames at the device rate
    constexpr int64_t updateTime = 10000000LL * 882 / 44100;
    constexpr int64_t periodTime = 100000;
    constexpr int64_t periods = std::max<int64_t> ((updateTime + periodTime / 2) / periodTime, 1);

    this->m_updateFrames = static_cast<int> ((periodTime * periods * this->m_audioSpec.freq + 5000000) / 10000000);

    this->updateHrtf ();

    if (this->m_deviceID != 0) {
	SDL_PauseAudioDevice (this->m_deviceID, 0);
    }
}

SDLAudioDriver::~SDLAudioDriver () {
    if (this->m_initialized) {
	{
	    const std::lock_guard lock (this->m_device->callbackMutex);

	    this->m_device->driver = nullptr;
	}

	bool closed = !this->m_opening || this->finishDevice (DEVICE_CLOSE_WAIT);

	if (closed) {
	    this->startDevice (this->m_audioSpec, 0, false);
	    closed = this->finishDevice (DEVICE_CLOSE_WAIT);
	}

	if (!closed) {
	    const std::lock_guard lock (this->m_device->mutex);

	    this->m_device->abandoned = true;
	    s_leftBehind++;
	    this->m_deviceThread.detach ();
	}

	for (const auto* buffer : this->m_streams | std::views::values) {
	    delete buffer;
	}

	this->m_streams.clear ();

	if (closed) {
	    SDL_QuitSubSystem (SDL_INIT_EVENTS);
	}
    }

    // made before the audio system starts, so it is there on every path out of the constructor
    SDL_DestroyMutex (this->m_streamListMutex);
}

bool SDLAudioDriver::stuck () { return s_leftBehind > 0; }

void SDLAudioDriver::startDevice (const SDL_AudioSpec& wanted, const int allowedChanges, const bool open) {
    auto device = this->m_device;
    const SDL_AudioDeviceID old = std::exchange (this->m_deviceID, 0);

    device->busy = true;
    device->id = 0;
    device->error.clear ();
    this->m_opening = true;

    auto spec = wanted;
    spec.callback = audio_callback;
    spec.userdata = device.get ();

    this->m_deviceThread = std::thread ([device, old, spec, allowedChanges, open, name = this->m_driverName] {
	// what SDL keeps per thread, it only frees that for threads of its own
	const std::unique_ptr<void, void (*) (void*)> cleanup (device.get (), [] (void*) {
#if SDL_VERSION_ATLEAST(2, 0, 16)
	    SDL_TLSCleanup ();
#endif
	});
	SDL_AudioDeviceID id = 0;
	SDL_AudioSpec got {};
	std::string error;

	WallpaperEngine::Logging::guardThread ("Sound device", [&] {
	    closeDevice (old);

	    if (!open) {
		return;
	    }

#ifdef SDL_HINT_AUDIODRIVER
	    // the same driver again: while the server is away SDL would take the sound card itself
	    if (!name.empty ()) {
		SDL_SetHint (SDL_HINT_AUDIODRIVER, name.c_str ());
	    }
#endif

	    if (SDL_InitSubSystem (SDL_INIT_AUDIO) < 0) {
		error = std::string ("Cannot initialize SDL audio system, SDL_GetError: ") + SDL_GetError ();
		return;
	    }

	    id = openDevice (spec, got, allowedChanges, error);
	});

	std::unique_lock lock (device->mutex);

	// the streams were opened for the format that was asked for
	if (id != 0 && device->late && (got.freq != spec.freq || got.channels != spec.channels)) {
	    lock.unlock ();
	    SDL_CloseAudioDevice (id);
	    id = openDevice (spec, got, 0, error);
	    lock.lock ();
	}

	if (device->abandoned) {
	    lock.unlock ();
	    closeDevice (id);
	    s_leftBehind--;
	    return;
	}

	const char* const driver = id != 0 ? SDL_GetCurrentAudioDriver () : nullptr;

	device->id = id;
	device->spec = got;
	device->driverName = driver != nullptr ? driver : "";
	device->error = error;
	device->busy = false;
	device->finished.notify_all ();
    });
}

bool SDLAudioDriver::finishDevice (const std::chrono::milliseconds wait) {
    {
	std::unique_lock lock (this->m_device->mutex);

	if (!this->m_device->finished.wait_for (lock, wait, [this] { return !this->m_device->busy; })) {
	    this->m_device->late = true;
	    return false;
	}
    }

    this->m_deviceThread.join ();
    this->m_opening = false;
    this->m_deviceID = this->m_device->id;
    this->m_deviceLost = this->m_deviceID == 0;

    if (this->m_deviceLost) {
	// a computer without any sound device does not have to look for one all the time
	this->m_nextDeviceCheck = std::chrono::steady_clock::now () + this->m_deviceRetry;
	this->m_deviceRetry = std::min (this->m_deviceRetry * 2, LONGEST_DEVICE_RETRY);
    } else {
	this->m_deviceRetry = DEVICE_CHECK_INTERVAL;
	this->m_driverName = this->m_device->driverName;
    }

    return true;
}

int SDLAudioDriver::addStream (
    AudioStream* stream, int volume, float level, float left, float right, const bool paused
) {
    const int newStreamId = this->m_lastStreamID;
    this->m_lastStreamID++;

    auto* buffer = new SDLAudioBuffer { stream };

    buffer->volume = volume;
    buffer->level = level;
    buffer->gainLeft = left;
    buffer->gainRight = right;
    buffer->paused = paused;
    // WE 2.9 starts a sound with the gains of the moment, its audio thread processes at least one chunk of them before
    // the scene changes them again: a sound started while the scene loads sits far away (no first frame yet) and
    // fades in from there
    buffer->gainer = SpatialGainer (this->m_audioSpec.freq);
    buffer->gainer.begin (glm::vec2 (left, right), level, 0);

    SDL_LockMutex (this->m_streamListMutex);

    this->m_streams.insert_or_assign (newStreamId, buffer);

    SDL_UnlockMutex (this->m_streamListMutex);

    return newStreamId;
}
void SDLAudioDriver::removeStream (int streamId) {
    SDLAudioBuffer* removed = nullptr;

    // same lock the audio callback holds while iterating m_streams, else erasing races it and the stream may be deleted
    // in use
    SDL_LockMutex (this->m_streamListMutex);

    if (const auto it = this->m_streams.find (streamId); it != this->m_streams.end ()) {
	removed = it->second;
	this->m_streams.erase (it);
    }

    SDL_UnlockMutex (this->m_streamListMutex);

    // outside the lock, an AudioStream waits for its reader thread
    delete removed;
}

void SDLAudioDriver::setStreamVolume (int streamId, int volume) {
    // no lock: called every frame per sound and the callback holds it while mixing; only this thread modifies the map,
    // the volume is atomic
    if (const auto it = this->m_streams.find (streamId); it != this->m_streams.end ()) {
	it->second->volume.store (volume, std::memory_order_relaxed);
    }
}

void SDLAudioDriver::setStreamGains (int streamId, float level, float left, float right) {
    if (const auto it = this->m_streams.find (streamId); it != this->m_streams.end ()) {
	it->second->level.store (level, std::memory_order_relaxed);
	it->second->gainLeft.store (left, std::memory_order_relaxed);
	it->second->gainRight.store (right, std::memory_order_relaxed);
    }
}

void SDLAudioDriver::setStreamPaused (int streamId, bool paused) {
    if (const auto it = this->m_streams.find (streamId); it != this->m_streams.end ()) {
	it->second->paused.store (paused, std::memory_order_relaxed);
    }
}

void SDLAudioDriver::setStreamHrtf (int streamId, const StreamHrtf* hrtf) {
    // same reasoning as setStreamVolume for the lookup, the filters themselves are copied under the stream's lock
    if (const auto it = this->m_streams.find (streamId); it != this->m_streams.end ()) {
	Debugging::LockGuard lock (it->second->hrtfMutex);

	it->second->hrtfSet = hrtf != nullptr;

	if (hrtf != nullptr) {
	    it->second->hrtf = *hrtf;
	}
    }
}

const Hrtf::Store* SDLAudioDriver::getHrtf () const {
    return this->m_hrtfEnabled.load (std::memory_order_acquire) ? this->m_hrtfStore.get () : nullptr;
}

Hrtf::Mixer* SDLAudioDriver::getHrtfMixer () const {
    return this->m_hrtfEnabled.load (std::memory_order_acquire) ? this->m_hrtfMixer.get () : nullptr;
}

unsigned SDLAudioDriver::getHrtfGeneration () const { return this->m_hrtfGeneration.load (std::memory_order_acquire); }

void SDLAudioDriver::update (float dt) {
    AudioDriver::update (dt);
    this->reviveDevice ();
    this->releaseFinishedStreams ();
    this->updateHrtf ();
}

// a sound server that restarts takes the device with it and SDL does not open it again; sdl2-compat goes on calling the
// callback of the dead device and only tells in an event
void SDLAudioDriver::reviveDevice () {
    if (!this->m_initialized) {
	return;
    }

    if (this->m_opening) {
	const bool again = !this->m_driverName.empty ();

	// SDL is the other thread's until it is done
	if (!this->finishDevice (std::chrono::milliseconds (0)) || this->m_deviceID == 0) {
	    return;
	}

	sLog.out ("Sound objects: the audio device is ", again ? "open again" : "there now");
	SDL_PauseAudioDevice (this->m_deviceID, 0);
    }

    const auto now = std::chrono::steady_clock::now ();

    if (now < this->m_nextDeviceCheck) {
	return;
    }

    this->m_nextDeviceCheck = now + DEVICE_CHECK_INTERVAL;

    SDL_Event event;
    SDL_PumpEvents ();

    while (SDL_PeepEvents (&event, 1, SDL_GETEVENT, SDL_FIRSTEVENT, SDL_LASTEVENT) > 0) {
	this->m_deviceLost
	    = this->m_deviceLost || (event.type == SDL_AUDIODEVICEREMOVED && event.adevice.iscapture == 0);
    }

    if (!this->m_deviceLost && SDL_GetAudioDeviceStatus (this->m_deviceID) != SDL_AUDIO_STOPPED) {
	return;
    }

    // the format of before, the streams were opened for it
    this->startDevice (this->m_audioSpec, 0, true);
}

void SDLAudioDriver::updateHrtf () {
    if (!this->m_initialized || this->m_hrtfFailed) {
	return;
    }

    const auto mode = this->getApplicationContext ().settings.audio.hrtf;

    if (mode == Application::ApplicationContext::HRTF_AUTO && this->m_headphonesDetector == nullptr
	&& this->getApplicationContext ().settings.audio.enabled) {
	this->m_headphonesDetector = std::make_unique<Detectors::HeadphonesDetector> ();
    }

    const bool headphones = this->m_headphonesDetector != nullptr && this->m_headphonesDetector->headphones ();
    // OpenAL Soft only renders HRTF on stereo output
    const bool wanted = this->m_audioSpec.channels == 2
	&& (mode == Application::ApplicationContext::HRTF_ON
	    || (mode == Application::ApplicationContext::HRTF_AUTO && headphones));

    if (wanted == this->m_hrtfEnabled.load (std::memory_order_relaxed)) {
	return;
    }

    if (wanted && this->m_hrtfStore == nullptr) {
	this->m_hrtfStore = Hrtf::loadDefault (static_cast<unsigned> (this->m_audioSpec.freq));

	if (this->m_hrtfStore == nullptr) {
	    this->m_hrtfFailed = true;
	    return;
	}

	this->m_hrtfMixer = std::make_unique<Hrtf::Mixer> (this->m_hrtfStore->irSize);
    }

    if (wanted) {
	this->m_hrtfGeneration.fetch_add (1, std::memory_order_release);
    }

    this->m_hrtfEnabled.store (wanted, std::memory_order_release);

    sLog.out (
	"Sound objects: HRTF ", wanted ? "on" : "off",
	mode == Application::ApplicationContext::HRTF_AUTO ? (headphones ? " (headphones)" : " (speakers)")
							   : " (forced)"
    );
}

void SDLAudioDriver::stopStream (int streamId, std::unique_ptr<AudioStream> stream) {
    SDL_LockMutex (this->m_streamListMutex);

    if (const auto it = this->m_streams.find (streamId); it != this->m_streams.end () && this->m_initialized) {
	it->second->owned = std::move (stream);
	it->second->stopping.store (true, std::memory_order_release);
    }

    SDL_UnlockMutex (this->m_streamListMutex);

    if (stream != nullptr) {
	this->removeStream (streamId);
    }
}

void SDLAudioDriver::releaseFinishedStreams () {
    std::vector<SDLAudioBuffer*> finished;

    // only mixUpdate marks a stopping voice finished; while automute holds the callback back or the device is gone
    // nothing mixes, and there is no fade to hear anyway
    const bool mixing = this->m_deviceID != 0 && SDL_GetAudioDeviceStatus (this->m_deviceID) == SDL_AUDIO_PLAYING
	&& !this->getAudioDetector ().anythingPlaying ();

    SDL_LockMutex (this->m_streamListMutex);

    for (auto it = this->m_streams.begin (); it != this->m_streams.end ();) {
	const bool done = it->second->finished.load (std::memory_order_acquire)
	    || (!mixing && it->second->stopping.load (std::memory_order_acquire));

	if (done && it->second->owned != nullptr) {
	    finished.push_back (it->second);
	    it = this->m_streams.erase (it);
	} else {
	    ++it;
	}
    }

    SDL_UnlockMutex (this->m_streamListMutex);

    // outside the lock, an AudioStream waits for its reader thread
    for (const auto* buffer : finished) {
	delete buffer;
    }
}

AVSampleFormat SDLAudioDriver::getFormat () const { return AV_SAMPLE_FMT_FLT; }

int SDLAudioDriver::getSampleRate () const { return this->m_audioSpec.freq; }

int SDLAudioDriver::getChannels () const { return this->m_audioSpec.channels; }
