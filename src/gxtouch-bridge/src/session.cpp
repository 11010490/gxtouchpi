#include "session.h"

#include <QDateTime>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <utility>

using mqtt::Type;

namespace {

quint64 nextSessionId = 1;

// "<action>/<portal id>/<path>", e.g. N/c0619ab12345/settings/0/Settings/Gui/Brightness
struct VenusTopic {
	QChar action;
	QStringView portalId;
	QStringView path;
};

std::optional<VenusTopic> splitVenusTopic(QStringView topic)
{
	if (topic.size() < 4 || topic[1] != u'/')
		return {};
	const QChar action = topic[0];
	if (action != u'N' && action != u'R' && action != u'W')
		return {};
	const qsizetype slash = topic.indexOf(u'/', 2);
	if (slash < 0)
		return {};
	return VenusTopic { action, topic.mid(2, slash - 2), topic.mid(slash + 1) };
}

QString connAckReason(quint8 code, bool paired)
{
	switch (code) {
	case 1: return QStringLiteral("unacceptable protocol version");
	case 2: return QStringLiteral("client identifier rejected");
	case 3: return QStringLiteral("server unavailable");
	case 4:
	case 5:
		if (paired)
			return QStringLiteral("login refused: the display's pairing was removed on the Cerbo. "
				"Pair again with gxtouch-pair, or forget the pairing (gxtouch-pair --forget)");
		return QStringLiteral("login refused: check CERBO_PASSWORD in gxtouch.txt and that "
			"Settings > Integrations > MQTT Access is On");
	default: return QStringLiteral("refused with code %1").arg(code);
	}
}

} // namespace

CerboClock::CerboClock(Setter setter)
	: m_setter(std::move(setter))
{
}

bool CerboClock::setRealtime(qint64 secs)
{
	const timespec time { time_t(secs), 0 };
	return clock_settime(CLOCK_REALTIME, &time) == 0;
}

void CerboClock::heartbeat(const QByteArray &payload)
{
	// 2024-01-01 to 2100-01-01: anything else is not the time.
	constexpr qint64 earliest = 1704067200;
	constexpr qint64 latest = 4102444800;
	const QJsonValue value = QJsonDocument::fromJson(payload).object().value(QStringLiteral("value"));
	if (!value.isDouble())
		return;
	const double secs = value.toDouble();
	if (!(secs >= earliest && secs < latest))
		return;
	const qint64 cerbo = qint64(secs);
	const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
	if (qAbs(cerbo * 1000 - nowMs) <= 2000)
		return;
	if (!m_setter(cerbo)) {
		const int error = errno;
		if (!m_warned) {
			m_warned = true;
			qWarning().noquote() << "cannot set the clock from the Cerbo GX:" << qt_error_string(error)
				<< "(needs CAP_SYS_TIME)";
		}
		return;
	}
	qInfo().noquote() << "set the clock from the Cerbo GX:"
		<< QDateTime::fromMSecsSinceEpoch(nowMs).toUTC().toString(Qt::ISODate) << "->"
		<< QDateTime::fromSecsSinceEpoch(cerbo).toUTC().toString(Qt::ISODate);
}

ProxySession::ProxySession(QTcpSocket *client, const Config &config, CerboLocator *locator, PinStore *pins,
	DisplaySettings *display, StatusFile *status, CerboClock *clock, QObject *parent)
	: QObject(parent)
	, m_config(config)
	, m_locator(locator)
	, m_pins(pins)
	, m_display(display)
	, m_status(status)
	, m_clock(clock)
	, m_id(nextSessionId++)
	, m_client(client)
{
	client->setParent(this);
	client->setSocketOption(QAbstractSocket::LowDelayOption, 1);
	connect(client, &QTcpSocket::readyRead, this, &ProxySession::onClientData);
	connect(client, &QTcpSocket::disconnected, this, [this] { finish(QStringLiteral("client disconnected")); });

	m_retryTimer.setSingleShot(true);
	connect(&m_retryTimer, &QTimer::timeout, this, &ProxySession::connectUpstream);
	m_heartbeatTimer.setSingleShot(true);
	m_heartbeatTimer.setInterval(heartbeatTimeoutMs);
	connect(&m_heartbeatTimer, &QTimer::timeout, this, [this] {
		qWarning().noquote() << QStringLiteral("no heartbeat from the Cerbo GX for %1 s - closing session %2")
			.arg(m_heartbeatTimer.interval() / 1000.0).arg(m_id);
		finish(QStringLiteral("no heartbeat from the Cerbo GX"));
	});
	connect(m_locator, &CerboLocator::currentChanged, this, [this] {
		if (m_state == State::ConnectingUpstream && !m_connector) {
			m_retryTimer.stop();
			connectUpstream();
		}
	});
	connect(m_display, &DisplaySettings::changed, this, [this] {
		if (m_state == State::Relaying)
			publishDisplaySettings();
	});
}

