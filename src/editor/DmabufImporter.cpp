#include "DmabufImporter.h"

#include "WallpaperEngine/Render/GpuVendor.h"
#include "WallpaperEngine/Render/Helpers/EglDevice.h"
#include "WallpaperEngine/WebBrowser/IPC/DmabufImageAttributes.h"

#include <sys/stat.h>

#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>

#include <iostream>

using WallpaperEngine::WebBrowser::IPC::DmabufFrame;

namespace Editor {
using WallpaperEngine::Render::hasExtension;

namespace {
    // the engine cycles through four buffers
    constexpr size_t MAX_ENTRIES = 8;

    using ImageTargetTexture = void (*) (GLenum target, void* image);

    struct Functions {
	PFNEGLCREATEIMAGEKHRPROC createImage = nullptr;
	PFNEGLDESTROYIMAGEKHRPROC destroyImage = nullptr;
	ImageTargetTexture targetTexture = nullptr;
	bool modifiers = false;
    };

    Functions queryFunctions (EGLDisplay display) {
	Functions result;

	if (QOpenGLContext::currentContext () == nullptr) {
	    return result;
	}

	const char* eglExtensions = eglQueryString (display, EGL_EXTENSIONS);

	if (!hasExtension (eglExtensions, "EGL_EXT_image_dma_buf_import")
	    || !hasExtension (eglExtensions, "EGL_KHR_image_base")
	    || !QOpenGLContext::currentContext ()->hasExtension ("GL_OES_EGL_image")) {
	    return result;
	}

	result.createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC> (eglGetProcAddress ("eglCreateImageKHR"));
	result.destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC> (eglGetProcAddress ("eglDestroyImageKHR"));
	result.targetTexture
	    = reinterpret_cast<ImageTargetTexture> (eglGetProcAddress ("glEGLImageTargetTexture2DOES"));
	result.modifiers = hasExtension (eglExtensions, "EGL_EXT_image_dma_buf_import_modifiers");

	if (result.createImage == nullptr || result.destroyImage == nullptr || result.targetTexture == nullptr) {
	    result = {};
	}

	return result;
    }

