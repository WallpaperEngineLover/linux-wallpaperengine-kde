#include "PreviewGlWidget.h"

#include "DmabufImporter.h"
#include "ViewportWidget.h"

#include <QMatrix4x4>
#include <QOpenGLContext>
#include <QOpenGLFunctions>

namespace Editor {
PreviewGlWidget::PreviewGlWidget (ViewportWidget* viewport, QWidget* parent) :
    QOpenGLWidget (parent), m_viewport (viewport) {
    setAttribute (Qt::WA_TransparentForMouseEvents);
}

PreviewGlWidget::~PreviewGlWidget () {
    if (m_importer != nullptr && isValid ()) {
	makeCurrent ();
	m_blitter.destroy ();
	m_importer.reset ();
	doneCurrent ();
    }
}

void PreviewGlWidget::initializeGL () { m_blitter.create (); }

PreviewGlWidget::Result PreviewGlWidget::present (const WallpaperEngine::WebBrowser::IPC::DmabufFrame& frame) {
    if (!isValid ()) {
	return Result::NotReady;
    }

    makeCurrent ();

    if (m_importer == nullptr) {
	if (!DmabufImporter::available ()) {
	    doneCurrent ();

	    return Result::Unavailable;
	}

	m_importer = std::make_unique<DmabufImporter> ();
    }

    const GLuint texture = m_importer->textureFor (frame);

    doneCurrent ();

    if (texture == 0) {
	return Result::Unavailable;
    }

    m_texture = texture;
    m_size = QSize (static_cast<int> (frame.width), static_cast<int> (frame.height));
    emit holding (frame.sequence);
    update ();

    return Result::Shown;
}

void PreviewGlWidget::paintGL () {
    auto* functions = context ()->functions ();

    functions->glClearColor (0x14 / 255.0f, 0x16 / 255.0f, 0x1a / 255.0f, 1.0f);
    functions->glClear (GL_COLOR_BUFFER_BIT);

    if (m_texture == 0 || !m_blitter.isCreated ()) {
	return;
    }

    const qreal ratio = devicePixelRatioF ();
    const QRectF area = m_viewport->sceneRect ();
    const QRectF device (area.x () * ratio, area.y () * ratio, area.width () * ratio, area.height () * ratio);
    const QSize whole (static_cast<int> (width () * ratio), static_cast<int> (height () * ratio));

    functions->glViewport (0, 0, whole.width (), whole.height ());
    m_blitter.bind ();
    m_blitter.blit (
	m_texture, QOpenGLTextureBlitter::targetTransform (device.toAlignedRect (), QRect (QPoint (0, 0), whole)),
	QOpenGLTextureBlitter::OriginBottomLeft
    );
    m_blitter.release ();
}

QImage PreviewGlWidget::picture () {
    if (m_texture == 0 || !isValid () || m_importer == nullptr) {
	return {};
    }

    makeCurrent ();

    const QImage image = m_importer->grab (m_texture, m_size);

    doneCurrent ();

    return image;
}
}
