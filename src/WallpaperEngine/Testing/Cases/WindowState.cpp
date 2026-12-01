#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "TestContext.h"
#include "WallpaperEngine/Desktop/WindowState.h"

#include <string>
#include <vector>

using namespace WallpaperEngine::Desktop;
using Catch::Matchers::ContainsSubstring;
using WallpaperEngine::Application::ApplicationContext;
using WallpaperEngine::Testing::makeContext;

TEST_CASE ("The window that pauses a wallpaper is found and named", "[windowstate]") {
    auto context = makeContext ();
    const std::vector<std::string> outputs = { "DP-2", "DP-3" };
    const std::vector<WindowState> windows = {
	{ "org.kde.konsole", "DP-2", WindowState::Focused },
	{ "chromium", "HDMI-1", WindowState::Maximized },
	{ "we_manager", "DP-3", WindowState::Maximized | WindowState::Focused },
    };

    CHECK (pausingWindows (windows, outputs, context).empty ());

    const auto only = pausingWindows (windows, { "DP-3" }, context);

    REQUIRE (only.size () == 1);
    CHECK (only.front ()->appId == "we_manager");
    CHECK_THAT (describePausingWindow (only.front ()), ContainsSubstring ("we_manager on DP-3, maximized"));
}

TEST_CASE ("Nothing pauses when no window is maximized or fullscreen on a drawn output", "[windowstate]") {
    auto context = makeContext ();
    const std::vector<std::string> outputs = { "DP-2" };
    const std::vector<WindowState> windows = {
	{ "org.kde.konsole", "DP-2", WindowState::Focused },
	{ "chromium", "HDMI-1", WindowState::Maximized },
    };

    CHECK (pausingWindows (windows, outputs, context).empty ());
    CHECK (describePausingWindow (nullptr).empty ());
}

TEST_CASE ("A fullscreen window is described as fullscreen", "[windowstate]") {
    auto context = makeContext ();
    const std::vector<std::string> outputs = { "DP-2" };
    const std::vector<WindowState> windows = { { "", "DP-2", WindowState::Fullscreen | WindowState::Focused } };

    const auto found = pausingWindows (windows, outputs, context);

    REQUIRE (found.size () == 1);
    CHECK_THAT (describePausingWindow (found.front ()), ContainsSubstring ("unnamed window on DP-2, fullscreen"));
}

TEST_CASE ("A wallpaper on two outputs only pauses when both are covered", "[windowstate]") {
    auto context = makeContext ();
    const std::vector<std::string> both = { "DP-2", "DP-3" };
    const std::vector<WindowState> one = { { "game", "DP-2", WindowState::Fullscreen | WindowState::Focused } };
    const std::vector<WindowState> two = { { "game", "DP-2", WindowState::Fullscreen | WindowState::Focused },
					   { "browser", "DP-3", WindowState::Maximized } };

    CHECK (pausingWindows (one, both, context).empty ());
    CHECK (pausingWindows (two, both, context).size () == 2);
    CHECK (pausingWindows (one, { "DP-2" }, context).size () == 1);
    CHECK (pausingWindows (one, {}, context).empty ());
    CHECK_THAT (
	describePausingWindows ({ two[0], two[1] }), ContainsSubstring ("game on DP-2, fullscreen; browser on DP-3")
    );
}
