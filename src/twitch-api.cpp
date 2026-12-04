#include "twitch-api.hpp"
#include "twitch-auth.hpp"
#include "plugin-support.h"

#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUrlQuery>
#include <QDateTime>


TwitchApi::TwitchApi(TwitchAuth *auth, QObject *parent)
	: QObject(parent)
	, m_auth(auth)
	, m_nam(new QNetworkAccessManager(this))
{
}

QNetworkRequest TwitchApi::makeAuthRequest(const QUrl &url) const
{
	QNetworkRequest req(url);
	// Client ID comes from TwitchAuth, which got it from the dock UI
	req.setRawHeader("Client-Id", m_auth->clientId().toUtf8());
	req.setRawHeader("Authorization",
	                 ("Bearer " + m_auth->accessToken()).toUtf8());
	return req;
}

// ---------------------------------------------------------------------------
// Resolve user ID
// ---------------------------------------------------------------------------
void TwitchApi::resolveUserId(
	const QString &login,
	std::function<void(const QString &, const QString &)> callback)
{
	doResolveUserId(login, callback, false);
}

void TwitchApi::doResolveUserId(
	const QString &login,
	std::function<void(const QString &, const QString &)> callback,
	bool isRetry)
{
	QUrl url("https://api.twitch.tv/helix/users");
	QUrlQuery q;
	q.addQueryItem("login", login);
	url.setQuery(q);

	plog(LOG_INFO, "Resolving user ID for login: %s",
	     login.toUtf8().constData());

	QNetworkRequest req = makeAuthRequest(url);
	QNetworkReply *reply = m_nam->get(req);

	connect(reply, &QNetworkReply::finished, this, [=]() {
		reply->deleteLater();

		int status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		QByteArray body = reply->readAll();

		plog(LOG_INFO, "resolveUserId response for %s: HTTP %d",
		     login.toUtf8().constData(), status);

		if (status == 401 && !isRetry) {
			plog(LOG_WARNING,
			     "resolveUserId got 401 -- refreshing token and retrying");
			m_auth->refreshToken([=](bool ok) {
				if (ok) {
					doResolveUserId(login, callback, true);
				} else {
					plog(LOG_ERROR,
					     "Token refresh failed during resolveUserId");
					callback("", "");
				}
			});
			return;
		}

		if (status != 200) {
			plog(LOG_ERROR,
			     "resolveUserId failed -- HTTP %d body: %s",
			     status, body.constData());
			callback("", "");
			return;
		}

		QJsonArray data =
			QJsonDocument::fromJson(body)
			.object()["data"].toArray();

		if (data.isEmpty()) {
			plog(LOG_WARNING,
			     "No user found for login: %s",
			     login.toUtf8().constData());
			callback("", "");
			return;
		}

		QJsonObject user = data[0].toObject();
		QString userId      = user["id"].toString();
		QString displayName = user["display_name"].toString();

		plog(LOG_INFO, "Resolved %s -> id=%s display=%s",
		     login.toUtf8().constData(),
		     userId.toUtf8().constData(),
		     displayName.toUtf8().constData());

		callback(userId, displayName);
	});
}

// ---------------------------------------------------------------------------
// Send shoutout
// ---------------------------------------------------------------------------
void TwitchApi::sendShoutout(
	const QString &fromBroadcasterId,
	const QString &toBroadcasterId,
	const QString &moderatorId,
	std::function<void(bool, const QString &)> callback)
{
	doSendShoutout(fromBroadcasterId, toBroadcasterId,
	               moderatorId, callback, false);
}

