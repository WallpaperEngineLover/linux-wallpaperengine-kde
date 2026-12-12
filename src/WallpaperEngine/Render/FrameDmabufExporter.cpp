#include "FrameDmabufExporter.h"
#include "GpuVendor.h"
#include "WallpaperEngine/Render/Helpers/EglExtensions.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include <dlfcn.h>
#include <fcntl.h>

#include <sys/socket.h>
#include <unistd.h>

#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/WebBrowser/IPC/DmabufImageAttributes.h"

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
	// tiled buffers, all present or none
	GbmBuffer* (*createWithModifiers) (GbmDevice*, uint32_t, uint32_t, uint32_t, const uint64_t*, unsigned)
	    = nullptr;
	uint64_t (*getModifier) (GbmBuffer*) = nullptr;
	int (*getPlaneCount) (GbmBuffer*) = nullptr;
	int (*getFdForPlane) (GbmBuffer*, int) = nullptr;
	uint32_t (*getStrideForPlane) (GbmBuffer*, int) = nullptr;
	uint32_t (*getOffset) (GbmBuffer*, int) = nullptr;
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

	    *reinterpret_cast<void**> (&result.createWithModifiers) = symbol ("gbm_bo_create_with_modifiers");
	    *reinterpret_cast<void**> (&result.getModifier) = symbol ("gbm_bo_get_modifier");
	    *reinterpret_cast<void**> (&result.getPlaneCount) = symbol ("gbm_bo_get_plane_count");
	    *reinterpret_cast<void**> (&result.getFdForPlane) = symbol ("gbm_bo_get_fd_for_plane");
	    *reinterpret_cast<void**> (&result.getStrideForPlane) = symbol ("gbm_bo_get_stride_for_plane");
	    *reinterpret_cast<void**> (&result.getOffset) = symbol ("gbm_bo_get_offset");

	    if (result.getModifier == nullptr || result.getPlaneCount == nullptr || result.getFdForPlane == nullptr
		|| result.getStrideForPlane == nullptr || result.getOffset == nullptr) {
		result.createWithModifiers = nullptr;
	    }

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
	// what the driver can render ARGB8888 into, empty without EGL_EXT_image_dma_buf_import_modifiers
	std::vector<uint64_t> modifiers;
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

	const std::string node = renderNodeOf (display);

	if (node.empty ()) {
	    return result;
	}

	const bool glImport = hasGlExtension ("GL_OES_EGL_image");

	result.createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC> (eglGetProcAddress ("eglCreateImageKHR"));
	result.destroyImage = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC> (eglGetProcAddress ("eglDestroyImageKHR"));
	result.targetTexture
	    = reinterpret_cast<ImageTargetTexture> (eglGetProcAddress ("glEGLImageTargetTexture2DOES"));
	result.renderNode = node;

	if (hasExtension (extensions, "EGL_EXT_image_dma_buf_import_modifiers")) {
	    const auto queryModifiers = reinterpret_cast<PFNEGLQUERYDMABUFMODIFIERSEXTPROC> (
		eglGetProcAddress ("eglQueryDmaBufModifiersEXT")
	    );
	    EGLint count = 0;

	    if (queryModifiers != nullptr
		&& queryModifiers (display, static_cast<EGLint> (FOURCC_ARGB8888), 0, nullptr, nullptr, &count)
		&& count > 0) {
		std::vector<EGLuint64KHR> all (static_cast<size_t> (count));
		std::vector<EGLBoolean> externalOnly (static_cast<size_t> (count));

		if (queryModifiers (
			display, static_cast<EGLint> (FOURCC_ARGB8888), count, all.data (), externalOnly.data (), &count
		    )) {
		    for (EGLint i = 0; i < count; i++) {
			// a buffer only sampled as an external image cannot be drawn into
			if (!externalOnly[static_cast<size_t> (i)]) {
			    result.modifiers.push_back (all[static_cast<size_t> (i)]);
			}
		    }
		}
	    }
	}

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

bool FrameDmabufExporter::available () {
    return !GpuVendor::nvidiaContext () && loadFunctions ().createImage != nullptr;
}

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

