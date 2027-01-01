#include "DBusMediaSource.h"

#include "WallpaperEngine/Data/Utils/FloatCompare.h"
#include "WallpaperEngine/Desktop/SessionBus.h"
#include "WallpaperEngine/Logging/Log.h"

#include <algorithm>
#include <system_error>
#include <thread>
#include <tuple>

using namespace WallpaperEngine::Media;

namespace {
std::string basicString (DBusMessageIter& value) {
    const char* text = nullptr;

    // libdbus ends the process over a wrong type, and players do send them
    if (dbus_message_iter_get_arg_type (&value) == DBUS_TYPE_STRING) {
	dbus_message_iter_get_basic (&value, &text);
    }

    return text ?: "";
}

// an entry that is no string with a variant has no key
std::string dictEntry (DBusMessageIter& dict, DBusMessageIter& value) {
    DBusMessageIter entry;
    dbus_message_iter_recurse (&dict, &entry);

    std::string key = basicString (entry);

    dbus_message_iter_next (&entry);

    if (dbus_message_iter_get_arg_type (&entry) != DBUS_TYPE_VARIANT) {
	return {};
    }

    dbus_message_iter_recurse (&entry, &value);

    return key;
}

template <typename Number> double basicNumber (DBusMessageIter& value) {
    Number number {};
    dbus_message_iter_get_basic (&value, &number);

    return static_cast<double> (number);
}

// players do not agree on the integer type of times, some even send a double
double readNumber (DBusMessageIter& value) {
    switch (dbus_message_iter_get_arg_type (&value)) {
	case DBUS_TYPE_INT64:
	    return basicNumber<dbus_int64_t> (value);
	case DBUS_TYPE_UINT64:
	    return basicNumber<dbus_uint64_t> (value);
	case DBUS_TYPE_INT32:
	    return basicNumber<dbus_int32_t> (value);
	case DBUS_TYPE_UINT32:
	    return basicNumber<dbus_uint32_t> (value);
	case DBUS_TYPE_DOUBLE:
	    return basicNumber<double> (value);
	default:
	    return 0.0;
    }
}

// xesam:artist and the like are lists, some players send plain text
std::string firstString (DBusMessageIter& value) {
    if (dbus_message_iter_get_arg_type (&value) != DBUS_TYPE_ARRAY) {
	return basicString (value);
    }

    DBusMessageIter list;

    dbus_message_iter_recurse (&value, &list);

    return basicString (list);
}

void readMetadataEntry (MediaSource::MediaInfo& track, const std::string& key, DBusMessageIter& value) {
    if (key == "xesam:title") {
	track.title = basicString (value);
    } else if (key == "xesam:artist") {
	track.artist = firstString (value);
    } else if (key == "xesam:albumArtist") {
	track.albumArtist = firstString (value);
    } else if (key == "xesam:genre") {
	track.genres = firstString (value);
    } else if (key == "xesam:album") {
	track.album = basicString (value);
    } else if (key == "mpris:artUrl") {
	if (auto url = basicString (value); !url.empty ()) {
	    track.url = std::move (url);
	}
    } else if (key == "mpris:length") {
	track.duration = readNumber (value);
    }
}

std::optional<std::string> statusOf (DBusMessage* reply) {
    DBusMessageIter variant;

    if (reply == nullptr || !WallpaperEngine::Desktop::propertyValue (reply, variant)
	|| dbus_message_iter_get_arg_type (&variant) != DBUS_TYPE_STRING) {
	return std::nullopt;
    }

    return basicString (variant);
}
}

