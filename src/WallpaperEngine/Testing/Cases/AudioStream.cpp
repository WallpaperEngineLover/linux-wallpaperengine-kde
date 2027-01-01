#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <numbers>
#include <thread>
#include <vector>

#include "TestContext.h"
#include "WallpaperEngine/Audio/AudioContext.h"
#include "WallpaperEngine/Audio/AudioStream.h"
#include "WallpaperEngine/Audio/Drivers/AudioDriver.h"
#include "WallpaperEngine/Audio/Drivers/Detectors/AudioPlayingDetector.h"
#include "WallpaperEngine/Audio/Drivers/Recorders/PlaybackRecorder.h"
#include "WallpaperEngine/Data/Utils/MemoryStream.h"
#include "WallpaperEngine/Render/Drivers/Detectors/FullScreenDetector.h"

using namespace std::chrono_literals;
using Catch::Approx;
using WallpaperEngine::Application::ApplicationContext;
using WallpaperEngine::Audio::AudioContext;
using WallpaperEngine::Audio::AudioStream;
using WallpaperEngine::Audio::Drivers::AudioDriver;
using WallpaperEngine::Audio::Drivers::Detectors::AudioPlayingDetector;
using WallpaperEngine::Audio::Drivers::Recorders::PlaybackRecorder;
using WallpaperEngine::Data::Utils::MemoryStream;
using WallpaperEngine::Render::Drivers::Detectors::FullScreenDetector;

namespace {
class QuietScreen final : public FullScreenDetector {
public:
    using FullScreenDetector::FullScreenDetector;

    [[nodiscard]] bool anythingFullscreen () const override { return false; }
};

class FixedDriver final : public AudioDriver {
public:
    FixedDriver (
	ApplicationContext& context, AudioPlayingDetector& detector, PlaybackRecorder& recorder, int rate,
	const WallpaperEngine::Audio::Hrtf::Store* hrtf
    ) : AudioDriver (context, detector, recorder), m_rate (rate), m_hrtf (hrtf) { }

    int addStream (AudioStream*, int, float, float, float, bool) override { return 0; }
    void removeStream (int) override { }
    void setStreamVolume (int, int) override { }
    void setStreamGains (int, float, float, float) override { }
    void setStreamPaused (int, bool) override { }

    [[nodiscard]] AVSampleFormat getFormat () const override { return AV_SAMPLE_FMT_FLT; }
    [[nodiscard]] int getSampleRate () const override { return m_rate; }
    [[nodiscard]] int getChannels () const override { return 2; }
    [[nodiscard]] const WallpaperEngine::Audio::Hrtf::Store* getHrtf () const override { return m_hrtf; }

private:
    int m_rate;
    const WallpaperEngine::Audio::Hrtf::Store* m_hrtf;
};

// streams follow OpenAL's resampler only with HRTF on, these tests pin it there
const WallpaperEngine::Audio::Hrtf::Store OpenAlHrtf {};

struct Device {
    explicit Device (int rate, bool openal = true) :
	context (WallpaperEngine::Testing::makeContext ()), screen (context), detector (context, screen),
	driver (context, detector, recorder, rate, openal ? &OpenAlHrtf : nullptr), audio (driver) {
	context.state.general.keepRunning = true;
    }

    ApplicationContext context;
    QuietScreen screen;
    AudioPlayingDetector detector;
    PlaybackRecorder recorder;
    FixedDriver driver;
    AudioContext audio;
};

void put (std::vector<char>& out, const void* data, size_t size) {
    out.insert (out.end (), static_cast<const char*> (data), static_cast<const char*> (data) + size);
}

void putLE (std::vector<char>& out, uint32_t value, int bytes) {
    for (int i = 0; i < bytes; i++) {
	out.push_back (static_cast<char> ((value >> (8 * i)) & 0xff));
    }
}

template <typename Sample> std::shared_ptr<MemoryStream> wav (int rate, int channels, int frames, Sample sample) {
    std::vector<char> data;

    for (int i = 0; i < frames; i++) {
	for (int c = 0; c < channels; c++) {
	    putLE (data, static_cast<uint16_t> (static_cast<int16_t> (sample (i, c))), 2);
	}
    }

    std::vector<char> file;

    put (file, "RIFF", 4);
    putLE (file, 36 + data.size (), 4);
    put (file, "WAVEfmt ", 8);
    putLE (file, 16, 4);
    putLE (file, 1, 2);
    putLE (file, channels, 2);
    putLE (file, rate, 4);
    putLE (file, rate * channels * 2, 4);
    putLE (file, channels * 2, 2);
    putLE (file, 16, 2);
    put (file, "data", 4);
    putLE (file, data.size (), 4);
    file.insert (file.end (), data.begin (), data.end ());

    auto buffer = std::make_unique<char[]> (file.size ());

    std::memcpy (buffer.get (), file.data (), file.size ());

    return std::make_shared<MemoryStream> (std::move (buffer), file.size ());
}

constexpr float Scale = 1.0f / 32768.0f;

std::vector<float> readFrames (AudioStream& stream, int frames, int chunk = 64) {
    std::vector<float> out;
    std::vector<float> part (static_cast<size_t> (chunk) * 2);
    const auto deadline = std::chrono::steady_clock::now () + 5s;

    while (static_cast<int> (out.size ()) < frames * 2 && std::chrono::steady_clock::now () < deadline) {
	const int want = std::min (chunk, frames - static_cast<int> (out.size () / 2));
	const int got = stream.read (part.data (), want);

	if (got < 0) {
	    break;
	}

	if (got == 0) {
	    std::this_thread::sleep_for (1ms);
	    continue;
	}

	out.insert (out.end (), part.begin (), part.begin () + got * 2);
    }

    return out;
}
}

