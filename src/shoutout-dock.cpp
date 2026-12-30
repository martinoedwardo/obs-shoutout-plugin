#include "shoutout-dock.hpp"
#include "twitch-auth.hpp"
#include "twitch-api.hpp"
#include "queue-manager.hpp"
#include "chat-listener.hpp"
#include "plugin-support.h"

#include <obs-module.h>
#include <obs-frontend-api.h>

#include <QDateTime>
#include <QScrollBar>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

// ---------------------------------------------------------------------------
// OBS registration
// ---------------------------------------------------------------------------
void ShoutoutDock::Register()
{
	// Called from obs_module_load on the main thread
	auto *dock = new ShoutoutDock();

	obs_frontend_add_dock_by_id(
		"ShoutoutManagerDock",
		"Shoutout Manager",
		dock);

	plog(LOG_INFO, "ShoutoutDock registered with OBS");
}

// ---------------------------------------------------------------------------
ShoutoutDock::ShoutoutDock(QWidget *parent)
	: QWidget(parent)
	, m_auth(new TwitchAuth(this))
	, m_api(new TwitchApi(m_auth, this))
	, m_queue(new QueueManager(m_auth, m_api, this))
	, m_chat(new ChatListener(m_auth, m_api, this))
{
	// OBS provides the dock frame and its title bar; this widget is just
	// the contents. Do not set a window title here or it renders twice.
	setObjectName("ShoutoutManagerDock");
	setMinimumWidth(300);

	buildUi();
	loadCredentials();

	// Wire up auth signals
	QObject::connect(m_auth, &TwitchAuth::authSuccess,
	                 this, &ShoutoutDock::onAuthSuccess);
	QObject::connect(m_auth, &TwitchAuth::authFailed,
	                 this, &ShoutoutDock::onAuthFailed);
	QObject::connect(m_auth, &TwitchAuth::loggedOut,
	                 this, &ShoutoutDock::onLoggedOut);
	QObject::connect(m_auth, &TwitchAuth::tokenRefreshed, this, [this]() {
		log("Token refreshed automatically");
	});
	QObject::connect(m_auth, &TwitchAuth::tokenRefreshFailed, this, [this]() {
		log("[!] Token refresh failed -- please reconnect");
		updateAuthUi(false, "Token expired -- please reconnect");
	});

	// Wire up queue signals
	QObject::connect(m_queue, &QueueManager::queueChanged,
	                 this, &ShoutoutDock::onQueueChanged);
	QObject::connect(m_queue, &QueueManager::shoutoutSent,
	                 this, &ShoutoutDock::onShoutoutSent);
	QObject::connect(m_queue, &QueueManager::shoutoutSkipped,
	                 this, &ShoutoutDock::onShoutoutSkipped);
	QObject::connect(m_queue, &QueueManager::errorOccurred,
	                 this, &ShoutoutDock::onErrorOccurred);

	// Wire up chat signals
	QObject::connect(m_chat, &ChatListener::connected,
	                 this, &ShoutoutDock::onChatConnected);
	QObject::connect(m_chat, &ChatListener::disconnected,
	                 this, &ShoutoutDock::onChatDisconnected);
	QObject::connect(m_chat, &ChatListener::shoutoutCommand,
	                 this, &ShoutoutDock::onShoutoutCommand);
	QObject::connect(m_chat, &ChatListener::commandIgnored,
	                 this, [this](const QString &chatter) {
		log(QString("Ignored !bso from %1 -- only you and your "
		            "moderators can use it").arg(chatter));
	});
	QObject::connect(m_chat, &ChatListener::subscriptionActive,
	                 this, [this]() {
		log("[ok] Listening for !bso commands in chat");
	});
	QObject::connect(m_chat, &ChatListener::error,
	                 this, [this](const QString &msg) {
		log("[!] Chat error: " + msg);
	});

	// Try loading saved tokens
	// Hand the saved credentials to TwitchAuth before it validates any
	// stored session -- the Client-Id header is required for that call.
	m_auth->setCredentials(m_clientIdEdit->text(),
	                       m_clientSecretEdit->text());

	m_auth->loadTokens();
}

