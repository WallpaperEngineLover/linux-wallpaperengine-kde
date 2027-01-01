#pragma once

#include "MediaSource.h"
#include <atomic>
#include <dbus/dbus.h>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace WallpaperEngine::Media {
class DBusMediaSource : public MediaSource {
public:
    explicit DBusMediaSource (std::chrono::milliseconds updateInterval);
    ~DBusMediaSource () override;

    void parseMetadata (DBusMessageIter& variant);
    void parsePlaybackStatus (DBusMessageIter& variant);
    void setPlaybackStatus (const std::string& status);
    void parsePosition (DBusMessageIter& variant);

    void update () override;
    void drain () override;
    void discard () override;

    [[nodiscard]] bool discarding () const { return this->m_discarding; }
    void noteMissed () { this->m_missed = true; }

    [[nodiscard]] bool isCurrentPlayer (const char* sender) const;
    void switchPlayer (const std::string& player);

protected:
    void performUpdate () override;
    bool connect ();
    void attach (DBusConnection* connection);
    void disconnect ();
    void resync ();
    void handleLoss ();
    void tryReconnect ();
    [[nodiscard]] bool isConnected () const;
    void initialStatusFetch ();
    void detectPlayer ();

    using Reply = std::function<void (DBusMessage*)>;
    using Names = std::vector<std::string>;

    struct DetectRound {
	Names players;
	std::vector<std::optional<std::string>> statuses;
	Names playing;
	std::optional<std::string> paused;
	std::optional<std::string> previous;
	size_t waiting = 0;
    };

    struct InFlight {
	DBusMediaSource* owner = nullptr;
	DBusPendingCall* call = nullptr;
	std::string busName;
	std::chrono::steady_clock::time_point deadline;
	Reply reply;
    };

    void call (
	const char* busName, const char* path, const char* interface, const char* method, const Names& arguments,
	Reply reply
    );
    void getProperty (const std::string& service, const char* property, Reply reply);
    void uniqueName (const std::string& name, std::function<void (std::optional<std::string>)> done);
    void finishCall (InFlight* flight);
    void forgetCall (const InFlight* flight);
    static void cancelCall (DBusPendingCall* call);
    void expireCalls ();
    void markUnresponsive (const std::string& busName);
    void noteNoPlayer (const Names& players);
    void finishDetection (const std::shared_ptr<DetectRound>& round);
    void claimPlayer (const std::shared_ptr<DetectRound>& round, size_t next);
    void cancelCalls ();
    static void onReply (DBusPendingCall* pending, void* data);

    std::optional<std::string> m_currentPlayer = std::nullopt;
    std::map<std::string, std::chrono::steady_clock::time_point> m_unresponsive;
    std::set<std::pair<std::string, std::string>> m_reportedErrors;
    std::list<InFlight> m_inFlight;
    bool m_detecting = false;
    bool m_positionPending = false;

    // the session bus can take long to answer a new connection, that is waited for off the render thread
    struct PendingConnect {
	std::atomic<bool> done = false;
	std::atomic<bool> abandoned = false;
	std::atomic<DBusConnection*> bus = nullptr;
    };

    DBusConnection* m_connection = nullptr;
    std::chrono::steady_clock::time_point m_nextReconnect {};
    std::shared_ptr<PendingConnect> m_pending;
    bool m_discarding = false;
    bool m_missed = false;
};
}