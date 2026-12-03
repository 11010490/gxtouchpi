#include "config.h"

#include <QFile>

bool Config::loadFile(const QString &path, QString *error)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly)) {
		*error = QStringLiteral("%1: %2").arg(path, file.errorString());
		return false;
	}
	int lineNumber = 0;
	while (!file.atEnd()) {
		++lineNumber;
		QString line = QString::fromUtf8(file.readLine());
		if (line.endsWith(u'\n'))
			line.chop(1);
		if (line.endsWith(u'\r'))
			line.chop(1);
		if (line.trimmed().isEmpty() || line.trimmed().startsWith(u'#'))
			continue;
		const qsizetype eq = line.indexOf(u'=');
		if (eq < 0) {
			*error = QStringLiteral("%1:%2: expected KEY=VALUE").arg(path).arg(lineNumber);
			return false;
		}
		if (!set(line.left(eq).trimmed(), line.mid(eq + 1), error)) {
			*error = QStringLiteral("%1:%2: %3").arg(path).arg(lineNumber).arg(*error);
			return false;
		}
	}
	return true;
}

bool Config::set(const QString &key, const QString &value, QString *error)
{
	if (key == u"CERBO_HOST") {
		cerboHost = value.trimmed();
	} else if (key == u"CERBO_PORTAL_ID") {
		portalId = value.trimmed();
	} else if (key == u"CERBO_PASSWORD") {
		password = value;
	} else if (key == u"CERBO_MQTT_USER") {
		if (!value.isEmpty())
			username = value;
	} else if (key == u"CERBO_MQTT_TLS") {
		const QString v = value.trimmed().toLower();
		if (v == u"auto" || v.isEmpty())
			tls = Tls::Auto;
		else if (v == u"on")
			tls = Tls::On;
		else if (v == u"off")
			tls = Tls::Off;
		else {
			*error = QStringLiteral("CERBO_MQTT_TLS must be auto, on or off");
			return false;
		}
	} else if (key == u"CERBO_MQTT_PORT") {
		if (value.trimmed().isEmpty()) {
			port = 0;
		} else {
			bool ok = false;
			const uint p = value.trimmed().toUInt(&ok);
			if (!ok || p == 0 || p > 65535) {
				*error = QStringLiteral("CERBO_MQTT_PORT is not a port number");
				return false;
			}
			port = quint16(p);
		}
	} else if (key == u"VENUS_RELEASE") {
		expectedVenus = value.trimmed();
	}
	// Unknown keys are ignored so older bridges accept newer config files.
	return true;
}
