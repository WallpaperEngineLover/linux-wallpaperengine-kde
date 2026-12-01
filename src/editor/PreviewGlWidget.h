#pragma once

#include <memory>

#include <QOpenGLTextureBlitter>
#include <QOpenGLWidget>

#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

namespace Editor {
class DmabufImporter;
class ViewportWidget;

// The live preview drawn by the GPU: the engine's pictures arrive as dma-buf, are imported as textures of this widget's
// context and blitted into the scene's rectangle (the one the viewport's overlay uses), nothing is read back to the
// CPU. The widget sits under the transparent ViewportWidget, which draws the grid, guides, handles and the like on top.
class PreviewGlWidget : public QOpenGLWidget {
    Q_OBJECT

public:
    enum class Result { Shown, NotReady, Unavailable };

    explicit PreviewGlWidget (ViewportWidget* viewport, QWidget* parent = nullptr);
    ~PreviewGlWidget () override;

    // shows the picture of a frame (the caller closes its descriptors); NotReady until the context exists (try the next
    // frame), Unavailable when this context cannot import dma-bufs (EGL is needed) or the driver refuses the buffer
    Result present (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame);

    [[nodiscard]] bool hasPicture () const { return m_texture != 0; }
    QImage picture ();

signals:
    // the sequence of the frame whose buffer is drawn from now on: the engine does not write it
    void holding (quint64 sequence);

protected:
    void initializeGL () override;
    void paintGL () override;

private:
    ViewportWidget* m_viewport;
    std::unique_ptr<DmabufImporter> m_importer;
    QOpenGLTextureBlitter m_blitter;
    GLuint m_texture = 0;
    QSize m_size;
};
}
