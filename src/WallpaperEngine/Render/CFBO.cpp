#include "CFBO.h"
#include "RenderTarget.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/TextureWrap.h"

#include <algorithm>
#include <charconv>
#include <utility>

#include "WallpaperEngine/Logging/Log.h"

using namespace WallpaperEngine::Render;

namespace {
// 3-channel formats get an alpha channel, RGB targets aren't guaranteed to be renderable
GLint internalFormat (const TextureFormat format) {
    switch (format) {
	case TextureFormat_RG88:
	    return GL_RG8;
	case TextureFormat_R8:
	    return GL_R8;
	case TextureFormat_RG1616f:
	    return GL_RG16F;
	case TextureFormat_R16f:
	    return GL_R16F;
	case TextureFormat_RGBA16161616f:
	case TextureFormat_RGB161616f:
	    return GL_RGBA16F;
	case TextureFormat_RGBa1010102:
	    return GL_RGB10_A2;
	case TextureFormat_R32f:
	    return GL_R32F;
	case TextureFormat_RGBA16161616:
	case TextureFormat_RGB161616:
	    return GL_RGBA16;
	case TextureFormat_RGBA16161616S:
	case TextureFormat_RGB161616S:
	    return GL_RGBA16_SNORM;
	default:
	    return GL_RGBA8;
    }
}

// passes leave their color mask behind
void clearTransparent () {
    GLboolean mask[4] = {};

    glGetBooleanv (GL_COLOR_WRITEMASK, mask);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    clearColor ();
    glColorMask (mask[0], mask[1], mask[2], mask[3]);
}
}

CFBO::CFBO (
    std::string name, const TextureFormat format, const uint32_t flags, const float scale, uint32_t realWidth,
    uint32_t realHeight, uint32_t textureWidth, uint32_t textureHeight, const glm::vec4& borderColor,
    const uint32_t mipLevels
) : m_name (std::move (name)), m_format (format), m_flags (flags), m_mipLevels (std::max (mipLevels, 1u)) {
    constexpr GLenum drawBuffers[1] = { GL_COLOR_ATTACHMENT0 };
    glGenFramebuffers (1, &this->m_framebuffer);
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_framebuffer);
    glGenTextures (1, &this->m_texture);
    glBindTexture (GL_TEXTURE_2D, this->m_texture);

    if (format == TextureFormat_D32f) {
	try {
	    this->setupDepthOnly (textureWidth, textureHeight);
	} catch (...) {
	    this->release ();
	    throw;
	}

	this->m_resolution = { textureWidth, textureHeight, realWidth, realHeight };
	this->m_frames.push_back (
	    std::make_shared<Frame> (Frame {
		.frameNumber = 0,
		.frametime = 0,
		.x = 0,
		.y = 0,
		.width1 = static_cast<float> (textureWidth),
		.width2 = static_cast<float> (realWidth),
		.height1 = static_cast<float> (textureHeight),
		.height2 = static_cast<float> (realHeight),
	    })
	);
	return;
    }

    for (uint32_t level = 0; level < this->m_mipLevels; level++) {
	glTexImage2D (
	    GL_TEXTURE_2D, static_cast<GLint> (level), internalFormat (format),
	    static_cast<GLsizei> (std::max (textureWidth >> level, 1u)),
	    static_cast<GLsizei> (std::max (textureHeight >> level, 1u)), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr
	);
    }
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint> (this->m_mipLevels - 1));
#if !NDEBUG
    glObjectLabel (GL_TEXTURE, this->m_texture, -1, this->m_name.c_str ());
