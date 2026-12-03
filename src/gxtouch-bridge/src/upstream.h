// Connecting to the Cerbo's MQTT broker (FlashMQ with dbus-flashmq).
//
// Venus OS listens on 8883 (TLS, self-signed certificate created on the
// device) and 1883 (plain). The certificate cannot be verified against a CA,
// so it is pinned on first use: a later connection with a different
// certificate for the same Cerbo is refused instead of sending the security
// profile password to it.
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
// MQTT is only tried when nothing listens on the TLS port.
QList<Endpoint> endpointsFor(const CerboInfo &cerbo, const Config &config);

class PinStore {
public:
	enum class Result { Pinned, Matched, Mismatch };

	explicit PinStore(const QString &file);
	// Compares the certificate digest with the stored one for this Cerbo, or
	// stores it if there is none yet.
	Result check(const QString &key, const QByteArray &sha256);

private:
	QString m_file;
};

class UpstreamConnector : public QObject {
	Q_OBJECT
public:
	UpstreamConnector(const QList<Endpoint> &endpoints, const QString &pinKey, PinStore *pins,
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
	QString m_pinKey;
	PinStore *m_pins;
	QPointer<QTcpSocket> m_socket;
	bool m_tcpConnected = false;
	bool m_done = false;
	QStringList m_errors;
	QTimer m_timeout;
};
