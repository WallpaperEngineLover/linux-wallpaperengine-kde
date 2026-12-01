#include "FrameDmabufExporter.h"
#include "WallpaperEngine/Render/Helpers/EglExtensions.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>

#include <dlfcn.h>
#include <fcntl.h>

#include <sys/socket.h>
#include <unistd.h>

#include "WallpaperEngine/Logging/Log.h"

using WallpaperEngine::WebBrowser::IPC::DmabufFrame;

namespace WallpaperEngine::Render {
namespace {
    constexpr size_t RING = 4;

    // libgbm is loaded when the first frame is exported, so the engine does not need it to start (or to build)
    struct GbmDevice;
    struct GbmBuffer;

    struct Gbm {
	void* library = nullptr;
	GbmDevice* (*createDevice) (int) = nullptr;
	void (*destroyDevice) (GbmDevice*) = nullptr;
	GbmBuffer* (*createBuffer) (GbmDevice*, uint32_t, uint32_t, uint32_t, uint32_t) = nullptr;
	void (*destroyBuffer) (GbmBuffer*) = nullptr;
	int (*getFd) (GbmBuffer*) = nullptr;
	uint32_t (*getStride) (GbmBuffer*) = nullptr;
    };

    constexpr uint32_t FOURCC_ARGB8888 = 0x34325241;
    constexpr uint32_t GBM_USE_RENDERING = 1u << 2;
    constexpr uint32_t GBM_USE_LINEAR = 1u << 4;
    constexpr uint64_t MODIFIER_LINEAR = 0;

    const Gbm& gbm () {
	static const Gbm loaded = [] {
	    Gbm result;

	    result.library = dlopen ("libgbm.so.1", RTLD_NOW | RTLD_LOCAL);

	    if (result.library == nullptr) {
		return result;
	    }

	    const auto symbol = [&result] (const char* name) { return dlsym (result.library, name); };

	    *reinterpret_cast<void**> (&result.createDevice) = symbol ("gbm_create_device");
	    *reinterpret_cast<void**> (&result.destroyDevice) = symbol ("gbm_device_destroy");
	    *reinterpret_cast<void**> (&result.createBuffer) = symbol ("gbm_bo_create");
	    *reinterpret_cast<void**> (&result.destroyBuffer) = symbol ("gbm_bo_destroy");
	    *reinterpret_cast<void**> (&result.getFd) = symbol ("gbm_bo_get_fd");
	    *reinterpret_cast<void**> (&result.getStride) = symbol ("gbm_bo_get_stride");

	    if (result.createDevice == nullptr || result.destroyDevice == nullptr || result.createBuffer == nullptr
		|| result.destroyBuffer == nullptr || result.getFd == nullptr || result.getStride == nullptr) {
		result.createDevice = nullptr;
	    }

	    return result;
	}();

	return loaded;
    }

    struct Functions {
	PFNEGLCREATEIMAGEKHRPROC createImage = nullptr;
	PFNEGLDESTROYIMAGEKHRPROC destroyImage = nullptr;
	ImageTargetTexture targetTexture = nullptr;
	std::string renderNode;
    };

    Functions queryFunctions () {
	Functions result;
	const EGLDisplay display = eglGetCurrentDisplay ();

	if (display == EGL_NO_DISPLAY || gbm ().createDevice == nullptr) {
	    return result;
	}

	const char* extensions = eglQueryString (display, EGL_EXTENSIONS);

	if (!hasExtension (extensions, "EGL_EXT_image_dma_buf_import")
	    || !hasExtension (extensions, "EGL_KHR_image_base")) {
	    return result;
	}

	const auto queryDisplay
	    = reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC> (eglGetProcAddress ("eglQueryDisplayAttribEXT"));
	const auto queryDevice
	    = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC> (eglGetProcAddress ("eglQueryDeviceStringEXT"));
	EGLAttrib device = 0;

	if (queryDisplay == nullptr || queryDevice == nullptr || !queryDisplay (display, EGL_DEVICE_EXT, &device)) {
	    return result;
	}

	const char* node = queryDevice (reinterpret_cast<EGLDeviceEXT> (device), EGL_DRM_RENDER_NODE_FILE_EXT);

	if (node == nullptr) {
	    return result;
	}

	const bool glImport = hasGlExtension ("GL_OES_EGL_image");

	result.createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC> (eglGetProcAddress ("eglCreateImageKHR"));
	result.destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC> (eglGetProcAddress ("eglDestroyImageKHR"));
	result.targetTexture
	    = reinterpret_cast<ImageTargetTexture> (eglGetProcAddress ("glEGLImageTargetTexture2DOES"));
	result.renderNode = node;

	if (!glImport || result.createImage == nullptr || result.destroyImage == nullptr
	    || result.targetTexture == nullptr) {
	    result = {};
	}

	return result;
    }

