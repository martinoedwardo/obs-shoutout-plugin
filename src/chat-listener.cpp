#include "chat-listener.hpp"
#include "twitch-auth.hpp"
#include "twitch-api.hpp"
#include "plugin-support.h"

#include <QNetworkRequest>
#include <QNetworkReply>
#include <QNetworkAccessManager>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRandomGenerator>

const QString ChatListener::WS_HOST  = "eventsub.wss.twitch.tv";
const quint16 ChatListener::WS_PORT  = 443;
const QString ChatListener::WS_PATH  = "/ws";

ChatListener::ChatListener(TwitchAuth *auth,
                           TwitchApi  *api,
                           QObject    *parent)
	: QObject(parent)
	, m_auth(auth)
	, m_api(api)
	, m_socket(new QSslSocket(this))
	, m_reconnectTimer(new QTimer(this))
	, m_keepaliveTimer(new QTimer(this))
	, m_wsHandshakeComplete(false)
	, m_intentionalDisconnect(false)
	, m_reconnectAttempts(0)
{
	m_reconnectTimer->setSingleShot(true);
	m_keepaliveTimer->setInterval(8000); // ping every 8s, Twitch timeout is 10s

	QObject::connect(m_socket, &QSslSocket::encrypted,
	                 this, &ChatListener::onEncrypted);
	QObject::connect(m_socket, &QSslSocket::disconnected,
	                 this, &ChatListener::onDisconnected);
	QObject::connect(m_socket, &QSslSocket::readyRead,
	                 this, &ChatListener::onReadyRead);
	QObject::connect(m_socket,
	    QOverload<QAbstractSocket::SocketError>::of(
	        &QSslSocket::errorOccurred),
	    this, &ChatListener::onSocketError);
	QObject::connect(m_reconnectTimer, &QTimer::timeout,
	                 this, &ChatListener::onReconnectTimer);
	QObject::connect(m_keepaliveTimer, &QTimer::timeout,
	                 this, &ChatListener::onKeepaliveTimer);
}

ChatListener::~ChatListener()
{
	m_intentionalDisconnect = true;
	m_keepaliveTimer->stop();
	m_reconnectTimer->stop();
	m_socket->disconnectFromHost();
}

// ---------------------------------------------------------------------------
void ChatListener::connect()
{
	m_intentionalDisconnect = false;
	m_wsHandshakeComplete = false;
	m_rxBuffer.clear();
	plog(LOG_INFO, "ChatListener: connecting to %s:%d...",
	     WS_HOST.toUtf8().constData(), WS_PORT);
	m_socket->connectToHostEncrypted(WS_HOST, WS_PORT);
}

void ChatListener::disconnect()
{
	plog(LOG_INFO, "ChatListener: intentional disconnect");
	m_intentionalDisconnect = true;
	m_keepaliveTimer->stop();
	m_reconnectTimer->stop();
	m_socket->disconnectFromHost();
}

bool ChatListener::isConnected() const { return m_wsHandshakeComplete; }

// ---------------------------------------------------------------------------
// Keepalive
// ---------------------------------------------------------------------------
void ChatListener::onKeepaliveTimer()
{
	if (!m_wsHandshakeComplete) return;
	plog(LOG_DEBUG, "ChatListener: sending keepalive ping");
	sendWsPing();
}

void ChatListener::sendWsPing()
{
	// Client->server frames must be masked (RFC 6455)
	// FIN=1 opcode=9 (ping), MASK=1, payloadlen=0, mask=0x00000000
	const char frame[] = {
		(char)0x89, // FIN + ping
		(char)0x80, // mask=1, len=0
		(char)0x00, (char)0x00, (char)0x00, (char)0x00 // mask key
	};
	m_socket->write(QByteArray(frame, sizeof(frame)));
	m_socket->flush();
}

// ---------------------------------------------------------------------------
// TLS + WebSocket handshake
// ---------------------------------------------------------------------------
void ChatListener::onEncrypted()
{
	plog(LOG_INFO,
	     "ChatListener: TLS established -- sending WebSocket upgrade");
	sendWebSocketUpgrade();
}

void ChatListener::sendWebSocketUpgrade()
{
	QByteArray keyBytes(16, 0);
	for (int i = 0; i < 16; i++)
		keyBytes[i] = static_cast<char>(
			QRandomGenerator::global()->bounded(256));
	QString wsKey = keyBytes.toBase64();

	QString handshake =
		QString("GET %1 HTTP/1.1\r\n"
			"Host: %2\r\n"
			"Upgrade: websocket\r\n"
			"Connection: Upgrade\r\n"
			"Sec-WebSocket-Key: %3\r\n"
			"Sec-WebSocket-Version: 13\r\n\r\n")
		.arg(WS_PATH, WS_HOST, wsKey);

	m_socket->write(handshake.toUtf8());
}