void ProxySession::onClientData()
{
	m_clientReader.append(m_client->readAll());
	m_status->guiActive();
	while (const auto packet = m_clientReader.next()) {
		if (m_state == State::Finished)
			return;
		if (m_state == State::AwaitConnect)
			handleConnect(*packet);
		else
			handleClientPacket(*packet);
	}
	if (m_clientReader.hasError())
		finish(QStringLiteral("malformed MQTT from client"));
}

void ProxySession::handleConnect(const mqtt::Packet &packet)
{
	auto connectPacket = mqtt::parseConnect(packet);
	if (!connectPacket) {
		finish(QStringLiteral("client did not start with CONNECT"));
		return;
	}
	if (connectPacket->protocolLevel != 3 && connectPacket->protocolLevel != 4) {
		finish(QStringLiteral("unsupported MQTT protocol level %1").arg(connectPacket->protocolLevel));
		return;
	}
	if (!m_config.password.isEmpty()) {
		connectPacket->username = m_config.username.toUtf8();
		connectPacket->password = m_config.password.toUtf8();
	}
	m_connectPacket = mqtt::makeConnect(*connectPacket).serialize();
	m_state = State::ConnectingUpstream;
	m_status->setWaitingForCerbo(m_id, true);
	connectUpstream();
}

void ProxySession::connectUpstream()
{
	if (m_state != State::ConnectingUpstream || m_connector)
		return;
	const auto cerbo = m_locator->current();
	if (!cerbo) {
		// Still discovering; currentChanged() brings us back here.
		return;
	}
	const bool pinned = m_pins->hasPin(cerbo->portalId);
	m_connector = new UpstreamConnector(endpointsFor(*cerbo, m_config, pinned), cerbo->portalId, m_pins, this);
	connect(m_connector, &UpstreamConnector::connected, this, &ProxySession::onUpstreamConnected);
	connect(m_connector, &UpstreamConnector::failed, this, &ProxySession::onUpstreamFailed);
	m_connector->start();
}

void ProxySession::onUpstreamConnected(const Endpoint &endpoint)
{
	m_upstream = m_connector->takeSocket();
	m_connector->deleteLater();
	m_connector.clear();
	m_upstream->setParent(this);
	m_endpoint = endpoint.toString();
	m_upstreamReader = mqtt::PacketReader();
	connect(m_upstream, &QTcpSocket::readyRead, this, &ProxySession::onUpstreamData);
	connect(m_upstream, &QTcpSocket::disconnected, this, &ProxySession::onUpstreamDisconnected);

	m_state = State::AwaitConnAck;
	m_upstream->write(m_connectPacket);
	const auto pending = std::exchange(m_pendingToBroker, {});
	for (const mqtt::Packet &packet : pending)
		handleClientPacket(packet);
	if (m_upstream && m_upstream->bytesAvailable())
		onUpstreamData();
}

void ProxySession::onUpstreamFailed(const QString &reason)
{
	m_connector->deleteLater();
	m_connector.clear();
	++m_failures;
	if (m_failures == 1 || m_failures % 20 == 0)
		qWarning().noquote() << "cannot reach the Cerbo GX:" << reason;
	m_status->setConnection(m_id, false, QString(), reason);
	// The Cerbo may have a new address (DHCP); look for it again now and then.
	if (m_failures % 3 == 0)
		m_locator->rediscover();
	scheduleRetry();
}