bool FrameDmabufExporter::build (const int width, const int height, const bool tiled) {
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
	GbmBuffer* buffer = tiled
	    ? gbm ().createWithModifiers (
		  static_cast<GbmDevice*> (m_device), static_cast<uint32_t> (width), static_cast<uint32_t> (height),
		  FOURCC_ARGB8888, functions.modifiers.data (), static_cast<unsigned> (functions.modifiers.size ())
	      )
	    : gbm ().createBuffer (
		  static_cast<GbmDevice*> (m_device), static_cast<uint32_t> (width), static_cast<uint32_t> (height),
		  FOURCC_ARGB8888, GBM_USE_RENDERING | GBM_USE_LINEAR
	      );

	if (buffer == nullptr) {
	    return fail ();
	}

	slot.buffer = buffer;
	slot.frame.width = static_cast<uint32_t> (width);
	slot.frame.height = static_cast<uint32_t> (height);
	slot.frame.fourcc = FOURCC_ARGB8888;

	if (tiled) {
	    const int planes = gbm ().getPlaneCount (buffer);

	    if (planes < 1 || planes > WallpaperEngine::WebBrowser::IPC::DmabufFrame::MAX_PLANES) {
		return fail ();
	    }

	    slot.frame.modifier = gbm ().getModifier (buffer);
	    slot.frame.planeCount = planes;

	    for (int plane = 0; plane < planes; plane++) {
		slot.frame.fd[plane] = gbm ().getFdForPlane (buffer, plane);
		slot.frame.stride[plane] = gbm ().getStrideForPlane (buffer, plane);
		slot.frame.offset[plane] = gbm ().getOffset (buffer, plane);

		if (slot.frame.fd[plane] < 0) {
		    return fail ();
		}
	    }
	} else {
	    const int fd = gbm ().getFd (buffer);

	    if (fd < 0) {
		return fail ();
	    }

	    slot.frame.modifier = MODIFIER_LINEAR;
	    slot.frame.planeCount = 1;
	    slot.frame.fd[0] = fd;
	    slot.frame.stride[0] = gbm ().getStride (buffer);
	    slot.frame.offset[0] = 0;
	}

	// a linear buffer names its modifier too where the display takes one, the driver's implicit one may be tiled
	EGLint attributes[WallpaperEngine::WebBrowser::IPC::DMABUF_ATTRIBUTE_COUNT];
	WallpaperEngine::WebBrowser::IPC::dmabufImageAttributes (
	    slot.frame, tiled || !functions.modifiers.empty (), attributes
	);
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

    // linear unless LWE_DMABUF_TILED asks for tiled: tiled is faster to draw into but only imports on the GPU that
    // made it, and the receiver may be on another one; tiled falls back to linear when the buffer cannot be made
    const char* wanted = std::getenv ("LWE_DMABUF_TILED");
    const bool tiled = wanted != nullptr && *wanted != 0 && std::strcmp (wanted, "0") != 0
	&& gbm ().createWithModifiers != nullptr && !loadFunctions ().modifiers.empty ();

    if (tiled && build (width, height, true)) {
	return true;
    }

    if (build (width, height, false)) {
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

std::vector<FrameDmabufExporter::Span> FrameDmabufExporter::spans (
    const float start, const float end, const int from, const int to, const OutputWrap wrap, const int readSize
) {
    // a frame zoomed out this far repeats more often than is worth drawing
    constexpr int MOST = 256;
    std::vector<Span> out;

    if (start == end || from == to || readSize <= 0) {
	return out;
    }

    const auto at = [&] (float value) {
	return from + static_cast<int> (std::lround ((value - start) / (end - start) * static_cast<float> (to - from)));
    };
    std::vector<float> cuts { start };

    if (start < end) {
	for (long k = std::lround (std::floor (start)) + 1; static_cast<float> (k) < end && cuts.size () <= MOST; k++) {
	    cuts.push_back (static_cast<float> (k));
	}
    } else {
	for (long k = std::lround (std::ceil (start)) - 1; static_cast<float> (k) > end && cuts.size () <= MOST; k--) {
	    cuts.push_back (static_cast<float> (k));
	}
    }

    cuts.push_back (end);

    const float texel = 1.0f / static_cast<float> (readSize);

    for (size_t i = 0; i + 1 < cuts.size (); i++) {
	const float a = cuts[i];
	const float b = cuts[i + 1];
	Span span { .at0 = at (a), .at1 = at (b) };

	if (span.at0 == span.at1) {
	    continue;
	}

	const float cell = std::floor (std::min (a, b));

	if (showsBorder ((a + b) * 0.5, wrap)) {
	    span.border = true;
	} else if (cell == 0.0f || wrap == OutputWrap::Repeat) {
	    // past MOST cuts the last span covers many repeats: it shows one, a blit outside the frame reads nothing
	    span.from = std::clamp (a - cell, 0.0f, 1.0f);
	    span.to = std::clamp (b - cell, 0.0f, 1.0f);
	} else {
	    span.from = cell < 0.0f ? 0.0f : 1.0f - texel;
	    span.to = cell < 0.0f ? texel : 1.0f;
	}

	out.push_back (span);
    }

    return out;
}

void FrameDmabufExporter::blitPiece (const Piece& piece, const int outputHeight) {
    const Source& source = piece.source;
    const Rectangle area = destination (piece, outputHeight);
    const auto columns = spans (source.ustart, source.uend, area.x0, area.x1, source.wrap, source.readWidth);
    const auto rows = spans (source.vstart, source.vend, area.y0, area.y1, source.wrap, source.readHeight);
    const bool same = source.readWidth == piece.width && source.readHeight == piece.height && source.ustart == 0.0f
	&& source.uend == 1.0f && source.vstart == 0.0f && source.vend == 1.0f;

    glBindFramebuffer (GL_READ_FRAMEBUFFER, source.framebuffer);

    for (const Span& row : rows) {
	for (const Span& column : columns) {
	    if (row.border || column.border) {
		glEnable (GL_SCISSOR_TEST);
		glScissor (
		    std::min (column.at0, column.at1), std::min (row.at0, row.at1), std::abs (column.at1 - column.at0),
		    std::abs (row.at1 - row.at0)
		);
		glClearColor (source.border.r, source.border.g, source.border.b, 1.0f);
		glClear (GL_COLOR_BUFFER_BIT);
		glDisable (GL_SCISSOR_TEST);
		continue;
	    }

	    glBlitFramebuffer (
		static_cast<GLint> (std::lround (column.from * static_cast<float> (source.readWidth))),
		static_cast<GLint> (std::lround (row.from * static_cast<float> (source.readHeight))),
		static_cast<GLint> (std::lround (column.to * static_cast<float> (source.readWidth))),
		static_cast<GLint> (std::lround (row.to * static_cast<float> (source.readHeight))), column.at0, row.at0,
		column.at1, row.at1, GL_COLOR_BUFFER_BIT, same ? GL_NEAREST : GL_LINEAR
	    );
	}
    }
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
