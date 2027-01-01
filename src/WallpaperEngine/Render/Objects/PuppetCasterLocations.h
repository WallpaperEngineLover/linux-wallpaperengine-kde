#pragma once

#include <array>

#include <GL/glew.h>

namespace WallpaperEngine::Render::Objects {
struct PuppetCasterLocations {
    GLint position = -1;
    GLint texCoord = -1;
    GLint vertexAlpha = -1;
    std::array<GLint, 3> meshAttributes { -1, -1, -1 };
    std::array<GLint, 6> meshSwitches { -1, -1, -1, -1, -1, -1 };
    GLint modelViewProjection = -1;
    GLint alphaTest = -1;
    GLint alphaScale = -1;
};
}
