#include "WallpaperApplication.h"

#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Logging/ThreadGuard.h"
#include "WallpaperEngine/Render/CWallpaper.h"
#include "WallpaperEngine/Render/Drivers/Output/Output.h"
#include "WallpaperEngine/Render/Drivers/Output/OutputViewport.h"
#include "WallpaperEngine/Render/RenderContext.h"

#include <GL/glew.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <thread>
#include <vector>

#include <unistd.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace {
using WallpaperEngine::Application::ApplicationContext;
using WallpaperEngine::Render::RenderContext;
using WallpaperEngine::Render::Drivers::Output::OutputViewport;

struct ViewportCapture {
    uint8_t* buffer;
    int readWidth;
    int readHeight;
    int vpWidth;
    int vpHeight;
    int xoffset;
    int yoffset;
    float ustart, uend, vstart, vend;
    WallpaperEngine::Render::OutputWrap wrap;
    std::array<uint8_t, 3> border;
};

using ScreenshotPart = std::pair<std::string, glm::ivec4>;

std::vector<ScreenshotPart> viewportParts (
    const ApplicationContext& context, const RenderContext& renderContext, const std::string& screen,
    const OutputViewport& viewport, const bool vflip
) {
    const int screenWidth = viewport.viewport.z - viewport.viewport.x;
    std::vector<ScreenshotPart> parts;

    if (const auto* split = context.findSplitScreen (screen); split != nullptr) {
	const auto& output = viewport.viewport;

	for (const auto& slot : split->slots) {
	    const auto rect = renderContext.getSlotRect (slot);

	    if (!rect.has_value ()) {
		continue;
	    }

	    const int top = vflip ? output.y + output.w - (rect->y + rect->w) : rect->y - output.y;
	    parts.emplace_back (slot, glm::ivec4 (rect->x - output.x, top, rect->z, rect->w));
	}
    } else {
	parts.emplace_back (screen, glm::ivec4 (0, 0, screenWidth, viewport.viewport.w - viewport.viewport.y));
    }

    return parts;
}

uint8_t* readWallpaperPixels (WallpaperEngine::Render::CWallpaper& wallpaper, const std::string& screen) {
    // the default framebuffer is unreliable on some drivers (NVIDIA/Wayland)
    glBindFramebuffer (GL_FRAMEBUFFER, wallpaper.renderAdjustedFramebuffer ());

    glFinish ();

    while (glGetError () != GL_NO_ERROR) { }

    const int readWidth = wallpaper.getFramebufferWidth ();
    const int readHeight = wallpaper.getFramebufferHeight ();
    const auto bufferSize = readWidth * readHeight * 3;
    auto* buffer = new uint8_t[bufferSize];

    glPixelStorei (GL_PACK_ALIGNMENT, 1);
    if (GLEW_VERSION_4_5) {
	glReadnPixels (0, 0, readWidth, readHeight, GL_RGB, GL_UNSIGNED_BYTE, bufferSize, buffer);
    } else {
	glReadPixels (0, 0, readWidth, readHeight, GL_RGB, GL_UNSIGNED_BYTE, buffer);
    }

    glBindFramebuffer (GL_FRAMEBUFFER, 0);

    if (const GLenum error = glGetError (); error != GL_NO_ERROR) {
	sLog.error ("Cannot obtain pixel data for screen ", screen, ". OpenGL error: ", error);
	delete[] buffer;
	return nullptr;
    }

    return buffer;
}

// the output pixel's center in the picture's 0..1 range
double sampleCenter (const int pixel, const int size, const float start, const float end) {
    return start + (pixel + 0.5) / size * (end - start);
}

// sample from the output pixel's center, its left edge truncated 250/1920*1920 to 249
int firstSample (const double center, const int readSize, const int samples) {
    return static_cast<int> (std::floor (center * readSize - samples * 0.5 + 0.5));
}

