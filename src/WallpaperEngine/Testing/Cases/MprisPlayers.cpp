#include <catch2/catch_test_macros.hpp>

#include <csignal>
#include <dbus/dbus.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "TestSupport.h"
#include "WallpaperEngine/Media/DBusMediaSource.h"

using namespace WallpaperEngine::Media;
using namespace std::chrono;

namespace {
// a bus of its own, so nothing here can reach the session bus of whoever runs the tests
class PrivateBus {
public:
    PrivateBus () {
	int fds[2];

	if (pipe (fds) != 0) {
	    return;
	}

	this->m_pid = fork ();

	if (this->m_pid == 0) {
	    dup2 (fds[1], STDOUT_FILENO);
	    close (fds[0]);
	    close (fds[1]);
	    execlp ("dbus-daemon", "dbus-daemon", "--session", "--nofork", "--print-address=1", nullptr);
	    _exit (127);
	}

	close (fds[1]);

	if (this->m_pid < 0) {
	    close (fds[0]);
	    return;
	}

	char buffer[512] = {};
	size_t used = 0;
	const auto deadline = steady_clock::now () + seconds (5);

	while (used < sizeof (buffer) - 1 && steady_clock::now () < deadline) {
	    const auto count = read (fds[0], buffer + used, 1);

	    if (count <= 0 || buffer[used] == '\n') {
		break;
	    }

	    used++;
	}

	close (fds[0]);
	buffer[used] = '\0';
	this->m_address = buffer;
    }

    ~PrivateBus () {
	if (this->m_pid > 0) {
	    kill (this->m_pid, SIGTERM);
	    waitpid (this->m_pid, nullptr, 0);
	}
    }

    PrivateBus (const PrivateBus&) = delete;
    PrivateBus& operator= (const PrivateBus&) = delete;

