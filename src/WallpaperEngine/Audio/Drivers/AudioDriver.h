#pragma once

#include <vector>

#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Audio/AudioStream.h"
#include "WallpaperEngine/Audio/Drivers/Detectors/AudioPlayingDetector.h"
#include "WallpaperEngine/Audio/Drivers/Recorders/PlaybackRecorder.h"
#include "WallpaperEngine/Audio/Hrtf.h"

namespace WallpaperEngine {
namespace Application {
    class ApplicationContext;
}

namespace Audio {
    class AudioStream;

    namespace Drivers {
	namespace Detectors {
	    class AudioPlayingDetector;
	}

	namespace Recorders {
	    class PulseAudioPlaybackRecorder;
	}

	struct StreamHrtf {
	    int channels = 1;
	    std::array<Hrtf::Filter, 2> filters {};
	};

	class AudioDriver {
	public:
	    explicit AudioDriver (
		Application::ApplicationContext& applicationContext, Detectors::AudioPlayingDetector& detector,
		Recorders::PlaybackRecorder& recorder
	    );

	    virtual ~AudioDriver () = default;
	    // volume 0-128 or -1 for the global volume; level and left/right are the initial gains, see setStreamGains
	    virtual int addStream (
		AudioStream* stream, int volume = -1, float level = 1.0f, float left = 1.0f, float right = 1.0f,
		bool paused = false
	    ) = 0;

	    virtual void removeStream (int streamId) = 0;

	    // 0-128, negative goes back to the global volume
	    virtual void setStreamVolume (int streamId, int volume) = 0;

	    // level applies at once (WE 2.9's sound volume), left / right are the speaker gains, which glide there
	    virtual void setStreamGains (int streamId, float level, float left, float right) = 0;

	    virtual void setStreamPaused (int streamId, bool paused) = 0;
	    // stops like an OpenAL source: one more update without new audio (an HRTF voice's delay fades out), then
	    // removed
	    virtual void stopStream (int streamId, std::unique_ptr<AudioStream> stream) {
		this->removeStream (streamId);
	    }
	    virtual void setStreamHrtf (int streamId, const StreamHrtf* hrtf) { }
	    [[nodiscard]] virtual const Hrtf::Store* getHrtf () const { return nullptr; }

	    // dt is seconds since the previous frame, scaled by the playback speed
	    virtual void update (float dt);

	    [[nodiscard]] virtual AVSampleFormat getFormat () const = 0;
	    [[nodiscard]] virtual int getSampleRate () const = 0;
	    [[nodiscard]] virtual int getChannels () const = 0;
	    [[nodiscard]] Application::ApplicationContext& getApplicationContext () const;
	    [[nodiscard]] Detectors::AudioPlayingDetector& getAudioDetector () const;
	    [[nodiscard]] Recorders::PlaybackRecorder& getRecorder () const;

	private:
	    Application::ApplicationContext& m_applicationContext;
	    Detectors::AudioPlayingDetector& m_detector;
	    Recorders::PlaybackRecorder* m_recorder;
	};
    }
}
}