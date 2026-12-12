// Starts the engine with --screenshot-dmabuf-fd on a socket pair, imports the dma-buf pictures it sends into a surfaceless EGL
// context on a render node and writes one of them as a PPM (top row first), with the rate it came at. Checks the engine's
// frame exporter without Qt.
//
//   dmabuf_probe <out.ppm> <frames to wait> <engine> [engine args...]        (build: tools/dmabuf/build.sh)
//
// The engine is started like the editor starts it (headless, no desktop variables: the caller sets the environment).
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#define GL_GLEXT_PROTOTYPES 1
#include <GL/glext.h>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

using namespace WallpaperEngine::WebBrowser::IPC;

int main (int argc, char** argv) {
    if (argc < 4) {
	std::fprintf (stderr, "usage: dmabuf_probe <out.ppm> <frames> <engine> [engine args...]\n");
	return 2;
    }

    const std::string out = argv[1];
    const int want = std::atoi (argv[2]);
    int mainEnd = -1, hostEnd = -1;

    if (!makeDmabufSocketPair (mainEnd, hostEnd)) {
	return 2;
    }

    // the host end has to survive the exec
    fcntl (hostEnd, F_SETFD, 0);

    const pid_t child = fork ();

    if (child == 0) {
	close (mainEnd);

	std::vector<std::string> args = { argv[3] };

	for (int i = 4; i < argc; i++) {
	    args.push_back (argv[i]);
	}

	args.insert (args.end (), { "--screenshot-dmabuf-fd", std::to_string (hostEnd) });

	std::vector<char*> raw;

	for (auto& a : args) {
	    raw.push_back (a.data ());
	}

	raw.push_back (nullptr);
	execv (raw[0], raw.data ());
	_exit (127);
    }

    close (hostEnd);

    const auto getDevices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC> (eglGetProcAddress ("eglQueryDevicesEXT"));
    const auto getPlatformDisplay
	= reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC> (eglGetProcAddress ("eglGetPlatformDisplayEXT"));
    EGLDeviceEXT devices[8];
    EGLint deviceCount = 0;

    if (getDevices == nullptr || !getDevices (8, devices, &deviceCount) || deviceCount < 1) {
	std::fprintf (stderr, "no EGL device\n");
	return 3;
    }

    EGLDisplay display = EGL_NO_DISPLAY;

    const auto deviceString
	= reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC> (eglGetProcAddress ("eglQueryDeviceStringEXT"));
    const char* wanted = std::getenv ("LWE_HEADLESS_DEVICE");

    // the engine's GPU (LWE_HEADLESS_DEVICE, else the card of the boot display, as the engine picks): a tiled buffer only
    // imports there
    const auto bootVga = [] (const char* node) {
	const std::string name = std::string (node).substr (std::string (node).rfind ('/') + 1);
	std::FILE* file = std::fopen (("/sys/class/drm/" + name + "/device/boot_vga").c_str (), "r");
	int value = 0;

	if (file != nullptr) {
	    value = std::fgetc (file) == '1';
	    std::fclose (file);
	}

	return value != 0;
    };

    for (int pass = 0; pass < 2 && display == EGL_NO_DISPLAY; pass++)
    for (EGLint i = 0; i < deviceCount && display == EGL_NO_DISPLAY; i++) {
	const char* node = deviceString != nullptr ? deviceString (devices[i], EGL_DRM_RENDER_NODE_FILE_EXT) : nullptr;

	if (node == nullptr || (wanted != nullptr && *wanted != 0 && std::strcmp (node, wanted) != 0)
	    || ((wanted == nullptr || *wanted == 0) && pass == 0 && !bootVga (node))) {
	    continue;
	}

	display = getPlatformDisplay (EGL_PLATFORM_DEVICE_EXT, devices[i], nullptr);

	if (display != EGL_NO_DISPLAY && !eglInitialize (display, nullptr, nullptr)) {
	    display = EGL_NO_DISPLAY;
	}
    }

    eglBindAPI (EGL_OPENGL_API);

    const EGLint configAttributes[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
    EGLConfig config;
    EGLint configs = 0;

    eglChooseConfig (display, configAttributes, &config, 1, &configs);

    const EGLContext context = eglCreateContext (display, config, EGL_NO_CONTEXT, nullptr);

    if (context == EGL_NO_CONTEXT || !eglMakeCurrent (display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) {
	std::fprintf (stderr, "no EGL context\n");
	return 3;
    }

    const auto createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC> (eglGetProcAddress ("eglCreateImageKHR"));
    const auto target
	= reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC> (eglGetProcAddress ("glEGLImageTargetTexture2DOES"));
    int got = 0;
    bool wrote = false;
    const auto started = std::chrono::steady_clock::now ();
    std::chrono::steady_clock::time_point first;

    for (;;) {
	pollfd waiting = { mainEnd, POLLIN, 0 };

	if (poll (&waiting, 1, 100) <= 0 && waitpid (child, nullptr, WNOHANG) == child) {
	    break;
	}

	bool closed = false;
	auto frame = receiveLatestDmabufFrame (mainEnd, 16384, 16384, closed);

	if (closed) {
	    break;
	}

	if (!frame) {
	    if (std::chrono::steady_clock::now () - started > std::chrono::seconds (60)) {
		break;
	    }

	    continue;
	}

	if (got == 0) {
	    first = std::chrono::steady_clock::now ();
	}

	got++;

	if (got >= want && !wrote) {
	    std::fprintf (stderr, "frame %ux%u fourcc %x modifier %llx planes %d stride %u offset %llu; EGL: %s\n", frame->width, frame->height, frame->fourcc, static_cast<unsigned long long> (frame->modifier), frame->planeCount, frame->stride[0], static_cast<unsigned long long> (frame->offset[0]), eglQueryString (display, EGL_EXTENSIONS));
	    EGLint attributes[64];
	    int n = 0;
	    const auto add = [&] (EGLint a, EGLint b) {
		attributes[n++] = a;
		attributes[n++] = b;
	    };

	    add (EGL_WIDTH, static_cast<EGLint> (frame->width));
	    add (EGL_HEIGHT, static_cast<EGLint> (frame->height));
	    add (EGL_LINUX_DRM_FOURCC_EXT, static_cast<EGLint> (frame->fourcc));
	    add (EGL_DMA_BUF_PLANE0_FD_EXT, frame->fd[0]);
	    add (EGL_DMA_BUF_PLANE0_OFFSET_EXT, static_cast<EGLint> (frame->offset[0]));
	    add (EGL_DMA_BUF_PLANE0_PITCH_EXT, static_cast<EGLint> (frame->stride[0]));
	    // the driver exports no modifier (INVALID) for an implicitly tiled buffer: the import must not name one either
	    const bool explicitModifier = frame->modifier != 0x00ffffffffffffffull;

	    if (explicitModifier) {
		add (EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, static_cast<EGLint> (frame->modifier & 0xffffffff));
		add (EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, static_cast<EGLint> (frame->modifier >> 32));
	    }

	    if (frame->planeCount > 1) {
		add (EGL_DMA_BUF_PLANE1_FD_EXT, frame->fd[1]);
		add (EGL_DMA_BUF_PLANE1_OFFSET_EXT, static_cast<EGLint> (frame->offset[1]));
		add (EGL_DMA_BUF_PLANE1_PITCH_EXT, static_cast<EGLint> (frame->stride[1]));
		if (explicitModifier) {
		    add (EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, static_cast<EGLint> (frame->modifier & 0xffffffff));
		    add (EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT, static_cast<EGLint> (frame->modifier >> 32));
		}
	    }

	    if (frame->planeCount > 2) {
		add (EGL_DMA_BUF_PLANE2_FD_EXT, frame->fd[2]);
		add (EGL_DMA_BUF_PLANE2_OFFSET_EXT, static_cast<EGLint> (frame->offset[2]));
		add (EGL_DMA_BUF_PLANE2_PITCH_EXT, static_cast<EGLint> (frame->stride[2]));
		if (explicitModifier) {
		    add (EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, static_cast<EGLint> (frame->modifier & 0xffffffff));
		    add (EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT, static_cast<EGLint> (frame->modifier >> 32));
		}
	    }

	    add (EGL_NONE, EGL_NONE);

	    const EGLImageKHR image = createImage (display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attributes);

	    if (image == EGL_NO_IMAGE_KHR) {
		std::fprintf (stderr, "cannot import the dma-buf (EGL error 0x%x), fourcc %x modifier %llx planes %d\n", eglGetError (),
			      frame->fourcc, static_cast<unsigned long long> (frame->modifier), frame->planeCount);
		return 4;
	    }

	    GLuint texture = 0, framebuffer = 0;

	    glGenTextures (1, &texture);
	    glBindTexture (GL_TEXTURE_2D, texture);
	    target (GL_TEXTURE_2D, image);
	    const auto gen = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC> (eglGetProcAddress ("glGenFramebuffers"));

	    gen (1, &framebuffer);

	    const auto bind = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC> (eglGetProcAddress ("glBindFramebuffer"));
	    const auto attach
		= reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC> (eglGetProcAddress ("glFramebufferTexture2D"));

	    bind (GL_FRAMEBUFFER, framebuffer);
	    attach (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);

	    std::vector<uint8_t> pixels (static_cast<size_t> (frame->width) * frame->height * 4);

	    glReadPixels (0, 0, static_cast<GLsizei> (frame->width), static_cast<GLsizei> (frame->height), GL_RGBA,
			  GL_UNSIGNED_BYTE, pixels.data ());

	    FILE* file = std::fopen (out.c_str (), "wb");

	    std::fprintf (file, "P6\n%u %u\n255\n", frame->width, frame->height);

	    for (int y = static_cast<int> (frame->height) - 1; y >= 0; y--) {
		for (uint32_t x = 0; x < frame->width; x++) {
		    std::fwrite (&pixels[(static_cast<size_t> (y) * frame->width + x) * 4], 1, 3, file);
		}
	    }

	    std::fclose (file);
	    wrote = true;
	}

	frame->closeAll ();

	if (wrote && got >= want + 60) {
	    break;
	}
    }

    const double seconds
	= std::chrono::duration<double> (std::chrono::steady_clock::now () - first).count ();

    std::printf ("frames %d, %.1f a second after the first, picture %s\n", got, got > 1 ? (got - 1) / seconds : 0.0,
		 wrote ? "written" : "NOT written");
    kill (child, SIGTERM);
    waitpid (child, nullptr, 0);

    return wrote ? 0 : 1;
}