    [[nodiscard]] const std::string& address () const { return this->m_address; }

private:
    pid_t m_pid = -1;
    std::string m_address;
};

// libdbus keeps the session address it first used for the whole process, so every test shares one daemon
const std::string& sharedBusAddress () {
    struct Shared {
	PrivateBus bus;
	std::optional<WallpaperEngine::Testing::EnvGuard> environment;

	Shared () {
	    if (!this->bus.address ().empty ()) {
		this->environment.emplace ("DBUS_SESSION_BUS_ADDRESS", this->bus.address ());
	    }
	}
    };

    static const Shared shared;

    return shared.bus.address ();
}

struct PlayerSetup {
    std::string name;
    std::string status = "Playing";
    std::string title = "Some Song";
    int timeType = DBUS_TYPE_INT64;
    bool answers = true;
    std::shared_ptr<std::atomic<bool>> hangs = std::make_shared<std::atomic<bool>> (false);
};

void appendNumber (DBusMessageIter* parent, int type, double value) {
    DBusMessageIter variant;
    const char signature[2] = { static_cast<char> (type), '\0' };

    dbus_message_iter_open_container (parent, DBUS_TYPE_VARIANT, signature, &variant);

    switch (type) {
	case DBUS_TYPE_INT64:
	    {
		auto number = static_cast<dbus_int64_t> (value);
		dbus_message_iter_append_basic (&variant, type, &number);
		break;
	    }
	case DBUS_TYPE_UINT64:
	    {
		auto number = static_cast<dbus_uint64_t> (value);
		dbus_message_iter_append_basic (&variant, type, &number);
		break;
	    }
	case DBUS_TYPE_INT32:
	    {
		auto number = static_cast<dbus_int32_t> (value);
		dbus_message_iter_append_basic (&variant, type, &number);
		break;
	    }
	case DBUS_TYPE_UINT32:
	    {
		auto number = static_cast<dbus_uint32_t> (value);
		dbus_message_iter_append_basic (&variant, type, &number);
		break;
	    }
	default:
	    dbus_message_iter_append_basic (&variant, type, &value);
	    break;
    }

    dbus_message_iter_close_container (parent, &variant);
}

void appendString (DBusMessageIter* parent, const char* text) {
    DBusMessageIter variant;

    dbus_message_iter_open_container (parent, DBUS_TYPE_VARIANT, "s", &variant);
    dbus_message_iter_append_basic (&variant, DBUS_TYPE_STRING, &text);
    dbus_message_iter_close_container (parent, &variant);
}

void appendEntry (DBusMessageIter* dict, const char* key, const std::function<void (DBusMessageIter*)>& value) {
    DBusMessageIter entry;

    dbus_message_iter_open_container (dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
    dbus_message_iter_append_basic (&entry, DBUS_TYPE_STRING, &key);
    value (&entry);
    dbus_message_iter_close_container (dict, &entry);
}

DBusHandlerResult playerFilter (DBusConnection* connection, DBusMessage* message, void* data) {
    const auto& setup = *static_cast<const PlayerSetup*> (data);

    if (!dbus_message_is_method_call (message, "org.freedesktop.DBus.Properties", "Get")) {
	return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }

    if (!setup.answers || *setup.hangs) {
	return DBUS_HANDLER_RESULT_HANDLED;
    }

    const char* interface = nullptr;
    const char* property = nullptr;

    dbus_message_get_args (
	message, nullptr, DBUS_TYPE_STRING, &interface, DBUS_TYPE_STRING, &property, DBUS_TYPE_INVALID
    );

    DBusMessage* reply = dbus_message_new_method_return (message);
    DBusMessageIter out;

    dbus_message_iter_init_append (reply, &out);

    if (property != nullptr && std::strcmp (property, "PlaybackStatus") == 0) {
	appendString (&out, setup.status.c_str ());
    } else if (property != nullptr && std::strcmp (property, "Position") == 0) {
	appendNumber (&out, setup.timeType, 50000000);
    } else if (property != nullptr && std::strcmp (property, "Metadata") == 0) {
	DBusMessageIter variant;
	DBusMessageIter dict;

	dbus_message_iter_open_container (&out, DBUS_TYPE_VARIANT, "a{sv}", &variant);
	dbus_message_iter_open_container (&variant, DBUS_TYPE_ARRAY, "{sv}", &dict);
	appendEntry (&dict, "xesam:title", [&] (DBusMessageIter* entry) {
	    appendString (entry, setup.title.c_str ());
	});
	appendEntry (&dict, "mpris:length", [&] (DBusMessageIter* entry) {
	    appendNumber (entry, setup.timeType, 200000000);
	});
	dbus_message_iter_close_container (&variant, &dict);
	dbus_message_iter_close_container (&out, &variant);
    } else {
	dbus_message_unref (reply);
	reply = dbus_message_new_error (message, DBUS_ERROR_UNKNOWN_PROPERTY, "no such property");
    }

    dbus_connection_send (connection, reply, nullptr);
    dbus_message_unref (reply);

    return DBUS_HANDLER_RESULT_HANDLED;
}

class FakePlayer {
public:
    FakePlayer (const std::string& address, PlayerSetup setup) : m_setup (std::move (setup)) {
	dbus_threads_init_default ();

	DBusError error;
	dbus_error_init (&error);

	this->m_connection = dbus_connection_open_private (address.c_str (), &error);
	REQUIRE (this->m_connection != nullptr);
	REQUIRE (dbus_bus_register (this->m_connection, &error));
	REQUIRE (
	    dbus_bus_request_name (this->m_connection, this->m_setup.name.c_str (), 0, &error)
	    == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER
	);
	dbus_connection_add_filter (this->m_connection, playerFilter, &this->m_setup, nullptr);

	this->m_thread = std::thread ([this] {
	    while (!this->m_stop) {
		dbus_connection_read_write_dispatch (this->m_connection, 20);
	    }
	});
    }

    ~FakePlayer () {
	this->m_stop = true;
	this->m_thread.join ();
	dbus_connection_close (this->m_connection);
	dbus_connection_unref (this->m_connection);
    }

    FakePlayer (const FakePlayer&) = delete;
    FakePlayer& operator= (const FakePlayer&) = delete;

private:
    PlayerSetup m_setup;
    DBusConnection* m_connection = nullptr;
    std::atomic<bool> m_stop = false;
    std::thread m_thread;
};

bool updateUntil (
    DBusMediaSource& source, const std::function<bool ()>& done, milliseconds limit = milliseconds (5000)
) {
    const auto deadline = steady_clock::now () + limit;

    while (steady_clock::now () < deadline) {
	source.update ();

	if (done ()) {
	    return true;
	}

	std::this_thread::sleep_for (milliseconds (10));
    }

    return false;
}

double millisecondsOf (const std::function<void ()>& work) {
    const auto start = steady_clock::now ();

    work ();

    return duration<double, std::milli> (steady_clock::now () - start).count ();
}
}

TEST_CASE ("A player that never answers does not hold the media source") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    FakePlayer hung (address, { .name = "org.mpris.MediaPlayer2.hung", .answers = false });
    DBusMediaSource source (milliseconds (10));

