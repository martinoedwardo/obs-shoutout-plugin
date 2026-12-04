#include "twitch-auth.hpp"
#include "plugin-support.h"

#include <obs-module.h>
#include <util/config-file.h>

#include <QDesktopServices>
#include <QUrl>
#include <QUrlQuery>
#include <QTcpSocket>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QSslSocket>
#include <QSslError>
#include <QRegularExpression>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

// ---------------------------------------------------------------------------
// Twitch application credentials
// These match your app registration at dev.twitch.tv
// ---------------------------------------------------------------------------
// Client ID and secret are entered in the dock UI and passed in via
// setCredentials(). Nothing is hardcoded, so the same DLL works for
// any Twitch application without recompiling.
static const int     CALLBACK_PORT = 21334;
static const QString REDIRECT_URI  = "http://localhost:21334/callback";

// Scopes required:
//   moderator:manage:shoutouts  -- fire the /chat/shoutouts API
//   user:read:chat              -- read chat via EventSub
//   user:write:chat             -- send chat messages (confirmation message)
//   user:bot                    -- act as a bot user in chat
static const QString SCOPES =
	"moderator:manage:shoutouts user:read:chat user:write:chat user:bot";

// ---------------------------------------------------------------------------
TwitchAuth::TwitchAuth(QObject *parent)
	: QObject(parent)
	, m_nam(new QNetworkAccessManager(this))
	, m_server(new QTcpServer(this))
	, m_refreshTimer(new QTimer(this))
	, m_validateTimer(new QTimer(this))
{
	connect(m_server, &QTcpServer::newConnection,
	        this, &TwitchAuth::onCallbackConnection);

	m_refreshTimer->setSingleShot(true);
	connect(m_refreshTimer, &QTimer::timeout, this, [this]() {
		plog(LOG_INFO, "Access token expires soon -- refreshing early");
		refreshToken(nullptr);
	});

	m_validateTimer->setInterval(60 * 60 * 1000); // hourly
	connect(m_validateTimer, &QTimer::timeout,
	        this, &TwitchAuth::validateToken);
}

TwitchAuth::~TwitchAuth()
{
	if (m_server->isListening())
		m_server->close();
}

// ---------------------------------------------------------------------------
bool TwitchAuth::isAuthenticated() const
{
	return !m_accessToken.isEmpty();
}

QString TwitchAuth::accessToken() const
{
	return m_accessToken;
}

QString TwitchAuth::broadcasterId() const
{
	return m_broadcasterId;
}

QString TwitchAuth::broadcasterLogin() const
{
	return m_broadcasterLogin;
}

QString TwitchAuth::clientId() const
{
	return m_clientId;
}

bool TwitchAuth::hasCredentials() const
{
	return !m_clientId.isEmpty() && !m_clientSecret.isEmpty();
}

void TwitchAuth::setCredentials(const QString &clientId,
                                const QString &clientSecret)
{
	m_clientId     = clientId.trimmed();
	m_clientSecret = clientSecret.trimmed();
	plog(LOG_INFO, "Credentials set (client id length %d, secret length %d)",
	     (int)m_clientId.length(), (int)m_clientSecret.length());
}

// ---------------------------------------------------------------------------
// Token persistence
// ---------------------------------------------------------------------------
QString TwitchAuth::tokenFilePath() const
{
	// Store alongside OBS config
	char *configPath = obs_module_get_config_path(
		obs_current_module(), "tokens.json");
	QString path = QString::fromUtf8(configPath);
	bfree(configPath);
	return path;
}

void TwitchAuth::saveTokens()
{
	QJsonObject obj;
	obj["access_token"]  = m_accessToken;
	obj["refresh_token"] = m_refreshToken;
	obj["broadcaster_id"]    = m_broadcasterId;
	obj["broadcaster_login"] = m_broadcasterLogin;

	QString path = tokenFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QFile f(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.write(QJsonDocument(obj).toJson());
		plog(LOG_INFO, "Tokens saved to %s",
		     path.toUtf8().constData());
	} else {
		plog(LOG_WARNING, "Failed to save tokens to %s",
		     path.toUtf8().constData());
	}
}

void TwitchAuth::deleteTokens()
{
	m_refreshTimer->stop();
	m_validateTimer->stop();
	QFile::remove(tokenFilePath());
	m_accessToken      = "";
	m_refreshToken     = "";
	m_broadcasterId    = "";
	m_broadcasterLogin = "";
}

