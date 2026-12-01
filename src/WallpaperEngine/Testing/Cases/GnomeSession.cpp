#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <optional>
#include <string>

#include "TestSupport.h"
#include "WallpaperEngine/Desktop/GnomeShell.h"

using WallpaperEngine::Desktop::isGnomeSession;

namespace {
bool withDesktop (const char* value) {
    const WallpaperEngine::Testing::EnvGuard desktop ("XDG_CURRENT_DESKTOP", value);

    return isGnomeSession ();
}
}

TEST_CASE ("isGnomeSession finds GNOME anywhere in the XDG_CURRENT_DESKTOP list") {
    CHECK (withDesktop ("GNOME"));
    CHECK (withDesktop ("ubuntu:GNOME"));
    CHECK (withDesktop ("GNOME-Classic:GNOME"));
    CHECK (withDesktop ("GNOME:extra"));
}

TEST_CASE ("isGnomeSession only takes whole entries") {
    CHECK_FALSE (withDesktop (nullptr));
    CHECK_FALSE (withDesktop (""));
    CHECK_FALSE (withDesktop ("KDE"));
    CHECK_FALSE (withDesktop ("GNOME-Flashback"));
    CHECK_FALSE (withDesktop ("X-Cinnamon"));
    CHECK_FALSE (withDesktop ("Budgie:GNOME-ish"));
}