#endif
    if ((flags & TextureFlags_ClampUVsBorder) && !(flags & TextureFlags_ClampUVs)) {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
	// an opaque border, else GL_LINEAR smears transparent black into the edge texels (letterboxing, zoomed out)
	glTexParameterfv (GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, &borderColor.x);
    } else {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, textureWrapS (flags));
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, textureWrapT (flags));
    }

    if (flags & TextureFlags_NoInterpolation) {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    } else if (this->m_mipLevels > 1) {
	// WE samples its mipmapped frame buffer trilinear without anisotropy
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    } else {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    }

    if (this->m_mipLevels == 1) {
	glTexParameterf (GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, 8.0f);
    }

    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, this->m_texture, 0);
    glDrawBuffers (1, drawBuffers);

    if (glCheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE && internalFormat (format) != GL_RGBA8) {
	sLog.error ("FBO ", this->m_name, " can't render to format ", format, ", falling back to RGBA8");
	for (uint32_t level = 0; level < this->m_mipLevels; level++) {
	    glTexImage2D (
		GL_TEXTURE_2D, static_cast<GLint> (level), GL_RGBA8,
		static_cast<GLsizei> (std::max (textureWidth >> level, 1u)),
		static_cast<GLsizei> (std::max (textureHeight >> level, 1u)), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr
	    );
	}
	this->m_format = TextureFormat_ARGB8888;
    }

    if (glCheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
	// the destructor does not run for a constructor that throws
	this->release ();
	sLog.exception ("Framebuffer ", this->m_name, " of ", textureWidth, "x", textureHeight, " is not complete");
    }

    // start transparent, an opaque scene clear color would make empty layer areas solid
    clearTransparent ();

    this->m_resolution = { textureWidth, textureHeight, realWidth, realHeight };

    const auto frame = std::make_shared<Frame> ();

    frame->frameNumber = 0;
    frame->frametime = 0;
    frame->height1 = static_cast<float> (textureHeight);
    frame->height2 = static_cast<float> (realHeight);
    frame->width1 = static_cast<float> (textureWidth);
    frame->width2 = static_cast<float> (realWidth);
    frame->x = 0;
    frame->y = 0;

    this->m_frames.push_back (frame);
}

void CFBO::setupDepthOnly (const uint32_t width, const uint32_t height) {
    // what WE's comparison sampler for the atlas does: linear filtered
    // compare, GREATER (reversed depth), border address with a zero border, so outside the atlas counts as lit
    constexpr GLfloat border[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    glTexImage2D (
	GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, static_cast<GLsizei> (width), static_cast<GLsizei> (height), 0,
	GL_DEPTH_COMPONENT, GL_FLOAT, nullptr
    );
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    // a clamped depth target (WE's _rt_FullDepthBuffer, flags 3) is read as plain values
    if (this->m_flags & TextureFlags_ClampUVs) {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    } else {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
	glTexParameterfv (GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_GREATER);
    }
#if !NDEBUG
    glObjectLabel (GL_TEXTURE, this->m_texture, -1, this->m_name.c_str ());
#endif
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, this->m_texture, 0);
    glDrawBuffer (GL_NONE);
    glReadBuffer (GL_NONE);

    if (glCheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
	sLog.exception ("Depth framebuffer ", this->m_name, " is not complete");
    }

    glDepthMask (GL_TRUE);
    clearDepth (0.0f);
}

CFBO::~CFBO () { this->release (); }

void CFBO::release () {
    if (this->m_depthbuffer != GL_NONE) {
	glDeleteRenderbuffers (1, &this->m_depthbuffer);
    }

    glDeleteTextures (1, &this->m_texture);
    glDeleteFramebuffers (1, &this->m_framebuffer);
}

void CFBO::attachDepthBuffer () {
    if (this->m_depthbuffer != GL_NONE) {
	return;
    }

    GLint previous = 0;
    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &previous);

    glGenRenderbuffers (1, &this->m_depthbuffer);
    glBindRenderbuffer (GL_RENDERBUFFER, this->m_depthbuffer);
    glRenderbufferStorage (
	GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, static_cast<GLsizei> (this->m_resolution.x),
	static_cast<GLsizei> (this->m_resolution.y)
    );
    glBindRenderbuffer (GL_RENDERBUFFER, 0);

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_framebuffer);
    glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, this->m_depthbuffer);

    if (glCheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
	sLog.error ("FBO ", this->m_name, " can't take a depth buffer");
	glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
	glDeleteRenderbuffers (1, &this->m_depthbuffer);
	this->m_depthbuffer = GL_NONE;
    }

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, previous);
}