ShoutoutDock::~ShoutoutDock()
{
	m_chat->disconnect();
}

// ---------------------------------------------------------------------------
// UI construction
// ---------------------------------------------------------------------------
void ShoutoutDock::buildUi()
{
	QWidget *container = this;

	QVBoxLayout *mainLayout = new QVBoxLayout(container);
	mainLayout->setContentsMargins(8, 8, 8, 8);
	mainLayout->setSpacing(6);

	// --- Credentials group ---
	QGroupBox *credGroup = new QGroupBox("Twitch Application", container);
	QVBoxLayout *credLayout = new QVBoxLayout(credGroup);

	credLayout->addWidget(new QLabel("Client ID:"));
	m_clientIdEdit = new QLineEdit(credGroup);
	m_clientIdEdit->setPlaceholderText("Paste your Twitch Client ID here");
	credLayout->addWidget(m_clientIdEdit);

	credLayout->addWidget(new QLabel("Client Secret:"));
	m_clientSecretEdit = new QLineEdit(credGroup);
	m_clientSecretEdit->setPlaceholderText("Paste your Twitch Client Secret here");
	m_clientSecretEdit->setEchoMode(QLineEdit::Password);
	credLayout->addWidget(m_clientSecretEdit);

	mainLayout->addWidget(credGroup);

	// --- Auth status ---
	m_statusLabel = new QLabel("Not connected.", container);
	m_statusLabel->setWordWrap(true);
	m_statusLabel->setStyleSheet("color: #aaaaaa; font-style: italic;");
	mainLayout->addWidget(m_statusLabel);

	// --- Connect button ---
	m_connectBtn = new QPushButton("Connect Twitch Account", container);
	m_connectBtn->setStyleSheet(
		"QPushButton { background-color: #6441a5; color: white; "
		"border-radius: 4px; padding: 6px; font-weight: bold; }"
		"QPushButton:hover { background-color: #7d5bbe; }"
		"QPushButton:disabled { background-color: #444; color: #888; }");
	mainLayout->addWidget(m_connectBtn);

	QObject::connect(m_connectBtn, &QPushButton::clicked,
	                 this, &ShoutoutDock::onConnectClicked);

	// --- Queue group ---
	QGroupBox *queueGroup = new QGroupBox("Shoutout Queue", container);
	QVBoxLayout *queueLayout = new QVBoxLayout(queueGroup);

	m_queueList = new QListWidget(queueGroup);
	m_queueList->setMaximumHeight(120);
	queueLayout->addWidget(m_queueList);

	// Button row for queue actions
	QHBoxLayout *queueBtnLayout = new QHBoxLayout();

	m_removeSelectedBtn = new QPushButton("Remove Selected", queueGroup);
	m_removeSelectedBtn->setToolTip("Remove the highlighted user from the queue");
	queueBtnLayout->addWidget(m_removeSelectedBtn);
	QObject::connect(m_removeSelectedBtn, &QPushButton::clicked,
	                 this, &ShoutoutDock::onRemoveSelectedClicked);

	m_clearQueueBtn = new QPushButton("Clear All", queueGroup);
	m_clearQueueBtn->setToolTip("Remove all users from the queue");
	queueBtnLayout->addWidget(m_clearQueueBtn);
	QObject::connect(m_clearQueueBtn, &QPushButton::clicked,
	                 this, &ShoutoutDock::onClearQueueClicked);

	queueLayout->addLayout(queueBtnLayout);

	mainLayout->addWidget(queueGroup);

	// --- Activity log ---
	QGroupBox *logGroup = new QGroupBox("Activity Log", container);
	QVBoxLayout *logLayout = new QVBoxLayout(logGroup);

	m_logEdit = new QTextEdit(logGroup);
	m_logEdit->setReadOnly(true);
	m_logEdit->setMaximumHeight(150);
	m_logEdit->setStyleSheet(
		"QTextEdit { background-color: #1a1a1a; color: #cccccc; "
		"font-family: monospace; font-size: 11px; }");
	logLayout->addWidget(m_logEdit);

	mainLayout->addWidget(logGroup);
	mainLayout->addStretch();

	updateAuthUi(false, "Not connected. Enter credentials and sign in.");
}