TEST_CASE ("A file at the device rate is played sample for sample") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 2, 1000, [] (int i, int c) { return c == 0 ? i * 20 : -i * 10; }));

    CHECK (stream.getSourceChannels () == 2);
    CHECK (stream.getDuration () == Approx (1000.0 / 48000.0).margin (1e-3));

    const auto out = readFrames (stream, 900);

    REQUIRE (out.size () == 1800);

    for (int i = 0; i < 900; i++) {
	CAPTURE (i);
	CHECK (out[i * 2] == Approx (static_cast<float> (i * 20) * Scale).margin (1e-6));
	CHECK (out[i * 2 + 1] == Approx (static_cast<float> (-i * 10) * Scale).margin (1e-6));
    }
}

TEST_CASE ("A mono file is sent to both channels unchanged") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 500, [] (int i, int) { return i * 30 - 4000; }));

    CHECK (stream.getSourceChannels () == 1);

    const auto out = readFrames (stream, 400);

    REQUIRE (out.size () == 800);

    for (int i = 0; i < 400; i++) {
	CAPTURE (i);
	CHECK (out[i * 2] == Approx (static_cast<float> (i * 30 - 4000) * Scale).margin (1e-6));
	CHECK (out[i * 2 + 1] == out[i * 2]);
    }
}

TEST_CASE ("A file at half the device rate is interpolated linearly") {
    Device device (48000);
    AudioStream stream (device.audio, wav (24000, 1, 600, [] (int i, int) { return i * 40; }));

    const auto out = readFrames (stream, 800);

    REQUIRE (out.size () == 1600);

    for (int i = 0; i < 400; i++) {
	CAPTURE (i);
	CHECK (out[i * 4] == Approx (static_cast<float> (i * 40) * Scale).margin (1e-6));
	CHECK (out[i * 4 + 2] == Approx (static_cast<float> (i * 40 + 20) * Scale).margin (1e-5));
    }
}

TEST_CASE ("A file at twice the device rate skips every other frame") {
    Device device (24000);
    AudioStream stream (device.audio, wav (48000, 1, 1200, [] (int i, int) { return i * 10; }));

    const auto out = readFrames (stream, 500);

    REQUIRE (out.size () == 1000);

    for (int i = 0; i < 500; i++) {
	CAPTURE (i);
	CHECK (out[i * 2] == Approx (static_cast<float> (i * 20) * Scale).margin (1e-6));
    }
}

TEST_CASE ("A file that runs out holds its last frame to the end of the update and then ends the voice") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 100, [] (int i, int) { return 1000 + i; }));
    std::vector<float> out (512 * 2);
    int got = 0;

    for (int attempt = 0; attempt < 5000 && got == 0; attempt++) {
	got = stream.read (out.data (), 256);

	if (got == 0) {
	    std::this_thread::sleep_for (1ms);
	}
    }

    REQUIRE (got == 256);
    CHECK (out[99 * 2] == Approx (1099.0f * Scale).margin (1e-6));
    CHECK (out[255 * 2] == Approx (1099.0f * Scale).margin (1e-6));
    CHECK (stream.ended ());
    CHECK (stream.read (out.data (), 256) < 0);
}

TEST_CASE ("A repeating file loops without a gap") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 100, [] (int i, int) { return 2000 + i * 7; }), true);

    CHECK (stream.isRepeat ());

    const auto out = readFrames (stream, 450);

    REQUIRE (out.size () == 900);

    for (int i = 0; i < 450; i++) {
	CAPTURE (i);
	CHECK (out[i * 2] == Approx (static_cast<float> (2000 + (i % 100) * 7) * Scale).margin (1e-6));
    }

    CHECK_FALSE (stream.ended ());
}

TEST_CASE ("The mixing passes of an update follow the source step") {
    Device same (48000);
    AudioStream plain (same.audio, wav (48000, 1, 100, [] (int i, int) { return i; }));

    CHECK (plain.passes (960) == std::vector<int> { 960 });
    CHECK (plain.passes (2500) == std::vector<int> { 2500 });

    Device slow (48000);
    AudioStream fast (slow.audio, wav (192000, 1, 100, [] (int i, int) { return i; }));
    const auto parts = fast.passes (960);
    int total = 0;

    for (const int part : parts) {
	total += part;
    }

    CHECK (total == 960);
    CHECK (parts.size () > 1);

    for (size_t i = 0; i + 1 < parts.size (); i++) {
	CHECK (parts[i] % 4 == 0);
    }
}

TEST_CASE ("A stopping voice fades from its place to the quietest upcoming sample") {
    Device device (48000);
    AudioStream stream (
	device.audio, wav (48000, 1, 400, [] (int i, int) {
	    return static_cast<int> (10000.0 * std::sin (static_cast<double> (i) * std::numbers::pi / 20.0));
	})
    );

    REQUIRE (readFrames (stream, 30).size () == 60);

    std::vector<float> tail (64 * 2);

    stream.stopTail (tail.data (), 64);

    CHECK (stream.ended ());
    CHECK (std::abs (tail[63 * 2]) < 0.05f);
    CHECK (tail[63 * 2] == tail[62 * 2]);
}

TEST_CASE ("A repeating file without any audio ends instead of starting over forever") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 0, [] (int, int) { return 0; }), true);
    float frame[2] = {};
    int got = 0;

    for (int i = 0; i < 2000 && got >= 0; i++) {
	got = stream.read (frame, 1);
	std::this_thread::sleep_for (1ms);
    }

    CHECK (got < 0);
}

