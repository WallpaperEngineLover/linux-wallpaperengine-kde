#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace WallpaperEngine::WebBrowser::IPC {
struct WebHostSharedMemory {
    static constexpr uint32_t FRAME_SLOTS = 3;
    static constexpr uint32_t FRAME_SLOT_MASK = 3;
    static constexpr uint32_t FRAME_DIRTY = 4;
    std::atomic<uint32_t> frameSlot { 1 };
    std::atomic<uint32_t> slotWidth[FRAME_SLOTS] {};
    std::atomic<uint32_t> slotHeight[FRAME_SLOTS] {};

    // dmabuf frames (--web-frames dmabuf) travel over a socket instead of the slots above. Host: frames sent so far,
    // main: the newest one it took; the host stops sending three frames ahead, so a main process that isn't drawing
    // (paused) doesn't make it pile up buffers. dmabufRejected is the host saying the buffers it got can't be shared
    std::atomic<uint64_t> dmabufSent { 0 };
    std::atomic<uint64_t> dmabufTaken { 0 };
    std::atomic<bool> dmabufRejected { false };
    // the host saying the page draws but the browser made no GPU buffer for it
    std::atomic<bool> dmabufMissing { false };

    std::atomic<uint32_t> frameRequestSeq { 0 };

    std::atomic<uint32_t> desiredWidth { 0 };
    std::atomic<uint32_t> desiredHeight { 0 };

    std::atomic<bool> helperReady { false };
    std::atomic<bool> helperFailed { false };

    std::atomic<bool> quitRequested { false };
    std::atomic<bool> audioMuted { false };
    std::atomic<bool> paused { false };
    std::atomic<uint32_t> fps { 0 };
    std::atomic<double> mouseX { 0.0 };
    std::atomic<double> mouseY { 0.0 };
    // Matches WallpaperEngine::Input::MouseClickStatus (Released = 0, Clicked = 1)
    std::atomic<int32_t> leftClick { 0 };
    std::atomic<int32_t> rightClick { 0 };

    // Main -> host: latest [left 64 | right 64] bands, unprocessed. Torn reads are harmless here, no seqlock
    static constexpr std::size_t AUDIO_BANDS = 128;
    std::atomic<float> audioBands[AUDIO_BANDS] {};

    static constexpr std::size_t MEDIA_TEXT = 256;
    static constexpr std::size_t MEDIA_PATH = 1024;
    std::atomic<uint32_t> mediaSeq { 0 };
    // Bumped only when the cover changed, so the host doesn't reload and re-encode it for every progress update
    uint32_t mediaCoverVersion = 0;
    int32_t mediaState = 0;
    bool mediaAvailable = false;
    double mediaPosition = 0.0;
    double mediaDuration = 0.0;
    char mediaTitle[MEDIA_TEXT] = {};
    char mediaArtist[MEDIA_TEXT] = {};
    char mediaAlbum[MEDIA_TEXT] = {};
    char mediaCoverPath[MEDIA_PATH] = {};
    uint8_t mediaPalette[5][3] = {};

    static constexpr std::size_t PROPERTIES_TEXT = 65536;
    std::atomic<uint32_t> propertiesSeq { 0 };
    char propertiesText[PROPERTIES_TEXT] = {};

    uint32_t maxWidth = 0;
    uint32_t maxHeight = 0;

    [[nodiscard]] uint8_t* frameBuffer (uint32_t slot) { return frameBuffer (slot, maxWidth, maxHeight); }

    [[nodiscard]] uint8_t* frameBuffer (uint32_t slot, uint32_t capacityWidth, uint32_t capacityHeight) {
	return reinterpret_cast<uint8_t*> (this) + sizeof (WebHostSharedMemory)
	    + static_cast<std::size_t> (slot) * capacityWidth * capacityHeight * 4;
    }

    [[nodiscard]] static bool
    frameFits (uint32_t slot, uint32_t width, uint32_t height, uint32_t capacityWidth, uint32_t capacityHeight) {
	return slot < FRAME_SLOTS && width <= capacityWidth && height <= capacityHeight;
    }

    uint32_t publishFrame (uint32_t backSlot) {
	return frameSlot.exchange (backSlot | FRAME_DIRTY, std::memory_order_acq_rel) & FRAME_SLOT_MASK;
    }

    std::optional<uint32_t> takeFrame (uint32_t frontSlot) {
	if ((frameSlot.load (std::memory_order_acquire) & FRAME_DIRTY) == 0) {
	    return std::nullopt;
	}

	return frameSlot.exchange (frontSlot, std::memory_order_acq_rel) & FRAME_SLOT_MASK;
    }

    void requestFrame ();

    uint32_t waitForFrameRequest (uint32_t lastSeen, uint32_t timeoutMs);

    [[nodiscard]] static std::size_t totalSize (uint32_t maxWidth, uint32_t maxHeight) {
	return sizeof (WebHostSharedMemory) + FRAME_SLOTS * static_cast<std::size_t> (maxWidth) * maxHeight * 4;
    }
};

WebHostSharedMemory* createSharedMemory (std::string& outName, uint32_t maxWidth, uint32_t maxHeight);

void setFrameSlotsResident (const std::string& name, uint32_t maxWidth, uint32_t maxHeight, bool resident);

void removeStaleWebHostFiles ();

inline constexpr const char* CEF_PROFILE_LOCK = "lwe-host.lock";

bool isLockedByAnyone (const std::string& path);

WebHostSharedMemory* attachSharedMemory (const std::string& name, uint32_t maxWidth, uint32_t maxHeight);

// only the creator unlinks the shm name
void closeSharedMemory (
    WebHostSharedMemory* mem, const std::string& name, uint32_t maxWidth, uint32_t maxHeight, bool unlinkSegment
);
}