void TwitchApi::doSendShoutout(
	const QString &from,
	const QString &to,
	const QString &mod,
	std::function<void(bool, const QString &)> callback,
	bool isRetry)
{
	// All parameters are query params -- no request body
	QUrl url("https://api.twitch.tv/helix/chat/shoutouts");
	QUrlQuery q;
	q.addQueryItem("from_broadcaster_id", from);
	q.addQueryItem("to_broadcaster_id",   to);
	q.addQueryItem("moderator_id",        mod);
	url.setQuery(q);

	plog(LOG_INFO,
	     "Sending shoutout: from_broadcaster_id=%s "
	     "to_broadcaster_id=%s moderator_id=%s",
	     from.toUtf8().constData(),
	     to.toUtf8().constData(),
	     mod.toUtf8().constData());

	QNetworkRequest req = makeAuthRequest(url);
	// POST with empty body -- Twitch shoutouts API uses query params only
	QNetworkReply *reply = m_nam->post(req, QByteArray());

	connect(reply, &QNetworkReply::finished, this, [=]() {
		reply->deleteLater();

		int status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		QByteArray body = reply->readAll();

		plog(LOG_INFO, "sendShoutout response: HTTP %d body: %s",
		     status, body.isEmpty() ? "(empty)" : body.constData());

		if (status == 401 && !isRetry) {
			plog(LOG_WARNING,
			     "sendShoutout got 401 -- refreshing token and retrying");
			m_auth->refreshToken([=](bool ok) {
				if (ok) {
					doSendShoutout(from, to, mod,
					               callback, true);
				} else {
					plog(LOG_ERROR,
					     "Token refresh failed during sendShoutout");
					callback(false, "Token refresh failed");
				}
			});
			return;
		}

		// Twitch returns 204 No Content on success
		if (status == 204) {
			plog(LOG_INFO,
			     "Shoutout to %s sent successfully (HTTP 204)",
			     to.toUtf8().constData());
			callback(true, "");
			return;
		}

		// Parse error details from body
		QString errorMsg;
		if (!body.isEmpty()) {
			QJsonObject obj =
				QJsonDocument::fromJson(body).object();
			errorMsg = obj["message"].toString();
			if (errorMsg.isEmpty())
				errorMsg = QString::fromUtf8(body);
		}

		// Common error codes with helpful log messages
		switch (status) {
		case 400:
			plog(LOG_ERROR,
			     "sendShoutout HTTP 400 Bad Request: %s -- "
			     "check broadcaster/moderator IDs are correct",
			     errorMsg.toUtf8().constData());
			break;
		case 401:
			plog(LOG_ERROR,
			     "sendShoutout HTTP 401 Unauthorized: %s -- "
			     "token missing moderator:manage:shoutouts scope",
			     errorMsg.toUtf8().constData());
			break;
		case 403:
			plog(LOG_ERROR,
			     "sendShoutout HTTP 403 Forbidden: %s",
			     errorMsg.toUtf8().constData());
			break;
		case 429: {
			// Twitch tells us exactly when the cooldown expires
			// via Ratelimit-Reset (unix timestamp) header
			QByteArray resetHeader = reply->rawHeader("Ratelimit-Reset");
			if (resetHeader.isEmpty())
				resetHeader = reply->rawHeader("ratelimit-reset");
			int retryAfterSecs = 120; // default fallback
			if (!resetHeader.isEmpty()) {
				qint64 resetTs = resetHeader.toLongLong();
				qint64 nowTs = QDateTime::currentSecsSinceEpoch();
				retryAfterSecs = (int)qMax(0LL, resetTs - nowTs) + 2;
			}
			plog(LOG_WARNING,
			     "sendShoutout HTTP 429 Rate Limited -- "
			     "retry in %d seconds (likely a manual /shoutout "
			     "was used, or Twitch 2-min cooldown is active)",
			     retryAfterSecs);
			// Pass retry delay back to caller via errorMsg
			callback(false, QString("429:%1").arg(retryAfterSecs));
			return;
		}
		default:
			plog(LOG_ERROR,
			     "sendShoutout HTTP %d: %s",
			     status, errorMsg.toUtf8().constData());
			break;
		}

		callback(false, errorMsg.isEmpty()
		         ? QString("HTTP %1").arg(status)
		         : errorMsg);
	});
}

// ---------------------------------------------------------------------------
// Send chat message
// ---------------------------------------------------------------------------
void TwitchApi::sendChatMessage(
	const QString &broadcasterId,
	const QString &message,
	std::function<void(bool)> callback)
{
	doSendChatMessage(broadcasterId, message, callback, false);
}

void TwitchApi::doSendChatMessage(
	const QString &broadcasterId,
	const QString &message,
	std::function<void(bool)> callback,
	bool isRetry)
{
	plog(LOG_INFO, "Sending chat message: %s",
	     message.toUtf8().constData());

	QJsonObject body;
	body["broadcaster_id"] = broadcasterId;
	body["sender_id"]      = broadcasterId; // broadcaster sends as themselves
	body["message"]        = message;

	QNetworkRequest req = makeAuthRequest(
		QUrl("https://api.twitch.tv/helix/chat/messages"));
	req.setHeader(QNetworkRequest::ContentTypeHeader,
	              "application/json");

	QNetworkReply *reply = m_nam->post(
		req, QJsonDocument(body).toJson(QJsonDocument::Compact));

	connect(reply, &QNetworkReply::finished, this, [=]() {
		reply->deleteLater();

		int status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		QByteArray respBody = reply->readAll();

		plog(LOG_INFO, "sendChatMessage response: HTTP %d body: %s",
		     status,
		     respBody.isEmpty() ? "(empty)" : respBody.constData());

		if (status == 401 && !isRetry) {
			plog(LOG_WARNING,
			     "sendChatMessage got 401 -- refreshing and retrying");
			m_auth->refreshToken([=](bool ok) {
				if (ok)
					doSendChatMessage(broadcasterId,
					                  message,
					                  callback, true);
				else {
					plog(LOG_ERROR,
					     "Token refresh failed during sendChatMessage");
					callback(false);
				}
			});
			return;
		}

		if (status == 200) {
			plog(LOG_INFO, "Chat message sent successfully");
			callback(true);
		} else {
			plog(LOG_ERROR,
			     "sendChatMessage failed HTTP %d: %s",
			     status, respBody.constData());
			callback(false);
		}
	});
}