void ChatListener::onDisconnected()
{
	plog(LOG_INFO, "ChatListener: disconnected (intentional=%s)",
	     m_intentionalDisconnect ? "yes" : "no");

	m_wsHandshakeComplete = false;
	m_keepaliveTimer->stop();
	emit disconnected();

	if (!m_intentionalDisconnect)
		scheduleReconnect();
}

void ChatListener::onSocketError(QAbstractSocket::SocketError err)
{
	plog(LOG_WARNING, "ChatListener: socket error %d: %s",
	     (int)err,
	     m_socket->errorString().toUtf8().constData());
	if (!m_intentionalDisconnect)
		scheduleReconnect();
}

void ChatListener::scheduleReconnect()
{
	m_reconnectAttempts++;
	int delay = qMin(5000 * m_reconnectAttempts, 30000);
	plog(LOG_INFO,
	     "ChatListener: scheduling reconnect in %d ms (attempt %d)",
	     delay, m_reconnectAttempts);
	m_reconnectTimer->setInterval(delay);
	m_reconnectTimer->start();
}

void ChatListener::onReconnectTimer()
{
	if (!m_auth->isAuthenticated()) {
		scheduleReconnect();
		return;
	}
	plog(LOG_INFO, "ChatListener: attempting reconnect...");
	connect();
}

// ---------------------------------------------------------------------------
// WebSocket frame parsing
// ---------------------------------------------------------------------------
void ChatListener::onReadyRead()
{
	m_rxBuffer.append(m_socket->readAll());

	if (!m_wsHandshakeComplete) {
		int end = m_rxBuffer.indexOf("\r\n\r\n");
		if (end == -1) return;

		QString headers = QString::fromUtf8(m_rxBuffer.left(end));
		m_rxBuffer.remove(0, end + 4);

		if (headers.contains("101 Switching Protocols",
		                      Qt::CaseInsensitive)) {
			plog(LOG_INFO, "ChatListener: WebSocket handshake complete");
			m_wsHandshakeComplete = true;
			m_reconnectAttempts = 0;
			m_keepaliveTimer->start(); // START KEEPALIVE HERE
			plog(LOG_INFO,
			     "ChatListener: keepalive timer started (interval=%dms)",
			     m_keepaliveTimer->interval());
			emit connected();
		} else {
			plog(LOG_ERROR, "ChatListener: WebSocket handshake failed");
			m_socket->disconnectFromHost();
			return;
		}
	}

	parseFrames();
}

void ChatListener::parseFrames()
{
	while (m_rxBuffer.size() >= 2) {
		const auto *buf =
			reinterpret_cast<const unsigned char *>(
				m_rxBuffer.constData());

		int  opcode    = (buf[0] & 0x0F);
		bool masked    = (buf[1] & 0x80) != 0;
		quint64 paylen = (buf[1] & 0x7F);
		int headerSize = 2;

		if (paylen == 126) {
			if (m_rxBuffer.size() < 4) break;
			paylen = ((quint64)buf[2] << 8) | buf[3];
			headerSize = 4;
		} else if (paylen == 127) {
			if (m_rxBuffer.size() < 10) break;
			paylen = 0;
			for (int i = 0; i < 8; i++)
				paylen = (paylen << 8) | buf[2 + i];
			headerSize = 10;
		}

		if (masked) headerSize += 4;

		if ((quint64)m_rxBuffer.size() < (quint64)headerSize + paylen)
			break;

		QByteArray payload = m_rxBuffer.mid(headerSize, (int)paylen);

		if (masked) {
			const auto *mask =
				reinterpret_cast<const unsigned char *>(
					m_rxBuffer.constData()) + (headerSize - 4);
			for (int i = 0; i < payload.size(); i++)
				payload[i] ^= mask[i % 4];
		}

		m_rxBuffer.remove(0, (int)((quint64)headerSize + paylen));
		handleFrame(payload, opcode);

		if (opcode == 0x8) break; // close frame ends processing
	}
}

void ChatListener::handleFrame(const QByteArray &payload, int opcode)
{
	switch (opcode) {
	case 0x8: // Close
		plog(LOG_INFO, "ChatListener: server sent Close frame");
		m_socket->disconnectFromHost();
		break;

	case 0x9: { // Ping -> send Pong
		plog(LOG_DEBUG, "ChatListener: ping -> pong");
		QByteArray pong;
		pong.append(static_cast<char>(0x8A)); // FIN + pong
		// masked, payload same as ping
		pong.append(static_cast<char>(0x80 | (payload.size() & 0x7F)));
		pong.append('\x00'); pong.append('\x00');
		pong.append('\x00'); pong.append('\x00');
		pong.append(payload); // XOR with 0x00 = unchanged
		m_socket->write(pong);
		m_socket->flush();
		break;
	}

	case 0xA: // Pong (response to our ping)
		plog(LOG_DEBUG, "ChatListener: pong received");
		break;

	case 0x1: // Text
	case 0x0: // Continuation
		handleJsonMessage(payload);
		break;
	}
}

