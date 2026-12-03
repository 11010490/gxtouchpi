#include "upstream.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSslSocket>

namespace {
constexpr int connectTimeoutMs = 8000;

QJsonObject loadPins(const QString &file)
{
	QFile in(file);
	if (!in.open(QIODevice::ReadOnly))
		return {};
	return QJsonDocument::fromJson(in.readAll()).object();
}

// The stored digest for a portal ID or host name (both case-insensitive).
QString storedPin(const QJsonObject &pins, const QString &key)
{
	for (auto it = pins.constBegin(); it != pins.constEnd(); ++it) {
		if (it.key().compare(key, Qt::CaseInsensitive) == 0)
			return it.value().toString();
	}
	return {};
}
} // namespace

QString Endpoint::toString() const
{
	return QStringLiteral("%1://%2:%3").arg(tls ? QStringLiteral("mqtts") : QStringLiteral("mqtt"), host).arg(port);
}

QList<Endpoint> endpointsFor(const CerboInfo &cerbo, const Config &config, bool pinned)
{
	switch (config.tls) {
	case Config::Tls::On:
		return { { cerbo.host, quint16(config.port ? config.port : 8883), true } };
	case Config::Tls::Off:
		return { { cerbo.host, quint16(config.port ? config.port : 1883), false } };
	case Config::Tls::Auto:
		break;
	}
	if (pinned)
		return { { cerbo.host, quint16(config.port && config.port != 1883 ? config.port : 8883), true } };
	if (config.port)
		return { { cerbo.host, config.port, config.port != 1883 } };
	return { { cerbo.host, 8883, true }, { cerbo.host, 1883, false } };
}

PinStore::PinStore(const QString &file)
	: m_file(file)
{
}

QStringList PinStore::keys() const
{
	return loadPins(m_file).keys();
}

bool PinStore::hasPin(const QString &portalId) const
{
	const QJsonObject pins = loadPins(m_file);
	return portalId.isEmpty() ? !pins.isEmpty() : !storedPin(pins, portalId).isEmpty();
}

PinStore::Result PinStore::check(const QString &portalId, const QString &host, const QByteArray &sha256)
{
	QJsonObject pins = loadPins(m_file);
	const QString hex = QString::fromLatin1(sha256.toHex());
	if (portalId.isEmpty() && !pins.isEmpty()) {
		// Not identified yet: it has to be one of the paired Cerbos.
		for (auto it = pins.constBegin(); it != pins.constEnd(); ++it) {
			if (it.value().toString() == hex)
				return Result::Matched;
		}
		return Result::Mismatch;
	}

	const QString key = portalId.isEmpty() ? host : portalId;
	const QString stored = storedPin(pins, key);
	if (stored == hex)
		return Result::Matched;
	if (!stored.isEmpty())
		return Result::Mismatch;

	pins.insert(key, hex);
	QDir().mkpath(QFileInfo(m_file).absolutePath());
	QSaveFile out(m_file);
	if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(pins).toJson()) < 0 || !out.commit())
		qWarning().noquote() << "cannot store TLS pin in" << m_file << ":" << out.errorString();
	return Result::Pinned;
}

UpstreamConnector::UpstreamConnector(const QList<Endpoint> &endpoints, const QString &portalId, PinStore *pins,
	QObject *parent)
	: QObject(parent)
	, m_endpoints(endpoints)
	, m_portalId(portalId)
	, m_pins(pins)
{
	m_timeout.setSingleShot(true);
	m_timeout.setInterval(connectTimeoutMs);
	connect(&m_timeout, &QTimer::timeout, this, [this] {
		fail(QStringLiteral("%1: timed out").arg(m_endpoints.value(m_index).toString()), !m_tcpConnected);
	});
}

void UpstreamConnector::start()
{
	tryNext();
}

QTcpSocket *UpstreamConnector::takeSocket()
{
	QTcpSocket *socket = m_socket.data();
	if (socket) {
		socket->disconnect(this);
		socket->setParent(nullptr);
	}
	m_socket.clear();
	return socket;
}

