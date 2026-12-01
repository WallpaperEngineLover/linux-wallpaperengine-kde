#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace WallpaperEngine::Render {
/**
 * A live picture handed to another process through a memory mapped file (the editor's preview: `--screenshot-mailbox`):
 * the writer keeps the newest finished frame in one of two slots and counts the frames, the reader copies the newest
 * one without a lock. The pixels are 32 bit BGRX (what QImage::Format_RGB32 is), top row first.
 *
 * File: a 64 byte header (magic "LWFM", version, width, height, stride, the slot count, the frame counter)
 * followed by three slots of `stride * height` bytes; frame number n lives in slot n % 3. The writer fills the next
 * slot and publishes it by storing the new frame number (release); the reader reads the counter, copies that frame's
 * slot, reads the counter again and keeps the copy only when the writer cannot have come back to the slot meanwhile (it
 * advanced by less than two frames). A picture of another size goes into a new file renamed over the old one (the
 * reader notices the other file and maps it).
 */
class FrameMailboxWriter {
public:
    explicit FrameMailboxWriter (std::filesystem::path path);
    ~FrameMailboxWriter ();

    FrameMailboxWriter (const FrameMailboxWriter&) = delete;
    FrameMailboxWriter& operator= (const FrameMailboxWriter&) = delete;

    bool publishRgb (const uint8_t* rgb, int width, int height);

private:
    void close ();
    bool open (int width, int height);

    std::filesystem::path m_path;
    void* m_map = nullptr;
    size_t m_size = 0;
};

class FrameMailboxReader {
public:
    explicit FrameMailboxReader (std::filesystem::path path);
    ~FrameMailboxReader ();

    FrameMailboxReader (const FrameMailboxReader&) = delete;
    FrameMailboxReader& operator= (const FrameMailboxReader&) = delete;

    bool read (std::vector<uint8_t>& pixels, int& width, int& height, uint64_t& frame);

private:
    void close ();
    bool open ();

    std::filesystem::path m_path;
    void* m_map = nullptr;
    size_t m_size = 0;
    uint64_t m_inode = 0;
    uint64_t m_seen = 0;
};
}