// ---------------------------------------------------------------------------
// EventSub JSON messages
// ---------------------------------------------------------------------------
void ChatListener::handleJsonMessage(const QByteArray &payload)
{
	QJsonObject root = QJsonDocument::fromJson(payload).object();
	QJsonObject metadata = root["metadata"].toObject();
	QJsonObject p        = root["payload"].toObject();
	QString msgType = metadata["message_type"].toString();

	if (msgType == "session_welcome") {
		m_sessionId = p["session"].toObject()["id"].toString();
		int keepaliveSecs =
			p["session"].toObject()["keepalive_timeout_seconds"].toInt(10);
		plog(LOG_INFO,
		     "ChatListener: EventSub session_welcome, "
		     "session_id=%s keepalive_timeout=%ds",
		     m_sessionId.toUtf8().constData(), keepaliveSecs);
		subscribe(m_sessionId);

	} else if (msgType == "session_keepalive") {
		plog(LOG_DEBUG, "ChatListener: session_keepalive received");

	} else if (msgType == "session_reconnect") {
		QString url = p["session"].toObject()
		              ["reconnect_url"].toString();
		plog(LOG_INFO, "ChatListener: session_reconnect -> %s",
		     url.toUtf8().constData());
		QUrl reconnectUrl(url);
		m_keepaliveTimer->stop();
		m_socket->disconnectFromHost();
		m_socket->connectToHostEncrypted(
			reconnectUrl.host(), reconnectUrl.port(443));

	} else if (msgType == "notification") {
		QString subType = metadata["subscription_type"].toString();
		if (subType != "channel.chat.message") return;

		QJsonObject event = p["event"].toObject();
		QString text =
			event["message"].toObject()["text"].toString().trimmed();
		QString chatterLogin = event["chatter_user_login"].toString();

		plog(LOG_DEBUG, "ChatListener: chat from %s: %s",
		     chatterLogin.toUtf8().constData(),
		     text.toUtf8().constData());

		if (text.startsWith("!bso ", Qt::CaseInsensitive) ||
		    text.compare("!bso", Qt::CaseInsensitive) == 0) {
			if (!isBroadcasterOrModerator(event)) {
				plog(LOG_INFO,
				     "ChatListener: ignored !bso from %s "
				     "(not the broadcaster or a moderator)",
				     chatterLogin.toUtf8().constData());
				emit commandIgnored(chatterLogin);
				return;
			}
			QString arg = text.mid(5).trimmed();
			if (arg.isEmpty()) return;
			if (arg.startsWith('@')) arg = arg.mid(1);
			plog(LOG_INFO,
			     "ChatListener: !bso from %s -> %s",
			     chatterLogin.toUtf8().constData(),
			     arg.toUtf8().constData());
			emit shoutoutCommand(arg);
		}

	} else if (msgType == "revocation") {
		plog(LOG_WARNING, "ChatListener: subscription revoked");
		emit error("EventSub subscription revoked");
	}
}

