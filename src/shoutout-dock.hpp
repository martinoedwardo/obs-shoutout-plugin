#pragma once

#include <QWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QListWidget>
#include <QTextEdit>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <obs-frontend-api.h>

class TwitchAuth;
class TwitchApi;
class QueueManager;
class ChatListener;

// ---------------------------------------------------------------------------
// ShoutoutDock
//
// A plain QWidget, NOT a QDockWidget.
//
// obs_frontend_add_dock_by_id() wraps whatever widget it is given inside an
// OBS-managed dock. Passing a QDockWidget here produces a dock nested inside a
// dock, which renders as two stacked title bars.
//
// Provides:
//   - Client ID / Client Secret input fields
//   - Connect / Disconnect button
//   - Auth status label
//   - Live queue display
//   - Activity log (last 50 entries)
//   - Clear Queue button
// ---------------------------------------------------------------------------
class ShoutoutDock : public QWidget {
	Q_OBJECT

public:
	explicit ShoutoutDock(QWidget *parent = nullptr);
	~ShoutoutDock();

	// Called from obs_module_load to register with OBS
	static void Register();

private slots:
	void onConnectClicked();
	void onClearQueueClicked();
	void onRemoveSelectedClicked();
	void onAuthSuccess(const QString &login, const QString &userId);
	void onAuthFailed(const QString &reason);
	void onLoggedOut();
	void onQueueChanged(const QStringList &queue);
	void onShoutoutSent(const QString &username);
	void onShoutoutSkipped(const QString &username, const QString &reason);
	void onErrorOccurred(const QString &message);
	void onChatConnected();
	void onChatDisconnected();
	void onShoutoutCommand(const QString &username);

private:
	void buildUi();
	void updateAuthUi(bool authenticated, const QString &statusText);
	void log(const QString &message);
	void saveCredentials();
	void loadCredentials();
	QString settingsFilePath() const;

	// UI elements
	QLineEdit   *m_clientIdEdit;
	QLineEdit   *m_clientSecretEdit;
	QPushButton *m_connectBtn;
	QLabel      *m_statusLabel;
	QListWidget *m_queueList;
	QPushButton *m_clearQueueBtn;
	QPushButton *m_removeSelectedBtn;
	QTextEdit   *m_logEdit;

	// Core components
	TwitchAuth    *m_auth;
	TwitchApi     *m_api;
	QueueManager  *m_queue;
	ChatListener  *m_chat;
};