static DBusHandlerResult dbus_message_filter (DBusConnection* connection, DBusMessage* message, void* user_data) {
    const auto mediaSource = static_cast<DBusMediaSource*> (user_data);

    if (!dbus_message_is_signal (message, "org.freedesktop.DBus.Properties", "PropertiesChanged")
	|| !dbus_message_has_signature (message, "sa{sv}as")) {
	return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }

    if (mediaSource->discarding ()) {
	mediaSource->noteMissed ();
	return DBUS_HANDLER_RESULT_HANDLED;
    }

    const char* interface = nullptr;
    DBusMessageIter iter;

    dbus_message_iter_init (message, &iter);
    dbus_message_iter_get_basic (&iter, &interface);

    if (interface == nullptr || std::string_view (interface) != "org.mpris.MediaPlayer2.Player") {
	return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
    }

    DBusMessageIter changed;

    dbus_message_iter_next (&iter);
    dbus_message_iter_recurse (&iter, &changed);

    // signals come from every MPRIS player on the bus: only the followed one updates the track, another one takes
    // over only by starting to play, idle players (a browser with nothing loaded) are ignored
    const char* sender = dbus_message_get_sender (message);

    if (!mediaSource->isCurrentPlayer (sender)) {
	DBusMessageIter scan = changed;
	bool startedPlaying = false;

	while (dbus_message_iter_get_arg_type (&scan) == DBUS_TYPE_DICT_ENTRY) {
	    DBusMessageIter value;

	    if (dictEntry (scan, value) == "PlaybackStatus") {
		startedPlaying = basicString (value) == "Playing";
	    }

	    dbus_message_iter_next (&scan);
	}

	if (startedPlaying && sender != nullptr) {
	    mediaSource->switchPlayer (sender);
	}

	return DBUS_HANDLER_RESULT_HANDLED;
    }

    while (dbus_message_iter_get_arg_type (&changed) == DBUS_TYPE_DICT_ENTRY) {
	DBusMessageIter value;
	const std::string keyStr = dictEntry (changed, value);

	if (keyStr == "Metadata") {
	    mediaSource->parseMetadata (value);
	} else if (keyStr == "PlaybackStatus") {
	    mediaSource->parsePlaybackStatus (value);
	}

	dbus_message_iter_next (&changed);
    }

    return DBUS_HANDLER_RESULT_HANDLED;
}

namespace {
constexpr std::chrono::seconds RECONNECT_INTERVAL (5);
// a player that does not answer would otherwise hold the render thread for libdbus' default of 25 s per call
constexpr int CALL_TIMEOUT_MS = 500;
constexpr std::chrono::seconds UNRESPONSIVE_BACKOFF (60);
}

DBusMediaSource::DBusMediaSource (std::chrono::milliseconds updateInterval) : MediaSource (updateInterval) {
    if (!this->connect ()) {
	// a headless run on a system with only dbus-broker has no bus, media info is optional
	sLog.error ("Media: no session bus, trying again every ", RECONNECT_INTERVAL.count (), "s");
	this->m_nextReconnect = std::chrono::steady_clock::now () + RECONNECT_INTERVAL;
    }
}

DBusMediaSource::~DBusMediaSource () {
    if (this->m_pending) {
	this->m_pending->abandoned = true;
	Desktop::closeBus (this->m_pending->bus.exchange (nullptr));
    }

    this->disconnect ();
}

bool DBusMediaSource::connect () {
    DBusConnection* connection = Desktop::privateBus (DBUS_BUS_SESSION);

    if (connection == nullptr) {
	sLog.debug ("Media: session bus connection failed");
	return false;
    }

    this->attach (connection);
    return true;
}

void DBusMediaSource::attach (DBusConnection* connection) {
    dbus_connection_add_filter (connection, dbus_message_filter, this, nullptr);
    dbus_bus_add_match (
	connection,
	"type='signal',interface='org.freedesktop.DBus.Properties',member='PropertiesChanged',"
	"path='/org/mpris/MediaPlayer2',arg0='org.mpris.MediaPlayer2.Player'",
	nullptr
    );
    dbus_connection_flush (connection);

    this->m_connection = connection;
}

void DBusMediaSource::disconnect () {
    if (this->m_connection == nullptr) {
	return;
    }

    this->cancelCalls ();
    dbus_connection_remove_filter (this->m_connection, dbus_message_filter, this);
    dbus_connection_close (this->m_connection);
    dbus_connection_unref (this->m_connection);
    this->m_connection = nullptr;
}

bool DBusMediaSource::isConnected () const {
    return this->m_connection != nullptr && dbus_connection_get_is_connected (this->m_connection);
}

void DBusMediaSource::handleLoss () {
    sLog.error ("Media: the session bus dropped the connection, trying again every ", RECONNECT_INTERVAL.count (), "s");

    this->m_currentPlayer.reset ();
    this->m_mediaInfo.available = false;
    this->disconnect ();
    this->m_nextReconnect = std::chrono::steady_clock::now () + RECONNECT_INTERVAL;
}

