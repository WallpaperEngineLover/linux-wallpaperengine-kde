#include "GLFWOpenGLDriver.h"
#include "VideoFactories.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/GpuVendor.h"

#include "WallpaperEngine/Render/Drivers/Output/GLFWWindowOutput.h"
#ifdef ENABLE_X11
#include "WallpaperEngine/Render/Drivers/Output/X11Output.h"
#endif

#define GLFW_EXPOSE_NATIVE_X11

#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

using namespace WallpaperEngine::Render::Drivers;

static bool isWebProject (const std::filesystem::path& background) {
    std::error_code error;
    const auto file = std::filesystem::is_directory (background, error) ? background / "project.json" : background;
    static const std::regex webType (R"("type"\s*:\s*"web")", std::regex::icase);
    return std::regex_search (WallpaperEngine::Data::Utils::readText (file), webType);
}

// dmabuf web frames are imported through EGL, which a GLX context has no display for: --web-frames dmabuf asks for an
// EGL context, and so does auto when the first wallpaper is a web page (the swap, the cursor and everything else go
// through GLFW either way). AMD and Intel take EGL even for scenes, so a web wallpaper swapped in later can still use
// dmabuf without a new window. The NVIDIA proprietary driver keeps GLX, where dmabuf is not trusted
static bool wantsEglContext (const ApplicationContext& context) {
    const auto& frames = context.settings.render.webFrames;

    if (frames == "dmabuf") {
	return true;
    }

    if (frames != "auto" || WallpaperEngine::Render::GpuVendor::nvidiaDriverLoaded ()) {
	return false;
    }

    // AMD's and Intel's Mesa drivers import the browser's dmabufs without the NVIDIA caveats
    if (GpuVendor::amdOrIntelPresent ()) {
	return true;
    }

    const auto& general = context.settings.general;

    if (!general.defaultBackground.empty () && isWebProject (general.defaultBackground)) {
	return true;
    }

    return std::ranges::any_of (general.screenBackgrounds, [] (const auto& entry) {
	return isWebProject (entry.second);
    });
}

static void CustomGLFWErrorHandler (int errorCode, const char* reason) {
    sLog.error ("GLFW error ", errorCode, ": ", reason);
}

