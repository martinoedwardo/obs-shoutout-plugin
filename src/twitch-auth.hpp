#pragma once

#include <QString>
#include <QObject>
#include <QTcpServer>
#include <QNetworkAccessManager>
#include <QJsonObject>
#include <functional>
#include <QList>
#include <QTimer>

// ---------------------------------------------------------------------------
// TwitchAuth
//
// Handles the full OAuth 2.0 Authorization Code + PKCE flow:
//   1. Generate code_verifier / code_challenge
//   2. Open browser -> Twitch authorize URL
//   3. Spin up local HTTP server on port 21334 to catch the redirect
//   4. Exchange auth code for access + refresh tokens
//   5. Persist tokens to OBS config dir
//   6. Auto-refresh when expired
// ---------------------------------------------------------------------------
class TwitchAuth : public QObject {
	Q_OBJECT

public:
	explicit TwitchAuth(QObject *parent = nullptr);
	~TwitchAuth();

	// Call once at startup -- loads saved tokens if present
	void loadTokens();

	// Opens browser and starts local callback server
	void startAuthFlow();

	// Disconnect and clear saved tokens
	void logout();

	// Returns true if we have a non-empty access token
	bool isAuthenticated() const;

	// Access token for API calls -- may be empty if not authed
	QString accessToken() const;

	// Broadcaster user ID (populated after successful auth)
	QString broadcasterId() const;

	// Broadcaster login name
	QString broadcasterLogin() const;

	// Twitch application credentials, supplied from the dock UI.
	// Must be set before startAuthFlow() or loadTokens().
	void setCredentials(const QString &clientId,
	                    const QString &clientSecret);

	// Client ID, so TwitchApi/ChatListener can set the Client-Id header
	QString clientId() const;

	// True once a non-empty client id and secret have been set
	bool hasCredentials() const;

	// Trigger a token refresh; calls callback(true/false) when done
	void refreshToken(std::function<void(bool)> callback);

signals:
	void authSuccess(const QString &login, const QString &userId);
	void authFailed(const QString &reason);
	void tokenRefreshed();
	void tokenRefreshFailed();
	void loggedOut();

private slots:
	void onCallbackConnection();
	void onTokenExchangeReply();
	void onRefreshReply();
	void onUserInfoReply();

private:
	void openBrowser(const QString &url);
	void exchangeCode(const QString &code);
	void fetchUserInfo();
	// GET id.twitch.tv/oauth2/validate. Twitch requires apps to do this at
	// startup and hourly; the reply also tells us when the token expires.
	void validateToken();
	// Refresh a few minutes before the token expires
	void scheduleRefresh(int expiresInSecs);
	// Deliver a refresh result to everyone waiting on it
	void finishRefresh(bool ok);
	void saveTokens();
	void deleteTokens();
	QString tokenFilePath() const;

	// PKCE helpers
	static QString generateCodeVerifier();
	static QString generateCodeChallenge(const QString &verifier);
	static QString generateState();

	QNetworkAccessManager *m_nam;
	QTcpServer            *m_server;

	QString m_clientId;
	QString m_clientSecret;
	QString m_codeVerifier;
	QString m_state;
	QString m_accessToken;
	QString m_refreshToken;
	QString m_broadcasterId;
	QString m_broadcasterLogin;

	// Everyone waiting on the in-flight refresh. Several parts of the plugin
	// can hit an expired token at once; they share one refresh request.
	QList<std::function<void(bool)>> m_refreshCallbacks;
	bool    m_refreshInFlight = false;
	QTimer *m_refreshTimer;   // single-shot, fires shortly before expiry
	QTimer *m_validateTimer;  // hourly validation required by Twitch
};
