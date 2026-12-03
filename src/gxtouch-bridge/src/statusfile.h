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
	// gui-v2 is connected to the bridge and waits while the bridge tries to
	// reach the Cerbo: gui-v2 sends nothing then, which is not a freeze.
	// Reported as "waitingForCerbo".
	void setWaitingForCerbo(bool waiting);

	// gui-v2 sent something. Reported as "guiLastActivityUptime" in
	// CLOCK_BOOTTIME seconds (as /proc/uptime, unaffected by clock steps), for
	// a watchdog that restarts a frozen gui-v2 (it talks at least every 30 s).
	// To keep writes rare the file is only updated for it when the value in
	// it is guiActivityIntervalSecs old (other updates include the latest).
	void guiActive();
	static constexpr int guiActivityIntervalSecs = 10;
	void setGuiActivityInterval(int secs) { m_guiActivityInterval = secs; }

private:
	void set(const QString &key, const QJsonValue &value);
	void write();

	QString m_path;
	QString m_expectedVenus;
	QString m_warnedVersion;
	QJsonObject m_status;
	qint64 m_guiActivity = 0;
	int m_guiActivityInterval = guiActivityIntervalSecs;
	QTimer m_writeTimer;
};