    // the answer is the driver's, the same for as long as the display is: the extension lists are walked once
    Functions loadFunctions () {
	static std::mutex guard;
	static EGLDisplay known = EGL_NO_DISPLAY;
	static Functions cached;
	const EGLDisplay display = eglGetCurrentDisplay ();

	if (display == EGL_NO_DISPLAY) {
	    return {};
	}

	std::lock_guard lock (guard);

	if (display != known) {
	    cached = queryFunctions ();
	    known = display;
	}

	return cached;
    }

    // the framebuffer bindings and the switches a blit changes, put back when it is done
    struct BlitState {
	BlitState () {
	    scissor = glIsEnabled (GL_SCISSOR_TEST);
	    glGetIntegerv (GL_READ_FRAMEBUFFER_BINDING, &read);
	    glGetIntegerv (GL_DRAW_FRAMEBUFFER_BINDING, &draw);
	    glGetBooleanv (GL_COLOR_WRITEMASK, colorMask);
	    glGetFloatv (GL_COLOR_CLEAR_VALUE, clearColor);
	}

	~BlitState () {
	    glClearColor (clearColor[0], clearColor[1], clearColor[2], clearColor[3]);
	    glColorMask (colorMask[0], colorMask[1], colorMask[2], colorMask[3]);

	    if (scissor) {
		glEnable (GL_SCISSOR_TEST);
	    }

	    glBindFramebuffer (GL_READ_FRAMEBUFFER, static_cast<GLuint> (read));
	    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, static_cast<GLuint> (draw));
	}

	BlitState (const BlitState&) = delete;
	BlitState& operator= (const BlitState&) = delete;

	GLint read = 0;
	GLint draw = 0;
	GLboolean colorMask[4] = {};
	GLfloat clearColor[4] = {};
	GLboolean scissor = GL_FALSE;
    };
}

bool FrameDmabufExporter::available () { return loadFunctions ().createImage != nullptr; }

FrameDmabufExporter::FrameDmabufExporter (const int socket) : m_socket (socket) { }

FrameDmabufExporter::~FrameDmabufExporter () {
    release ();

    if (m_socket >= 0) {
	close (m_socket);
    }
}

void FrameDmabufExporter::release () {
    const Functions functions = loadFunctions ();

    for (Slot& slot : m_slots) {
	slot.frame.closeAll ();

	if (slot.framebuffer != 0) {
	    glDeleteFramebuffers (1, &slot.framebuffer);
	}

	if (slot.texture != 0) {
	    glDeleteTextures (1, &slot.texture);
	}

	if (slot.image != nullptr && functions.destroyImage != nullptr) {
	    functions.destroyImage (eglGetCurrentDisplay (), slot.image);
	}

	if (slot.buffer != nullptr && gbm ().destroyBuffer != nullptr) {
	    gbm ().destroyBuffer (static_cast<GbmBuffer*> (slot.buffer));
	}
    }

    m_slots.clear ();

    if (m_device != nullptr && gbm ().destroyDevice != nullptr) {
	gbm ().destroyDevice (static_cast<GbmDevice*> (m_device));
	m_device = nullptr;
    }

    if (m_node >= 0) {
	close (m_node);
	m_node = -1;
    }
}

