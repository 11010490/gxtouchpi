#pragma once

#include <QHostAddress>
#include <QString>

#include <optional>

struct Config {
	enum class Tls { Auto, On, Off };

	// Cerbo GX; an empty host means "discover with SSDP".
	QString cerboHost;
	QString portalId;
	// The login: the security profile password (CERBO_PASSWORD, user
	// "gxtouch"), or the display's own after pairing (cerbo-pairing.conf).
	QString username = QStringLiteral("gxtouch");
	QString password;
	Tls tls = Tls::Auto;
	quint16 port = 0;	// 0: 8883 for TLS, 1883 for plain MQTT
	quint16 webPort = 443;	// the Cerbo's web server, for pairing

	// Where gui-v2 connects.
	QHostAddress listenAddress = QHostAddress(QHostAddress::LocalHost);
	quint16 listenPort = 1883;

	QString stateDir = QStringLiteral("/data/gxtouch");
	QString backlightClassDir = QStringLiteral("/sys/class/backlight");
	QString statusFile = QStringLiteral("/run/gxtouch/status.json");
	// Venus OS release the bundled gui-v2 belongs to (VENUS_RELEASE in
	// /etc/gxtouch/gui-v2.version); empty skips the version check.
	QString expectedVenus;

	// Reads the KEY=VALUE file written by gxtouch-config. Values are taken
	// verbatim (passwords may contain any character).
	bool loadFile(const QString &path, QString *error);
	bool set(const QString &key, const QString &value, QString *error);
};