// ---------------------------------------------------------------------------
// Permission check for !bso
//
// Only the broadcaster and their moderators may queue shoutouts.
//   - Broadcaster: the chatter's user ID equals the channel's user ID. This
//     uses plain ID fields, so the broadcaster can never be locked out even
//     if badge data is missing or changes format.
//   - Moderators: carry a badge whose set_id is "moderator". Twitch's
//     "lead_moderator" badge is accepted too, in case it is shown instead.
// ---------------------------------------------------------------------------
bool ChatListener::isBroadcasterOrModerator(const QJsonObject &event) const
{
	const QString chatterId = event["chatter_user_id"].toString();
	if (!chatterId.isEmpty() &&
	    chatterId == event["broadcaster_user_id"].toString())
		return true;

	const QJsonArray badges = event["badges"].toArray();
	for (const QJsonValue &badge : badges) {
		const QString setId = badge.toObject()["set_id"].toString();
		if (setId == "broadcaster" || setId == "moderator" ||
		    setId == "lead_moderator")
			return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Subscription management
// ---------------------------------------------------------------------------
void ChatListener::subscribe(const QString &sessionId)
{
	plog(LOG_INFO,
	     "ChatListener: subscribing (session %s, broadcaster %s)",
	     sessionId.toUtf8().constData(),
	     m_auth->broadcasterId().toUtf8().constData());
	deleteExistingSubscriptions(sessionId);
}

void ChatListener::deleteExistingSubscriptions(const QString &sessionId)
{
	QNetworkAccessManager *nam = new QNetworkAccessManager(this);
	QNetworkRequest req(QUrl(
		"https://api.twitch.tv/helix/eventsub/subscriptions"
		"?type=channel.chat.message"));
	req.setRawHeader("Client-Id", m_auth->clientId().toUtf8());
	req.setRawHeader("Authorization",
	                 ("Bearer " + m_auth->accessToken()).toUtf8());

	QNetworkReply *reply = nam->get(req);
	QObject::connect(reply, &QNetworkReply::finished, this, [=]() {
		reply->deleteLater();

		int status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		QByteArray body = reply->readAll();

		if (status == 200) {
			QJsonArray subs =
				QJsonDocument::fromJson(body)
				.object()["data"].toArray();
			plog(LOG_INFO,
			     "ChatListener: found %d existing subscription(s) to clean up",
			     (int)subs.size());
			for (const QJsonValue &sub : subs) {
				QString subId = sub.toObject()["id"].toString();
				plog(LOG_INFO,
				     "ChatListener: deleting old subscription %s",
				     subId.toUtf8().constData());
				QNetworkAccessManager *d = new QNetworkAccessManager(this);
				QNetworkRequest dr(QUrl(
					"https://api.twitch.tv/helix/"
					"eventsub/subscriptions?id=" + subId));
				dr.setRawHeader("Client-Id", m_auth->clientId().toUtf8());
				dr.setRawHeader("Authorization",
				    ("Bearer " + m_auth->accessToken()).toUtf8());
				QNetworkReply *dr2 = d->deleteResource(dr);
				QObject::connect(dr2, &QNetworkReply::finished,
				    this, [=]() {
					dr2->deleteLater();
					d->deleteLater();
					plog(LOG_INFO,
					     "ChatListener: deleted subscription %s",
					     subId.toUtf8().constData());
				});
			}
		}
		nam->deleteLater();
		doSubscribe(sessionId);
	});
}

void ChatListener::doSubscribe(const QString &sessionId, bool isRetry)
{
	QJsonObject condition;
	condition["broadcaster_user_id"] = m_auth->broadcasterId();
	condition["user_id"]             = m_auth->broadcasterId();

	QJsonObject transport;
	transport["method"]     = "websocket";
	transport["session_id"] = sessionId;

	QJsonObject body;
	body["type"]      = "channel.chat.message";
	body["version"]   = "1";
	body["condition"] = condition;
	body["transport"] = transport;

	QNetworkAccessManager *nam = new QNetworkAccessManager(this);
	QNetworkRequest req(
		QUrl("https://api.twitch.tv/helix/eventsub/subscriptions"));
	req.setRawHeader("Client-Id", m_auth->clientId().toUtf8());
	req.setRawHeader("Authorization",
	                 ("Bearer " + m_auth->accessToken()).toUtf8());
	req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

	QNetworkReply *reply = nam->post(
		req, QJsonDocument(body).toJson(QJsonDocument::Compact));

	QObject::connect(reply, &QNetworkReply::finished, this, [=]() {
		reply->deleteLater();
		nam->deleteLater();

		int status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		QByteArray respBody = reply->readAll();

		plog(LOG_INFO,
		     "ChatListener: subscription response HTTP %d: %s",
		     status,
		     respBody.isEmpty() ? "(empty)" : respBody.constData());

		// 401 = the access token expired. Refresh it and retry once.
		// Without this, Twitch closes the unsubscribed connection after
		// 10 seconds and every reconnect fails the same way, forever.
		if (status == 401 && !isRetry) {
			plog(LOG_WARNING,
			     "ChatListener: subscription got 401 -- refreshing "
			     "token and retrying");
			m_auth->refreshToken([this, sessionId](bool ok) {
				if (!ok) {
					emit error("Twitch login expired -- click "
					           "Disconnect, then Connect Twitch "
					           "Account");
					return;
				}
				// Only retry if this is still the live session; if we
				// reconnected meanwhile, that session subscribes itself.
				if (sessionId == m_sessionId)
					doSubscribe(sessionId, true);
			});
			return;
		}

		if (status == 202) {
			m_reconnectAttempts = 0;
			plog(LOG_INFO,
			     "ChatListener: channel.chat.message subscription active");
			emit subscriptionActive();
		} else {
			plog(LOG_ERROR,
			     "ChatListener: subscription failed HTTP %d: %s",
			     status, respBody.constData());
			emit error(
				QString("EventSub subscription failed HTTP %1")
				.arg(status));
		}
	});
}