void CFBO::resize (uint32_t width, uint32_t height, const uint32_t mipLevels) {
    width = std::max (width, 1u);
    height = std::max (height, 1u);
    const uint32_t levels = mipLevels > 0 ? mipLevels : this->m_mipLevels;

    if (width == this->getRealWidth () && height == this->getRealHeight () && levels == this->m_mipLevels) {
	return;
    }

    this->m_mipLevels = levels;

    GLint previous = 0;
    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &previous);

    if (this->m_format == TextureFormat_D32f) {
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_framebuffer);
	glBindTexture (GL_TEXTURE_2D, this->m_texture);
	this->setupDepthOnly (width, height);
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, previous);
    } else {
	glBindTexture (GL_TEXTURE_2D, this->m_texture);
	for (uint32_t level = 0; level < this->m_mipLevels; level++) {
	    glTexImage2D (
		GL_TEXTURE_2D, static_cast<GLint> (level), internalFormat (this->m_format),
		static_cast<GLsizei> (std::max (width >> level, 1u)),
		static_cast<GLsizei> (std::max (height >> level, 1u)), 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr
	    );
	}
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint> (this->m_mipLevels - 1));

	if (this->m_depthbuffer != GL_NONE) {
	    glBindRenderbuffer (GL_RENDERBUFFER, this->m_depthbuffer);
	    glRenderbufferStorage (
		GL_RENDERBUFFER, GL_DEPTH_COMPONENT32F, static_cast<GLsizei> (width), static_cast<GLsizei> (height)
	    );
	    glBindRenderbuffer (GL_RENDERBUFFER, 0);
	}

	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_framebuffer);
	clearTransparent ();
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, previous);
    }

    this->m_resolution = { width, height, width, height };

    for (const auto& frame : this->m_frames) {
	frame->width1 = frame->width2 = static_cast<float> (width);
	frame->height1 = frame->height2 = static_cast<float> (height);
    }
}

void CFBO::generateMipmaps () const {
    if (this->m_mipLevels < 2) {
	return;
    }

    glBindTexture (GL_TEXTURE_2D, this->m_texture);
    glGenerateMipmap (GL_TEXTURE_2D);
}

uint32_t CFBO::getMipLevels () const { return this->m_mipLevels; }

const std::string& CFBO::getName () const { return this->m_name; }

TextureFormat CFBO::getFormat () const { return this->m_format; }

uint32_t CFBO::getFlags () const { return this->m_flags; }

void CFBO::swapContents (CFBO& other) {
    std::swap (this->m_framebuffer, other.m_framebuffer);
    std::swap (this->m_depthbuffer, other.m_depthbuffer);
    std::swap (this->m_texture, other.m_texture);
    std::swap (this->m_mipLevels, other.m_mipLevels);
    std::swap (this->m_resolution, other.m_resolution);
    std::swap (this->m_format, other.m_format);
    std::swap (this->m_flags, other.m_flags);
    std::swap (this->m_frames, other.m_frames);
}

GLuint CFBO::getFramebuffer () const { return this->m_framebuffer; }

GLuint CFBO::getDepthbuffer () const { return this->m_depthbuffer; }

GLuint CFBO::getTextureID (uint32_t imageIndex) const { return this->m_texture; }

uint32_t CFBO::getTextureWidth (uint32_t imageIndex) const { return static_cast<uint32_t> (this->m_resolution.x); }

uint32_t CFBO::getTextureHeight (uint32_t imageIndex) const { return static_cast<uint32_t> (this->m_resolution.y); }

uint32_t CFBO::getRealWidth () const { return static_cast<uint32_t> (this->m_resolution.z); }

uint32_t CFBO::getRealHeight () const { return static_cast<uint32_t> (this->m_resolution.w); }

const std::vector<FrameSharedPtr>& CFBO::getFrames () const { return this->m_frames; }

const glm::vec4* CFBO::getResolution () const { return &this->m_resolution; }

bool CFBO::isAnimated () const { return false; }

void CFBO::incrementUsageCount () const { }
void CFBO::decrementUsageCount () const { }
void CFBO::update () const { }
bool CFBO::isReady () const { return true; }

std::optional<glm::vec4> CFBO::parseColor (const std::string& value) {
    std::string hex = value;

    if (!hex.empty () && hex[0] == '#') {
	hex = hex.substr (1);
    }

    if (hex.size () != 6 && hex.size () != 8) {
	return std::nullopt;
    }

    uint32_t parsed = 0;
    const char* end = hex.data () + hex.size ();

    if (const auto result = std::from_chars (hex.data (), end, parsed, 16);
	result.ec != std::errc () || result.ptr != end) {
	return std::nullopt;
    }

    const bool hasAlpha = hex.size () == 8;
    const float r = static_cast<float> ((parsed >> (hasAlpha ? 24 : 16)) & 0xFF) / 255.0f;
    const float g = static_cast<float> ((parsed >> (hasAlpha ? 16 : 8)) & 0xFF) / 255.0f;
    const float b = static_cast<float> ((parsed >> (hasAlpha ? 8 : 0)) & 0xFF) / 255.0f;
    const float a = hasAlpha ? static_cast<float> (parsed & 0xFF) / 255.0f : 1.0f;

    return glm::vec4 { r, g, b, a };
}