void blitCapture (
    const ViewportCapture& capture, uint8_t* bitmap, const int width, const int height, const bool vflip
) {
    const float spanX = std::abs (capture.uend - capture.ustart) * static_cast<float> (capture.readWidth)
	/ static_cast<float> (capture.vpWidth);
    const float spanY = std::abs (capture.vend - capture.vstart) * static_cast<float> (capture.readHeight)
	/ static_cast<float> (capture.vpHeight);
    const int samplesX = std::max (1, static_cast<int> (std::lround (spanX)));
    const int samplesY = std::max (1, static_cast<int> (std::lround (spanY)));

    // the sample origin of a column or a row, and whether it lies past the picture's edge, does not depend on the
    // other axis
    std::vector<int> originsX (static_cast<size_t> (std::max (capture.vpWidth, 0)));
    std::vector<int> originsY (static_cast<size_t> (std::max (capture.vpHeight, 0)));
    std::vector<char> borderX (originsX.size ());
    std::vector<char> borderY (originsY.size ());

    for (int x = 0; x < capture.vpWidth; x++) {
	const double center = sampleCenter (x, capture.vpWidth, capture.ustart, capture.uend);

	originsX[static_cast<size_t> (x)] = firstSample (center, capture.readWidth, samplesX);
	borderX[static_cast<size_t> (x)] = WallpaperEngine::Render::showsBorder (center, capture.wrap);
    }

    for (int y = 0; y < capture.vpHeight; y++) {
	const double center = sampleCenter (y, capture.vpHeight, capture.vstart, capture.vend);

	originsY[static_cast<size_t> (y)] = firstSample (center, capture.readHeight, samplesY);
	borderY[static_cast<size_t> (y)] = WallpaperEngine::Render::showsBorder (center, capture.wrap);
    }

    const auto source = [&capture] (int index, int size) {
	return WallpaperEngine::Render::wrappedTexel (index, size, capture.wrap);
    };

    for (int y = 0; y < capture.vpHeight; y++) {
	for (int x = 0; x < capture.vpWidth; x++) {
	    const int xfinal = x + capture.xoffset;
	    // FBOs aren't flipped like the default framebuffer
	    const int yfinal = capture.yoffset + (vflip ? y : (capture.vpHeight - y - 1));

	    if (yfinal < 0 || yfinal >= height || xfinal < 0 || xfinal >= width) {
		continue;
	    }

	    uint8_t* out = bitmap + (yfinal * width + xfinal) * 3;

	    if (borderX[static_cast<size_t> (x)] || borderY[static_cast<size_t> (y)]) {
		std::copy_n (capture.border.begin (), 3, out);
		continue;
	    }

	    const int srcX = originsX[static_cast<size_t> (x)];
	    const int srcY = originsY[static_cast<size_t> (y)];
	    int sum[3] = { 0, 0, 0 };

	    for (int sy = 0; sy < samplesY; sy++) {
		const int row = source (srcY + sy, capture.readHeight);

		for (int sx = 0; sx < samplesX; sx++) {
		    const int column = source (srcX + sx, capture.readWidth);
		    const int srcIdx = (row * capture.readWidth + column) * 3;

		    sum[0] += capture.buffer[srcIdx];
		    sum[1] += capture.buffer[srcIdx + 1];
		    sum[2] += capture.buffer[srcIdx + 2];
		}
	    }

	    const int count = samplesX * samplesY;

	    for (int channel = 0; channel < 3; channel++) {
		out[channel] = static_cast<uint8_t> ((sum[channel] + count / 2) / count);
	    }
	}
    }

    delete[] capture.buffer;
}

bool writeBitmap (
    const std::filesystem::path& target, const std::string& extension, const int width, const int height,
    const uint8_t* bitmap
) {
    if (extension == ".bmp") {
	return stbi_write_bmp (target.c_str (), width, height, 3, bitmap) != 0;
    }

    if (extension == ".png") {
	return stbi_write_png (target.c_str (), width, height, 3, bitmap, width * 3) != 0;
    }

    if (extension == ".jpg" || extension == ".jpeg") {
	return stbi_write_jpg (target.c_str (), width, height, 3, bitmap, 100) != 0;
    }

    return false;
}

// whoever waits for the file never sees half of it
void writeScreenshotFile (
    const std::filesystem::path& filename, const std::string& extension, const int width, const int height,
    const uint8_t* bitmap
) {
    const std::filesystem::path partial = filename.string () + ".partial";
    std::error_code error;

    if (!writeBitmap (partial, extension, width, height, bitmap)
	|| (std::filesystem::rename (partial, filename, error), error)) {
	std::filesystem::remove (partial, error);
	writeBitmap (filename, extension, width, height, bitmap);
    }
}
}

