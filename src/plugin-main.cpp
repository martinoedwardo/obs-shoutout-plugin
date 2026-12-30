#include <obs-module.h>
#include "plugin-support.h"
#include "shoutout-dock.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSslSocket>
#include <QStringList>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-shoutout-manager", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Twitch shoutout queue manager - !bso command";
}

// ---------------------------------------------------------------------------
// Qt TLS backend
//
// Qt loads its TLS implementation as a plugin from <libraryPath>/tls/. OBS
// ships Windows' Schannel backend at obs-plugins/64bit/tls/qschannelbackend.dll,
// which is NOT one of Qt's default library paths. Without this, every HTTPS
// request fails with "No functional TLS backend was found" and the plugin
// cannot reach Twitch at all.
//
// Library paths must be added BEFORE anything calls QSslSocket::supportsSsl(),
// because Qt resolves and caches the active backend on first use.
// ---------------------------------------------------------------------------
static void ensureTlsBackend(void)
{
	const QString appDir = QCoreApplication::applicationDirPath();

	// obs64.exe lives in <obs>/bin/64bit, so the plugin dir is ../../obs-plugins/64bit
	QStringList candidates;
	candidates << QDir::cleanPath(appDir + "/../../obs-plugins/64bit")
	           << QDir::cleanPath(appDir + "/../../obs-plugins/32bit")
	           << appDir;

#ifdef __APPLE__
	// OBS for macOS ships no Qt TLS backend at all, so our bundle carries
	// one in Contents/PlugIns/tls. The binary is in Contents/MacOS.
	const QString binary = QString::fromUtf8(
		obs_get_module_binary_path(obs_current_module()));
	candidates << QDir::cleanPath(QFileInfo(binary).absolutePath() +
	                              "/../PlugIns");
#endif

	const QStringList existing = QCoreApplication::libraryPaths();

	for (const QString &dir : candidates) {
		if (existing.contains(dir))
			continue;
		if (!QDir(dir + "/tls").exists())
			continue;

		QCoreApplication::addLibraryPath(dir);
		plog(LOG_INFO, "Added Qt plugin path for TLS backend: %s",
		     dir.toUtf8().constData());
	}

	if (QSslSocket::supportsSsl()) {
		plog(LOG_INFO, "TLS backend available: %s",
		     QSslSocket::sslLibraryVersionString()
		             .toUtf8().constData());
	} else {
		plog(LOG_ERROR,
		     "No Qt TLS backend found -- HTTPS requests to Twitch "
		     "will fail. Expected a backend (qschannelbackend.dll, or "
		     "libqsecuretransportbackend.dylib on macOS) in a 'tls' "
		     "folder under one of Qt's library paths.");
		for (const QString &p : QCoreApplication::libraryPaths())
			plog(LOG_ERROR, "  searched: %s",
			     p.toUtf8().constData());
	}
}

bool obs_module_load(void)
{
	plog(LOG_INFO, "Loading plugin v%s", PLUGIN_VERSION);
	ensureTlsBackend();
	ShoutoutDock::Register();
	plog(LOG_INFO, "Plugin loaded successfully");
	return true;
}

void obs_module_unload(void)
{
	plog(LOG_INFO, "Plugin unloaded");
}