// ---------------------------------------------------------------------------
// Credential persistence
//
// Stored in the plugin's own config folder rather than OBS's global config.
// obs_module_get_config_path() has been stable across every OBS 28-32 release,
// whereas obs_frontend_get_global_config() is deprecated and scheduled for
// removal. Keeping our own file means OBS upgrades cannot break this.
//   %APPDATA%\obs-studio\plugin_config\obs-shoutout-manager\settings.json
// ---------------------------------------------------------------------------
QString ShoutoutDock::settingsFilePath() const
{
	char *p = obs_module_get_config_path(obs_current_module(),
	                                     "settings.json");
	QString path = QString::fromUtf8(p);
	bfree(p);
	return path;
}

void ShoutoutDock::saveCredentials()
{
	QJsonObject obj;
	obj["client_id"]     = m_clientIdEdit->text().trimmed();
	obj["client_secret"] = m_clientSecretEdit->text().trimmed();

	QString path = settingsFilePath();
	QDir().mkpath(QFileInfo(path).absolutePath());

	QFile f(path);
	if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		f.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
		f.write(QJsonDocument(obj).toJson());
		plog(LOG_INFO, "Credentials saved to %s",
		     path.toUtf8().constData());
	} else {
		plog(LOG_WARNING, "Could not write settings file: %s",
		     path.toUtf8().constData());
	}
}

void ShoutoutDock::loadCredentials()
{
	QFile f(settingsFilePath());
	if (!f.open(QIODevice::ReadOnly)) {
		plog(LOG_INFO, "No saved credentials found yet");
		return;
	}

	QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
	m_clientIdEdit->setText(obj["client_id"].toString());
	m_clientSecretEdit->setText(obj["client_secret"].toString());
	plog(LOG_INFO, "Credentials loaded from settings file");
}

// ---------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------
void ShoutoutDock::onConnectClicked()
{
	if (m_auth->isAuthenticated()) {
		// Already connected -- disconnect
		m_chat->disconnect();
		m_auth->logout();
		return;
	}

	QString clientId     = m_clientIdEdit->text().trimmed();
	QString clientSecret = m_clientSecretEdit->text().trimmed();

	if (clientId.isEmpty() || clientSecret.isEmpty()) {
		log("[!] Enter Client ID and Client Secret first");
		return;
	}

	saveCredentials();
	m_auth->setCredentials(clientId, clientSecret);
	log("Opening browser for Twitch authentication...");
	updateAuthUi(false, "Authenticating...");
	m_connectBtn->setEnabled(false);

	m_auth->startAuthFlow();
}

void ShoutoutDock::onClearQueueClicked()
{
	m_queue->clearQueue();
	log("Queue cleared");
}

void ShoutoutDock::onRemoveSelectedClicked()
{
	QListWidgetItem *item = m_queueList->currentItem();
	if (!item) {
		log("No user selected -- click a name in the queue first");
		return;
	}
	QString username = item->text();
	// Strip cooldown suffix if present (e.g. "username (on cooldown)")
	int parenIdx = username.indexOf(' ');
	if (parenIdx > 0)
		username = username.left(parenIdx);

	if (m_queue->removeUser(username))
		log(QString("Removed %1 from queue").arg(username));
	else
		log(QString("Could not find %1 in queue").arg(username));
}

