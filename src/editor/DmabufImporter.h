#pragma once

#include <list>
#include <memory>

#include <QOpenGLExtraFunctions>
#include <QSize>

#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

namespace Editor {
class DmabufImporter : protected QOpenGLExtraFunctions {
public:
    [[nodiscard]] static bool available ();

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
