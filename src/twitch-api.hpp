#pragma once

#include <QObject>
#include <QNetworkAccessManager>
#include <QString>
#include <functional>

// ---------------------------------------------------------------------------
// TwitchApi
//
// Wraps all Twitch Helix API calls needed by the shoutout plugin:
//   - resolveUserId()   -- look up a user's numeric ID by login name
//   - sendShoutout()    -- POST /helix/chat/shoutouts
//   - sendChatMessage() -- POST /helix/chat/messages
//
// All calls automatically retry once after a 401 by refreshing the token.
// Every request and response is logged via plog() for easy debugging.
// ---------------------------------------------------------------------------
class TwitchAuth;

class TwitchApi : public QObject {
	Q_OBJECT

public:
	explicit TwitchApi(TwitchAuth *auth, QObject *parent = nullptr);

	// Look up a Twitch user ID by login name.
	// callback(userId, displayName) -- userId is empty on failure.
	void resolveUserId(
		const QString &login,
		std::function<void(const QString &userId,
		                   const QString &displayName)> callback);

	// Fire the Twitch /chat/shoutouts API.
	// broadcasterId and moderatorId are both the broadcaster's own ID.
	// callback(success, errorMessage)
	void sendShoutout(
		const QString &fromBroadcasterId,
		const QString &toBroadcasterId,
		const QString &moderatorId,
		std::function<void(bool, const QString &)> callback);

	// Post a message to chat.
	// callback(success)
	void sendChatMessage(
		const QString &broadcasterId,
		const QString &message,
		std::function<void(bool)> callback);

private:
	void doResolveUserId(
		const QString &login,
		std::function<void(const QString &, const QString &)> callback,
		bool isRetry);

	void doSendShoutout(
		const QString &from,
		const QString &to,
		const QString &mod,
		std::function<void(bool, const QString &)> callback,
		bool isRetry);

	void doSendChatMessage(
		const QString &broadcasterId,
		const QString &message,
		std::function<void(bool)> callback,
		bool isRetry);

	QNetworkRequest makeAuthRequest(const QUrl &url) const;

	TwitchAuth            *m_auth;
	QNetworkAccessManager *m_nam;
};