    const double first = millisecondsOf ([&] { source.update (); });
    CHECK (first < 3000.0);

    std::this_thread::sleep_for (milliseconds (20));

    const double second = millisecondsOf ([&] { source.update (); });
    CHECK (second < 300.0);
}

TEST_CASE ("A player that answers still shows up next to one that does not") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    FakePlayer hung (address, { .name = "org.mpris.MediaPlayer2.aaa", .answers = false });
    FakePlayer working (address, { .name = "org.mpris.MediaPlayer2.zzz", .title = "Working" });
    DBusMediaSource source (milliseconds (10));

    REQUIRE (updateUntil (source, [&] { return source.getMediaInfo ().title == "Working"; }));
    CHECK (source.getMediaInfo ().playbackState == MediaSource::Playing);
}

TEST_CASE ("Times of any number type are read") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    for (const int type : { DBUS_TYPE_INT64, DBUS_TYPE_UINT64, DBUS_TYPE_INT32, DBUS_TYPE_UINT32, DBUS_TYPE_DOUBLE }) {
	FakePlayer player (
	    address, { .name = "org.mpris.MediaPlayer2.numbers" + std::to_string (type), .timeType = type }
	);
	DBusMediaSource source (milliseconds (10));

	REQUIRE (updateUntil (source, [&] { return source.getMediaInfo ().position > 0.0; }));
	CHECK (source.getMediaInfo ().duration == 200000000.0);
	CHECK (source.getMediaInfo ().position == 50000000.0);
    }
}

TEST_CASE ("A paused player is shown when nothing plays") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    FakePlayer paused (address, { .name = "org.mpris.MediaPlayer2.paused", .status = "Paused", .title = "Resting" });
    DBusMediaSource source (milliseconds (10));

    REQUIRE (updateUntil (source, [&] { return source.getMediaInfo ().title == "Resting"; }));
    CHECK (source.getMediaInfo ().playbackState == MediaSource::Paused);
}

TEST_CASE ("A player that plays wins over a paused one") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    FakePlayer paused (address, { .name = "org.mpris.MediaPlayer2.aaa", .status = "Paused", .title = "Resting" });
    FakePlayer playing (address, { .name = "org.mpris.MediaPlayer2.zzz", .title = "Loud" });
    DBusMediaSource source (milliseconds (10));

    REQUIRE (updateUntil (source, [&] { return source.getMediaInfo ().title == "Loud"; }));
    CHECK (source.getMediaInfo ().playbackState == MediaSource::Playing);
}

TEST_CASE ("A player that quits is not playing any more") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    auto player = std::make_unique<FakePlayer> (
	address, PlayerSetup { .name = "org.mpris.MediaPlayer2.quits", .title = "Last one" }
    );
    DBusMediaSource source (milliseconds (10));
    int stopped = 0;

    const auto remove = source.addMetadataListener ([&stopped] (const MediaSource::MediaInfo& info) {
	stopped += info.playbackState == MediaSource::Stopped ? 1 : 0;
    });

    REQUIRE (updateUntil (source, [&] {
	return source.getMediaInfo ().title == "Last one"
	    && source.getMediaInfo ().playbackState == MediaSource::Playing;
    }));

    stopped = 0;
    player.reset ();

    REQUIRE (updateUntil (source, [&] { return source.getMediaInfo ().playbackState == MediaSource::Stopped; }));
    CHECK (stopped == 1);
    CHECK_FALSE (source.getMediaInfo ().available);
    remove ();
}

