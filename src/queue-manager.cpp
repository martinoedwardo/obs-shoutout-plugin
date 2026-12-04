#include "queue-manager.hpp"
#include "twitch-auth.hpp"
#include "twitch-api.hpp"
#include "plugin-support.h"

QueueManager::QueueManager(TwitchAuth *auth,
                           TwitchApi  *api,
                           QObject    *parent)
	: QObject(parent)
	, m_auth(auth)
	, m_api(api)
	// NOTE: order must match the declaration order in the header,
	// because C++ initialises members in declaration order.
	, m_tickTimer(new QTimer(this))
	, m_busy(false)
{
	connect(m_tickTimer, &QTimer::timeout,
	        this, &QueueManager::onTick);
	m_tickTimer->start(TICK_INTERVAL_MS);

	plog(LOG_INFO,
	     "QueueManager started -- tick every %d ms, "
	     "global cooldown %d s, per-streamer cooldown %d s",
	     TICK_INTERVAL_MS,
	     GLOBAL_COOLDOWN_SECS,
	     PER_STREAMER_COOLDOWN_SECS);
}

// ---------------------------------------------------------------------------
bool QueueManager::enqueue(const QString &username)
{
	QString lower = username.toLower().trimmed();
	if (lower.isEmpty())
		return false;

	if (m_queue.contains(lower, Qt::CaseInsensitive)) {
		plog(LOG_INFO, "Enqueue: %s is already in queue",
		     lower.toUtf8().constData());
		return false;
	}

	m_queue.append(lower);
	plog(LOG_INFO, "Enqueued: %s (queue size: %d)",
	     lower.toUtf8().constData(), (int)m_queue.size());

	emit queueChanged(m_queue);
	return true;
}

void QueueManager::clearQueue()
{
	plog(LOG_INFO, "Queue cleared (%d entries removed)",
	     (int)m_queue.size());
	m_queue.clear();
	emit queueChanged(m_queue);
}

bool QueueManager::removeUser(const QString &username)
{
	QString lower = username.toLower().trimmed();
	int idx = -1;
	for (int i = 0; i < m_queue.size(); i++) {
		if (m_queue[i].compare(lower, Qt::CaseInsensitive) == 0) {
			idx = i;
			break;
		}
	}
	if (idx == -1) return false;

	m_queue.removeAt(idx);
	m_deferredRetry.remove(lower);
	plog(LOG_INFO, "Removed from queue: %s", lower.toUtf8().constData());
	emit queueChanged(m_queue);
	return true;
}

QStringList QueueManager::queue() const
{
	return m_queue;
}

bool QueueManager::isBusy() const
{
	return m_busy;
}

int QueueManager::globalCooldownRemaining() const
{
	if (!m_lastShoutoutTime.isValid())
		return 0;

	int elapsed = static_cast<int>(
		m_lastShoutoutTime.secsTo(QDateTime::currentDateTimeUtc()));
	int remaining = GLOBAL_COOLDOWN_SECS - elapsed;
	return remaining > 0 ? remaining : 0;
}

// ---------------------------------------------------------------------------
// Tick -- called every 5 seconds
// ---------------------------------------------------------------------------
void QueueManager::onTick()
{
	if (m_queue.isEmpty())
		return;

	if (m_busy) {
		plog(LOG_DEBUG, "Tick: busy -- waiting for current shoutout");
		return;
	}

	if (!m_auth->isAuthenticated()) {
		plog(LOG_WARNING,
		     "Tick: queue has %d items but not authenticated",
		     (int)m_queue.size());
		return;
	}

	int cooldownLeft = globalCooldownRemaining();
	if (cooldownLeft > 0) {
		plog(LOG_DEBUG,
		     "Tick: global cooldown %d s remaining -- waiting",
		     cooldownLeft);
		return;
	}

	// Skip past any users whose deferred retry time hasn't arrived yet.
	// Move them to the back so the queue doesn't block on them.
	QDateTime now = QDateTime::currentDateTimeUtc();
	int checked = 0;
	int total = m_queue.size();
	while (checked < total) {
		const QString &front = m_queue.first();
		QString key = front.toLower();
		if (m_deferredRetry.contains(key) &&
		    m_deferredRetry[key] > now) {
			// Not ready yet -- move to back
			int secsLeft = (int)now.secsTo(m_deferredRetry[key]);
			plog(LOG_DEBUG,
			     "Tick: %s still on cooldown (%ds left), "
			     "moving to back of queue",
			     front.toUtf8().constData(), secsLeft);
			m_queue.append(m_queue.takeFirst());
			emit queueChanged(m_queue);
			checked++;
		} else {
			// Ready -- clear any stale deferred entry and process
			m_deferredRetry.remove(key);
			break;
		}
	}

	if (checked == total) {
		// Every user in queue is on cooldown -- nothing to do this tick
		return;
	}

	processNext();
}