void ProxySession::scheduleRetry()
{
	const int exponent = std::min(m_failures, 4);
	m_retryTimer.start(std::min(1000 << exponent, 10000));
}

void ProxySession::onUpstreamDisconnected()
{
	if (m_state == State::AwaitConnAck) {
		// Closed before answering CONNECT: try again, the client is still waiting.
		m_upstream->disconnect(this);
		m_upstream->deleteLater();
		m_upstream.clear();
		m_state = State::ConnectingUpstream;
		++m_failures;
		scheduleRetry();
		return;
	}
	finish(QStringLiteral("the Cerbo GX closed the connection"));
}

void ProxySession::onUpstreamData()
{
	m_upstreamReader.append(m_upstream->readAll());
	while (const auto packet = m_upstreamReader.next()) {
		if (m_state == State::Finished)
			return;
		if (m_state != State::AwaitConnAck) {
			handleBrokerPacket(*packet);
			continue;
		}
		const auto code = mqtt::connAckReturnCode(*packet);
		if (!code) {
			finish(QStringLiteral("the Cerbo GX did not answer CONNECT"));
			return;
		}
		sendToClient(*packet);
		m_state = State::Relaying;
		m_status->setWaitingForCerbo(m_id, false);
		if (*code == 0) {
			qInfo().noquote() << "session" << m_id << "connected to the Cerbo GX at" << m_endpoint;
			m_failures = 0;
			m_loggedIn = true;
			m_status->setConnection(m_id, true, m_endpoint, QString());
		} else {
			// gui-v2 shows the refusal; the Cerbo closes the connection.
			const QString reason = connAckReason(*code, m_config.username.startsWith(u"token/"));
			qWarning().noquote() << "the Cerbo GX at" << m_endpoint << "refused the connection:" << reason;
			m_status->setConnection(m_id, false, m_endpoint, reason);
		}
	}
	if (m_upstreamReader.hasError())
		finish(QStringLiteral("malformed MQTT from the Cerbo GX"));
}

void ProxySession::handleClientPacket(const mqtt::Packet &packet)
{
	if (m_state == State::ConnectingUpstream) {
		m_pendingToBroker.append(packet);
		return;
	}

	switch (packet.type()) {
	case Type::Publish:
		if (const auto publish = mqtt::parsePublish(packet); publish && answerLocally(*publish))
			return;
		break;
	case Type::PubRel:
		if (const auto id = mqtt::ackPacketId(packet); id && m_locallyAnsweredQos2.remove(*id)) {
			sendToClient(mqtt::makeAck(Type::PubComp, *id));
			return;
		}
		break;
	case Type::Subscribe:
		if (const auto subscribe = mqtt::parseSubscribe(packet)) {
			for (const QString &filter : subscribe->filters) {
				if (!m_subscriptions.contains(filter))
					m_subscriptions.append(filter);
				if (const auto topic = splitVenusTopic(filter))
					learnPortalId(topic->portalId);
			}
		}
		break;
	case Type::Unsubscribe:
		if (const auto unsubscribe = mqtt::parseUnsubscribe(packet)) {
			for (const QString &filter : unsubscribe->filters)
				m_subscriptions.removeAll(filter);
		}
		break;
	case Type::Disconnect:
		sendToBroker(packet);
		finish(QString());
		return;
	default:
		break;
	}
	sendToBroker(packet);
}

bool ProxySession::answerLocally(const mqtt::Publish &publish)
{
	const auto topic = splitVenusTopic(publish.topic);
	if (!topic)
		return false;
	learnPortalId(topic->portalId);
	if (!m_display->available() || topic->action == u'N')
		return false;

	if (const auto setting = DisplaySettings::fromPath(topic->path)) {
		acknowledgeLocally(publish);
		if (topic->action == u'W')
			m_display->write(*setting, publish.payload);	// changed() publishes the result
		else
			publishDisplaySetting(*setting);
		return true;
	}
	if (topic->action == u'R' && DisplaySettings::isParentPath(topic->path)) {
		// Read of a subtree: the Cerbo answers for the rest of it.
		QMetaObject::invokeMethod(this, &ProxySession::publishDisplaySettings, Qt::QueuedConnection);
	}
	return false;
}

