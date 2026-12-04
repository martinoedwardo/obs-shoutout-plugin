#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QMap>
#include <QTimer>

class TwitchAuth;
class TwitchApi;

// ---------------------------------------------------------------------------
// QueueManager
//
// Manages the shoutout queue and enforces Twitch cooldowns:
//   - Global cooldown: 2 minutes between any two shoutouts
//   - Per-streamer cooldown: 1 hour before the same streamer can be
//     shouted out again
//
// Flow when !bso <username> is received:
//   1. Add username to queue (if not already present)
//   2. Tick timer fires every 5 seconds
//   3. On tick: if queue non-empty and not busy and global cooldown elapsed:
//      a. Pop front of queue
//      b. resolveUserId(username)
//      c. Check per-streamer cooldown
//      d. sendShoutout()
//      e. sendChatMessage("!bso issued to @username - success")
//      f. Start global cooldown timer (125 seconds - 2 min + 5s buffer)
// ---------------------------------------------------------------------------
class QueueManager : public QObject {
	Q_OBJECT

public:
	explicit QueueManager(TwitchAuth *auth,
	                      TwitchApi  *api,
	                      QObject    *parent = nullptr);

	// Add a username to the queue. Returns false if already queued.
	bool enqueue(const QString &username);

	// Clear the entire queue
	void clearQueue();

	// Remove a specific user from the queue by name
	bool removeUser(const QString &username);

	// Current queue contents (for UI display)
	QStringList queue() const;

	// Is a shoutout currently in-flight?
	bool isBusy() const;

	// Seconds remaining on global cooldown (0 if ready)
	int globalCooldownRemaining() const;

signals:
	// Emitted whenever the queue contents change
	void queueChanged(const QStringList &queue);

	// Emitted after a successful shoutout
	void shoutoutSent(const QString &username);

	// Emitted when a user is skipped (not found, on cooldown, etc.)
	void shoutoutSkipped(const QString &username, const QString &reason);

	// Emitted on any error worth showing in the UI
	void errorOccurred(const QString &message);

private slots:
	void onTick();

private:
	void processNext();
	bool isOnPerStreamerCooldown(const QString &userId) const;
	void recordShoutout(const QString &userId);

	TwitchAuth *m_auth;
	TwitchApi  *m_api;
	QTimer     *m_tickTimer;

	QStringList           m_queue;
	bool                  m_busy;
	QDateTime             m_lastShoutoutTime;
	QMap<QString, QDateTime> m_perStreamerCooldown; // userId -> last shoutout time
	QMap<QString, QDateTime> m_deferredRetry;       // username -> earliest retry time

	static constexpr int GLOBAL_COOLDOWN_SECS     = 125; // 2 min + 5s buffer
	static constexpr int PER_STREAMER_COOLDOWN_SECS = 3600; // 1 hour
	static constexpr int TICK_INTERVAL_MS           = 5000; // check every 5s
};
