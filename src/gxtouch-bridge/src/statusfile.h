// Connection status for gxtouch-status, written as JSON to /run/gxtouch.
//
// Every local MQTT connection (gui-v2, or a second client) is a session of
// its own. The status is "connected" while any session is connected to the
// Cerbo, and "waitingForCerbo" while any session waits for it: a second
// client closing does not make the display look offline.
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

struct CerboInfo;

class StatusFile : public QObject {
	Q_OBJECT
public:
	StatusFile(const QString &path, const QString &expectedVenus, QObject *parent = nullptr);

	void setCerbo(const CerboInfo &cerbo);
	// A session's connection to the Cerbo. The error is shown while no session
	// is connected.
	void setConnection(quint64 session, bool connected, const QString &endpoint, const QString &error);
	// Venus OS version reported by the Cerbo; warns when it differs from the
	// release the bundled gui-v2 was taken from.
	void setVenusVersion(const QString &version);
	// gui-v2 is connected to the bridge and waits while the bridge tries to
	// reach the Cerbo: gui-v2 sends nothing then, which is not a freeze.
	// Reported as "waitingForCerbo".
	void setWaitingForCerbo(quint64 session, bool waiting);
	// The session is gone (also ends its waiting and connection).
	void sessionEnded(quint64 session);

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
	void updateConnection();
	void write();

	QString m_path;
	QString m_expectedVenus;
	QString m_warnedVersion;
	QJsonObject m_status;
	QHash<quint64, QString> m_connected;	// session -> endpoint
	QSet<quint64> m_waiting;
	QString m_lastEndpoint;
	QString m_lastError;
	qint64 m_guiActivity = 0;
	int m_guiActivityInterval = guiActivityIntervalSecs;
	QTimer m_writeTimer;
};