void ProxySession::acknowledgeLocally(const mqtt::Publish &publish)
{
	if (publish.qos == 1) {
		sendToClient(mqtt::makeAck(Type::PubAck, publish.packetId));
	} else if (publish.qos == 2) {
		m_locallyAnsweredQos2.insert(publish.packetId);
		sendToClient(mqtt::makeAck(Type::PubRec, publish.packetId));
	}
}

void ProxySession::handleBrokerPacket(const mqtt::Packet &packet)
{
	if (packet.type() == Type::Publish) {
		auto publish = mqtt::parsePublish(packet);
		const auto topic = publish ? splitVenusTopic(publish->topic) : std::nullopt;
		if (topic && topic->action == u'N') {
			learnPortalId(topic->portalId);
			if (topic->path == u"heartbeat" && topic->portalId.compare(m_portalId, Qt::CaseInsensitive) == 0) {
				m_heartbeatTimer.start();
				m_clock->heartbeat(publish->payload);
			}
			if (topic->path == u"full_publish_completed") {
				publishDisplaySettings();
			} else if (topic->path == u"platform/0/Firmware/Installed/Version") {
				const QJsonValue version = QJsonDocument::fromJson(publish->payload).object().value(QStringLiteral("value"));
				if (version.isString())
					m_status->setVenusVersion(version.toString());
			} else if (m_display->available()) {
				if (const auto setting = DisplaySettings::fromPath(topic->path)) {
					publish->payload = m_display->payload(*setting);
					sendToClient(mqtt::makePublish(*publish));
					return;
				}
			}
		}
	}
	sendToClient(packet);
}

void ProxySession::publishDisplaySettings()
{
	for (const auto setting : DisplaySettings::allSettings)
		publishDisplaySetting(setting);
}

void ProxySession::publishDisplaySetting(DisplaySettings::Setting setting)
{
	if (m_state != State::Relaying || m_portalId.isEmpty() || !m_display->available())
		return;
	mqtt::Publish publish;
	publish.topic = QStringLiteral("N/%1/%2").arg(m_portalId, DisplaySettings::path(setting));
	if (!clientSubscribedTo(publish.topic))
		return;
	publish.payload = m_display->payload(setting);
	sendToClient(mqtt::makePublish(publish));
}

void ProxySession::learnPortalId(QStringView portalId)
{
	if (!m_portalId.isEmpty() || portalId.isEmpty() || portalId == u"+" || portalId == u"#")
		return;
	m_portalId = portalId.toString();
	m_status->setCerbo(CerboInfo { m_locator->current() ? m_locator->current()->host : QString(), m_portalId, {}, -1 });
}

bool ProxySession::clientSubscribedTo(const QString &topic) const
{
	return std::any_of(m_subscriptions.cbegin(), m_subscriptions.cend(),
		[&topic](const QString &filter) { return mqtt::topicMatches(filter, topic); });
}

void ProxySession::sendToClient(const mqtt::Packet &packet)
{
	if (m_client)
		m_client->write(packet.serialize());
}

void ProxySession::sendToBroker(const mqtt::Packet &packet)
{
	if (m_upstream)
		m_upstream->write(packet.serialize());
}

void ProxySession::finish(const QString &reason)
{
	if (m_state == State::Finished)
		return;
	m_state = State::Finished;
	if (!reason.isEmpty())
		qInfo().noquote() << "session" << m_id << "closed:" << reason;
	m_retryTimer.stop();
	m_heartbeatTimer.stop();
	if (m_connector) {
		m_connector->deleteLater();
		m_connector.clear();
	}
	for (QTcpSocket *socket : { m_upstream.data(), m_client.data() }) {
		if (!socket)
			continue;
		socket->disconnect(this);
		socket->flush();
		socket->disconnectFromHost();
	}
	if (m_loggedIn)
		m_status->setConnection(m_id, false, m_endpoint, reason);
	m_status->sessionEnded(m_id);
	Q_EMIT finished();
}