// ---------------------------------------------------------------------------
// Process the front of the queue
// ---------------------------------------------------------------------------
void QueueManager::processNext()
{
	if (m_queue.isEmpty())
		return;

	m_busy = true;
	QString username = m_queue.takeFirst();
	emit queueChanged(m_queue);

	plog(LOG_INFO, "Processing shoutout for: %s", username.toUtf8().constData());

	// Step 1: Resolve the user ID
	m_api->resolveUserId(username, [=](const QString &userId,
	                                   const QString &displayName) {
		if (userId.isEmpty()) {
			plog(LOG_WARNING,
			     "Skipping %s -- Twitch user not found",
			     username.toUtf8().constData());
			emit shoutoutSkipped(username, "User not found on Twitch");
			m_busy = false;
			return;
		}

		// Step 2: Check per-streamer cooldown
		if (isOnPerStreamerCooldown(userId)) {
			int secsAgo = static_cast<int>(
				m_perStreamerCooldown[userId]
				.secsTo(QDateTime::currentDateTimeUtc()));
			int remaining = PER_STREAMER_COOLDOWN_SECS - secsAgo;
			plog(LOG_INFO,
			     "%s on per-streamer cooldown (%d min remaining) "
			     "-- deferring to back of queue",
			     username.toUtf8().constData(),
			     remaining / 60);

			// Put back at END of queue with a retry timestamp
			// so other users can be processed in the meantime
			QString key = username.toLower();
			m_deferredRetry[key] =
				QDateTime::currentDateTimeUtc().addSecs(remaining);
			m_queue.append(username);
			emit queueChanged(m_queue);
			emit shoutoutSkipped(
				username,
				QString("On cooldown (%1 min) -- moved to back of queue")
				.arg(remaining / 60));
			m_busy = false;
			return;
		}

		QString broadcasterId = m_auth->broadcasterId();

		// Step 3: Send the shoutout
		m_api->sendShoutout(
			broadcasterId, userId, broadcasterId,
			[=](bool success, const QString &errorMsg) {
				if (success) {
					// Record cooldowns
					m_lastShoutoutTime =
						QDateTime::currentDateTimeUtc();
					recordShoutout(userId);

					plog(LOG_INFO,
					     "Shoutout to %s (@%s) succeeded",
					     userId.toUtf8().constData(),
					     displayName.toUtf8().constData());

					emit shoutoutSent(displayName.isEmpty()
					                  ? username
					                  : displayName);

					// Step 4: Send confirmation chat message
					QString msg = QString(
						"!bso issued to @%1 - success")
						.arg(displayName.isEmpty()
						     ? username
						     : displayName);

					m_api->sendChatMessage(
						broadcasterId, msg,
						[=](bool chatOk) {
							if (!chatOk) {
								plog(LOG_WARNING,
								     "Shoutout sent but "
								     "confirmation chat "
								     "message failed");
							}
							m_busy = false;
						});
				} else {
					plog(LOG_ERROR,
					     "Shoutout to %s failed: %s",
					     username.toUtf8().constData(),
					     errorMsg.toUtf8().constData());

					// 429 rate limit -- re-queue at front and
					// wait exactly as long as Twitch says
					if (errorMsg.startsWith("429:")) {
						int waitSecs =
							errorMsg.mid(4).toInt();
						if (waitSecs < 1) waitSecs = 120;
						plog(LOG_WARNING,
						     "Rate limited -- re-queuing %s, "
						     "waiting %d seconds",
						     username.toUtf8().constData(),
						     waitSecs);
						m_queue.prepend(username);
						emit queueChanged(m_queue);
						// Block the queue for exactly
						// the cooldown duration
						m_lastShoutoutTime =
							QDateTime::currentDateTimeUtc()
							.addSecs(waitSecs -
							         GLOBAL_COOLDOWN_SECS);
						emit errorOccurred(
							QString("Rate limited -- %1 "
							        "re-queued, retrying "
							        "in %2s")
							.arg(username)
							.arg(waitSecs));
					} else {
						emit errorOccurred(
							QString("Shoutout failed "
							        "for %1: %2")
							.arg(username, errorMsg));
					}

					m_busy = false;
				}
			});
	});
}

bool QueueManager::isOnPerStreamerCooldown(const QString &userId) const
{
	if (!m_perStreamerCooldown.contains(userId))
		return false;

	int secsAgo = static_cast<int>(
		m_perStreamerCooldown[userId]
		.secsTo(QDateTime::currentDateTimeUtc()));
	return secsAgo < PER_STREAMER_COOLDOWN_SECS;
}

void QueueManager::recordShoutout(const QString &userId)
{
	m_perStreamerCooldown[userId] = QDateTime::currentDateTimeUtc();
}
