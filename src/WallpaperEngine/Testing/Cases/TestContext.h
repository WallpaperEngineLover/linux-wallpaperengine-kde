#pragma once

#include "WallpaperEngine/Application/ApplicationContext.h"

namespace WallpaperEngine::Testing {
inline Application::ApplicationContext makeContext () {
    static const char* argv[] = { "linux-wallpaperengine" };

    return { 1, const_cast<char**> (argv) };
}
}
