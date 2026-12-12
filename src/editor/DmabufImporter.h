#pragma once

#include <list>
#include <memory>
#include <optional>

#include <QOpenGLExtraFunctions>
#include <QSize>
#include <QString>

#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

namespace Editor {
class DmabufImporter : protected QOpenGLExtraFunctions {
public:
    [[nodiscard]] static bool available ();
    // the render node of the EGL display Qt draws this application's GL widgets with, empty when EGL cannot tell
    // (no EGL, no EGL_EXT_device_query, a software renderer); none at all on NVIDIA (Qt draws on NVIDIA's driver or
    // the node belongs to it), GPU sharing is only trusted on AMD and Intel
    [[nodiscard]] static std::optional<QString> sharingNode ();

    DmabufImporter ();
    ~DmabufImporter ();

    DmabufImporter (const DmabufImporter&) = delete;
    DmabufImporter& operator= (const DmabufImporter&) = delete;

    [[nodiscard]] GLuint textureFor (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame);

    [[nodiscard]] QImage grab (GLuint texture, QSize size);

private:
    struct Entry;

    void drop (Entry& entry);

    std::list<std::unique_ptr<Entry>> m_entries;
    void* m_display = nullptr;
    bool m_errorLogged = false;
};
}