bool WallpaperApplication::exportFrameDmabuf () const {
    const int descriptor = this->m_context.settings.screenshot.dmabufFd;

    if (descriptor < 0 || (this->m_dmabufExporter != nullptr && this->m_dmabufExporter->failed ())) {
	return false;
    }

    auto& output = this->m_renderContext->getOutput ();
    const bool vflip = output.renderVFlip ();
    const auto& wallpapers = this->m_renderContext->getWallpapers ();
    std::vector<Render::FrameDmabufExporter::Piece> pieces;
    int currentXOffset = 0;

    for (const auto& [screen, viewport] : output.getViewports ()) {
	viewport->makeCurrent ();

	const int screenWidth = viewport->viewport.z - viewport->viewport.x;

	for (const auto& [part, area] :
	     viewportParts (this->m_context, *this->m_renderContext, screen, *viewport, vflip)) {
	    const auto wallpaperIt = wallpapers.find (part);

	    if (wallpaperIt == wallpapers.end ()) {
		continue;
	    }

	    auto& wallpaper = *wallpaperIt->second;
	    const glm::vec4 uvs = wallpaper.getOutputUVs ();

	    pieces.push_back (
		{ { wallpaper.renderAdjustedFramebuffer (), wallpaper.getFramebufferWidth (),
		    wallpaper.getFramebufferHeight (), uvs.x, uvs.y, uvs.z, uvs.w, vflip, wallpaper.getOutputWrap (),
		    wallpaper.getCornerColor () },
		  currentXOffset + area.x,
		  area.y,
		  area.z,
		  area.w }
	    );
	}

	if (viewport->single) {
	    currentXOffset += screenWidth;
	}
    }

    if (pieces.empty ()) {
	return false;
    }

    if (this->m_dmabufExporter == nullptr) {
	if (!Render::FrameDmabufExporter::available ()) {
	    sLog.out ("The GPU cannot export dma-bufs here (or is NVIDIA), the pictures go through the CPU");
	    this->m_context.settings.screenshot.dmabufFd = -1;
	    close (descriptor);

	    return false;
	}

	this->m_dmabufExporter = std::make_unique<Render::FrameDmabufExporter> (descriptor);
    }

    const bool single = pieces.size () == 1;

    return this->m_dmabufExporter->publish (
	pieces, single ? pieces.front ().width : output.getFullWidth (),
	single ? pieces.front ().height : output.getFullHeight ()
    );
}

void WallpaperApplication::takeScreenshot (const std::filesystem::path& filename) const {
    if (this->m_context.settings.screenshot.dmabufFd >= 0 && this->exportFrameDmabuf ()) {
	return;
    }

    const int width = this->m_renderContext->getOutput ().getFullWidth ();
    const int height = this->m_renderContext->getOutput ().getFullHeight ();
    const bool vflip = this->m_renderContext->getOutput ().renderVFlip ();
    const auto& wallpapers = this->m_renderContext->getWallpapers ();

    std::vector<ViewportCapture> captures;
    int currentXOffset = 0;

    for (const auto& [screen, viewport] : this->m_renderContext->getOutput ().getViewports ()) {
	viewport->makeCurrent ();

	const int screenWidth = viewport->viewport.z - viewport->viewport.x;

	for (const auto& [part, area] :
	     viewportParts (this->m_context, *this->m_renderContext, screen, *viewport, vflip)) {
	    const auto wallpaperIt = wallpapers.find (part);
	    if (wallpaperIt == wallpapers.end ()) {
		sLog.error ("Cannot find wallpaper for screen ", part);
		continue;
	    }

	    const auto& wallpaper = wallpaperIt->second;
	    auto* buffer = readWallpaperPixels (*wallpaper, screen);

	    if (buffer == nullptr) {
		continue;
	    }

	    const glm::vec4 uvs = wallpaper->getOutputUVs ();

	    captures.push_back (
		{ buffer, wallpaper->getFramebufferWidth (), wallpaper->getFramebufferHeight (), area.z, area.w,
		  currentXOffset + area.x, area.y, uvs.x, uvs.y, uvs.z, uvs.w, wallpaper->getOutputWrap (),
		  wallpaper->getCornerColorBytes () }
	    );
	}

	if (viewport->single) {
	    currentXOffset += screenWidth;
	}
    }

    const auto extension = filename.extension ();
    const std::string extStr = extension.string ();

    if (!this->m_context.settings.screenshot.mailbox.empty () && this->m_frameMailbox == nullptr) {
	this->m_frameMailbox
	    = std::make_shared<Render::FrameMailboxWriter> (this->m_context.settings.screenshot.mailbox);
    }

    const auto mailbox = this->m_frameMailbox;
    const auto encode = [captures, width, height, vflip, extStr, filename, mailbox] () {
	auto* bitmap = new uint8_t[width * height * 3] { 0 };

	for (const auto& capture : captures) {
	    blitCapture (capture, bitmap, width, height, vflip);
	}

	if (mailbox != nullptr) {
	    mailbox->publishRgb (bitmap, width, height);
	} else {
	    writeScreenshotFile (filename, extStr, width, height, bitmap);
	}

	delete[] bitmap;
    };

    if (this->m_screenshotWriter.joinable ()) {
	this->m_screenshotWriter.join ();
    }

    this->m_screenshotWriter
	= std::jthread ([encode] { WallpaperEngine::Logging::guardThread ("Screenshot writer", encode); });
}
