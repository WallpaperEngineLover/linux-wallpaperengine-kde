#pragma once

#include "WallpaperEngine/Debugging/ThreadSafety.h"

namespace WallpaperEngine::WebBrowser::CEF {
inline Debugging::Mutex& propertyValues () {
    static Debugging::Mutex mutex;
    return mutex;
}
}
