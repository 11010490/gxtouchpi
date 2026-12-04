#include "discovery.h"

#include "upstream.h"

#include <QDebug>
#include <QNetworkDatagram>
#include <QNetworkInterface>
#include <QNetworkReply>
#include <QXmlStreamReader>

#include <algorithm>

namespace {

const QHostAddress ssdpGroup(QStringLiteral("239.255.255.250"));
constexpr quint16 ssdpPort = 1900;

// Venus OS announces itself as a Basic device (simple-upnpd).
const QByteArray searchRequest =
	"M-SEARCH * HTTP/1.1\r\n"
	"HOST: 239.255.255.250:1900\r\n"
	"MAN: \"ssdp:discover\"\r\n"
	"MX: 2\r\n"
	"ST: urn:schemas-upnp-org:device:Basic:1\r\n"
	"\r\n";

const QString mdnsFallbackHost = QStringLiteral("venus.local");

} // namespace

std::optional<CerboInfo> parseDeviceDescription(const QByteArray &xml, const QString &host)
{
	QXmlStreamReader reader(xml);
	QString manufacturer;
	CerboInfo cerbo;
	cerbo.host = host;
	while (!reader.atEnd()) {
		if (reader.readNext() != QXmlStreamReader::StartElement)
			continue;
		const QStringView name = reader.name();
		if (name == u"manufacturer") {
			manufacturer = reader.readElementText().trimmed();
		} else if (name == u"X_VrmPortalId") {
			cerbo.portalId = reader.readElementText().trimmed();
		} else if (name == u"X_VenusVersion") {
			cerbo.venusVersion = reader.readElementText().trimmed();
		} else if (name == u"X_MqttOnLan") {
			bool ok = false;
			const int value = reader.readElementText().trimmed().toInt(&ok);
			if (ok)
				cerbo.mqttOnLan = value;
		}
	}
	if (manufacturer != u"Victron Energy" || cerbo.portalId.isEmpty())
		return {};
	return cerbo;
}

SsdpDiscovery::SsdpDiscovery(QObject *parent)
	: QObject(parent)
{
	if (!m_socket.bind(QHostAddress(QHostAddress::AnyIPv4), 0))
		qWarning().noquote() << "SSDP: cannot bind:" << m_socket.errorString();
	connect(&m_socket, &QUdpSocket::readyRead, this, &SsdpDiscovery::readDatagrams);
	m_roundTimer.setSingleShot(true);
	m_roundTimer.setInterval(3500);
	connect(&m_roundTimer, &QTimer::timeout, this, &SsdpDiscovery::searchFinished);
}

void SsdpDiscovery::search()
{
	m_fetched.clear();
	bool sent = false;
	const auto interfaces = QNetworkInterface::allInterfaces();
	for (const QNetworkInterface &iface : interfaces) {
		const auto flags = iface.flags();
		if (!flags.testFlag(QNetworkInterface::IsUp) || !flags.testFlag(QNetworkInterface::IsRunning)
			|| !flags.testFlag(QNetworkInterface::CanMulticast) || flags.testFlag(QNetworkInterface::IsLoopBack))
			continue;
		const auto entries = iface.addressEntries();
		const bool hasIpv4 = std::any_of(entries.cbegin(), entries.cend(), [](const QNetworkAddressEntry &e) {
			return e.ip().protocol() == QAbstractSocket::IPv4Protocol;
		});
		if (!hasIpv4)
			continue;
		m_socket.setMulticastInterface(iface);
		if (m_socket.writeDatagram(searchRequest, ssdpGroup, ssdpPort) > 0)
			sent = true;
	}
	if (!sent)
		m_socket.writeDatagram(searchRequest, ssdpGroup, ssdpPort);
	m_roundTimer.start();
}

void SsdpDiscovery::readDatagrams()
{
	while (m_socket.hasPendingDatagrams()) {
		const QNetworkDatagram datagram = m_socket.receiveDatagram();
		const auto lines = datagram.data().split('\n');
		for (const QByteArray &line : lines) {
			const qsizetype colon = line.indexOf(':');
			if (colon < 0 || line.left(colon).trimmed().toLower() != "location")
				continue;
			const QUrl location(QString::fromLatin1(line.mid(colon + 1).trimmed()));
			if (location.isValid() && location.scheme() == u"http" && !m_fetched.contains(location)) {
				m_fetched.insert(location);
				fetchDescription(location);
			}
		}
	}
}