void DBusMediaSource::tryReconnect () {
    if (this->m_connection != nullptr) {
	return;
    }

    if (this->m_pending) {
	if (!this->m_pending->done) {
	    return;
	}

	DBusConnection* connection = this->m_pending->bus.exchange (nullptr);
	this->m_pending.reset ();

	if (connection != nullptr) {
	    this->attach (connection);
	    sLog.out ("Media: reconnected to the session bus");
	} else {
	    this->m_nextReconnect = std::chrono::steady_clock::now () + RECONNECT_INTERVAL;
	}

	return;
    }

    if (std::chrono::steady_clock::now () < this->m_nextReconnect) {
	return;
    }

    this->m_pending = std::make_shared<PendingConnect> ();

    try {
	std::thread ([pending = this->m_pending] {
	    DBusConnection* connection = Desktop::privateBus (DBUS_BUS_SESSION);
	    pending->bus = connection;

	    if (pending->abandoned) {
		Desktop::closeBus (pending->bus.exchange (nullptr));
	    }

	    pending->done = true;
	}).detach ();
    } catch (const std::system_error&) {
	this->m_pending.reset ();
	this->m_nextReconnect = std::chrono::steady_clock::now () + RECONNECT_INTERVAL;
    }
}

void DBusMediaSource::parseMetadata (DBusMessageIter& variant) {
    if (dbus_message_iter_get_arg_type (&variant) != DBUS_TYPE_ARRAY) {
	return;
    }

    DBusMessageIter dict;
    dbus_message_iter_recurse (&variant, &dict);

    if (dbus_message_iter_get_arg_type (&dict) != DBUS_TYPE_DICT_ENTRY) {
	return;
    }

    // the dict is the whole track: what it leaves out is not the last track's artist or cover
    MediaInfo track {};

    while (dbus_message_iter_get_arg_type (&dict) == DBUS_TYPE_DICT_ENTRY) {
	DBusMessageIter value;
	const std::string keyStr = dictEntry (dict, value);

	readMetadataEntry (track, keyStr, value);
	dbus_message_iter_next (&dict);
    }

    auto& info = this->m_mediaInfo;
    const bool metadataChanged = std::tie (info.title, info.artist, info.albumArtist, info.genres)
	    != std::tie (track.title, track.artist, track.albumArtist, track.genres)
	|| !WallpaperEngine::Data::Utils::sameFloat (info.duration, track.duration);
    const bool albumChanged = std::tie (info.album, info.url) != std::tie (track.album, track.url);

    info.title = std::move (track.title);
    info.artist = std::move (track.artist);
    info.albumArtist = std::move (track.albumArtist);
    info.genres = std::move (track.genres);
    info.duration = track.duration;
    info.album = std::move (track.album);
    info.url = std::move (track.url);

    // sLog.debug is empty in a release build, its arguments (the url copy) are not
#if !NDEBUG
    sLog.debug (
	"Player metadata received: title=", this->m_mediaInfo.title, ",artist=", this->m_mediaInfo.artist,
	",album=", this->m_mediaInfo.album,
	",url=", this->m_mediaInfo.url.has_value () ? this->m_mediaInfo.url->substr (0, 96) : ""
    );
#endif

    if (metadataChanged) {
	this->fireMetadataListeners ();
    }

    if (albumChanged) {
	this->fireAlbumArtListeners ();
    }
}

void DBusMediaSource::parsePlaybackStatus (DBusMessageIter& variant) {
    this->setPlaybackStatus (basicString (variant));
}

void DBusMediaSource::setPlaybackStatus (const std::string& status) {
    PlaybackState newState = PlaybackState::Stopped;

    if (status == "Playing") {
	newState = PlaybackState::Playing;
    } else if (status == "Paused") {
	newState = PlaybackState::Paused;
    }

    if (newState != this->m_mediaInfo.playbackState) {
	this->m_mediaInfo.playbackState = newState;
	this->fireMetadataListeners ();
    }
}

bool DBusMediaSource::isCurrentPlayer (const char* sender) const {
    return sender != nullptr && this->m_currentPlayer.has_value () && *this->m_currentPlayer == sender;
}

void DBusMediaSource::switchPlayer (const std::string& player) {
    this->m_currentPlayer = player;
    this->m_mediaInfo.playbackState = PlaybackState::Playing;
    this->initialStatusFetch ();
    this->fireMetadataListeners ();
}

void DBusMediaSource::uniqueName (const std::string& name, std::function<void (std::optional<std::string>)> done) {
    this->call (
	"org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetNameOwner", { name },
	[done = std::move (done)] (DBusMessage* reply) {
	    const char* owner = nullptr;

	    if (reply == nullptr || !dbus_message_get_args (reply, nullptr, DBUS_TYPE_STRING, &owner, DBUS_TYPE_INVALID)
		|| owner == nullptr) {
		done (std::nullopt);
		return;
	    }

	    done (std::string (owner));
	}
    );
}