    // only the GUI thread previews, so no lock
    Functions loadFunctions () {
	static EGLDisplay known = EGL_NO_DISPLAY;
	static Functions cached;
	const EGLDisplay display = eglGetCurrentDisplay ();

	if (display == EGL_NO_DISPLAY) {
	    return {};
	}

	if (display != known) {
	    cached = queryFunctions (display);
	    known = display;
	}

	return cached;
    }
}

struct DmabufImporter::Entry {
    dev_t device = 0;
    ino_t inode = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fourcc = 0;
    uint64_t modifier = 0;
    uint32_t stride = 0;
    uint64_t offset = 0;
    EGLImageKHR image = EGL_NO_IMAGE_KHR;
    GLuint texture = 0;
};

bool DmabufImporter::available () { return loadFunctions ().createImage != nullptr; }

std::optional<QString> DmabufImporter::sharingNode () {
    QOffscreenSurface surface;
    QOpenGLContext context;

    surface.create ();

    if (!context.create () || !context.makeCurrent (&surface)) {
	return QString ();
    }

    const auto* vendor = reinterpret_cast<const char*> (context.functions ()->glGetString (GL_VENDOR));
    const bool nvidia = WallpaperEngine::Render::GpuVendor::nvidiaVendor (vendor);
    const std::string node = WallpaperEngine::Render::renderNodeOf (eglGetCurrentDisplay ());

    context.doneCurrent ();

    if (nvidia || WallpaperEngine::Render::GpuVendor::nvidiaNode (node)) {
	return std::nullopt;
    }

    return QString::fromStdString (node);
}

DmabufImporter::DmabufImporter () : m_display (eglGetCurrentDisplay ()) { initializeOpenGLFunctions (); }

DmabufImporter::~DmabufImporter () {
    for (auto& entry : m_entries) {
	drop (*entry);
    }
}

void DmabufImporter::drop (Entry& entry) {
    if (entry.texture != 0) {
	glDeleteTextures (1, &entry.texture);
	entry.texture = 0;
    }

    const auto destroyImage = loadFunctions ().destroyImage;

    if (entry.image != EGL_NO_IMAGE_KHR && destroyImage != nullptr) {
	destroyImage (m_display, entry.image);
	entry.image = EGL_NO_IMAGE_KHR;
    }
}

GLuint DmabufImporter::textureFor (const DmabufFrame& frame) {
    const Functions functions = loadFunctions ();
    struct stat info {};

    // a tiled buffer read without its modifier would come out scrambled rather than fail
    if (functions.createImage == nullptr || frame.planeCount < 1 || frame.fd[0] < 0 || fstat (frame.fd[0], &info) != 0
	|| (!functions.modifiers && frame.modifier != 0)) {
	return 0;
    }

    for (auto it = m_entries.begin (); it != m_entries.end (); ++it) {
	const Entry& entry = **it;

	if (entry.device == info.st_dev && entry.inode == info.st_ino && entry.width == frame.width
	    && entry.height == frame.height && entry.fourcc == frame.fourcc && entry.modifier == frame.modifier
	    && entry.stride == frame.stride[0] && entry.offset == frame.offset[0]) {
	    m_entries.splice (m_entries.begin (), m_entries, it);

	    return m_entries.front ()->texture;
	}
    }

    EGLint attributes[WallpaperEngine::WebBrowser::IPC::DMABUF_ATTRIBUTE_COUNT];

    WallpaperEngine::WebBrowser::IPC::dmabufImageAttributes (frame, functions.modifiers, attributes);

    const EGLImageKHR image
	= functions.createImage (m_display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attributes);

    if (image == EGL_NO_IMAGE_KHR) {
	if (!m_errorLogged) {
	    m_errorLogged = true;
	    std::cerr << "dma-buf preview: eglCreateImage failed (EGL error 0x" << std::hex << eglGetError ()
		      << std::dec << ") for a " << frame.width << "x" << frame.height << " buffer, fourcc 0x"
		      << std::hex << frame.fourcc << ", modifier 0x" << frame.modifier << std::dec << std::endl;
	}

	return 0;
    }

    // buffers of another size are a resize behind us
    for (auto it = m_entries.begin (); it != m_entries.end ();) {
	if ((*it)->width != frame.width || (*it)->height != frame.height) {
	    drop (**it);
	    it = m_entries.erase (it);
	} else {
	    ++it;
	}
    }

    auto entry = std::make_unique<Entry> ();

    entry->device = info.st_dev;
    entry->inode = info.st_ino;
    entry->width = frame.width;
    entry->height = frame.height;
    entry->fourcc = frame.fourcc;
    entry->modifier = frame.modifier;
    entry->stride = frame.stride[0];
    entry->offset = frame.offset[0];
    entry->image = image;

    GLint previous = 0;

    glGetIntegerv (GL_TEXTURE_BINDING_2D, &previous);
    glGenTextures (1, &entry->texture);
    glBindTexture (GL_TEXTURE_2D, entry->texture);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    while (glGetError () != GL_NO_ERROR) { }

    functions.targetTexture (GL_TEXTURE_2D, image);

    const GLenum error = glGetError ();

    glBindTexture (GL_TEXTURE_2D, static_cast<GLuint> (previous));

    if (error != GL_NO_ERROR) {
	if (!m_errorLogged) {
	    m_errorLogged = true;
	    std::cerr << "dma-buf preview: the GL driver refused the imported buffer (GL error 0x" << std::hex << error
		      << std::dec << ")" << std::endl;
	}

	drop (*entry);

	return 0;
    }

    m_entries.push_front (std::move (entry));

    if (m_entries.size () > MAX_ENTRIES) {
	drop (*m_entries.back ());
	m_entries.pop_back ();
    }

    return m_entries.front ()->texture;
}

QImage DmabufImporter::grab (const GLuint texture, const QSize size) {
    if (texture == 0 || size.isEmpty ()) {
	return {};
    }

    GLint previousFramebuffer = 0;
    GLuint framebuffer = 0;

    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    glGenFramebuffers (1, &framebuffer);
    glBindFramebuffer (GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

    QImage picture;

    if (glCheckFramebufferStatus (GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
	QImage raw (size, QImage::Format_RGBA8888);

	glPixelStorei (GL_PACK_ALIGNMENT, 1);
	glReadPixels (0, 0, size.width (), size.height (), GL_RGBA, GL_UNSIGNED_BYTE, raw.bits ());
	// GL's row 0 is the bottom of the picture
	picture = raw.mirrored (false, true).convertToFormat (QImage::Format_RGB32);
    }

    glBindFramebuffer (GL_FRAMEBUFFER, static_cast<GLuint> (previousFramebuffer));
    glDeleteFramebuffers (1, &framebuffer);

    return picture;
}
}
