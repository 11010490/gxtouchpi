// Finding the Cerbo GX on the network.
//
// Venus OS announces itself over UPnP/SSDP (simple-upnpd) with a device
// description that includes the VRM portal ID, the Venus OS version and
// whether MQTT on LAN is enabled. When no host is configured the bridge uses
// that; if nothing answers it tries venus.local (mDNS, avahi on Venus OS).
// Without CERBO_PORTAL_ID, once a Cerbo is paired (its TLS certificate is
// pinned) only paired Cerbos are used, so another device claiming to be a GX
// device does not get the password.
#pragma once

#include "config.h"

#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUdpSocket>
#include <QUrl>

#include <optional>

class PinStore;

struct CerboInfo {
	QString host;
	QString portalId;		// empty when only a host name is known
	QString venusVersion;	// from UPnP, if known
	int mqttOnLan = -1;		// 0 off, 1 on, 2 paired devices only, -1 unknown
};

// Parses a Venus OS UPnP device description; nothing if it is not a GX device.
std::optional<CerboInfo> parseDeviceDescription(const QByteArray &xml, const QString &host);

class SsdpDiscovery : public QObject {
	Q_OBJECT
public:
	explicit SsdpDiscovery(QObject *parent = nullptr);

	// One search round: M-SEARCH on every interface, then about three seconds
	// to collect answers and fetch their descriptions.
	void search();

Q_SIGNALS:
	void deviceFound(const CerboInfo &cerbo);
	void searchFinished();

private:
	void readDatagrams();
	void fetchDescription(const QUrl &location);

	QUdpSocket m_socket;
	QNetworkAccessManager m_network;
	QSet<QUrl> m_fetched;
	QTimer m_roundTimer;
};

class CerboLocator : public QObject {
	Q_OBJECT
public:
	CerboLocator(const Config &config, PinStore *pins, QObject *parent = nullptr);

	std::optional<CerboInfo> current() const { return m_current; }
	// The current Cerbo stopped answering; look again (no-op for a configured host).
	void rediscover();

Q_SIGNALS:
	void currentChanged();

private:
	void onDeviceFound(const CerboInfo &cerbo);
	void onSearchFinished();
	void setCurrent(const CerboInfo &cerbo);

	Config m_config;
	PinStore *const m_pins;
	SsdpDiscovery *m_ssdp = nullptr;
	QSet<QString> m_ignored;	// devices warned about as not paired
	std::optional<CerboInfo> m_current;
	bool m_foundBySsdp = false;
	int m_emptyRounds = 0;
	QTimer m_retryTimer;
};