void DBusMediaSource::parsePosition (DBusMessageIter& variant) {
    const double position = readNumber (variant);

    if (!WallpaperEngine::Data::Utils::sameFloat (this->m_mediaInfo.position, position)) {
	this->m_mediaInfo.position = position;
	this->fireMetadataListeners ();
    }
}

void DBusMediaSource::update () {
    this->tryReconnect ();

    if (this->m_missed) {
	this->m_missed = false;
	this->resync ();
    }

    this->MediaSource::update ();
    this->drain ();

    this->m_mediaInfo.available = this->m_currentPlayer.has_value ();
}

void DBusMediaSource::drain () {
    if (this->m_connection != nullptr && !Desktop::drainBus (this->m_connection)) {
	this->handleLoss ();
	return;
    }

    this->expireCalls ();
}

void DBusMediaSource::discard () {
    if (this->m_connection == nullptr) {
	return;
    }

    this->m_discarding = true;
    const bool alive = Desktop::drainBus (this->m_connection);
    this->m_discarding = false;

    if (!alive) {
	this->handleLoss ();
    }
}

// signals were thrown away while nothing was shown, the player is asked for what changed meanwhile
void DBusMediaSource::resync () {
    if (!this->m_currentPlayer.has_value ()) {
	this->m_nextUpdate = {};
	return;
    }

    const std::string player = *this->m_currentPlayer;

    this->initialStatusFetch ();
    this->getProperty (player, "PlaybackStatus", [this, player] (DBusMessage* reply) {
	if (reply == nullptr) {
	    if (this->m_currentPlayer == player) {
		this->m_currentPlayer.reset ();
		this->m_nextUpdate = {};
	    }

	    return;
	}

	const auto status = statusOf (reply);

	if (!status.has_value ()) {
	    return;
	}

	this->setPlaybackStatus (*status);

	// another player may have started while its signals were thrown away, detectPlayer only takes one that plays
	if (*status != "Playing") {
	    this->detectPlayer ();
	}
    });
}

void DBusMediaSource::call (
    const char* busName, const char* path, const char* interface, const char* method, const Names& arguments,
    Reply reply
) {
    if (!this->isConnected ()) {
	reply (nullptr);
	return;
    }

    if (const auto silent = this->m_unresponsive.find (busName); silent != this->m_unresponsive.end ()) {
	if (std::chrono::steady_clock::now () < silent->second) {
	    reply (nullptr);
	    return;
	}

	this->m_unresponsive.erase (silent);
    }

    DBusMessage* message = dbus_message_new_method_call (busName, path, interface, method);

    for (const auto& argument : arguments) {
	const char* text = argument.c_str ();
	dbus_message_append_args (message, DBUS_TYPE_STRING, &text, DBUS_TYPE_INVALID);
    }

    DBusPendingCall* pending = nullptr;
    const bool sent = dbus_connection_send_with_reply (this->m_connection, message, &pending, CALL_TIMEOUT_MS);
    dbus_message_unref (message);

    if (!sent || pending == nullptr) {
	reply (nullptr);
	return;
    }

    InFlight& flight = this->m_inFlight.emplace_back ();
    flight.owner = this;
    flight.call = pending;
    flight.busName = busName;
    flight.deadline = std::chrono::steady_clock::now () + std::chrono::milliseconds (CALL_TIMEOUT_MS);
    flight.reply = std::move (reply);

    if (!dbus_pending_call_set_notify (pending, onReply, &flight, nullptr)) {
	cancelCall (pending);

	const auto handler = std::move (flight.reply);
	this->forgetCall (&flight);
	handler (nullptr);
    }
}

void DBusMediaSource::getProperty (const std::string& service, const char* property, Reply reply) {
    this->call (
	service.c_str (), "/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties", "Get",
	{ "org.mpris.MediaPlayer2.Player", property }, std::move (reply)
    );
}

void DBusMediaSource::cancelCall (DBusPendingCall* call) {
    dbus_pending_call_cancel (call);
    dbus_pending_call_unref (call);
}

void DBusMediaSource::forgetCall (const InFlight* flight) {
    this->m_inFlight.remove_if ([flight] (const InFlight& item) { return &item == flight; });
}

