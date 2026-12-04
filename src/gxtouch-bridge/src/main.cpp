// gxtouch-bridge: local MQTT endpoint for gui-v2, relayed to the Cerbo GX.
// See session.h for what is changed on the way.

#include "config.h"
#include "discovery.h"
#include "displaysettings.h"
#include "pairing.h"
#include "session.h"
#include "statusfile.h"
#include "upstream.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QTcpServer>

int main(int argc, char *argv[])
{
	QCoreApplication app(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("gxtouch-bridge"));

	QCommandLineParser parser;
	parser.setApplicationDescription(QStringLiteral("MQTT bridge between gui-v2 and a Cerbo GX"));
	parser.addHelpOption();
	const QCommandLineOption configOption(QStringLiteral("config"),
		QStringLiteral("KEY=VALUE settings file (CERBO_HOST, CERBO_PORTAL_ID, CERBO_PASSWORD, "
			"CERBO_MQTT_TLS, CERBO_MQTT_PORT, VENUS_RELEASE); repeatable, later files win."),
		QStringLiteral("file"));
	const QCommandLineOption listenOption(QStringLiteral("listen"),
		QStringLiteral("Local address:port for gui-v2 (default 127.0.0.1:1883)."), QStringLiteral("address:port"));
	const QCommandLineOption stateOption(QStringLiteral("state-dir"),
		QStringLiteral("Persistent state directory (default /data/gxtouch)."), QStringLiteral("dir"));
	const QCommandLineOption backlightOption(QStringLiteral("backlight-dir"),
		QStringLiteral("Backlight class directory (default /sys/class/backlight)."), QStringLiteral("dir"));
	const QCommandLineOption statusOption(QStringLiteral("status-file"),
		QStringLiteral("Status JSON file (default /run/gxtouch/status.json)."), QStringLiteral("file"));
	const QCommandLineOption pairOption(QStringLiteral("pair"),
		QStringLiteral("Pair the display with the Cerbo GX under this device ID (letters and digits), then exit."),
		QStringLiteral("device-id"));
	const QCommandLineOption unpairOption(QStringLiteral("unpair"),
		QStringLiteral("Remove the display's pairing on the Cerbo GX and on the display, then exit."));
	parser.addOptions({ configOption, listenOption, stateOption, backlightOption, statusOption, pairOption, unpairOption });
	parser.process(app);

	Config config;
	for (const QString &file : parser.values(configOption)) {
		QString error;
		if (!config.loadFile(file, &error)) {
			qCritical().noquote() << error;
			return 1;
		}
	}
	if (parser.isSet(listenOption)) {
		const QString value = parser.value(listenOption);
		const qsizetype colon = value.lastIndexOf(u':');
		bool ok = colon > 0;
		const uint port = ok ? value.mid(colon + 1).toUInt(&ok) : 0;
		if (!ok || port > 65535 || !config.listenAddress.setAddress(value.left(colon))) {
			qCritical().noquote() << "invalid --listen" << value;
			return 1;
		}
		config.listenPort = quint16(port);
	}
	if (parser.isSet(stateOption))
		config.stateDir = parser.value(stateOption);
	if (parser.isSet(backlightOption))
		config.backlightClassDir = parser.value(backlightOption);
	if (parser.isSet(statusOption))
		config.statusFile = parser.value(statusOption);
	// Pairing works with the login from gxtouch.txt (see Pairing::managementLogin()).
	if (parser.isSet(pairOption) || parser.isSet(unpairOption)) {
		PinStore pins(config.stateDir + QStringLiteral("/cerbo-tls.json"));
		PinStore webPins(config.stateDir + QStringLiteral("/cerbo-web-tls.json"));
		CerboLocator locator(config, &pins);
		Pairing pairing(config, &locator, &pins, &webPins);
		QObject::connect(&pairing, &Pairing::finished, &app, [&](bool ok, const QString &message) {
			if (ok)
				qInfo().noquote() << message;
			else
				qCritical().noquote() << message;
			app.exit(ok ? 0 : 1);
		});
		QMetaObject::invokeMethod(&pairing, [&] {
			if (parser.isSet(pairOption))
				pairing.pair(parser.value(pairOption));
			else
				pairing.unpair();
		}, Qt::QueuedConnection);
		return app.exec();
	}

	// The display's own login, once paired, replaces the one in gxtouch.txt.
	if (const QString pairing = Pairing::file(config); QFile::exists(pairing)) {
		QString error;
		if (!config.loadFile(pairing, &error)) {
			qCritical().noquote() << error;
			return 1;
		}
	}

	DisplaySettings display(config.backlightClassDir, config.stateDir + QStringLiteral("/display.json"));
	PinStore pins(config.stateDir + QStringLiteral("/cerbo-tls.json"));
	StatusFile status(config.statusFile, config.expectedVenus);
	CerboClock clock;
	CerboLocator locator(config, &pins);
	if (const auto cerbo = locator.current())
		status.setCerbo(*cerbo);
	QObject::connect(&locator, &CerboLocator::currentChanged, &status, [&] {
		if (const auto cerbo = locator.current())
			status.setCerbo(*cerbo);
	});

	QTcpServer server;
	if (!server.listen(config.listenAddress, config.listenPort)) {
		qCritical().noquote() << "cannot listen on" << config.listenAddress.toString() << config.listenPort
			<< ":" << server.errorString();
		return 1;
	}
	QObject::connect(&server, &QTcpServer::newConnection, &app, [&] {
		while (QTcpSocket *client = server.nextPendingConnection()) {
			auto *session = new ProxySession(client, config, &locator, &pins, &display, &status, &clock, &app);
			QObject::connect(session, &ProxySession::finished, session, &QObject::deleteLater);
		}
	});

	qInfo().noquote() << "listening on" << QStringLiteral("%1:%2").arg(config.listenAddress.toString()).arg(server.serverPort())
		<< "- Cerbo GX" << (config.cerboHost.isEmpty() ? QStringLiteral("auto-discovered") : config.cerboHost)
		<< "- gui-v2 built for Venus OS" << (config.expectedVenus.isEmpty() ? QStringLiteral("?") : config.expectedVenus)
		<< (config.username.startsWith(u"token/") ? QStringLiteral("- logging in as paired device %1").arg(config.username)
												 : QString());
	return app.exec();
}