TEST_CASE ("A file that is not audio is refused") {
    Device device (48000);
    auto buffer = std::make_unique<char[]> (64);

    std::memset (buffer.get (), 0x55, 64);

    CHECK_THROWS (AudioStream (device.audio, std::make_shared<MemoryStream> (std::move (buffer), 64)));
}

namespace {
int mixedTone (int i, int) {
    return static_cast<int> (
	9000.0 * std::sin (static_cast<double> (i) * 0.173) + 3000.0 * std::sin (static_cast<double> (i) * 0.031)
    );
}

std::vector<float> model (int fileRate, int deviceRate, int frames, int length, int (*sample) (int, int)) {
    const auto step = static_cast<uint32_t> (
	std::lrint (static_cast<float> (fileRate) / static_cast<float> (deviceRate) * 4096.0f)
    );
    std::vector<float> out;
    uint64_t pos = 0;
    uint32_t frac = 0;

    for (int i = 0; i < frames; i++) {
	const int a = sample (static_cast<int> (std::min<uint64_t> (pos, length - 1)), 0);
	const int b = sample (static_cast<int> (std::min<uint64_t> (pos + 1, length - 1)), 0);
	const float value
	    = (static_cast<float> (a) + static_cast<float> (b - a) * (static_cast<float> (frac) / 4096.0f)) * Scale;

	out.push_back (value);
	frac += step;
	pos += frac >> 12;
	frac &= 4095;
    }

    return out;
}
}

TEST_CASE ("Resampling follows OpenAL's fixed point steps whatever the update size") {
    for (const auto [fileRate, deviceRate] :
	 { std::pair { 44100, 48000 }, std::pair { 48000, 44100 }, std::pair { 22050, 48000 } }) {
	Device device (deviceRate);
	AudioStream stream (device.audio, wav (fileRate, 1, 12000, mixedTone));
	const auto out = readFrames (stream, 9000, 333);
	const auto expected = model (fileRate, deviceRate, 9000, 12000, mixedTone);

	REQUIRE (out.size () == 18000);

	for (int i = 0; i < 9000; i++) {
	    CAPTURE (fileRate, deviceRate, i);
	    REQUIRE (out[i * 2] == Approx (expected[i]).margin (2e-5));
	}
    }
}

namespace {
void waitForPackets (AudioStream& stream) {
    const auto deadline = std::chrono::steady_clock::now () + 5s;

    while (stream.getQueuePacketCount () == 0 && std::chrono::steady_clock::now () < deadline) {
	std::this_thread::sleep_for (1ms);
    }

    REQUIRE (stream.getQueuePacketCount () > 0);
}

std::vector<float> stopTailAfterThirtyFrames (AudioStream& stream) {
    REQUIRE (readFrames (stream, 30).size () == 60);

    std::vector<float> tail (40 * 2);

    stream.stopTail (tail.data (), 40);

    return tail;
}
}

TEST_CASE ("The queue counters follow the packets in and out") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 2, 200000, [] (int i, int c) { return (i * 3 + c) % 20000; }));
    waitForPackets (stream);

    CHECK (stream.getQueueSize () > 0);
    CHECK (stream.getQueueDuration () > 0);
    CHECK (stream.getTimeBase ().den > 0);

    std::vector<float> out (960 * 2);
    int total = 0;
    const auto deadline = std::chrono::steady_clock::now () + 5s;

    while (std::chrono::steady_clock::now () < deadline) {
	const int got = stream.read (out.data (), 960);

	if (got < 0) {
	    break;
	}

	total += got;
	CHECK (stream.getQueuePacketCount () >= 0);
	CHECK (stream.getQueueDuration () >= 0);
    }

    CHECK (total >= 200000);
    CHECK (stream.getQueuePacketCount () == 0);
    CHECK (stream.getQueueSize () == 0);
    CHECK (stream.getQueueDuration () == 0);
}

TEST_CASE ("The mixing passes split a fast source into runs that fit the line") {
    Device device (48000);
    AudioStream stream (device.audio, wav (100000, 1, 4000, mixedTone));

    REQUIRE (readFrames (stream, 107).size () == 214);

    CHECK (stream.passes (100) == std::vector<int> { 100 });
    CHECK (stream.passes (960) == std::vector<int> { 488, 472 });
    CHECK (stream.passes (5000) == std::vector<int> { 488, 488, 488, 488, 488, 488, 488, 488, 488, 488, 120 });
}

TEST_CASE ("A stopping voice runs on to its quietest upcoming sample and holds it") {
    struct Expected {
	int fileRate;
	std::vector<float> every3rd;
    };
    const Expected cases[] = {
	{ 100000, { 0.262288809f, 0.322106659f, 0.109198041f, 0.0361938477f, 0.0361938477f, 0.0361938477f } },
	{ 44100, { -0.255040616f, -0.267906129f, -0.219908535f, -0.124591976f, -0.0640258789f, -0.0640258789f } },
	{ 48000, { -0.107177734f, 0.0249938965f, 0.144439697f, 0.217590332f, 0.223175049f, 0.157867432f } },
    };

    for (const auto& expected : cases) {
	Device device (48000);
	AudioStream stream (device.audio, wav (expected.fileRate, 1, 4000, mixedTone));

	REQUIRE (readFrames (stream, 107).size () == 214);

	std::vector<float> tail (40 * 2);

	stream.stopTail (tail.data (), 40);

	CAPTURE (expected.fileRate);

	for (size_t k = 0; k < expected.every3rd.size (); k++) {
	    CHECK (tail[k * 3 * 2] == Approx (expected.every3rd[k]).margin (1e-6));
	}

	CHECK (tail[39 * 2] == tail[38 * 2]);
	CHECK (tail[0] == tail[1]);
    }
}

