#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <sys/socket.h>
#include <sys/un.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "TestContext.h"
#include "TestSupport.h"
#include "WallpaperEngine/Audio/Drivers/Detectors/PulseAudioPlayingDetector.h"
#include "WallpaperEngine/Audio/Drivers/Recorders/PlaybackRecorder.h"
#include "WallpaperEngine/Audio/Drivers/SDLAudioDriver.h"

using namespace std::chrono_literals;
using namespace WallpaperEngine::Audio::Drivers;
using WallpaperEngine::Testing::EnvGuard;
using Clock = std::chrono::steady_clock;

namespace {
// takes every connection and never says a word, like a sound server that hangs
struct SilentServer : WallpaperEngine::Testing::TempDir {
    std::string path = (root / "native").string ();
    int listener = socket (AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);

    SilentServer () : TempDir ("lwe-silent-sound") {
	sockaddr_un address { .sun_family = AF_UNIX, .sun_path = {} };

	path.copy (address.sun_path, sizeof (address.sun_path) - 1);
	REQUIRE (bind (listener, reinterpret_cast<const sockaddr*> (&address), sizeof (address)) == 0);
	REQUIRE (listen (listener, 32) == 0);
    }

    // the connections that wait fail with it
    void end () {
	if (listener >= 0) {
	    shutdown (listener, SHUT_RDWR);
	    close (listener);
	    listener = -1;
	}
    }

    ~SilentServer () { this->end (); }
};

class NothingFullscreen final : public WallpaperEngine::Render::Drivers::Detectors::FullScreenDetector {
public:
    using FullScreenDetector::FullScreenDetector;

    [[nodiscard]] bool anythingFullscreen () const override { return false; }
};
}

TEST_CASE ("a sound server that hangs keeps neither the start nor a frame nor the end waiting") {
    SilentServer server;
    const EnvGuard address ("PULSE_SERVER", "unix:" + server.path);
    const EnvGuard driverName ("SDL_AUDIODRIVER", "pulseaudio");
    auto context = WallpaperEngine::Testing::makeContext ();

    context.settings.audio.enabled = true;
    context.settings.audio.hrtf = WallpaperEngine::Application::ApplicationContext::HRTF_OFF;

    NothingFullscreen fullscreen (context);
    Detectors::AudioPlayingDetector detector (context, fullscreen);
    Recorders::PlaybackRecorder recorder;

    auto started = Clock::now ();
    auto driver = std::make_unique<SDLAudioDriver> (context, detector, recorder);

    CHECK (Clock::now () - started < 4s);
    CHECK (driver->getSampleRate () == 48000);
    CHECK (driver->getChannels () == 2);

    Clock::duration longest {};

    for (int i = 0; i < 300; i++) {
	started = Clock::now ();
	driver->update (0.016f);
	longest = std::max (longest, Clock::now () - started);
	std::this_thread::sleep_for (10ms);
    }

    CHECK (longest < 250ms);

    started = Clock::now ();
    driver.reset ();
    CHECK (Clock::now () - started < 6s);
    CHECK (SDLAudioDriver::stuck ());

    server.end ();
    CHECK (WallpaperEngine::Testing::waitUntil ([] { return !SDLAudioDriver::stuck (); }, 40s));
}

TEST_CASE ("automute does not wait for a sound server that hangs") {
    const SilentServer server;
    const EnvGuard address ("PULSE_SERVER", "unix:" + server.path);
    auto context = WallpaperEngine::Testing::makeContext ();

    context.settings.audio.automute = true;

    NothingFullscreen fullscreen (context);
    const auto started = Clock::now ();
    Detectors::PulseAudioPlayingDetector detector (context, fullscreen);

    CHECK (Clock::now () - started < 4s);

    for (int i = 0; i < 20; i++) {
	detector.update ();
    }

    CHECK_FALSE (detector.anythingPlaying ());
}
