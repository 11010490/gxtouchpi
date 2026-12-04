// One gui-v2 MQTT connection, relayed to the Cerbo GX.
//
// Packets are passed through unchanged, except:
//  - CONNECT gets the login from gxtouch.txt, or the display's own one once
//    it is paired with the Cerbo (see pairing.h);
//  - W/ and R/ requests for the GX Touch display settings are answered here,
//    and the Cerbo's N/ values for them are replaced by the local ones (see
//    DisplaySettings);
//  - before N/<portal id>/full_publish_completed the local display settings
//    are published, so they are part of every full publish.
// While the Cerbo cannot be reached the client is kept waiting for its
// CONNACK, so gui-v2 continues as soon as the Cerbo answers.
// Once the Cerbo has sent N/<portal id>/heartbeat (Venus OS: every 3 s), a
// missing heartbeat closes the session as if the Cerbo had closed it: a
// Cerbo without power leaves the connection silent, not closed. The
// heartbeat's value (the Cerbo's Unix time) also sets the display's clock.
#pragma once

#include "config.h"
#include "discovery.h"
#include "displaysettings.h"
#include "mqtt.h"
#include "statusfile.h"
#include "upstream.h"

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTcpSocket>
#include <QTimer>

#include <functional>

// Sets the system clock from the Cerbo's heartbeat: the display has no RTC
// and no NTP, the Cerbo is its only time source.
class CerboClock {
public:
	// Sets CLOCK_REALTIME to these Unix seconds; false (with errno) on failure.
	using Setter = std::function<bool(qint64 secs)>;

	explicit CerboClock(Setter setter = setRealtime);
	// N/<portal id>/heartbeat payload, {"value":<Unix time>}: steps the clock
	// when it is more than 2 s off.
	void heartbeat(const QByteArray &payload);

	static bool setRealtime(qint64 secs);

private:
	Setter m_setter;
	bool m_warned = false;
};

class ProxySession : public QObject {
	Q_OBJECT
public:
	ProxySession(QTcpSocket *client, const Config &config, CerboLocator *locator, PinStore *pins,
		DisplaySettings *display, StatusFile *status, CerboClock *clock, QObject *parent = nullptr);

	static constexpr int heartbeatTimeoutMs = 15000;
	void setHeartbeatTimeout(int ms) { m_heartbeatTimer.setInterval(ms); }

Q_SIGNALS:
	void finished();

private:
	enum class State { AwaitConnect, ConnectingUpstream, AwaitConnAck, Relaying, Finished };

	void onClientData();
	void onUpstreamData();
	void connectUpstream();
	void onUpstreamConnected(const Endpoint &endpoint);
	void onUpstreamFailed(const QString &reason);
	void onUpstreamDisconnected();
	void scheduleRetry();
	void finish(const QString &reason);

	void handleConnect(const mqtt::Packet &packet);
	void handleClientPacket(const mqtt::Packet &packet);
	void handleBrokerPacket(const mqtt::Packet &packet);
	bool answerLocally(const mqtt::Publish &publish);
	void acknowledgeLocally(const mqtt::Publish &publish);
	void publishDisplaySettings();
	void publishDisplaySetting(DisplaySettings::Setting setting);
	void learnPortalId(QStringView portalId);
	bool clientSubscribedTo(const QString &topic) const;
	void sendToClient(const mqtt::Packet &packet);
	void sendToBroker(const mqtt::Packet &packet);

	const Config m_config;
	CerboLocator *const m_locator;
	PinStore *const m_pins;
	DisplaySettings *const m_display;
	StatusFile *const m_status;
	CerboClock *const m_clock;
	const quint64 m_id;

	QPointer<QTcpSocket> m_client;
	QPointer<QTcpSocket> m_upstream;
	QPointer<UpstreamConnector> m_connector;
	mqtt::PacketReader m_clientReader;
	mqtt::PacketReader m_upstreamReader;
	State m_state = State::AwaitConnect;
	QByteArray m_connectPacket;
	QList<mqtt::Packet> m_pendingToBroker;
	QStringList m_subscriptions;
	QSet<quint16> m_locallyAnsweredQos2;
	QString m_portalId;
	QString m_endpoint;
	int m_failures = 0;
	bool m_loggedIn = false;	// the Cerbo accepted the login
	QTimer m_retryTimer;
	QTimer m_heartbeatTimer;	// runs once a heartbeat was relayed
};