TEST_CASE ("The mixing passes break at the line size whatever the fraction") {
    struct Expected {
	int frames;
	int read;
	std::vector<int> passes;
    };
    const Expected cases[] = {
	{ 492, 0, { 492 } },
	{ 493, 0, { 488, 5 } },
	{ 980, 0, { 488, 488, 4 } },
	{ 1956, 1, { 488, 488, 488, 488, 4 } },
	{ 1468, 33, { 488, 488, 492 } },
	{ 1956, 107, { 488, 488, 488, 488, 4 } },
    };

    for (const auto& expected : cases) {
	Device device (48000);
	AudioStream stream (device.audio, wav (100000, 1, 4000, mixedTone));

	if (expected.read > 0) {
	    REQUIRE (readFrames (stream, expected.read).size () == static_cast<size_t> (expected.read) * 2);
	}

	CAPTURE (expected.frames, expected.read);
	CHECK (stream.passes (expected.frames) == expected.passes);
    }
}

TEST_CASE ("A stopping voice before its first update fades from silence") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 4000, [] (int i, int) { return 100 + i * 20; }));

    waitForPackets (stream);

    std::vector<float> tail (40 * 2 + 2, 7.0f);

    stream.stopTail (tail.data (), 40);

    for (int i = 0; i < 80; i++) {
	CAPTURE (i);
	CHECK (tail[i] == 0.0f);
    }

    CHECK (tail[80] == 7.0f);
    CHECK (tail[81] == 7.0f);
}

TEST_CASE ("A stopping voice with nothing quieter ahead holds the sample before its place") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 4000, [] (int i, int) { return 100 + i * 20; }));

    const auto tail = stopTailAfterThirtyFrames (stream);

    for (const float value : tail) {
	CHECK (value == Approx (static_cast<float> (100 + 29 * 20) * Scale).margin (1e-6));
    }
}

TEST_CASE ("A stopping voice on equal samples stops at the first of them") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 4000, [] (int, int) { return 5000; }));

    waitForPackets (stream);

    std::vector<float> tail (40 * 2);

    stream.stopTail (tail.data (), 40);

    for (const float value : tail) {
	CHECK (value == 0.0f);
    }
}

TEST_CASE ("A stopping voice looks as far ahead as its padding and no further") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 4000, [] (int i, int) { return 30000 - i * 20; }));

    const auto tail = stopTailAfterThirtyFrames (stream);

    for (int i = 0; i < 40; i++) {
	CAPTURE (i);
	CHECK (tail[i * 2] == Approx (static_cast<float> (30000 - (30 + std::min (i, 22)) * 20) * Scale).margin (1e-6));
    }
}

namespace {
void waitForReader (AudioStream& stream) {
    int last = -1;
    int same = 0;
    const auto deadline = std::chrono::steady_clock::now () + 5s;

    while (same < 30 && std::chrono::steady_clock::now () < deadline) {
	std::this_thread::sleep_for (2ms);

	const int now = stream.getQueuePacketCount ();

	same = now == last && now > 0 ? same + 1 : 0;
	last = now;
    }

    REQUIRE (same >= 30);
}
}

TEST_CASE ("An update with the whole file queued is served in full") {
    Device device (48000);
    AudioStream stream (device.audio, wav (48000, 1, 4000, mixedTone));

    waitForReader (stream);

    std::vector<float> out (960 * 2);

    CHECK (stream.read (out.data (), 960) == 960);
    CHECK (stream.read (out.data (), 960) == 960);
    CHECK (stream.read (out.data (), 960) == 960);
    CHECK_FALSE (stream.ended ());
}

TEST_CASE ("A file that ends exactly with an update ends the voice there") {
    for (const int frames : { 960, 1920 }) {
	Device device (48000);
	AudioStream stream (device.audio, wav (48000, 1, frames, mixedTone));

	waitForReader (stream);

	std::vector<float> out (960 * 2);

	for (int done = 0; done < frames; done += 960) {
	    CAPTURE (frames, done);
	    CHECK_FALSE (stream.ended ());
	    CHECK (stream.read (out.data (), 960) == 960);
	}

	CHECK (stream.ended ());
	CHECK (stream.read (out.data (), 960) == -1);
    }
}

