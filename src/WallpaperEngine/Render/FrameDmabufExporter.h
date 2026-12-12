#pragma once

#include <GL/glew.h>
#include <array>
#include <cstdint>
#include <vector>

#include <glm/vec4.hpp>

#include "OutputWrap.h"
#include "WallpaperEngine/WebBrowser/IPC/DmabufChannel.h"

namespace WallpaperEngine::Render {
/**
 * Hands the finished picture to another process as a dma-buf (the editor's preview, `--screenshot-dmabuf-fd`): a small
 * ring of LINEAR ARGB8888 buffers is allocated with GBM (libgbm is loaded when needed; a texture exported by Mesa
 * carries an implicit tiling no importer can be told about), imported as render targets, every frame is blitted into
 * the next free one on the GPU, the GPU is waited for and the buffer is sent over a unix socket with SCM_RIGHTS
 * (WebBrowser/IPC/DmabufChannel.h).
 * The pixels never visit the CPU. The receiver tells the engine which sequence it is drawing (`holding`, one 8 byte
 * message, 0 when it lets go) so that buffer is not written meanwhile.
 *
 * The picture in the buffers is upright in GL's sense: texture row 0 is the bottom of the picture.
 */
class FrameDmabufExporter {
public:
    [[nodiscard]] static bool available ();

    explicit FrameDmabufExporter (int socket);
    ~FrameDmabufExporter ();

    FrameDmabufExporter (const FrameDmabufExporter&) = delete;
    FrameDmabufExporter& operator= (const FrameDmabufExporter&) = delete;

    struct Source {
	GLuint framebuffer = 0;
	int readWidth = 0;
	int readHeight = 0;
	float ustart = 0, uend = 1, vstart = 0, vend = 1;
	bool vflip = false;
	OutputWrap wrap = OutputWrap::Edge;
	glm::vec4 border { 0.0f, 0.0f, 0.0f, 1.0f };
    };

    struct Piece {
	Source source;
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;
    };

    struct Rectangle {
	int x0 = 0, y0 = 0, x1 = 0, y1 = 0;

	bool operator== (const Rectangle&) const = default;
    };

    [[nodiscard]] static Rectangle destination (const Piece& piece, int outputHeight);

    // one axis of a piece cut where the frame ends: from..to of the frame (0..1) drawn to at0..at1, or the border
    struct Span {
	float from = 0.0f, to = 0.0f;
	int at0 = 0, at1 = 0;
	bool border = false;

	bool operator== (const Span&) const = default;
    };

    // start..end of the frame's coordinates on from..to of the target, cut at every whole number: the part in 0..1
    // is the frame, the rest the frame's edge pixel, the border or the frame again as the wrap says
    [[nodiscard]] static std::vector<Span>
    spans (float start, float end, int from, int to, OutputWrap wrap, int readSize);

    [[nodiscard]] bool publish (const std::vector<Piece>& pieces, int width, int height);

    [[nodiscard]] bool publish (const Source& source, int width, int height) {
	return publish (std::vector<Piece> { { source, 0, 0, width, height } }, width, height);
    }

    [[nodiscard]] bool failed () const { return m_failed; }

private:
    struct Slot {
	GLuint texture = 0;
	GLuint framebuffer = 0;
	void* image = nullptr;
	void* buffer = nullptr;
	WebBrowser::IPC::DmabufFrame frame;
	uint64_t lastSequence = 0;
    };

    bool build (int width, int height, bool tiled);
    void release ();
    void readHolding ();
    bool ensureSlots (int width, int height);
    Slot* nextSlot ();
    static void blitPiece (const Piece& piece, int outputHeight);
    static void drawPieces (const Slot& target, const std::vector<Piece>& pieces, int width, int height);

    int m_socket = -1;
    int m_width = 0;
    int m_height = 0;
    std::vector<Slot> m_slots;
    void* m_device = nullptr;
    int m_node = -1;
    uint64_t m_sequence = 0;
    uint64_t m_holding = 0;
    bool m_failed = false;
};
}