void SsdpDiscovery::fetchDescription(const QUrl &location)
{
	QNetworkRequest request(location);
	request.setTransferTimeout(3000);
	QNetworkReply *reply = m_network.get(request);
	connect(reply, &QNetworkReply::finished, this, [this, reply, location] {
		reply->deleteLater();
		if (reply->error() != QNetworkReply::NoError)
			return;
		if (const auto cerbo = parseDeviceDescription(reply->readAll(), location.host()))
			Q_EMIT deviceFound(*cerbo);
	});
}

CerboLocator::CerboLocator(const Config &config, PinStore *pins, QObject *parent)
	: QObject(parent)
	, m_config(config)
	, m_pins(pins)
{
	if (!m_config.cerboHost.isEmpty()) {
		CerboInfo cerbo;
		cerbo.host = m_config.cerboHost;
		cerbo.portalId = m_config.portalId;
		m_current = cerbo;
		qInfo().noquote() << "Cerbo GX configured as" << cerbo.host;
		return;
	}

	m_ssdp = new SsdpDiscovery(this);
	connect(m_ssdp, &SsdpDiscovery::deviceFound, this, &CerboLocator::onDeviceFound);
	connect(m_ssdp, &SsdpDiscovery::searchFinished, this, &CerboLocator::onSearchFinished);
	m_retryTimer.setSingleShot(true);
	connect(&m_retryTimer, &QTimer::timeout, m_ssdp, &SsdpDiscovery::search);
	QTimer::singleShot(0, m_ssdp, &SsdpDiscovery::search);
}

void CerboLocator::rediscover()
{
	if (!m_ssdp)
		return;
	// Keep using the current address until another device answers.
	m_foundBySsdp = false;
	m_emptyRounds = 0;
	m_retryTimer.stop();
	m_ssdp->search();
}

void CerboLocator::onDeviceFound(const CerboInfo &cerbo)
{
	if (!m_config.portalId.isEmpty()
		&& cerbo.portalId.compare(m_config.portalId, Qt::CaseInsensitive) != 0) {
		qInfo().noquote() << "ignoring GX device" << cerbo.portalId << "at" << cerbo.host
			<< "(CERBO_PORTAL_ID is" << m_config.portalId << ")";
		return;
	}
	if (m_config.portalId.isEmpty()) {
		const QStringList paired = m_pins->keys();
		if (!paired.isEmpty() && !paired.contains(cerbo.portalId, Qt::CaseInsensitive)) {
			if (!m_ignored.contains(cerbo.portalId)) {
				m_ignored.insert(cerbo.portalId);
				qWarning().noquote() << QStringLiteral("ignoring GX device %1 at %2: not the Cerbo this display is tied "
					"to (%3) - delete %4 to use another").arg(cerbo.portalId, cerbo.host, paired.join(QStringLiteral(", ")), m_pins->file());
			}
			return;
		}
	}
	if (m_foundBySsdp && m_current) {
		if (m_current->portalId != cerbo.portalId) {
			qWarning().noquote() << "more than one GX device on the network: using" << m_current->portalId
				<< "and ignoring" << cerbo.portalId << "- set CERBO_PORTAL_ID in gxtouch.txt to choose";
			return;
		}
	}
	if (cerbo.mqttOnLan == 0) {
		qWarning().noquote() << "MQTT access is off on GX device" << cerbo.portalId
			<< "- set Settings > Integrations > MQTT Access to On";
	}
	m_foundBySsdp = true;
	m_emptyRounds = 0;
	m_retryTimer.stop();
	setCurrent(cerbo);
}

void CerboLocator::onSearchFinished()
{
	if (m_foundBySsdp)
		return;
	++m_emptyRounds;
	if (!m_current && m_emptyRounds >= 2) {
		qInfo().noquote() << "no GX device answered SSDP, trying" << mdnsFallbackHost;
		CerboInfo fallback;
		fallback.host = mdnsFallbackHost;
		fallback.portalId = m_config.portalId;
		setCurrent(fallback);
	}
	// Keep looking: quickly at first, then every 30 seconds.
	m_retryTimer.start(m_emptyRounds < 5 ? 2000 : 30000);
}

void CerboLocator::setCurrent(const CerboInfo &cerbo)
{
	if (m_current && m_current->host == cerbo.host && m_current->portalId == cerbo.portalId
		&& m_current->venusVersion == cerbo.venusVersion)
		return;
	m_current = cerbo;
	qInfo().noquote() << "Cerbo GX at" << cerbo.host
		<< (cerbo.portalId.isEmpty() ? QString() : QStringLiteral("portal ID %1").arg(cerbo.portalId))
		<< (cerbo.venusVersion.isEmpty() ? QString() : QStringLiteral("Venus OS %1").arg(cerbo.venusVersion));
	Q_EMIT currentChanged();
}
