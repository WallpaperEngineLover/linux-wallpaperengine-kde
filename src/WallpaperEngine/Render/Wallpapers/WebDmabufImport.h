#pragma once

#include <GL/glew.h>
#include <cstdint>
#include <list>
#include <memory>

#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

namespace WallpaperEngine::Render::Wallpapers {
// main process side of --web-frames dmabuf: imports the web host's GPU buffers through EGL_EXT_image_dma_buf_import
// and copies them into the wallpaper's frame buffer with the GPU; the pixels never visit the CPU. The host's browser
// reuses a few buffers, so imported ones are kept by the buffer's identity and dropped when it stops coming
class WebDmabufImport {
public:
    [[nodiscard]] static bool available ();

    WebDmabufImport ();
    ~WebDmabufImport ();

    [[nodiscard]] bool copyTo (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame, GLuint framebuffer);

    [[nodiscard]] bool framebufferHasContent (GLuint framebuffer, uint32_t width, uint32_t height);

private:
    struct Entry;

    Entry* find (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame);
    Entry* import (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame);

    std::list<std::unique_ptr<Entry>> m_entries;
    void* m_display;
    GLuint m_readFramebuffer = 0;
    GLuint m_gridFramebuffer = 0;
    GLuint m_gridTexture = 0;
    bool m_errorLogged = false;
};
}