namespace {
// 0.3 s of a 1 kHz tone at 44.1 kHz, mono, LAME encoded: 13 frames of 1152 samples, 1105 of them encoder delay
constexpr unsigned char LameTone[] = {
    0x49, 0x44, 0x33, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x23, 0x54, 0x53, 0x53, 0x45, 0x00, 0x00, 0x00, 0x0f, 0x00,
    0x00, 0x03, 0x4c, 0x61, 0x76, 0x66, 0x36, 0x32, 0x2e, 0x31, 0x32, 0x2e, 0x31, 0x30, 0x33, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0xfb, 0x40, 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49, 0x6e, 0x66, 0x6f, 0x00, 0x00, 0x00, 0x0f, 0x00, 0x00,
    0x00, 0x0d, 0x00, 0x00, 0x06, 0x04, 0x00, 0x2f, 0x2f, 0x2f, 0x2f, 0x2f, 0x2f, 0x2f, 0x40, 0x40, 0x40, 0x40, 0x40,
    0x40, 0x40, 0x40, 0x52, 0x52, 0x52, 0x52, 0x52, 0x52, 0x52, 0x52, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x63, 0x75,
    0x75, 0x75, 0x75, 0x75, 0x75, 0x75, 0x75, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x86, 0x97, 0x97, 0x97, 0x97,
    0x97, 0x97, 0x97, 0xa9, 0xa9, 0xa9, 0xa9, 0xa9, 0xa9, 0xa9, 0xa9, 0xba, 0xba, 0xba, 0xba, 0xba, 0xba, 0xba, 0xba,
    0xcb, 0xcb, 0xcb, 0xcb, 0xcb, 0xcb, 0xcb, 0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xdd, 0xee, 0xee, 0xee, 0xee,
    0xee, 0xee, 0xee, 0xee, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x4c, 0x61, 0x76, 0x63,
    0x36, 0x32, 0x2e, 0x32, 0x38, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x24, 0x04,
    0x92, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x04, 0x96, 0xd7, 0x8f, 0x85, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff,
    0xfb, 0x10, 0xc4, 0x00, 0x00, 0x04, 0x40, 0x01, 0x67, 0xb4, 0x30, 0x80, 0x30, 0xa3, 0x09, 0xa9, 0x43, 0x34, 0x70,
    0x00, 0x24, 0xa2, 0x00, 0x4e, 0x39, 0x45, 0xa0, 0x00, 0x0f, 0x83, 0xe1, 0xf7, 0x94, 0x58, 0x3e, 0x0f, 0x9f, 0x71,
    0x40, 0x40, 0xe1, 0x91, 0x38, 0x3e, 0x7f, 0x10, 0x06, 0x38, 0x3f, 0xff, 0xcf, 0xf2, 0x9e, 0x1f, 0x7d, 0x98, 0x77,
    0xff, 0xfa, 0x09, 0x8b, 0x9b, 0xe3, 0xa2, 0xbd, 0x0e, 0x67, 0x71, 0x91, 0x7f, 0x84, 0x30, 0xe0, 0x83, 0xbe, 0x99,
    0x6b, 0x80, 0x90, 0x1b, 0xe0, 0x34, 0x78, 0x6d, 0xf8, 0xd8, 0xd3, 0x47, 0x7d, 0x40, 0xd0, 0x97, 0xe1, 0x20, 0x69,
    0xff, 0xff, 0xc1, 0x92, 0x85, 0x80, 0x0c, 0xc0, 0xff, 0xfb, 0x12, 0xc4, 0x04, 0x03, 0xc5, 0x64, 0x2d, 0x24, 0x1d,
    0xe7, 0x80, 0x20, 0xaa, 0x05, 0xa2, 0x41, 0xbf, 0xe5, 0x40, 0x20, 0x00, 0xcb, 0xd2, 0x08, 0x01, 0x13, 0x02, 0xc0,
    0x67, 0x30, 0x9e, 0x0a, 0x53, 0x0a, 0x24, 0xb7, 0x32, 0xbc, 0x16, 0x23, 0x05, 0xd0, 0x17, 0x01, 0x01, 0xc8, 0x00,
    0x01, 0xd3, 0x50, 0x9e, 0x12, 0x66, 0x2b, 0xff, 0xff, 0xb4, 0x40, 0xe1, 0xd4, 0xbe, 0x2d, 0x49, 0x81, 0x81, 0x18,
    0x88, 0xa1, 0x91, 0x19, 0x9a, 0xdc, 0xd1, 0x83, 0x00, 0x67, 0x49, 0xa0, 0xb8, 0x0f, 0x31, 0x81, 0x80, 0x02, 0xd9,
    0xee, 0xd0, 0x19, 0x95, 0xfc, 0xf0, 0xb3, 0xa7, 0x76, 0x99, 0x5f, 0x4a, 0x6a, 0x88, 0x2a, 0x9e, 0xc5, 0xf5, 0xff,
    0xfb, 0x10, 0xc4, 0x03, 0x03, 0xc5, 0x0c, 0x2d, 0x14, 0x00, 0x6b, 0xe2, 0xc0, 0x9a, 0x85, 0xa2, 0x41, 0xaf, 0xe9,
    0x40, 0x2e, 0x11, 0x8b, 0x0c, 0x68, 0x0a, 0x9d, 0xd9, 0x06, 0x0c, 0xb0, 0xde, 0x66, 0x8a, 0x30, 0x1f, 0x46, 0x06,
    0x60, 0x04, 0x60, 0x60, 0x1e, 0x87, 0x80, 0x25, 0x49, 0x36, 0x46, 0xdd, 0xa2, 0x35, 0xbf, 0x4d, 0x3f, 0xff, 0xea,
    0x34, 0xa3, 0xe9, 0xb4, 0x40, 0x05, 0x01, 0x40, 0x62, 0xc1, 0x94, 0x49, 0xf3, 0x18, 0x3d, 0x80, 0x5c, 0x1a, 0x97,
    0x80, 0x01, 0x8b, 0x03, 0xf0, 0x26, 0x7c, 0x31, 0xe0, 0x28, 0x5a, 0x3d, 0xb2, 0x08, 0x2e, 0xe7, 0xe8, 0xff, 0xff,
    0x63, 0x41, 0x00, 0xd3, 0xd1, 0x19, 0xd4, 0x69, 0xff, 0xfb, 0x12, 0xc4, 0x05, 0x03, 0xc5, 0x4c, 0x2d, 0x12, 0x0d,
    0x7f, 0x4a, 0x00, 0x9e, 0x85, 0xa2, 0x81, 0xbf, 0x65, 0x40, 0x02, 0x66, 0x80, 0x41, 0xe9, 0xaa, 0x60, 0xe5, 0x10,
    0xec, 0x69, 0xbd, 0x02, 0x6e, 0x60, 0x75, 0x00, 0x68, 0x72, 0x47, 0x99, 0xc0, 0x46, 0x24, 0x09, 0x7f, 0xd6, 0x11,
    0xdb, 0xa4, 0x5f, 0x4d, 0x1f, 0xff, 0xed, 0x88, 0x48, 0x5d, 0x61, 0x14, 0x1d, 0xb4, 0x4f, 0x73, 0x08, 0x1e, 0x34,
    0x18, 0x33, 0x14, 0x0b, 0xa2, 0x3d, 0xfe, 0x1b, 0x53, 0x0a, 0x00, 0x52, 0x3b, 0xdb, 0x33, 0x86, 0x01, 0x0e, 0x8a,
    0xeb, 0xa1, 0xdf, 0xb1, 0xfa, 0x68, 0xff, 0xff, 0x8f, 0x0f, 0x13, 0xad, 0x45, 0x26, 0x9f, 0x22, 0x20, 0x71, 0xff,
    0xfb, 0x10, 0xc4, 0x06, 0x03, 0xc4, 0xd8, 0x2d, 0x14, 0x0d, 0xfb, 0x2a, 0x00, 0xa3, 0x05, 0xa2, 0x01, 0xbf, 0xe5,
    0x40, 0x01, 0x81, 0x8d, 0xd4, 0x98, 0x60, 0x71, 0xa1, 0xc7, 0x31, 0x0d, 0x98, 0x2e, 0x03, 0x41, 0xab, 0x29, 0x84,
    0x51, 0x65, 0xd3, 0x0d, 0x6a, 0x3c, 0xf3, 0x9f, 0xa7, 0xff, 0xff, 0xa5, 0x64, 0xaa, 0x12, 0x34, 0x0c, 0x0a, 0x0d,
    0x30, 0x81, 0xd0, 0x2a, 0x90, 0x83, 0xd4, 0x40, 0x9d, 0x01, 0x81, 0xc0, 0x17, 0x98, 0x88, 0x09, 0xa1, 0x5f, 0x42,
    0xcb, 0x03, 0x43, 0x4a, 0xf5, 0x58, 0xd4, 0xe4, 0xca, 0xe9, 0xa2, 0x9a, 0xff, 0xff, 0x8f, 0x8f, 0x13, 0x2b, 0x94,
    0x16, 0x03, 0x00, 0x98, 0x40, 0x99, 0x85, 0x9b, 0xff, 0xfb, 0x12, 0xc4, 0x07, 0x83, 0xc4, 0xc8, 0x2d, 0x14, 0x0d,
    0xfb, 0x2a, 0x20, 0x97, 0x85, 0xa2, 0xc1, 0xaf, 0x65, 0x40, 0x19, 0x25, 0x69, 0x85, 0xdf, 0x2a, 0x1c, 0x37, 0x91,
    0x09, 0x82, 0xa8, 0x34, 0x19, 0x91, 0x88, 0x44, 0x61, 0x6f, 0x7b, 0x41, 0x81, 0xa7, 0x7f, 0xff, 0xde, 0xb1, 0x61,
    0xcb, 0xb5, 0x13, 0x8b, 0x6a, 0x61, 0x85, 0x99, 0x34, 0x46, 0xeb, 0xb9, 0x88, 0x9d, 0x36, 0x1d, 0xff, 0x8c, 0x29,
    0x84, 0x38, 0x22, 0x1c, 0x07, 0x83, 0x82, 0x75, 0x62, 0x4e, 0xec, 0x3d, 0x67, 0xf4, 0xd5, 0x6c, 0xa8, 0xe4, 0xb4,
    0x51, 0xb8, 0xbb, 0xa6, 0x18, 0x29, 0x99, 0x24, 0x73, 0x23, 0x98, 0xac, 0xb6, 0xb1, 0xf6, 0xd8, 0x7b, 0x98, 0xff,
    0xfb, 0x10, 0xc4, 0x0b, 0x03, 0xc4, 0x74, 0x2d, 0x16, 0x00, 0x6b, 0xc2, 0xe0, 0x8d, 0x05, 0xa2, 0xc0, 0x0d, 0x78,
    0x58, 0x56, 0x81, 0x10, 0x08, 0x17, 0x46, 0x80, 0x59, 0x5e, 0x3a, 0x0f, 0x0c, 0x4a, 0xab, 0x55, 0x67, 0xca, 0x3a,
    0x9b, 0xc9, 0x52, 0x0e, 0x02, 0x10, 0xc8, 0x16, 0x94, 0xc5, 0xd4, 0x4e, 0x8f, 0xfd, 0x40, 0x64, 0x68, 0x5d, 0x89,
    0x81, 0xb0, 0x58, 0x08, 0xd0, 0x18, 0xb9, 0x1e, 0x39, 0x25, 0xdf, 0xd0, 0x6c, 0xa9, 0x80, 0xbe, 0xd6, 0x43, 0x3d,
    0x4e, 0x10, 0x50, 0x13, 0x98, 0x26, 0x01, 0x81, 0x8b, 0x1a, 0xdd, 0x9f, 0xa3, 0x86, 0x51, 0x85, 0x98, 0x0d, 0x9e,
    0x40, 0x02, 0xa3, 0x2d, 0x62, 0x80, 0x35, 0xb8, 0xff, 0xfb, 0x12, 0xc4, 0x11, 0x03, 0xc4, 0x70, 0x2d, 0x16, 0x00,
    0x7b, 0x23, 0x20, 0x8e, 0x85, 0xa3, 0x40, 0x0f, 0x60, 0x60, 0x63, 0x38, 0x35, 0x1a, 0x1a, 0xdb, 0x58, 0x87, 0xda,
    0x40, 0x04, 0x02, 0x4c, 0x09, 0x01, 0x28, 0xc3, 0x6d, 0xdc, 0xce, 0x78, 0x44, 0x38, 0xc1, 0xa4, 0x0a, 0xcf, 0x06,
    0x05, 0x1d, 0x07, 0x17, 0x63, 0xbf, 0x2c, 0xcf, 0xf4, 0xd5, 0xff, 0xff, 0x8e, 0x8f, 0x0c, 0x69, 0xec, 0xd1, 0x9b,
    0x23, 0xb0, 0x84, 0xe9, 0x94, 0xec, 0x61, 0x47, 0x55, 0xe6, 0xf3, 0x63, 0x1c, 0x60, 0x96, 0x09, 0x26, 0xca, 0x01,
    0x46, 0x84, 0x85, 0x88, 0xd3, 0xe2, 0x96, 0xf1, 0x28, 0x20, 0x6a, 0xea, 0x85, 0x0d, 0x81, 0xa1, 0x02, 0x22, 0xff,
    0xfb, 0x10, 0xc4, 0x17, 0x03, 0xc4, 0x68, 0x2d, 0x18, 0x0d, 0x7b, 0x0a, 0x20, 0x93, 0x85, 0xa2, 0xc0, 0x0d, 0xf8,
    0x58, 0xf2, 0x09, 0xc3, 0x01, 0xbd, 0x39, 0x32, 0x45, 0x1f, 0x43, 0x00, 0x30, 0x5f, 0x10, 0x00, 0xf0, 0x84, 0x01,
    0xd1, 0xe1, 0x82, 0x34, 0x38, 0x3a, 0x8f, 0xf4, 0x2a, 0x98, 0x22, 0x11, 0x69, 0xca, 0xe5, 0x14, 0x80, 0x20, 0xc6,
    0x00, 0x4a, 0x62, 0x30, 0x06, 0x0e, 0x96, 0x6e, 0x6b, 0x40, 0x34, 0x86, 0x06, 0x00, 0x9a, 0x01, 0x01, 0x44, 0x19,
    0x6e, 0x10, 0x23, 0xdd, 0x21, 0xb4, 0xf4, 0x0b, 0x11, 0x5d, 0xc9, 0x0a, 0x5b, 0x63, 0x0e, 0x28, 0xc8, 0x25, 0x36,
    0xff, 0x0c, 0x40, 0xab, 0x8c, 0xed, 0x68, 0x65, 0xff, 0xfb, 0x12, 0xc4, 0x1c, 0x03, 0xc4, 0x5c, 0x2d, 0x18, 0x00,
    0x6f, 0xc2, 0xe0, 0x94, 0x85, 0xa2, 0xc0, 0x0d, 0x78, 0x58, 0x8c, 0x1f, 0x01, 0x24, 0xc0, 0x74, 0x04, 0x8b, 0x42,
    0xef, 0x46, 0x5d, 0xe8, 0x76, 0xd7, 0xe9, 0x83, 0x14, 0xb5, 0xa5, 0x2d, 0x15, 0x02, 0x2c, 0x91, 0x98, 0x49, 0xe7,
    0xb1, 0x87, 0xe2, 0xe4, 0x9d, 0x93, 0x06, 0x61, 0x83, 0xd0, 0x0c, 0x82, 0x80, 0xe8, 0x68, 0x00, 0x59, 0xbc, 0x07,
    0x12, 0x94, 0xe4, 0xd5, 0x19, 0x0a, 0xda, 0x4c, 0x94, 0x7a, 0x05, 0x06, 0x03, 0x35, 0x3a, 0x62, 0x8c, 0x5c, 0x89,
    0xcc, 0xff, 0x90, 0x12, 0x01, 0xc2, 0xea, 0x4c, 0x0d, 0x43, 0xc0, 0x38, 0x80, 0xf6, 0x06, 0xf0, 0x49, 0x6b, 0xff,
    0xfb, 0x10, 0xc4, 0x22, 0x03, 0xc4, 0x3c, 0x2d, 0x1a, 0x00, 0x67, 0xc2, 0xe0, 0x8e, 0x85, 0xa2, 0xc0, 0x0d, 0x78,
    0x58, 0x7e, 0x8a, 0xff, 0xff, 0xb9, 0x6a, 0x52, 0xb1, 0xd5, 0xbc, 0xbb, 0x06, 0x01, 0x03, 0x06, 0x05, 0x01, 0x26,
    0x05, 0x9a, 0x07, 0xf8, 0x03, 0xa6, 0x3b, 0x0c, 0xc6, 0x17, 0x01, 0x80, 0x20, 0x42, 0x32, 0xb8, 0x0e, 0x13, 0x14,
    0x01, 0x2d, 0x6e, 0x01, 0x98, 0x18, 0x0c, 0x06, 0x02, 0x80, 0x00, 0x00, 0x00, 0x07, 0xff, 0xf9, 0x77, 0x00, 0x00,
    0x78, 0xe9, 0x5e, 0x8c, 0xea, 0x58, 0x09, 0x4c, 0xb0, 0x2d, 0xc3, 0xbc, 0xa7, 0xed, 0x28, 0x6d, 0xed, 0x10, 0x40,
    0x66, 0x3f, 0x01, 0xa0, 0x30, 0xb8, 0xb3, 0x3f, 0xff, 0xfb, 0x12, 0xc4, 0x28, 0x80, 0x04, 0x64, 0x2d, 0x2a, 0x15,
    0xd6, 0x00, 0x21, 0x0d, 0x93, 0xae, 0x77, 0x33, 0x00, 0x0a, 0xc5, 0x28, 0x18, 0x9c, 0x4a, 0x63, 0x8f, 0xff, 0x25,
    0x88, 0x19, 0x13, 0x19, 0x82, 0x09, 0xff, 0xe8, 0x39, 0x81, 0xa1, 0x7d, 0x3a, 0x60, 0x0c, 0x06, 0xd5, 0xde, 0x68,
    0xe8, 0xc8, 0xc8, 0x94, 0x20, 0x81, 0x10, 0x3a, 0x59, 0x4c, 0x09, 0x00, 0x30, 0x06, 0x02, 0x40, 0x89, 0x2b, 0x3e,
    0x10, 0x50, 0x48, 0x28, 0x28, 0x28, 0x2f, 0xff, 0x41, 0x49, 0x05, 0x0d, 0x4c, 0x41, 0x4d, 0x45, 0x33, 0x2e, 0x31,
    0x30, 0x30, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xff,
    0xfb, 0x10, 0xc4, 0x1f, 0x03, 0xc4, 0xa0, 0x2d, 0x46, 0xbc, 0xc4, 0x80, 0x08, 0x00, 0x00, 0x34, 0x80, 0x00, 0x00,
    0x04, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
    0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa,
};
}

