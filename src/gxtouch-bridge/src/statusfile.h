// Connection status for gxtouch-status, written as JSON to /run/gxtouch.
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QTimer>

struct CerboInfo;

class StatusFile : public QObject {
	Q_OBJECT
public:
	StatusFile(const QString &path, const QString &expectedVenus, QObject *parent = nullptr);

	void setCerbo(const CerboInfo &cerbo);
	void setConnection(bool connected, const QString &endpoint, const QString &error);
	// Venus OS version reported by the Cerbo; warns when it differs from the
	// release the bundled gui-v2 was taken from.
	void setVenusVersion(const QString &version);

private:
	void set(const QString &key, const QJsonValue &value);
	void write();

	QString m_path;
	QString m_expectedVenus;
	QString m_warnedVersion;
	QJsonObject m_status;
	QTimer m_writeTimer;
};
