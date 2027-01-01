#include "HeadlessOpenGLDriver.h"
#include "EglSharedContext.h"
#include "HeadlessCursor.h"
#include "VideoFactories.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/Drivers/Output/GLFWWindowOutput.h"
#include <iterator>
#include <sys/stat.h>

#include <EGL/eglext.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace WallpaperEngine::Render::Drivers;

namespace {
EGLDisplay openDisplay () {
    const auto queryDevices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC> (eglGetProcAddress ("eglQueryDevicesEXT"));
    const auto queryDeviceString
	= reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC> (eglGetProcAddress ("eglQueryDeviceStringEXT"));
    const auto getPlatformDisplay
	= reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC> (eglGetProcAddress ("eglGetPlatformDisplayEXT"));

    if (queryDevices == nullptr || queryDeviceString == nullptr || getPlatformDisplay == nullptr) {
	sLog.exception ("EGL device enumeration is not available, cannot render headless");
    }

    EGLint count = 0;
    queryDevices (0, nullptr, &count);
    std::vector<EGLDeviceEXT> devices (count);
    queryDevices (count, devices.data (), &count);

    const char* wanted = std::getenv ("LWE_HEADLESS_DEVICE");

    if (wanted != nullptr && *wanted == 0) {
	wanted = nullptr;
    }
    std::vector<std::pair<EGLDeviceEXT, std::string>> candidates;

    for (const auto device : devices) {
	// devices without a render node are software renderers (llvmpipe), the whole point is to avoid those
	const char* node = queryDeviceString (device, EGL_DRM_RENDER_NODE_FILE_EXT);

	if (node != nullptr && (wanted == nullptr || std::strcmp (node, wanted) == 0)) {
	    candidates.emplace_back (device, node);
	}
    }

    // EGL often lists the iGPU first, the card driving the boot display is the better guess
    std::ranges::stable_partition (candidates, [] (const auto& candidate) {
	const auto name = std::filesystem::path (candidate.second).filename ();
	std::ifstream bootVga ("/sys/class/drm" / name / "device/boot_vga");
	char value = '0';
	bootVga >> value;
	return value == '1';
    });

    for (const auto& [device, node] : candidates) {
	const EGLDisplay display = getPlatformDisplay (EGL_PLATFORM_DEVICE_EXT, device, nullptr);

	if (display != EGL_NO_DISPLAY && eglInitialize (display, nullptr, nullptr)) {
	    sLog.out ("Headless rendering on ", node);
	    return display;
	}
    }

    sLog.exception (
	"No usable GPU found for headless rendering", wanted ? " (LWE_HEADLESS_DEVICE=" : "", wanted ? wanted : "",
	wanted ? ")" : ""
    );
    return EGL_NO_DISPLAY;
}
}

HeadlessOpenGLDriver::FixedMouse::FixedMouse (const HeadlessOpenGLDriver& driver) : m_driver (driver) {
    if (const char* cursor = std::getenv ("LWE_HEADLESS_CURSOR"); cursor != nullptr) {
	const auto fixed = parseHeadlessCursor (cursor);

	m_fraction = fixed.has_value () ? glm::dvec2 (fixed->x, fixed->y) : glm::dvec2 (0.5);
    }

    if (const char* file = std::getenv ("LWE_HEADLESS_CURSOR_FILE"); file != nullptr) {
	m_file = file;
    }

    const char* path = std::getenv ("LWE_HEADLESS_CURSOR_PATH");
    std::istringstream steps (path != nullptr ? path : "");
    std::string text;

    while (std::getline (steps, text, ';')) {
	char* end = nullptr;
	const double time = std::strtod (text.c_str (), &end);

	if (end == text.c_str () || *end != ':') {
	    continue;
	}

	if (const auto cursor = parseHeadlessCursor (end + 1)) {
	    m_path.push_back ({ .time = time, .fraction = { cursor->x, cursor->y }, .down = cursor->down });
	}
    }
}

void HeadlessOpenGLDriver::FixedMouse::update () {
    if (!m_file.empty ()) {
	struct stat info {};

	// the writer renames a new file over the old one, so a changed modification time or inode means new content
	if (stat (m_file.c_str (), &info) == 0) {
	    const long long stamp = static_cast<long long> (info.st_mtim.tv_sec) * 1000000000LL + info.st_mtim.tv_nsec
		+ static_cast<long long> (info.st_ino);

	    if (stamp != m_fileStamp) {
		m_fileStamp = stamp;

		const std::string text = WallpaperEngine::Data::Utils::readText (m_file);

		if (const auto cursor = parseHeadlessCursor (text)) {
		    m_fraction = glm::dvec2 (cursor->x, cursor->y);
		    m_down = cursor->down;
		}
	    }
	}
    }

    const double elapsed
	= std::chrono::duration<double> (std::chrono::steady_clock::now () - m_driver.m_started).count ();

    for (const auto& step : m_path) {
	if (step.time > elapsed) {
	    break;
	}

	m_fraction = step.fraction;
	m_down = step.down;
    }
}