TEST_CASE ("An mp3 loses its encoder delay and padding, so it loops without a gap like WE 2.9") {
    Device device (44100);
    auto buffer = std::make_unique<char[]> (sizeof (LameTone));

    std::memcpy (buffer.get (), LameTone, sizeof (LameTone));

    AudioStream stream (device.audio, std::make_shared<MemoryStream> (std::move (buffer), sizeof (LameTone)), true);

    const auto out = readFrames (stream, 13230 * 2 + 2000);

    REQUIRE (out.size () >= static_cast<size_t> (13230 * 2) * 2);

    // a 1 kHz tone has a peak every 44 frames, so every 5 ms window of it is loud
    for (int from = 0; from + 220 <= 13230 * 2; from += 110) {
	float most = 0.0f;

	for (int i = from; i < from + 220; i++) {
	    most = std::max (most, std::abs (out[static_cast<size_t> (i) * 2]));
	}

	CAPTURE (from);
	CHECK (most > 0.05f);
    }
}

TEST_CASE ("Without HRTF a file goes through miniaudio's resampler: one zero frame first, the last frame never") {
    Device device (48000, false);
    AudioStream stream (device.audio, wav (48000, 1, 300, [] (int i, int) { return i * 30 - 4000; }));

    const auto out = readFrames (stream, 400);

    REQUIRE (out.size () == 300 * 2);
    CHECK (out[0] == 0.0f);

    for (int i = 0; i < 299; i++) {
	CAPTURE (i);
	CHECK (out[(i + 1) * 2] == Approx (static_cast<float> (i * 30 - 4000) * Scale).margin (1e-6));
	CHECK (out[(i + 1) * 2 + 1] == out[(i + 1) * 2]);
    }

    CHECK (stream.ended ());
}