void DBusMediaSource::onReply (DBusPendingCall* pending, void* data) {
    auto* flight = static_cast<InFlight*> (data);

    flight->owner->finishCall (flight);
}

void DBusMediaSource::finishCall (InFlight* flight) {
    DBusMessage* reply = dbus_pending_call_steal_reply (flight->call);
    const bool failed = reply == nullptr || dbus_message_get_type (reply) == DBUS_MESSAGE_TYPE_ERROR;
    const std::string busName = flight->busName;

    if (reply != nullptr && failed) {
	DBusError err;
	dbus_error_init (&err);
	dbus_set_error_from_message (&err, reply);

	if (dbus_error_has_name (&err, DBUS_ERROR_NO_REPLY)) {
	    this->markUnresponsive (busName);
	} else if (
	    dbus_error_has_name (&err, DBUS_ERROR_SERVICE_UNKNOWN)
	    || dbus_error_has_name (&err, DBUS_ERROR_NAME_HAS_NO_OWNER)
	    || dbus_error_has_name (&err, DBUS_ERROR_UNKNOWN_OBJECT)
	) {
	    sLog.debug ("DBus player ", busName, " went away: ", err.message);
	} else if (this->m_reportedErrors.size () < 64 && this->m_reportedErrors.emplace (busName, err.name).second) {
	    // the players are asked again every two seconds, and one like playerctld answers with the same error for as
	    // long as nothing plays
	    sLog.error ("DBus error: ", err.message, " (", err.name, ")");
	}

	dbus_error_free (&err);
    }

    const auto handler = std::move (flight->reply);

    dbus_pending_call_unref (flight->call);
    this->forgetCall (flight);

    handler (failed ? nullptr : reply);

    if (reply != nullptr) {
	dbus_message_unref (reply);
    }
}

// most players say nothing when they quit, the wallpaper would show their last track as playing until another one
// starts. One that is there and only slow to answer is most likely playing on
void DBusMediaSource::noteNoPlayer (const Names& players) {
    const bool silent = std::ranges::any_of (players, [this] (const std::string& name) {
	return this->m_unresponsive.contains (name);
    });

    if (!silent && !this->m_currentPlayer.has_value ()) {
	this->setPlaybackStatus ("Stopped");
    }
}

void DBusMediaSource::markUnresponsive (const std::string& busName) {
    // the bus daemon answers the lookups every player needs, a slow answer from it must not stop all of them
    if (busName == "org.freedesktop.DBus") {
	sLog.debug ("The bus daemon did not answer within ", CALL_TIMEOUT_MS, " ms");

	return;
    }

    this->m_unresponsive[busName] = std::chrono::steady_clock::now () + UNRESPONSIVE_BACKOFF;
    sLog.error (
	"DBus player ", busName, " did not answer within ", CALL_TIMEOUT_MS, " ms, leaving it alone for ",
	UNRESPONSIVE_BACKOFF.count (), "s"
    );
}

// libdbus only times a call out through the timeout functions of a main loop, which this connection has none of
void DBusMediaSource::expireCalls () {
    const auto now = std::chrono::steady_clock::now ();
    std::vector<std::pair<std::string, Reply>> expired;

    for (auto it = this->m_inFlight.begin (); it != this->m_inFlight.end ();) {
	if (it->deadline > now) {
	    ++it;
	    continue;
	}

	cancelCall (it->call);
	expired.emplace_back (it->busName, std::move (it->reply));
	it = this->m_inFlight.erase (it);
    }

    for (auto& [busName, reply] : expired) {
	this->markUnresponsive (busName);
	reply (nullptr);
    }
}

void DBusMediaSource::cancelCalls () {
    for (const auto& flight : this->m_inFlight) {
	cancelCall (flight.call);
    }

    this->m_inFlight.clear ();
    this->m_detecting = false;
    this->m_positionPending = false;
}

