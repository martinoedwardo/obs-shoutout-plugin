#pragma once

#include <QObject>
#include <QSslSocket>
#include <QTimer>
#include <QString>
#include <QByteArray>
#include <QJsonObject>

class TwitchAuth;
class TwitchApi;

class ChatListener : public QObject {
	Q_OBJECT

public:
	explicit ChatListener(TwitchAuth *auth,
	                      TwitchApi  *api,
	                      QObject    *parent = nullptr);
	~ChatListener();

	void connect();
	void disconnect();
	bool isConnected() const;

signals:
	void shoutoutCommand(const QString &username);
	// A viewer who is not the broadcaster or a moderator typed !bso
	void commandIgnored(const QString &chatterLogin);
	void connected();
	void disconnected();
	void subscriptionActive();
	void error(const QString &message);

private slots:
	void onEncrypted();
	void onDisconnected();
	void onReadyRead();
	void onSocketError(QAbstractSocket::SocketError err);
	void onReconnectTimer();
	void onKeepaliveTimer();

private:
	void sendWebSocketUpgrade();
	void sendWsPing();
	void parseFrames();
	void handleFrame(const QByteArray &payload, int opcode);
	void handleJsonMessage(const QByteArray &payload);
	bool isBroadcasterOrModerator(const QJsonObject &event) const;
	void subscribe(const QString &sessionId);
	void deleteExistingSubscriptions(const QString &sessionId);
	void doSubscribe(const QString &sessionId, bool isRetry = false);
	void scheduleReconnect();

	TwitchAuth *m_auth;
	TwitchApi  *m_api;
	QSslSocket *m_socket;
	QTimer     *m_reconnectTimer;
	QTimer     *m_keepaliveTimer;

	QString    m_sessionId;
	QByteArray m_rxBuffer;
	bool       m_wsHandshakeComplete;
	bool       m_intentionalDisconnect;
	int        m_reconnectAttempts;

	static const QString WS_HOST;
	static const quint16 WS_PORT;
	static const QString WS_PATH;
};
