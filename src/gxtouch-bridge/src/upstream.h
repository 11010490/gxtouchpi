// Connecting to the Cerbo's MQTT broker (FlashMQ with dbus-flashmq).
//
// Venus OS listens on 8883 (TLS, self-signed certificate created on the
// device) and 1883 (plain). The certificate cannot be verified against a CA,
// so it is pinned on first use: a later connection with a different
// certificate for the same Cerbo is refused instead of sending the security
// profile password to it. Once a Cerbo is pinned the password is only sent
// over TLS to a pinned certificate (see endpointsFor() and PinStore::check()).
#pragma once

#include "config.h"
#include "discovery.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QTcpSocket>
#include <QTimer>

struct Endpoint {
	QString host;
	quint16 port = 0;
	bool tls = false;

	QString toString() const;
};
Q_DECLARE_METATYPE(Endpoint)

// Endpoints to try in order for the configured TLS mode. In "auto" mode plain
// MQTT is only tried when nothing listens on the TLS port, and never for a
// Cerbo with a pinned certificate (PinStore::hasPin()): that one has TLS, so
// a closed TLS port is an outage or an attack, not a reason to send the
// password in clear.
QList<Endpoint> endpointsFor(const CerboInfo &cerbo, const Config &config, bool pinned);

class PinStore {
public:
	enum class Result { Pinned, Matched, Mismatch };

	explicit PinStore(const QString &file);

	QString file() const { return m_file; }
	// What the pins are stored under: portal IDs, or host names of Cerbos
	// pinned before they were identified.
	QStringList keys() const;
	// Whether connecting to this Cerbo has to use TLS with a pinned
	// certificate: it has a pin, or (empty portal ID: not identified yet,
	// e.g. venus.local) any Cerbo has one.
	bool hasPin(const QString &portalId) const;
	// Compares the certificate digest with the stored one for this Cerbo, or
	// stores it if there is none yet. With an empty portal ID the certificate
	// has to match one of the pins; it is only pinned (under the host name)
	// when there are none at all.
	Result check(const QString &portalId, const QString &host, const QByteArray &sha256);

private:
	QString m_file;
};

class UpstreamConnector : public QObject {
	Q_OBJECT
public:
	// An empty portal ID means the Cerbo is not identified yet (see PinStore::check()).
	UpstreamConnector(const QList<Endpoint> &endpoints, const QString &portalId, PinStore *pins,
		QObject *parent = nullptr);

	void start();
	// The connected socket, after connected(); the caller takes ownership.
	QTcpSocket *takeSocket();

Q_SIGNALS:
	void connected(const Endpoint &endpoint);
	void failed(const QString &reason);

private:
	void tryNext();
	void onTcpConnected();
	void onEncrypted();
	void onError();
	void fail(const QString &reason, bool tryOtherEndpoints);

	QList<Endpoint> m_endpoints;
	int m_index = -1;
	QString m_portalId;
	PinStore *m_pins;
	QPointer<QTcpSocket> m_socket;
	bool m_tcpConnected = false;
	bool m_done = false;
	QStringList m_errors;
	QTimer m_timeout;
};
