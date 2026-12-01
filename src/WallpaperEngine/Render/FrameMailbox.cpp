#include "FrameMailbox.h"

#include <atomic>
#include <cstring>
#include <new>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace WallpaperEngine::Render {
namespace {
    constexpr uint32_t MAGIC = 0x4D46574C; // "LWFM"
    constexpr uint32_t VERSION = 1;
    constexpr size_t HEADER_SIZE = 64;
    constexpr uint32_t SLOTS = 3;

    struct Header {
	std::atomic<uint32_t> magic;
	uint32_t version {};
	uint32_t width {};
	uint32_t height {};
	uint32_t stride {};
	uint32_t slots {};
	std::atomic<uint64_t> frame;
    };

    static_assert (sizeof (Header) <= HEADER_SIZE);
    static_assert (std::atomic<uint64_t>::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free);

    size_t slotSize (uint32_t stride, uint32_t height) { return static_cast<size_t> (stride) * height; }
}

FrameMailboxWriter::FrameMailboxWriter (std::filesystem::path path) : m_path (std::move (path)) { }

FrameMailboxWriter::~FrameMailboxWriter () { close (); }

void FrameMailboxWriter::close () {
    if (m_map != nullptr) {
	munmap (m_map, m_size);
	m_map = nullptr;
    }

    m_size = 0;
}

bool FrameMailboxWriter::open (int width, int height) {
    close ();

    const uint32_t stride = static_cast<uint32_t> (width) * 4;
    const size_t size = HEADER_SIZE + SLOTS * slotSize (stride, static_cast<uint32_t> (height));
    const std::filesystem::path partial = m_path.string () + ".partial";
    const int fd = ::open (partial.c_str (), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);

    if (fd < 0) {
	return false;
    }

    if (ftruncate (fd, static_cast<off_t> (size)) != 0) {
	::close (fd);

	return false;
    }

    void* map = mmap (nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

    ::close (fd);

    if (map == MAP_FAILED) {
	return false;
    }

    auto* header = new (map) Header ();

    header->version = VERSION;
    header->width = static_cast<uint32_t> (width);
    header->height = static_cast<uint32_t> (height);
    header->stride = stride;
    header->slots = SLOTS;
    header->frame.store (0, std::memory_order_relaxed);
    header->magic.store (MAGIC, std::memory_order_release);

    // the reader only ever sees a finished header: the file takes its name now
    std::error_code error;

    std::filesystem::rename (partial, m_path, error);

    if (error) {
	munmap (map, size);

	return false;
    }

    m_map = map;
    m_size = size;

    return true;
}

bool FrameMailboxWriter::publishRgb (const uint8_t* rgb, int width, int height) {
    if (width <= 0 || height <= 0) {
	return false;
    }

    const auto* mapped = static_cast<const Header*> (m_map);

    if (mapped == nullptr || static_cast<uint32_t> (width) != mapped->width
	|| static_cast<uint32_t> (height) != mapped->height) {
	if (!open (width, height)) {
	    return false;
	}
    }

    auto* header = static_cast<Header*> (m_map);
    const uint64_t next = header->frame.load (std::memory_order_relaxed) + 1;
    auto* out
	= static_cast<uint8_t*> (m_map) + HEADER_SIZE + (next % SLOTS) * slotSize (header->stride, header->height);
    const size_t pixels = static_cast<size_t> (width) * static_cast<size_t> (height);

    for (size_t i = 0; i < pixels; i++) {
	out[i * 4 + 0] = rgb[i * 3 + 2];
	out[i * 4 + 1] = rgb[i * 3 + 1];
	out[i * 4 + 2] = rgb[i * 3 + 0];
	out[i * 4 + 3] = 0xff;
    }

    header->frame.store (next, std::memory_order_release);

    return true;
}

FrameMailboxReader::FrameMailboxReader (std::filesystem::path path) : m_path (std::move (path)) { }

FrameMailboxReader::~FrameMailboxReader () { close (); }

void FrameMailboxReader::close () {
    if (m_map != nullptr) {
	munmap (m_map, m_size);
	m_map = nullptr;
    }

    m_size = 0;
    m_inode = 0;
    m_seen = 0;
}

bool FrameMailboxReader::open () {
    struct stat info {};

    if (stat (m_path.c_str (), &info) != 0 || static_cast<size_t> (info.st_size) < HEADER_SIZE) {
	return false;
    }

    // another file under the name (the picture changed its size): start again with that one
    if (m_map != nullptr && m_inode == static_cast<uint64_t> (info.st_ino)) {
	return true;
    }

    close ();

    const int fd = ::open (m_path.c_str (), O_RDONLY | O_CLOEXEC);

    if (fd < 0) {
	return false;
    }

    void* map = mmap (nullptr, static_cast<size_t> (info.st_size), PROT_READ, MAP_SHARED, fd, 0);

    if (map == MAP_FAILED) {
	::close (fd);

	return false;
    }

    const auto* header = static_cast<const Header*> (map);

    if (header->magic.load (std::memory_order_acquire) != MAGIC || header->version != VERSION || header->slots != SLOTS
	|| HEADER_SIZE + SLOTS * slotSize (header->stride, header->height) > static_cast<size_t> (info.st_size)) {
	munmap (map, static_cast<size_t> (info.st_size));
	::close (fd);

	return false;
    }

    ::close (fd);
    m_map = map;
    m_size = static_cast<size_t> (info.st_size);
    m_inode = static_cast<uint64_t> (info.st_ino);
    m_seen = 0;

    return true;
}

bool FrameMailboxReader::read (std::vector<uint8_t>& pixels, int& width, int& height, uint64_t& frame) {
    if (!open ()) {
	return false;
    }

    const auto* header = static_cast<const Header*> (m_map);

    for (int attempt = 0; attempt < 4; attempt++) {
	const uint64_t before = header->frame.load (std::memory_order_acquire);

	if (before == 0 || before == m_seen) {
	    return false;
	}

	const auto slot = static_cast<uint32_t> (before % SLOTS);
	const size_t bytes = slotSize (header->stride, header->height);

	pixels.resize (bytes);
	std::memcpy (pixels.data (), static_cast<const uint8_t*> (m_map) + HEADER_SIZE + slot * bytes, bytes);
	std::atomic_thread_fence (std::memory_order_acquire);

	// the writer fills the slots in turn: it is back on this one when it has published two frames since, and the
	// copy may be torn
	if (header->frame.load (std::memory_order_acquire) - before < 2) {
	    width = static_cast<int> (header->width);
	    height = static_cast<int> (header->height);
	    frame = before;
	    m_seen = before;

	    return true;
	}
    }

    return false;
}
}
