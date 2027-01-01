#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "WallpaperEngine/Audio/AudioStream.h"
#include "WallpaperEngine/Audio/Drivers/AudioDriver.h"
#include "WallpaperEngine/Audio/Drivers/Detectors/HeadphonesDetector.h"
#include "WallpaperEngine/Audio/Hrtf.h"
#include "WallpaperEngine/Audio/Spatializer.h"

#include "WallpaperEngine/Debugging/ThreadSafety.h"
#include <SDL.h>

namespace WallpaperEngine::Audio::Drivers {
struct SDLAudioBuffer {
    AudioStream* stream = nullptr;
    /** Per-stream volume override (0-128), -1 = use the driver's global volume */
    std::atomic<int> volume { -1 };
    std::atomic<float> level { 1.0f };
    std::atomic<float> gainLeft { 1.0f };
    std::atomic<float> gainRight { 1.0f };
    std::atomic<bool> paused { false };
    /** stopStream: one more update fading to silence, then finished and freed by update () with the stream */
    std::atomic<bool> stopping { false };
    std::atomic<bool> finished { false };
    std::unique_ptr<AudioStream> owned;
    /** audio callback only: the file ran out and its stopping update was mixed, the voice stays silent from here */
    bool over = false;

    /** audio callback only: set after a voice's first update */
    bool mixed = false;
    /** audio callback only: WE 2.9's speaker gain smoothing and the frames left of its chunk */
    SpatialGainer gainer;
    int gainerLeft = 0;
    /** the update a pause faded out, played again on resume (a stopping OpenAL voice keeps its position) */
    bool pauseFaded = false;
    std::vector<float> replay;

    Debugging::Mutex hrtfMutex;
    bool hrtfSet LWE_GUARDED_BY (hrtfMutex) = false;
    StreamHrtf hrtf LWE_GUARDED_BY (hrtfMutex) {};

    StreamHrtf hrtfMixing {};
    std::array<Hrtf::Channel, 2> hrtfChannels {};
    bool hrtfFading = false;
    int hrtfCounter = 0;
    std::vector<int> hrtfPasses;
    unsigned hrtfGeneration = 0;
    std::array<std::vector<float>, 2> hrtfSamples {};
};

class SDLAudioDriver;

/** Shared with the thread that talks to the sound server: one of its calls may never return, so it can outlive the
 * driver */
struct SDLDevice {
    std::mutex callbackMutex;
    /** the driver the callback mixes for, nullptr once it is gone */
    SDLAudioDriver* driver = nullptr;

    std::mutex mutex;
    std::condition_variable finished;
    bool busy = false;
    /** the driver went on with the format it asked for, a device that comes now has to take it */
    bool late = false;
    bool abandoned = false;
    SDL_AudioDeviceID id = 0;
    SDL_AudioSpec spec {};
    std::string driverName;
    std::string error;
};

class SDLAudioDriver final : public AudioDriver {
public:
    SDLAudioDriver (
	Application::ApplicationContext& applicationContext, Detectors::AudioPlayingDetector& detector,
	Recorders::PlaybackRecorder& recorder
    );
    ~SDLAudioDriver () override;

    int addStream (AudioStream* stream, int volume, float level, float left, float right, bool paused) override;
    void removeStream (int streamId) override;
    void setStreamVolume (int streamId, int volume) override;
    void setStreamGains (int streamId, float level, float left, float right) override;
    void setStreamPaused (int streamId, bool paused) override;
    void stopStream (int streamId, std::unique_ptr<AudioStream> stream) override;
    void setStreamHrtf (int streamId, const StreamHrtf* hrtf) override;
    [[nodiscard]] const Hrtf::Store* getHrtf () const override;

    void update (float dt) override;

    void render (float* out, int frames);

    /** A call into the sound server of a driver that is gone still has not returned: SDL must not be shut down then */
    [[nodiscard]] static bool stuck ();

    [[nodiscard]] AVSampleFormat getFormat () const override;
    [[nodiscard]] int getSampleRate () const override;
    [[nodiscard]] int getChannels () const override;

private:
    SDL_mutex* m_streamListMutex;
    int m_lastStreamID = 0;
    SDL_AudioDeviceID m_deviceID = 0;
    bool m_initialized = false;
    bool m_deviceLost = false;
    bool m_opening = false;
    std::shared_ptr<SDLDevice> m_device;
    std::thread m_deviceThread;
    std::string m_driverName;
    std::chrono::steady_clock::time_point m_nextDeviceCheck {};
    std::chrono::seconds m_deviceRetry { 2 };
    SDL_AudioSpec m_audioSpec {};
    std::map<int, SDLAudioBuffer*> m_streams {};

    [[nodiscard]] Hrtf::Mixer* getHrtfMixer () const;
    /** Changes every time HRTF is turned on, voices and the mixer start over then */
    [[nodiscard]] unsigned getHrtfGeneration () const;
    void mixUpdate (float* out, int frames);
    void mixVoice (SDLAudioBuffer* buffer, float* out, int frames, Hrtf::Mixer* hrtf);
    void fillVoiceUpdate (SDLAudioBuffer* buffer, int frames, int channels, bool detached, bool pausing, bool viaHrtf);
    void deliverVoice (
	SDLAudioBuffer* buffer, float* out, int frames, int channels, bool ending, bool detached, bool viaHrtf
    );
    void mixHrtf (const std::vector<SDLAudioBuffer*>& voices, float* out, int frames);

    // frames WE's OpenAL Soft mixes per update: its 20 ms default (882 at 44.1 kHz) as a multiple of the WASAPI period
    // at the device rate
    int m_updateFrames = 960;
    std::vector<float> m_pending;
    uint64_t m_mixedFrames = 0;
    /** audio callback only */
    std::vector<float> m_update;
    std::vector<SDLAudioBuffer*> m_hrtfVoices;
    std::array<std::vector<float>, 2> m_hrtfOutput;
    unsigned m_hrtfMixerGeneration = 0;

    /** Closes what is open and, unless it is for good, opens the device again, on a thread of its own */
    void startDevice (const SDL_AudioSpec& wanted, int allowedChanges, bool open);
    /** Takes over what startDevice () came to, false when it is not done within the time */
    bool finishDevice (std::chrono::milliseconds wait);
    void reviveDevice ();
    void releaseFinishedStreams ();
    void updateHrtf ();

    std::unique_ptr<Detectors::HeadphonesDetector> m_headphonesDetector;
    /** loaded the first time HRTF turns on and kept, the callback may still be using them */
    std::unique_ptr<Hrtf::Store> m_hrtfStore;
    std::unique_ptr<Hrtf::Mixer> m_hrtfMixer;
    bool m_hrtfFailed = false;
    std::atomic<bool> m_hrtfEnabled { false };
    std::atomic<unsigned> m_hrtfGeneration { 0 };
};
}