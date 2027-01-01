#include <csignal>
#include <cstdlib>
#include <iostream>
#include <malloc.h>
#include <string_view>

#include <SDL.h>

#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Application/WallpaperApplication.h"
#include "WallpaperEngine/Audio/Drivers/Recorders/PulseAudioPlaybackRecorder.h"
#include "WallpaperEngine/Audio/Drivers/SDLAudioDriver.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Scripting/JS.h"
#include "WallpaperEngine/WebBrowser/WebBrowserContext.h"

WallpaperEngine::Application::WallpaperApplication* app;
static volatile std::sig_atomic_t hotswapWhileLoading = 0;

static void signalhandler (const int sig) {
    if (app == nullptr) {
	if (sig == SIGUSR1) {
	    hotswapWhileLoading = 1;
	}

	return;
    }

    app->signal (sig);
}

static void initLogging () {
    static std::ostream out (std::cout.rdbuf ());
    static std::ostream error (std::cerr.rdbuf ());

    sLog.addOutput (&out);
    sLog.addError (&error);
}

// Hotswapping between wallpapers grew the resident size by 40 MB a minute with glibc's defaults (72 swaps: 638 MB to
// 1019 MB, all anonymous memory, heaptrack saw no leak): per thread arenas and a mmap threshold that rises with every
// freed big buffer leave freed textures and scene data scattered through the heap, and trimming never finds a free top.
// With these it stays at 330 MB. Explicit MALLOC_* variables win.
static void tuneAllocator () {
    if (std::getenv ("MALLOC_ARENA_MAX") == nullptr) {
	mallopt (M_ARENA_MAX, 2);
    }

    if (std::getenv ("MALLOC_MMAP_THRESHOLD_") == nullptr) {
	mallopt (M_MMAP_THRESHOLD, 256 * 1024);
    }

    if (std::getenv ("MALLOC_TRIM_THRESHOLD_") == nullptr) {
	mallopt (M_TRIM_THRESHOLD, 64 * 1024);
    }
}

// the CEF host and Chromium's children keep glibc's defaults, Chromium allocates most of its memory itself
static bool isWebChild (int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
	const std::string_view arg = argv[i];

	if (arg == "--web-host" || arg.starts_with ("--type=")) {
	    return true;
	}
    }

    return false;
}

int main (int argc, char* argv[]) {
    if (!isWebChild (argc, argv)) {
	tuneAllocator ();
    }

    WallpaperEngine::Scripting::JS::useNamedTimeZone ();

    try {
	// --type=* is a Chromium child process of a --web-host, hand it to CEF right away
	for (int i = 1; i < argc; i++) {
	    const std::string_view arg = argv[i];

	    if (!arg.starts_with ("--type=")) {
		continue;
	    }

	    if (!arg.starts_with ("--type=zygote") && !arg.starts_with ("--type=utility")) {
		initLogging ();
	    }

	    return WallpaperEngine::WebBrowser::WebBrowserContext::runSubprocess (argc, argv);
	}

	initLogging ();

	// we_manager reads our output through pipes and the engine outlives it: after the app quits, the next log line
	// (a hotswap logs right away) would end the engine with SIGPIPE
	std::signal (SIGPIPE, SIG_IGN);
	// ignored by whoever started the engine it would stay that way here, and no child could be waited for
	std::signal (SIGCHLD, SIG_DFL);

	// a request signal must not take the default action and end the engine while it reads its options (asking the
	// desktop for its theme takes seconds) or loads. The web host has the engine's name, it is not meant
	for (const int request : { SIGUSR1, SIGUSR2 }) {
	    std::signal (request, isWebChild (argc, argv) ? SIG_IGN : signalhandler);
	}

	WallpaperEngine::Application::ApplicationContext appContext (argc, argv);

	appContext.loadSettingsFromArgv ();

	if (appContext.settings.general.onlyListAudioInputs) {
	    const auto inputs = WallpaperEngine::Audio::Drivers::Recorders::PulseAudioPlaybackRecorder::listInputs ();

	    if (!inputs.has_value ()) {
		std::cerr << "Cannot reach the sound server\n";

		return 1;
	    }

	    for (const auto& input : *inputs) {
		std::cout << input.name << "\t" << (input.monitor ? "monitor\t" : "input\t") << input.description
			  << '\n';
	    }

	    return 0;
	}

	// leaving this scope by an exception destroys appContext before the catch below runs, and the app's audio
	// threads read through it: the app has to go first, which this does (it is declared after appContext)
	struct AppReleaser {
	    ~AppReleaser () {
		// the request signals may still be caught here (an early return, an exception): they must not reach an
		// app that is being destroyed
		auto* const released = app;

		app = nullptr;
		delete released;
	    }
	} appReleaser;

	app = new WallpaperEngine::Application::WallpaperApplication (appContext);

	// one sent while it loaded found no app to take it
	if (hotswapWhileLoading != 0) {
	    app->signal (SIGUSR1);
	}

	if (appContext.settings.general.onlyListProperties || appContext.settings.general.onlyListObjects
	    || appContext.settings.general.onlyListAudioObjects || appContext.settings.general.onlyListEffects
	    || appContext.settings.general.onlyListFonts) {
	    return 0;
	}

	if (appContext.settings.general.webHost) {
	    app->runWebHost ();
	    return 0;
	}

	std::signal (SIGINT, signalhandler);
	std::signal (SIGTERM, signalhandler);
	std::signal (SIGKILL, signalhandler);

	// a closed terminal ends the engine like the others do, nohup keeps it
	if (std::signal (SIGHUP, signalhandler) == SIG_IGN) {
	    std::signal (SIGHUP, SIG_IGN);
	}

	app->show ();

	std::signal (SIGINT, SIG_DFL);
	std::signal (SIGTERM, SIG_DFL);
	std::signal (SIGKILL, SIG_DFL);
	// one that comes too late must not cut the way out short, a closing terminal sends more than one
	std::signal (SIGHUP, SIG_IGN);
	std::signal (SIGUSR1, SIG_IGN);
	std::signal (SIGUSR2, SIG_IGN);

	delete app;
	app = nullptr;

	// after the app: the audio threads are joined by then, sdl2-compat's SDL_Quit breaks what they still use
	if (WallpaperEngine::Audio::Drivers::SDLAudioDriver::stuck ()) {
	    // a thread is still in SDL and the sound libraries, which neither SDL_Quit nor their exit handlers stand
	    std::cout.flush ();
	    std::cerr.flush ();
	    std::_Exit (0);
	}

	SDL_Quit ();

	return 0;
    } catch (const std::exception& e) {
	std::cerr << e.what () << std::endl;
	return 1;
    } catch (...) {
	std::cerr << "Stopped by an unknown error" << std::endl;
	return 1;
    }
}