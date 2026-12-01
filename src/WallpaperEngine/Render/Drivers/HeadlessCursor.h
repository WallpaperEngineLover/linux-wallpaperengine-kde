#pragma once

#include <cstdio>
#include <optional>
#include <string>

namespace WallpaperEngine::Render::Drivers {
struct HeadlessCursor {
    double x = 0.5;
    double y = 0.5;
    bool down = false;
};

inline std::optional<HeadlessCursor> parseHeadlessCursor (const std::string& text) {
    HeadlessCursor cursor;
    char button = 0;
    const int fields = std::sscanf (text.c_str (), "%lf,%lf,%c", &cursor.x, &cursor.y, &button);

    if (fields < 2) {
	return std::nullopt;
    }

    cursor.down = fields == 3 && button == 'd';

    return cursor;
}
}