void TwitchAuth::loadTokens()
{
	QString path = tokenFilePath();
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) {
		plog(LOG_INFO, "No saved tokens found at %s",
		     path.toUtf8().constData());
		return;
	}

	QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
	m_accessToken      = obj["access_token"].toString();
	m_refreshToken     = obj["refresh_token"].toString();
	m_broadcasterId    = obj["broadcaster_id"].toString();
	m_broadcasterLogin = obj["broadcaster_login"].toString();

	if (m_accessToken.isEmpty()) {
		plog(LOG_WARNING, "Saved token file is empty or malformed");
		return;
	}

	plog(LOG_INFO, "Loaded saved tokens for user: %s (id: %s)",
	     m_broadcasterLogin.toUtf8().constData(),
	     m_broadcasterId.toUtf8().constData());

	if (!hasCredentials()) {
		plog(LOG_WARNING,
		     "Tokens loaded but no Client ID/Secret set -- "
		     "cannot validate session yet");
		return;
	}

	// Validate by fetching user info -- this also catches expired tokens
	fetchUserInfo();
}

// ---------------------------------------------------------------------------
// PKCE helpers
// ---------------------------------------------------------------------------
QString TwitchAuth::generateCodeVerifier()
{
	QByteArray bytes(64, 0);
	for (int i = 0; i < 64; i++)
		bytes[i] = static_cast<char>(
			QRandomGenerator::global()->bounded(256));
	return bytes.toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString TwitchAuth::generateCodeChallenge(const QString &verifier)
{
	QByteArray hash = QCryptographicHash::hash(
		verifier.toUtf8(), QCryptographicHash::Sha256);
	return hash.toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString TwitchAuth::generateState()
{
	QByteArray bytes(16, 0);
	for (int i = 0; i < 16; i++)
		bytes[i] = static_cast<char>(
			QRandomGenerator::global()->bounded(256));
	return bytes.toHex();
}

// ---------------------------------------------------------------------------
// Auth flow
// ---------------------------------------------------------------------------
void TwitchAuth::startAuthFlow()
{
	if (!hasCredentials()) {
		plog(LOG_ERROR,
		     "Client ID / Secret are empty -- enter them in the "
		     "Shoutout Manager dock first");
		emit authFailed("Enter Client ID and Client Secret first");
		return;
	}

	// Stop any previous callback server
	if (m_server->isListening())
		m_server->close();

	if (!m_server->listen(QHostAddress::LocalHost, CALLBACK_PORT)) {
		plog(LOG_ERROR, "Failed to bind callback server on port %d: %s",
		     CALLBACK_PORT,
		     m_server->errorString().toUtf8().constData());
		emit authFailed("Could not start local callback server");
		return;
	}

	m_codeVerifier = generateCodeVerifier();
	m_state        = generateState();
	QString challenge = generateCodeChallenge(m_codeVerifier);

	QUrlQuery q;
	q.addQueryItem("client_id",             m_clientId);
	q.addQueryItem("redirect_uri",          REDIRECT_URI);
	q.addQueryItem("response_type",         "code");
	q.addQueryItem("scope",                 SCOPES);
	q.addQueryItem("state",                 m_state);
	q.addQueryItem("code_challenge",        challenge);
	q.addQueryItem("code_challenge_method", "S256");

	QUrl url("https://id.twitch.tv/oauth2/authorize");
	url.setQuery(q);

	plog(LOG_INFO, "Opening browser for Twitch auth: %s",
	     url.toString().toUtf8().constData());

	openBrowser(url.toString());
}

void TwitchAuth::openBrowser(const QString &url)
{
	QDesktopServices::openUrl(QUrl(url));
}

void TwitchAuth::logout()
{
	deleteTokens();
	plog(LOG_INFO, "Logged out -- tokens cleared");
	emit loggedOut();
}

// ---------------------------------------------------------------------------
// Local HTTP callback server
// ---------------------------------------------------------------------------
void TwitchAuth::onCallbackConnection()
{
	QTcpSocket *socket = m_server->nextPendingConnection();
	if (!socket)
		return;

	// Read the HTTP request
	socket->waitForReadyRead(3000);
	QString request = QString::fromUtf8(socket->readAll());

	// Parse first line: GET /callback?code=...&state=... HTTP/1.1
	QString firstLine = request.split('\n').value(0).trimmed();
	plog(LOG_INFO, "Raw callback first line: %s",
	     firstLine.toUtf8().constData());
	plog(LOG_DEBUG, "Callback received: %s",
	     firstLine.toUtf8().constData());

	QString responseHtml;

	// Extract query string
	QRegularExpression rx("GET /callback\\?([^ ]+) HTTP");
	QRegularExpressionMatch match = rx.match(firstLine);
	if (match.hasMatch()) {
		// Parse query params from the captured query string
		QUrl tempUrl("http://localhost/?" + match.captured(1));
		QUrlQuery params(tempUrl.query());
		plog(LOG_INFO, "Callback query string: %s",
		     match.captured(1).toUtf8().constData());
		plog(LOG_INFO, "Parsed code: %s",
		     params.queryItemValue("code").toUtf8().constData());
		plog(LOG_INFO, "Parsed state: %s",
		     params.queryItemValue("state").toUtf8().constData());

		QString error = params.queryItemValue("error");
		if (!error.isEmpty()) {
			QString desc =
				params.queryItemValue("error_description");
			plog(LOG_WARNING,
			     "Auth denied by user or Twitch: %s -- %s",
			     error.toUtf8().constData(),
			     desc.toUtf8().constData());
			responseHtml =
				"<html><body style='font-family:sans-serif;"
				"text-align:center;padding:60px'>"
				"<h1>&#x274C; Auth Failed</h1>"
				"<p>Error: " + error + "<br/>" + desc +
				"</p><p>You can close this tab.</p>"
				"</body></html>";
			emit authFailed(error + ": " + desc);
		} else {
			QString code  = params.queryItemValue("code");
			QString state = params.queryItemValue("state");

			if (state != m_state) {
				plog(LOG_ERROR,
				     "State mismatch! Expected %s got %s -- "
				     "possible CSRF",
				     m_state.toUtf8().constData(),
				     state.toUtf8().constData());
				responseHtml =
					"<html><body style='font-family:sans-serif;"
					"text-align:center;padding:60px'>"
					"<h1>&#x274C; Security Error</h1>"
					"<p>State mismatch. Please try again.</p>"
					"</body></html>";
				emit authFailed("State mismatch");
			} else {
				responseHtml =
					"<html><body style='font-family:sans-serif;"
					"text-align:center;padding:60px'>"
					"<h1>&#x2705; Authorised!</h1>"
					"<p>You can close this tab and return to OBS.</p>"
					"</body></html>";
				exchangeCode(code);
			}
		}
	} else {
		responseHtml =
			"<html><body><h1>Bad Request</h1></body></html>";
		plog(LOG_WARNING, "Callback: could not parse request line");
	}

	// Send HTTP response
	QByteArray body = responseHtml.toUtf8();
	QString response =
		QString("HTTP/1.1 200 OK\r\n"
			"Content-Type: text/html; charset=utf-8\r\n"
			"Content-Length: %1\r\n"
			"Connection: close\r\n\r\n")
		.arg(body.size());
	socket->write(response.toUtf8());
	socket->write(body);
	socket->flush();
	socket->disconnectFromHost();

	m_server->close();
}

// ---------------------------------------------------------------------------
// Token exchange
// ---------------------------------------------------------------------------
void TwitchAuth::exchangeCode(const QString &code)
{
	plog(LOG_INFO, "Exchanging auth code for tokens...");

	// Log SSL backend being used
	plog(LOG_INFO, "SSL library: %s",
	     QSslSocket::sslLibraryVersionString().toUtf8().constData());
	plog(LOG_INFO, "SSL supported: %s",
	     QSslSocket::supportsSsl() ? "yes" : "no");

	// Build body manually to ensure correct encoding
	// QUrlQuery::toString can over-encode values; use QUrl::toPercentEncoding instead
	QByteArray body;
	body += "client_id="     + QUrl::toPercentEncoding(m_clientId);
	body += "&client_secret=" + QUrl::toPercentEncoding(m_clientSecret);
	body += "&code="          + QUrl::toPercentEncoding(code);
	body += "&grant_type=authorization_code";
	body += "&redirect_uri="  + QUrl::toPercentEncoding(REDIRECT_URI);
	body += "&code_verifier=" + QUrl::toPercentEncoding(m_codeVerifier);

	plog(LOG_INFO, "Token exchange body: %s", body.constData());

	QNetworkRequest req(QUrl("https://id.twitch.tv/oauth2/token"));
	req.setHeader(QNetworkRequest::ContentTypeHeader,
	              "application/x-www-form-urlencoded");

	// Log any SSL errors rather than silently failing
	QNetworkReply *reply = m_nam->post(req, body);

	connect(reply, QOverload<QNetworkReply::NetworkError>::of(&QNetworkReply::errorOccurred),
	        this, [reply](QNetworkReply::NetworkError err) {
		plog(LOG_ERROR, "Token exchange network error %d: %s",
		     (int)err,
		     reply->errorString().toUtf8().constData());
	});

	connect(reply, &QNetworkReply::sslErrors,
	        this, [reply](const QList<QSslError> &errors) {
		for (const QSslError &e : errors)
			plog(LOG_ERROR, "Token exchange SSL error: %s",
			     e.errorString().toUtf8().constData());
		// Ignore SSL errors temporarily to diagnose if that is the issue
		reply->ignoreSslErrors();
	});

	connect(reply, &QNetworkReply::finished,
	        this, &TwitchAuth::onTokenExchangeReply);
}

void TwitchAuth::onTokenExchangeReply()
{
	QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
	reply->deleteLater();

	int statusCode = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	QByteArray body = reply->readAll();

	// Log network-level error (separate from HTTP status)
	if (reply->error() != QNetworkReply::NoError) {
		plog(LOG_ERROR,
		     "Token exchange network error %d: %s",
		     (int)reply->error(),
		     reply->errorString().toUtf8().constData());
	}

	plog(LOG_INFO, "Token exchange response: HTTP %d body: %s",
	     statusCode,
	     body.isEmpty() ? "(empty)" : body.constData());

	if (statusCode != 200) {
		plog(LOG_ERROR,
		     "Token exchange failed -- HTTP %d body: %s",
		     statusCode, body.constData());
		emit authFailed(QString("Token exchange HTTP %1").arg(statusCode));
		return;
	}

	QJsonObject obj = QJsonDocument::fromJson(body).object();
	m_accessToken  = obj["access_token"].toString();
	m_refreshToken = obj["refresh_token"].toString();
	scheduleRefresh(obj["expires_in"].toInt());

	if (m_accessToken.isEmpty()) {
		plog(LOG_ERROR, "Token exchange succeeded but no access_token "
		     "in response: %s", body.constData());
		emit authFailed("No access_token in response");
		return;
	}

	plog(LOG_INFO, "Tokens received -- fetching user info...");
	fetchUserInfo();
}

// ---------------------------------------------------------------------------
// User info
// ---------------------------------------------------------------------------
void TwitchAuth::fetchUserInfo()
{
	plog(LOG_INFO, "Fetching broadcaster user info...");

	QNetworkRequest req(QUrl("https://api.twitch.tv/helix/users"));
	req.setRawHeader("Client-Id", m_clientId.toUtf8());
	req.setRawHeader("Authorization",
	                 ("Bearer " + m_accessToken).toUtf8());

	QNetworkReply *reply = m_nam->get(req);
	connect(reply, &QNetworkReply::finished,
	        this, &TwitchAuth::onUserInfoReply);
}

void TwitchAuth::onUserInfoReply()
{
	QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
	reply->deleteLater();

	int statusCode = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	QByteArray body = reply->readAll();

	plog(LOG_INFO, "User info response: HTTP %d", statusCode);

	if (statusCode == 401) {
		plog(LOG_WARNING,
		     "User info returned 401 -- token likely expired, "
		     "attempting refresh...");
		refreshToken([this](bool ok) {
			if (ok)
				fetchUserInfo();
			else
				emit authFailed("Token expired and refresh failed");
		});
		return;
	}

	if (statusCode != 200) {
		plog(LOG_ERROR, "User info failed -- HTTP %d body: %s",
		     statusCode, body.constData());
		emit authFailed(
			QString("User info HTTP %1").arg(statusCode));
		return;
	}

	QJsonArray data =
		QJsonDocument::fromJson(body).object()["data"].toArray();
	if (data.isEmpty()) {
		plog(LOG_ERROR,
		     "User info response has empty data array: %s",
		     body.constData());
		emit authFailed("Empty user data in response");
		return;
	}

	QJsonObject user = data[0].toObject();
	m_broadcasterId    = user["id"].toString();
	m_broadcasterLogin = user["login"].toString();

	plog(LOG_INFO, "Authenticated as %s (id: %s)",
	     m_broadcasterLogin.toUtf8().constData(),
	     m_broadcasterId.toUtf8().constData());

	saveTokens();

	// Twitch requires validation at startup and hourly. This also learns
	// the expiry of a token loaded from disk, so the early refresh is
	// scheduled even when this session never refreshed it itself.
	validateToken();
	m_validateTimer->start();

	emit authSuccess(m_broadcasterLogin, m_broadcasterId);
}

// ---------------------------------------------------------------------------
// Token refresh
// ---------------------------------------------------------------------------
void TwitchAuth::refreshToken(std::function<void(bool)> callback)
{
	if (m_refreshToken.isEmpty()) {
		plog(LOG_WARNING, "Token refresh requested but no refresh "
		     "token stored -- need to re-authenticate");
		if (callback) callback(false);
		return;
	}

	m_refreshCallbacks.append(callback);
	if (m_refreshInFlight) {
		plog(LOG_INFO, "Token refresh already in progress -- waiting for it");
		return;
	}
	m_refreshInFlight = true;

	plog(LOG_INFO, "Refreshing access token...");

	QByteArray body;
	body += "client_id="     + QUrl::toPercentEncoding(m_clientId);
	body += "&client_secret=" + QUrl::toPercentEncoding(m_clientSecret);
	body += "&grant_type=refresh_token";
	body += "&refresh_token=" + QUrl::toPercentEncoding(m_refreshToken);

	QNetworkRequest req(QUrl("https://id.twitch.tv/oauth2/token"));
	req.setHeader(QNetworkRequest::ContentTypeHeader,
	              "application/x-www-form-urlencoded");

	QNetworkReply *reply = m_nam->post(req, body);
	connect(reply, &QNetworkReply::finished,
	        this, &TwitchAuth::onRefreshReply);
}

void TwitchAuth::onRefreshReply()
{
	QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
	reply->deleteLater();

	int statusCode = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	QByteArray body = reply->readAll();

	plog(LOG_INFO, "Token refresh response: HTTP %d", statusCode);


	if (statusCode != 200) {
		plog(LOG_ERROR,
		     "Token refresh failed -- HTTP %d body: %s -- "
		     "user will need to re-authenticate",
		     statusCode, body.constData());
		emit tokenRefreshFailed();
		finishRefresh(false);
		return;
	}

	QJsonObject obj = QJsonDocument::fromJson(body).object();
	m_accessToken  = obj["access_token"].toString();
	m_refreshToken = obj["refresh_token"].toString();
	scheduleRefresh(obj["expires_in"].toInt());

	if (m_accessToken.isEmpty()) {
		plog(LOG_ERROR,
		     "Token refresh response missing access_token: %s",
		     body.constData());
		emit tokenRefreshFailed();
		finishRefresh(false);
		return;
	}

	plog(LOG_INFO, "Token refreshed successfully");
	saveTokens();
	emit tokenRefreshed();
	finishRefresh(true);
}

// ---------------------------------------------------------------------------
// Refresh bookkeeping
// ---------------------------------------------------------------------------
void TwitchAuth::finishRefresh(bool ok)
{
	// Copy first: a callback may start another refresh, which must not see
	// (or clear) this batch of waiters.
	const auto callbacks = m_refreshCallbacks;
	m_refreshCallbacks.clear();
	m_refreshInFlight = false;

	for (const auto &cb : callbacks)
		if (cb)
			cb(ok);
}

void TwitchAuth::scheduleRefresh(int expiresInSecs)
{
	if (expiresInSecs <= 0)
		return;

	// Refresh 5 minutes early, but never sooner than 60s from now
	const int delaySecs = qMax(60, expiresInSecs - 300);
	m_refreshTimer->start(delaySecs * 1000);
	plog(LOG_INFO, "Access token valid for %d min -- will refresh in %d min",
	     expiresInSecs / 60, delaySecs / 60);
}

// ---------------------------------------------------------------------------
// Token validation (https://dev.twitch.tv/docs/authentication/validate-tokens/)
// ---------------------------------------------------------------------------
void TwitchAuth::validateToken()
{
	if (m_accessToken.isEmpty())
		return;

	QNetworkRequest req(QUrl("https://id.twitch.tv/oauth2/validate"));
	req.setRawHeader("Authorization",
	                 ("OAuth " + m_accessToken).toUtf8());

	QNetworkReply *reply = m_nam->get(req);
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		reply->deleteLater();

		const int status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const QByteArray body = reply->readAll();

		if (status == 200) {
			const int expiresIn = QJsonDocument::fromJson(body)
				.object()["expires_in"].toInt();
			plog(LOG_INFO, "Token validated with Twitch");
			scheduleRefresh(expiresIn);
		} else if (status == 401) {
			plog(LOG_WARNING,
			     "Token validation says the token is no longer "
			     "valid -- refreshing");
			refreshToken(nullptr);
		} else {
			// Network trouble etc. Not fatal: the next hourly check,
			// or any API call that gets a 401, will recover.
			plog(LOG_WARNING, "Token validation failed -- HTTP %d",
			     status);
		}
	});
}
