#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <thread>

#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Render/FrameMailbox.h"

using namespace WallpaperEngine::Render;

TEST_CASE ("a frame crosses the mailbox as BGRX and is delivered once", "[mailbox]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-mailbox-a");
    const auto path = dir.root / "a.frames";
    FrameMailboxWriter writer (path);
    FrameMailboxReader reader (path);
    std::vector<uint8_t> pixels;
    int width = 0, height = 0;
    uint64_t frame = 0;

    CHECK_FALSE (reader.read (pixels, width, height, frame));

    const std::vector<uint8_t> rgb = { 10, 20, 30, 40, 50, 60 };

    REQUIRE (writer.publishRgb (rgb.data (), 2, 1));
    REQUIRE (reader.read (pixels, width, height, frame));
    CHECK (width == 2);
    CHECK (height == 1);
    CHECK (frame == 1);
    CHECK (pixels == std::vector<uint8_t> { 30, 20, 10, 255, 60, 50, 40, 255 });
    CHECK_FALSE (reader.read (pixels, width, height, frame));

    REQUIRE (writer.publishRgb (rgb.data (), 2, 1));
    REQUIRE (writer.publishRgb (rgb.data (), 2, 1));
    REQUIRE (reader.read (pixels, width, height, frame));
    CHECK (frame == 3);
}

TEST_CASE ("a picture of another size starts a new file the reader follows", "[mailbox]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-mailbox-b");
    const auto path = dir.root / "b.frames";
    FrameMailboxWriter writer (path);
    FrameMailboxReader reader (path);
    std::vector<uint8_t> pixels;
    int width = 0, height = 0;
    uint64_t frame = 0;
    const std::vector<uint8_t> small (3 * 2 * 2, 7);
    const std::vector<uint8_t> big (3 * 4 * 3, 9);

    REQUIRE (writer.publishRgb (small.data (), 2, 2));
    REQUIRE (reader.read (pixels, width, height, frame));
    CHECK (width == 2);

    REQUIRE (writer.publishRgb (big.data (), 4, 3));
    REQUIRE (reader.read (pixels, width, height, frame));
    CHECK (width == 4);
    CHECK (height == 3);
    CHECK (frame == 1);
    CHECK (pixels.size () == 4u * 3 * 4);
}

TEST_CASE ("a reader never keeps a torn frame while the writer keeps going", "[mailbox]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-mailbox-c");
    const auto path = dir.root / "c.frames";
    constexpr int width = 256, height = 64;
    std::atomic<bool> stop = false;
    std::atomic<bool> ready = false;
    std::thread writerThread ([&] {
	FrameMailboxWriter writer (path);
	std::vector<uint8_t> rgb (static_cast<size_t> (width) * height * 3);
	uint8_t value = 0;

	while (!stop) {
	    std::fill (rgb.begin (), rgb.end (), value++);
	    writer.publishRgb (rgb.data (), width, height);
	    ready = true;
	    ready.notify_one ();
	}
    });

    ready.wait (false);

    FrameMailboxReader reader (path);
    std::vector<uint8_t> pixels;
    int w = 0, h = 0;
    uint64_t frame = 0;
    int taken = 0;
    int torn = 0;

    // the writer is a thread of its own: how many frames come in a given number of tries depends on the machine, so the
    // reader goes by time
    const auto deadline = std::chrono::steady_clock::now () + std::chrono::seconds (10);

    while (taken < 500 && std::chrono::steady_clock::now () < deadline) {
	if (reader.read (pixels, w, h, frame)) {
	    taken++;

	    for (size_t k = 0; k < pixels.size (); k += 4) {
		if (pixels[k] != pixels[0] || pixels[k + 1] != pixels[0] || pixels[k + 2] != pixels[0]) {
		    torn++;
		    break;
		}
	    }
	}
    }

    stop = true;
    writerThread.join ();

    CHECK (taken > 50);
    CHECK (torn == 0);
}