void DBusMediaSource::detectPlayer () {
    if (this->m_detecting) {
	return;
    }

    this->m_detecting = true;

    auto round = std::make_shared<DetectRound> ();
    round->previous = this->m_currentPlayer;

    this->call (
	"org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ListNames", {},
	[this, round] (DBusMessage* reply) {
	    DBusMessageIter iter;

	    if (reply != nullptr && dbus_message_iter_init (reply, &iter)
		&& dbus_message_iter_get_arg_type (&iter) == DBUS_TYPE_ARRAY) {
		DBusMessageIter array;
		dbus_message_iter_recurse (&iter, &array);

		while (dbus_message_iter_get_arg_type (&array) != DBUS_TYPE_INVALID) {
		    char* name;
		    dbus_message_iter_get_basic (&array, &name);

		    if (std::string_view (name).starts_with ("org.mpris.MediaPlayer2.")) {
			round->players.emplace_back (name);
		    }

		    dbus_message_iter_next (&array);
		}
	    }

	    if (round->players.empty ()) {
		this->m_detecting = false;

		if (reply != nullptr) {
		    this->noteNoPlayer (round->players);
		}

		return;
	    }

	    round->statuses.resize (round->players.size ());
	    round->waiting = round->players.size ();

	    for (size_t i = 0; i < round->players.size (); i++) {
		this->getProperty (round->players[i], "PlaybackStatus", [this, round, i] (DBusMessage* answer) {
		    round->statuses[i] = statusOf (answer);

		    if (--round->waiting == 0) {
			this->finishDetection (round);
		    }
		});
	    }
	}
    );
}

void DBusMediaSource::finishDetection (const std::shared_ptr<DetectRound>& round) {
    for (size_t i = 0; i < round->players.size (); i++) {
	const auto& status = round->statuses[i];

	if (!status.has_value ()) {
	    continue;
	}

	if (*status == "Paused" && !round->paused.has_value ()) {
	    round->paused = round->players[i];
	}

	if (*status == "Playing") {
	    round->playing.push_back (round->players[i]);
	}
    }

    this->claimPlayer (round, 0);
}

// signals carry the unique bus name, keep that one so they can be told apart
void DBusMediaSource::claimPlayer (const std::shared_ptr<DetectRound>& round, size_t next) {
    if (this->m_currentPlayer != round->previous) {
	this->m_detecting = false;
	return;
    }

    if (next < round->playing.size ()) {
	this->uniqueName (round->playing[next], [this, round, next] (std::optional<std::string> owner) {
	    if (!owner.has_value ()) {
		this->claimPlayer (round, next + 1);
		return;
	    }

	    this->m_detecting = false;

	    // a signal may have chosen a player while the owner was being asked for
	    if (this->m_currentPlayer != round->previous) {
		return;
	    }

	    this->m_currentPlayer = *owner;
	    this->setPlaybackStatus ("Playing");
	    this->initialStatusFetch ();
	});

	return;
    }

    if (round->previous.has_value () || !round->paused.has_value ()) {
	this->m_detecting = false;
	this->noteNoPlayer (round->players);
	return;
    }

    this->uniqueName (*round->paused, [this, round] (std::optional<std::string> owner) {
	this->m_detecting = false;

	if (!owner.has_value () || this->m_currentPlayer != round->previous) {
	    return;
	}

	this->m_currentPlayer = *owner;

	if (this->m_mediaInfo.playbackState != PlaybackState::Paused) {
	    this->m_mediaInfo.playbackState = PlaybackState::Paused;
	    this->fireMetadataListeners ();
	}

	this->initialStatusFetch ();
    });
}

void DBusMediaSource::initialStatusFetch () {
    if (!this->m_currentPlayer.has_value ()) {
	return;
    }

    const std::string player = *this->m_currentPlayer;

    this->getProperty (player, "Metadata", [this, player] (DBusMessage* reply) {
	DBusMessageIter variant;

	if (reply == nullptr || this->m_currentPlayer != player || !Desktop::propertyValue (reply, variant)) {
	    return;
	}

	this->parseMetadata (variant);
    });
}

void DBusMediaSource::performUpdate () {
    if (this->m_connection == nullptr) {
	return;
    }

    if (!this->isConnected ()) {
	this->handleLoss ();
	return;
    }

    if (!this->m_currentPlayer.has_value ()) {
	this->detectPlayer ();
	return;
    }

    if (this->m_positionPending) {
	return;
    }

    const std::string player = *this->m_currentPlayer;

    this->m_positionPending = true;
    this->getProperty (player, "Position", [this, player] (DBusMessage* reply) {
	this->m_positionPending = false;

	if (this->m_currentPlayer != player) {
	    return;
	}

	DBusMessageIter variant;

	if (reply == nullptr) {
	    this->m_currentPlayer.reset ();
	} else if (Desktop::propertyValue (reply, variant)) {
	    this->parsePosition (variant);
	}
    });
}