HeadlessOpenGLDriver::HeadlessOpenGLDriver (ApplicationContext& context, WallpaperApplication& app) :
    VideoDriver (app, m_mouseInput), m_mouseInput (*this) {
    this->m_display = openDisplay ();

    const EGLint configAttributes[] = { EGL_SURFACE_TYPE,
					EGL_PBUFFER_BIT,
					EGL_RENDERABLE_TYPE,
					EGL_OPENGL_BIT,
					EGL_RED_SIZE,
					8,
					EGL_GREEN_SIZE,
					8,
					EGL_BLUE_SIZE,
					8,
					EGL_ALPHA_SIZE,
					8,
					EGL_DEPTH_SIZE,
					24,
					EGL_STENCIL_SIZE,
					8,
					EGL_NONE };
    EGLint configs = 0;

    if (!eglChooseConfig (this->m_display, configAttributes, &this->m_config, 1, &configs) || configs == 0) {
	sLog.exception ("No pbuffer capable EGL config for headless rendering");
    }

    eglBindAPI (EGL_OPENGL_API);

    EGLint contextAttributes[] = { EGL_CONTEXT_MAJOR_VERSION,
				   3,
				   EGL_CONTEXT_MINOR_VERSION,
				   3,
				   EGL_CONTEXT_OPENGL_PROFILE_MASK,
				   EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
				   EGL_CONTEXT_OPENGL_DEBUG,
				   EGL_TRUE,
				   EGL_NONE };
    this->m_eglContext = eglCreateContext (this->m_display, this->m_config, EGL_NO_CONTEXT, contextAttributes);

    if (this->m_eglContext == EGL_NO_CONTEXT) {
	// Mesa 23.3 on virgl answers EGL_BAD_ATTRIBUTE for the debug flag alone, the same context without it works
	contextAttributes[6] = EGL_NONE;
	this->m_eglContext = eglCreateContext (this->m_display, this->m_config, EGL_NO_CONTEXT, contextAttributes);
    }

    if (this->m_eglContext == EGL_NO_CONTEXT) {
	sLog.exception ("Cannot create headless OpenGL context: ", eglGetError ());
    }

    if (context.settings.render.mode == ApplicationContext::EXPLICIT_WINDOW) {
	this->m_size = { context.settings.render.window.geometry.z, context.settings.render.window.geometry.w };
    }

    this->createSurface ();

    initializeGlew ();

    this->m_output = new Output::GLFWWindowOutput (context, *this);
}

HeadlessOpenGLDriver::~HeadlessOpenGLDriver () {
    delete this->m_output;
    eglMakeCurrent (this->m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface (this->m_display, this->m_surface);
    eglDestroyContext (this->m_display, this->m_eglContext);
    eglTerminate (this->m_display);
}

void HeadlessOpenGLDriver::createSurface () {
    const EGLint attributes[] = { EGL_WIDTH, this->m_size.x, EGL_HEIGHT, this->m_size.y, EGL_NONE };
    const EGLSurface surface = eglCreatePbufferSurface (this->m_display, this->m_config, attributes);

    if (surface == EGL_NO_SURFACE) {
	sLog.exception ("Cannot create a ", this->m_size.x, "x", this->m_size.y, " pbuffer: ", eglGetError ());
    }

    eglMakeCurrent (this->m_display, surface, surface, this->m_eglContext);

    if (this->m_surface != EGL_NO_SURFACE) {
	eglDestroySurface (this->m_display, this->m_surface);
    }

    this->m_surface = surface;
}

std::unique_ptr<VideoDriver::SharedContext> HeadlessOpenGLDriver::createSharedContext () const {
    const std::vector<EGLint> attributes
	= { EGL_CONTEXT_MAJOR_VERSION,           3,       EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
	    EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };

    return EglSharedContext::create (this->m_display, this->m_config, this->m_eglContext, attributes, true);
}

Output::Output& HeadlessOpenGLDriver::getOutput () { return *this->m_output; }

double HeadlessOpenGLDriver::getRenderTime () const {
    return std::chrono::duration<double> (std::chrono::steady_clock::now () - this->m_started).count ();
}

bool HeadlessOpenGLDriver::closeRequested () { return false; }

void HeadlessOpenGLDriver::resizeWindow (glm::ivec2 size) {
    if (size == this->m_size || size.x <= 0 || size.y <= 0) {
	return;
    }

    this->m_size = size;
    this->createSurface ();
}

void HeadlessOpenGLDriver::resizeWindow (glm::ivec4 sizeandpos) {
    this->resizeWindow (glm::ivec2 (sizeandpos.z, sizeandpos.w));
}

void HeadlessOpenGLDriver::showWindow () { }

void HeadlessOpenGLDriver::hideWindow () { }

glm::ivec2 HeadlessOpenGLDriver::getFramebufferSize () const { return this->m_size; }

uint32_t HeadlessOpenGLDriver::getFrameCounter () const { return this->m_frameCounter; }

void HeadlessOpenGLDriver::dispatchEventQueue () {
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    for (const auto& [screen, viewport] : this->m_output->getViewports ()) {
	this->getApp ().update (viewport);
    }

    this->m_output->updateRender ();

    // no swap to throttle on, keep at most one frame queued so --fps 1000 can't pile up work
    if (this->m_lastFrame != nullptr) {
	glClientWaitSync (this->m_lastFrame, GL_SYNC_FLUSH_COMMANDS_BIT, GL_TIMEOUT_IGNORED);
	glDeleteSync (this->m_lastFrame);
    }

    this->m_lastFrame = glFenceSync (GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush ();
    this->m_frameCounter++;
}

void* HeadlessOpenGLDriver::getProcAddress (const char* name) const {
    return reinterpret_cast<void*> (eglGetProcAddress (name));
}

__attribute__ ((constructor)) static void registerHeadlessOpenGLDriver () {
    const auto create
	= [] (ApplicationContext& context, WallpaperApplication& application) -> std::unique_ptr<VideoDriver> {
	return std::make_unique<HeadlessOpenGLDriver> (context, application);
    };

    sVideoFactories.registerDriver (ApplicationContext::EXPLICIT_WINDOW, "headless", create);
    sVideoFactories.registerDriver (ApplicationContext::NORMAL_WINDOW, "headless", create);
}