void ShoutoutDock::onAuthSuccess(const QString &login,
                                  const QString &userId)
{
	Q_UNUSED(userId)
	plog(LOG_INFO, "ShoutoutDock: auth success for %s",
	     login.toUtf8().constData());

	updateAuthUi(true,
	             QString("Connected as %1").arg(login));
	log(QString("[ok] Connected as %1").arg(login));

	// Start listening for !bso in chat
	m_chat->connect();
}

void ShoutoutDock::onAuthFailed(const QString &reason)
{
	plog(LOG_ERROR, "ShoutoutDock: auth failed: %s",
	     reason.toUtf8().constData());

	updateAuthUi(false, "Auth failed: " + reason);
	log("? Auth failed: " + reason);
	m_connectBtn->setEnabled(true);
}

void ShoutoutDock::onLoggedOut()
{
	m_chat->disconnect();
	updateAuthUi(false, "Disconnected.");
	log("Disconnected from Twitch");
}

void ShoutoutDock::onQueueChanged(const QStringList &queue)
{
	// Remember selection
	QString selected;
	if (m_queueList->currentItem())
		selected = m_queueList->currentItem()->text().split(' ').first();

	m_queueList->clear();
	for (const QString &name : queue) {
		m_queueList->addItem(name);
	}

	// Restore selection
	if (!selected.isEmpty()) {
		for (int i = 0; i < m_queueList->count(); i++) {
			if (m_queueList->item(i)->text().startsWith(
			        selected, Qt::CaseInsensitive)) {
				m_queueList->setCurrentRow(i);
				break;
			}
		}
	}

	// Enable/disable Remove Selected based on whether list has items
	m_removeSelectedBtn->setEnabled(m_queueList->count() > 0);
}

void ShoutoutDock::onShoutoutSent(const QString &username)
{
	log(QString("[ok] Shoutout sent to @%1").arg(username));
}

void ShoutoutDock::onShoutoutSkipped(const QString &username,
                                      const QString &reason)
{
	log(QString("? Skipped %1: %2").arg(username, reason));
}

void ShoutoutDock::onErrorOccurred(const QString &message)
{
	log("? " + message);
}

void ShoutoutDock::onChatConnected()
{
	log("Chat EventSub connected -- waiting for subscription...");
}

void ShoutoutDock::onChatDisconnected()
{
	log("Chat EventSub disconnected -- reconnecting...");
}

void ShoutoutDock::onShoutoutCommand(const QString &username)
{
	bool added = m_queue->enqueue(username);
	if (added) {
		log(QString("Queued: %1").arg(username));
	} else {
		log(QString("%1 is already in the queue").arg(username));
	}
}

// ---------------------------------------------------------------------------
void ShoutoutDock::updateAuthUi(bool authenticated,
                                 const QString &statusText)
{
	m_statusLabel->setText(statusText);
	m_statusLabel->setStyleSheet(
		authenticated
		? "color: #4caf50; font-weight: bold;"
		: "color: #aaaaaa; font-style: italic;");

	m_connectBtn->setText(
		authenticated ? "Disconnect" : "Connect Twitch Account");
	m_connectBtn->setEnabled(true);

	m_clientIdEdit->setEnabled(!authenticated);
	m_clientSecretEdit->setEnabled(!authenticated);
}

void ShoutoutDock::log(const QString &message)
{
	QString ts = QDateTime::currentDateTime()
	             .toString("hh:mm:ss");
	QString line = QString("[%1] %2").arg(ts, message);

	m_logEdit->append(line);

	// Keep log to last 50 lines
	QStringList lines = m_logEdit->toPlainText().split('\n');
	if (lines.size() > 50) {
		lines = lines.mid(lines.size() - 50);
		m_logEdit->setPlainText(lines.join('\n'));
	}

	// Auto-scroll to bottom
	m_logEdit->verticalScrollBar()->setValue(
		m_logEdit->verticalScrollBar()->maximum());

	// Also write to OBS log
	plog(LOG_INFO, "UI: %s", message.toUtf8().constData());
}