void UpstreamConnector::tryNext()
{
	if (m_socket) {
		m_socket->disconnect(this);
		m_socket->abort();
		m_socket->deleteLater();
		m_socket.clear();
	}
	++m_index;
	if (m_index >= m_endpoints.size()) {
		m_done = true;
		Q_EMIT failed(m_errors.isEmpty() ? QStringLiteral("no endpoint to try") : m_errors.join(QStringLiteral("; ")));
		return;
	}

	const Endpoint &endpoint = m_endpoints.at(m_index);
	m_tcpConnected = false;
	if (endpoint.tls) {
		auto *ssl = new QSslSocket(this);
		// Venus OS uses a self-signed certificate; it is pinned in onEncrypted().
		ssl->setPeerVerifyMode(QSslSocket::VerifyNone);
		connect(ssl, &QSslSocket::encrypted, this, &UpstreamConnector::onEncrypted);
		m_socket = ssl;
	} else {
		m_socket = new QTcpSocket(this);
	}
	connect(m_socket, &QTcpSocket::connected, this, &UpstreamConnector::onTcpConnected);
	connect(m_socket, &QAbstractSocket::errorOccurred, this, &UpstreamConnector::onError);
	m_timeout.start();

	if (auto *ssl = qobject_cast<QSslSocket *>(m_socket.data()))
		ssl->connectToHostEncrypted(endpoint.host, endpoint.port);
	else
		m_socket->connectToHost(endpoint.host, endpoint.port);
}

void UpstreamConnector::onTcpConnected()
{
	m_tcpConnected = true;
	m_socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
	m_socket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
	if (!m_endpoints.at(m_index).tls) {
		m_timeout.stop();
		m_done = true;
		Q_EMIT connected(m_endpoints.at(m_index));
	}
}

void UpstreamConnector::onEncrypted()
{
	m_timeout.stop();
	auto *ssl = qobject_cast<QSslSocket *>(m_socket.data());
	const Endpoint &endpoint = m_endpoints.at(m_index);
	const QSslCertificate certificate = ssl->peerCertificate();
	if (certificate.isNull()) {
		fail(QStringLiteral("%1: no TLS certificate").arg(endpoint.toString()), false);
		return;
	}
	const QByteArray digest = certificate.digest(QCryptographicHash::Sha256);
	switch (m_pins->check(m_portalId, endpoint.host, digest)) {
	case PinStore::Result::Pinned:
		qInfo().noquote() << "pinned TLS certificate of" << (m_portalId.isEmpty() ? endpoint.host : m_portalId)
			<< "sha256" << digest.toHex(':');
		break;
	case PinStore::Result::Matched:
		break;
	case PinStore::Result::Mismatch:
		fail(QStringLiteral("%1: TLS certificate changed (sha256 %2). If the Cerbo was reset or replaced, "
			"delete /data/gxtouch/cerbo-tls.json on the display")
				.arg(endpoint.toString(), QString::fromLatin1(digest.toHex(':'))),
			false);
		return;
	}
	m_done = true;
	Q_EMIT connected(endpoint);
}

void UpstreamConnector::onError()
{
	if (m_done || !m_socket)
		return;
	const QString reason = QStringLiteral("%1: %2").arg(m_endpoints.at(m_index).toString(), m_socket->errorString());
	// Only fall back (to plain MQTT) when nothing listens on the port. A TLS
	// failure after connecting is not a reason to send the password in clear.
	fail(reason, !m_tcpConnected);
}

void UpstreamConnector::fail(const QString &reason, bool tryOtherEndpoints)
{
	if (m_done)
		return;
	m_timeout.stop();
	m_errors.append(reason);
	// No more signals from this attempt; tryNext() disposes of the socket.
	if (m_socket) {
		m_socket->disconnect(this);
		m_socket->abort();
	}
	if (tryOtherEndpoints) {
		QMetaObject::invokeMethod(this, &UpstreamConnector::tryNext, Qt::QueuedConnection);
		return;
	}
	m_done = true;
	Q_EMIT failed(m_errors.join(QStringLiteral("; ")));
}