TEST_CASE ("miniaudio's resampler halves a step at half the rate and skips frames at twice the rate") {
    {
	Device device (48000, false);
	AudioStream stream (device.audio, wav (24000, 1, 200, [] (int i, int) { return 1000 + i * 40; }));

	const auto out = readFrames (stream, 300);

	REQUIRE (out.size () >= 300 * 2);
	CHECK (out[0] == 0.0f);
	CHECK (out[1 * 2] == Approx (500.0f * Scale).margin (1e-6));

	for (int i = 0; i < 140; i++) {
	    CAPTURE (i);
	    CHECK (out[(2 + i * 2) * 2] == Approx (static_cast<float> (1000 + i * 40) * Scale).margin (1e-6));
	    CHECK (out[(3 + i * 2) * 2] == Approx (static_cast<float> (1020 + i * 40) * Scale).margin (1e-6));
	}
    }

    {
	Device device (24000, false);
	AudioStream stream (device.audio, wav (48000, 1, 400, [] (int i, int) { return 1000 + i * 10; }));

	const auto out = readFrames (stream, 150);

	REQUIRE (out.size () == 150 * 2);
	CHECK (out[0] == 0.0f);

	for (int i = 1; i < 150; i++) {
	    CAPTURE (i);
	    CHECK (out[i * 2] == Approx (static_cast<float> (1000 + (2 * i - 1) * 10) * Scale).margin (1e-6));
	}
    }
}

TEST_CASE ("miniaudio's resampler steps by the exact rate ratio, where OpenAL's 12 bit step drifts") {
    Device device (48000, false);
    AudioStream stream (device.audio, wav (22050, 1, 20000, [] (int i, int) { return i; }));

    const auto out = readFrames (stream, 40000, 1024);

    REQUIRE (out.size () == 40000 * 2);

    // output k samples the file at k * 441 / 960, one frame late
    for (int k = 960; k < 40000; k += 960) {
	CAPTURE (k);
	CHECK (
	    out[static_cast<size_t> (k) * 2] == Approx (static_cast<float> (k / 960 * 441 - 1) * Scale).margin (1e-7)
	);
    }
}