GLFWOpenGLDriver::GLFWOpenGLDriver (const char* windowTitle, ApplicationContext& context, WallpaperApplication& app) :
    VideoDriver (app, m_mouseInput), m_mouseInput (*this) {
    glfwSetErrorCallback (CustomGLFWErrorHandler);

    // Electron sets it to wayland for its own session, an X11 EGL display made under it crashes in libwayland-client
    unsetenv ("EGL_PLATFORM");

    if (glfwInit () == GLFW_FALSE) {
	sLog.exception ("Failed to initialize glfw");
    }

    glfwWindowHint (GLFW_SAMPLES, 4);
    glfwWindowHint (GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint (GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint (GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    const bool eglContext = wantsEglContext (context);

    if (eglContext) {
	glfwWindowHint (GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
    }

    // drivers only emit KHR_debug output for debug contexts
    glfwWindowHint (GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
    glfwWindowHint (GLFW_VISIBLE, getenv ("LWE_DEBUG_VISIBLE_WINDOW") ? GLFW_TRUE : GLFW_FALSE);
    glfwWindowHintString (GLFW_X11_CLASS_NAME, "linux-wallpaperengine");
    glfwWindowHintString (GLFW_X11_INSTANCE_NAME, "linux-wallpaperengine");

    if (context.settings.render.mode == Application::ApplicationContext::EXPLICIT_WINDOW) {
	const bool regular = context.settings.render.window.regular;

	glfwWindowHint (GLFW_RESIZABLE, regular ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint (GLFW_DECORATED, regular ? GLFW_TRUE : GLFW_FALSE);
	glfwWindowHint (GLFW_FLOATING, regular ? GLFW_FALSE : GLFW_TRUE);
    }

#if !NDEBUG
    glfwWindowHint (GLFW_OPENGL_DEBUG_CONTEXT, GL_TRUE);
#endif

    this->m_window = glfwCreateWindow (640, 480, windowTitle, nullptr, nullptr);

    // GLFW before 3.3.9 passes EGL_PRESENT_OPAQUE_EXT on X11 too, which the NVIDIA driver rejects
    if (this->m_window == nullptr && eglContext) {
	sLog.error (
	    "Cannot create an EGL window, using the native context API (web frames then go through shared memory)"
	);
	glfwWindowHint (GLFW_CONTEXT_CREATION_API, GLFW_NATIVE_CONTEXT_API);
	this->m_window = glfwCreateWindow (640, 480, windowTitle, nullptr, nullptr);
    }

    if (this->m_window == nullptr) {
	sLog.exception ("Cannot create window");
    }

    glfwMakeContextCurrent (this->m_window);

    initializeGlew ();

    this->m_output = this->createWindowOutput (context);

    if (this->m_output != nullptr) {
	this->m_offscreen = context.settings.render.mode == ApplicationContext::EXPLICIT_WINDOW
	    && context.settings.render.window.asBackground && m_output->haveImageBuffer ();
    }
#ifdef ENABLE_X11
    else {
	m_output = new WallpaperEngine::Render::Drivers::Output::X11Output (context, *this);
	this->m_offscreen = true;
    }
#else
    else {
	sLog.exception ("Trying to start GLFW in background mode without X11 support installed. Bailing out");
    }
#endif
}

GLFWOpenGLDriver::~GLFWOpenGLDriver () {
    this->destroyOffscreenTarget ();
    delete this->m_output;
    glfwTerminate ();
}

Output::Output& GLFWOpenGLDriver::getOutput () { return *this->m_output; }

double GLFWOpenGLDriver::getRenderTime () const { return glfwGetTime (); }

bool GLFWOpenGLDriver::closeRequested () { return glfwWindowShouldClose (this->m_window); }

void GLFWOpenGLDriver::resizeWindow (glm::ivec2 size) { glfwSetWindowSize (this->m_window, size.x, size.y); }

void GLFWOpenGLDriver::resizeWindow (glm::ivec4 sizeandpos) {
    glfwSetWindowPos (this->m_window, sizeandpos.x, sizeandpos.y);
    glfwSetWindowSize (this->m_window, sizeandpos.z, sizeandpos.w);
}

void GLFWOpenGLDriver::showWindow () { glfwShowWindow (this->m_window); }

void GLFWOpenGLDriver::hideWindow () { glfwHideWindow (this->m_window); }

glm::ivec2 GLFWOpenGLDriver::getFramebufferSize () const {
    glm::ivec2 size;

    glfwGetFramebufferSize (this->m_window, &size.x, &size.y);

    return size;
}

uint32_t GLFWOpenGLDriver::getFrameCounter () const { return this->m_frameCounter; }

void GLFWOpenGLDriver::createOffscreenTarget (int width, int height) {
    glGenTextures (1, &this->m_targetColor);
    glBindTexture (GL_TEXTURE_2D, this->m_targetColor);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindTexture (GL_TEXTURE_2D, 0);

    this->m_targetSize = { width, height };
    glGenFramebuffers (1, &this->m_targetFramebuffer);
    glBindFramebuffer (GL_FRAMEBUFFER, this->m_targetFramebuffer);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, this->m_targetColor, 0);

    if (glCheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
	sLog.error ("The offscreen render target is incomplete, reading the window itself");
	this->destroyOffscreenTarget ();
	this->m_offscreen = false;
    }

    glBindFramebuffer (GL_FRAMEBUFFER, 0);
}

void GLFWOpenGLDriver::destroyOffscreenTarget () {
    if (this->m_targetFramebuffer != 0) {
	glDeleteFramebuffers (1, &this->m_targetFramebuffer);
	this->m_targetFramebuffer = 0;
    }

    if (this->m_targetColor != 0) {
	glDeleteTextures (1, &this->m_targetColor);
	this->m_targetColor = 0;
    }
}

void GLFWOpenGLDriver::dispatchEventQueue () {
    const glm::ivec2 fullSize { this->m_output->getFullWidth (), this->m_output->getFullHeight () };

    if (this->m_offscreen && this->m_targetFramebuffer != 0 && this->m_targetSize != fullSize) {
	this->destroyOffscreenTarget ();
    }

    if (this->m_offscreen && this->m_targetFramebuffer == 0) {
	this->createOffscreenTarget (fullSize.x, fullSize.y);
	this->getApp ().setDestinationFramebuffer (this->m_targetFramebuffer);
    }

    glBindFramebuffer (GL_FRAMEBUFFER, this->m_targetFramebuffer);
    // the last scene leaves its clear color and masks behind, and a monitor without a wallpaper shows this
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask (GL_TRUE);
    glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    this->updateViewports (*this->m_output);

    if (this->m_output->haveImageBuffer ()) {
	glBindFramebuffer (GL_READ_FRAMEBUFFER, this->m_targetFramebuffer);

	this->m_output->readImageBuffer ();
    }

    glBindFramebuffer (GL_FRAMEBUFFER, 0);

    this->m_output->updateRender ();
    {
	LWE_ZONE ("swap");
	glfwSwapBuffers (this->m_window);
    }
    glfwPollEvents ();
    this->m_frameCounter++;
}

// a window can be closed while it stands still, and one that answers no ping counts as hung
void GLFWOpenGLDriver::dispatchWhilePaused () {
    glfwPollEvents ();
    this->m_output->dispatchWhilePaused ();
}

bool GLFWOpenGLDriver::outputWaiting () const { return this->m_output->changePending (); }

void* GLFWOpenGLDriver::getProcAddress (const char* name) const {
    return reinterpret_cast<void*> (glfwGetProcAddress (name));
}

void* GLFWOpenGLDriver::getX11Display () const {
#if GLFW_VERSION_MAJOR > 3 || (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4)
    if (glfwGetPlatform () != GLFW_PLATFORM_X11) {
	return nullptr;
    }
#endif

    return glfwGetX11Display ();
}

GLFWwindow* GLFWOpenGLDriver::getWindow () const { return this->m_window; }

__attribute__ ((constructor)) static void registerGLFWOpenGLDriver () {
    sVideoFactories.registerDriver (
	ApplicationContext::DESKTOP_BACKGROUND, "x11",
	[] (ApplicationContext& context, WallpaperApplication& application) -> std::unique_ptr<VideoDriver> {
	    return std::make_unique<GLFWOpenGLDriver> ("wallpaperengine", context, application);
	}
    );
    sVideoFactories.registerDriver (
	ApplicationContext::EXPLICIT_WINDOW, DEFAULT_WINDOW_NAME,
	[] (ApplicationContext& context, WallpaperApplication& application) -> std::unique_ptr<VideoDriver> {
	    return std::make_unique<GLFWOpenGLDriver> ("wallpaperengine", context, application);
	}
    );
    sVideoFactories.registerDriver (
	ApplicationContext::NORMAL_WINDOW, DEFAULT_WINDOW_NAME,
	[] (ApplicationContext& context, WallpaperApplication& application) -> std::unique_ptr<VideoDriver> {
	    return std::make_unique<GLFWOpenGLDriver> ("wallpaperengine", context, application);
	}
    );
}