TEST_CASE ("A player that hangs goes on playing") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    const PlayerSetup setup { .name = "org.mpris.MediaPlayer2.hangs", .title = "Slow one" };
    const FakePlayer player (address, setup);
    DBusMediaSource source (milliseconds (10));
    int stopped = 0;

    REQUIRE (updateUntil (source, [&] {
	return source.getMediaInfo ().title == "Slow one"
	    && source.getMediaInfo ().playbackState == MediaSource::Playing;
    }));

    const auto remove = source.addMetadataListener ([&stopped] (const MediaSource::MediaInfo& info) {
	stopped += info.playbackState == MediaSource::Stopped ? 1 : 0;
    });
    const auto until = std::chrono::steady_clock::now () + milliseconds (1500);

    *setup.hangs = true;
    updateUntil (source, [&] { return std::chrono::steady_clock::now () > until; });
    remove ();
    CHECK (stopped == 0);
    CHECK (source.getMediaInfo ().playbackState == MediaSource::Playing);
}

TEST_CASE ("Idle players are not shown") {
    const std::string& address = sharedBusAddress ();

    if (address.empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    FakePlayer idle (address, { .name = "org.mpris.MediaPlayer2.idle", .status = "Stopped", .title = "Nothing" });
    DBusMediaSource source (milliseconds (10));

    CHECK_FALSE (updateUntil (source, [&] { return !source.getMediaInfo ().title.empty (); }, milliseconds (600)));
}

namespace {
using Fill = std::function<void (DBusMessageIter*)>;

// the metadata variant of a signal, without a bus
void parse (DBusMediaSource& source, const std::vector<std::pair<const char*, Fill>>& entries) {
    DBusMessage* message = dbus_message_new_signal ("/a", "a.b", "c");
    DBusMessageIter out;
    DBusMessageIter dict;

    dbus_message_iter_init_append (message, &out);
    dbus_message_iter_open_container (&out, DBUS_TYPE_ARRAY, "{sv}", &dict);

    for (const auto& [key, value] : entries) {
	appendEntry (&dict, key, value);
    }

    dbus_message_iter_close_container (&out, &dict);

    DBusMessageIter metadata;

    dbus_message_iter_init (message, &metadata);
    source.parseMetadata (metadata);
    dbus_message_unref (message);
}

Fill text (const char* value) {
    return [value] (DBusMessageIter* entry) { appendString (entry, value); };
}
}

TEST_CASE ("Metadata of the wrong type is read as far as it goes") {
    if (sharedBusAddress ().empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    DBusMediaSource source (milliseconds (10));

    parse (source, { { "xesam:title", text ("One") }, { "xesam:artist", text ("Somebody") } });
    CHECK (source.getMediaInfo ().title == "One");
    CHECK (source.getMediaInfo ().artist == "Somebody");

    parse (
	source,
	{ { "xesam:title", [] (DBusMessageIter* entry) { appendNumber (entry, DBUS_TYPE_INT32, 7); } },
	  { "xesam:artist", [] (DBusMessageIter* entry) { appendNumber (entry, DBUS_TYPE_DOUBLE, 1); } } }
    );
    CHECK (source.getMediaInfo ().title.empty ());
    CHECK (source.getMediaInfo ().artist.empty ());
}

TEST_CASE ("A track does not keep the artist and cover of the one before") {
    if (sharedBusAddress ().empty ()) {
	SKIP ("dbus-daemon is not available");
    }

    DBusMediaSource source (milliseconds (10));
    int covers = 0;
    const auto unregister = source.addAlbumArtListener ([&covers] (const MediaSource::MediaInfo&) { covers++; });

    parse (
	source,
	{ { "xesam:title", text ("One") },
	  { "xesam:artist", text ("Somebody") },
	  { "mpris:artUrl", text ("file:///nowhere/cover.png") } }
    );
    CHECK (covers == 1);
    CHECK (source.getMediaInfo ().url.has_value ());

    parse (source, { { "xesam:title", text ("Two") } });
    CHECK (source.getMediaInfo ().title == "Two");
    CHECK (source.getMediaInfo ().artist.empty ());
    CHECK_FALSE (source.getMediaInfo ().url.has_value ());
    CHECK (covers == 2);

    parse (source, { { "xesam:title", text ("Two") }, { "mpris:artUrl", text ("") } });
    CHECK (covers == 2);

    parse (source, {});
    CHECK (source.getMediaInfo ().title == "Two");

    unregister ();
}