bool FrameDmabufExporter::build (const int width, const int height) {
    release ();

    const Functions functions = loadFunctions ();
    const EGLDisplay display = eglGetCurrentDisplay ();

    if (functions.createImage == nullptr || display == EGL_NO_DISPLAY) {
	return false;
    }

    m_node = open (functions.renderNode.c_str (), O_RDWR | O_CLOEXEC);

    if (m_node < 0) {
	return false;
    }

    m_device = gbm ().createDevice (m_node);

    if (m_device == nullptr) {
	return false;
    }

    GLint previous = 0;
    GLint previousDraw = 0;

    glGetIntegerv (GL_TEXTURE_BINDING_2D, &previous);
    glGetIntegerv (GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
    m_slots.resize (RING);

    const auto fail = [&] {
	glBindTexture (GL_TEXTURE_2D, static_cast<GLuint> (previous));
	glBindFramebuffer (GL_DRAW_FRAMEBUFFER, static_cast<GLuint> (previousDraw));

	return false;
    };

    for (Slot& slot : m_slots) {
	auto* buffer = gbm ().createBuffer (
	    static_cast<GbmDevice*> (m_device), static_cast<uint32_t> (width), static_cast<uint32_t> (height),
	    FOURCC_ARGB8888, GBM_USE_RENDERING | GBM_USE_LINEAR
	);

	if (buffer == nullptr) {
	    return fail ();
	}

	slot.buffer = buffer;

	const int fd = gbm ().getFd (buffer);
	const uint32_t stride = gbm ().getStride (buffer);

	if (fd < 0) {
	    return fail ();
	}

	slot.frame.width = static_cast<uint32_t> (width);
	slot.frame.height = static_cast<uint32_t> (height);
	slot.frame.fourcc = FOURCC_ARGB8888;
	slot.frame.modifier = MODIFIER_LINEAR;
	slot.frame.planeCount = 1;
	slot.frame.fd[0] = fd;
	slot.frame.stride[0] = stride;
	slot.frame.offset[0] = 0;

	const EGLint attributes[] = {
	    EGL_WIDTH,
	    width,
	    EGL_HEIGHT,
	    height,
	    EGL_LINUX_DRM_FOURCC_EXT,
	    static_cast<EGLint> (FOURCC_ARGB8888),
	    EGL_DMA_BUF_PLANE0_FD_EXT,
	    fd,
	    EGL_DMA_BUF_PLANE0_OFFSET_EXT,
	    0,
	    EGL_DMA_BUF_PLANE0_PITCH_EXT,
	    static_cast<EGLint> (stride),
	    EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT,
	    0,
	    EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT,
	    0,
	    EGL_NONE,
	};

	slot.image = functions.createImage (display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attributes);

	if (slot.image == EGL_NO_IMAGE_KHR) {
	    slot.image = nullptr;

	    return fail ();
	}

	glGenTextures (1, &slot.texture);
	glBindTexture (GL_TEXTURE_2D, slot.texture);
	functions.targetTexture (GL_TEXTURE_2D, slot.image);
	glGenFramebuffers (1, &slot.framebuffer);
	glBindFramebuffer (GL_DRAW_FRAMEBUFFER, slot.framebuffer);
	glFramebufferTexture2D (GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, slot.texture, 0);

	if (glCheckFramebufferStatus (GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
	    return fail ();
	}
    }

    glBindTexture (GL_TEXTURE_2D, static_cast<GLuint> (previous));
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, static_cast<GLuint> (previousDraw));
    m_width = width;
    m_height = height;

    return true;
}

void FrameDmabufExporter::readHolding () {
    for (;;) {
	uint64_t holding = 0;
	const ssize_t got = recv (m_socket, &holding, sizeof (holding), MSG_DONTWAIT);

	if (got != static_cast<ssize_t> (sizeof (holding))) {
	    return;
	}

	m_holding = holding;
    }
}

FrameDmabufExporter::Rectangle FrameDmabufExporter::destination (const Piece& piece, const int outputHeight) {
    const int bottom = outputHeight - piece.y - piece.height;

    return { piece.x, piece.source.vflip ? bottom + piece.height : bottom, piece.x + piece.width,
	     piece.source.vflip ? bottom : bottom + piece.height };
}

bool FrameDmabufExporter::ensureSlots (const int width, const int height) {
    if (!m_slots.empty () && width == m_width && height == m_height) {
	return true;
    }

    if (build (width, height)) {
	return true;
    }

    sLog.error ("Cannot export the picture as a dma-buf, the receiver gets none");
    release ();
    m_failed = true;

    return false;
}

FrameDmabufExporter::Slot* FrameDmabufExporter::nextSlot () {
    Slot* target = nullptr;
    uint64_t oldest = UINT64_MAX;

    for (Slot& slot : m_slots) {
	if (m_holding != 0 && slot.lastSequence == m_holding) {
	    continue;
	}

	if (slot.lastSequence < oldest) {
	    oldest = slot.lastSequence;
	    target = &slot;
	}
    }

    return target;
}

void FrameDmabufExporter::blitPiece (const Piece& piece, const int outputHeight) {
    const Source& source = piece.source;
    const Rectangle area = destination (piece, outputHeight);

    glBindFramebuffer (GL_READ_FRAMEBUFFER, source.framebuffer);

    const bool same = source.readWidth == piece.width && source.readHeight == piece.height && source.ustart == 0.0f
	&& source.uend == 1.0f && source.vstart == 0.0f && source.vend == 1.0f;

    glBlitFramebuffer (
	static_cast<GLint> (std::lround (source.ustart * static_cast<float> (source.readWidth))),
	static_cast<GLint> (std::lround (source.vstart * static_cast<float> (source.readHeight))),
	static_cast<GLint> (std::lround (source.uend * static_cast<float> (source.readWidth))),
	static_cast<GLint> (std::lround (source.vend * static_cast<float> (source.readHeight))), area.x0, area.y0,
	area.x1, area.y1, GL_COLOR_BUFFER_BIT, same ? GL_NEAREST : GL_LINEAR
    );
}

void FrameDmabufExporter::drawPieces (const Slot& target, const std::vector<Piece>& pieces, int width, int height) {
    const BlitState saved;

    glDisable (GL_SCISSOR_TEST);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindFramebuffer (GL_DRAW_FRAMEBUFFER, target.framebuffer);

    // bars and slots that have no picture stay black, like the bitmap a screenshot starts from
    const bool whole = pieces.size () == 1 && pieces.front ().x == 0 && pieces.front ().y == 0
	&& pieces.front ().width == width && pieces.front ().height == height;

    if (!whole) {
	glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
	glClear (GL_COLOR_BUFFER_BIT);
    }

    for (const Piece& piece : pieces) {
	blitPiece (piece, height);
    }
}

bool FrameDmabufExporter::publish (const std::vector<Piece>& pieces, const int width, const int height) {
    if (m_failed || m_socket < 0 || width <= 0 || height <= 0 || pieces.empty ()) {
	return false;
    }

    if (std::any_of (pieces.begin (), pieces.end (), [] (const Piece& piece) {
	    return piece.source.framebuffer == 0;
	})) {
	return false;
    }

    if (!ensureSlots (width, height)) {
	return false;
    }

    readHolding ();

    // a buffer the receiver is drawing from is not written; the others are taken in turn
    Slot* target = nextSlot ();

    if (target == nullptr) {
	return true;
    }

    drawPieces (*target, pieces, width, height);

    // the receiver reads the memory the moment it has the descriptor: the GPU is done first
    glFinish ();

    m_sequence++;
    target->lastSequence = m_sequence;
    target->frame.sequence = m_sequence;
    (void)WebBrowser::IPC::sendDmabufFrame (m_socket, target->frame);

    return true;
}
}
