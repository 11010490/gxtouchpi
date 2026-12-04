// End-to-end tests: a raw MQTT client (standing in for gui-v2) talks to the
// bridge, which relays to a fake Cerbo broker.

#include "session.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

#include <cerrno>
#include <memory>

using namespace mqtt;

namespace {

const QString portal = QStringLiteral("c0619ab12345");
constexpr int heartbeatTimeoutMs = 400;
const QString brightnessPath = QStringLiteral("settings/0/Settings/Gui/Brightness");
const QString autoBrightnessPath = QStringLiteral("settings/0/Settings/Gui/AutoBrightness");

Packet publishPacket(const QString &topic, const QByteArray &payload, quint8 qos = 0, quint16 id = 0)
{
	Publish publish;
	publish.topic = topic;
	publish.payload = payload;
	publish.qos = qos;
	publish.packetId = id;
	return makePublish(publish);
}

Packet subscribePacket(const QString &filter)
{
	Packet packet;
	packet.header = quint8(Type::Subscribe) << 4 | 0x02;
	const QByteArray f = filter.toUtf8();
	packet.body = QByteArray::fromHex("0001");
	packet.body.append(char(f.size() >> 8)).append(char(f.size() & 0xff)).append(f).append(char(0));
	return packet;
}

QList<Publish> publishesIn(const QList<Packet> &packets)
{
	QList<Publish> result;
	for (const Packet &p : packets) {
		if (const auto publish = parsePublish(p))
			result << *publish;
	}
	return result;
}

QStringList topicsIn(const QList<Packet> &packets)
{
	QStringList topics;
	for (const Publish &p : publishesIn(packets))
		topics << p.topic;
	return topics;
}

int jsonValue(const QByteArray &payload)
{
	return QJsonDocument::fromJson(payload).object().value(QStringLiteral("value")).toInt(-999);
}

// Stands in for FlashMQ on the Cerbo.
class FakeCerbo : public QObject {
public:
	FakeCerbo()
	{
		QObject::connect(&m_server, &QTcpServer::newConnection, this, [this] {
			++connections;
			m_socket = m_server.nextPendingConnection();
			QObject::connect(m_socket, &QTcpSocket::disconnected, this, [this] { closedByBridge = true; });
			m_reader = PacketReader();
			QObject::connect(m_socket, &QTcpSocket::readyRead, this, [this] {
				m_reader.append(m_socket->readAll());
				while (const auto packet = m_reader.next()) {
					received << *packet;
					if (packet->type() == Type::Connect) {
						lastConnect = parseConnect(*packet);
						Packet connAck;
						connAck.header = quint8(Type::ConnAck) << 4;
						connAck.body = QByteArray(1, 0) + QByteArray(1, char(connAckCode));
						m_socket->write(connAck.serialize());
					}
				}
			});
		});
	}

	bool listen(quint16 port = 0) { return m_server.listen(QHostAddress::LocalHost, port); }
	quint16 port() const { return m_server.serverPort(); }
	void send(const Packet &packet) { m_socket->write(packet.serialize()); }
	void close() { m_socket->disconnectFromHost(); }

	quint8 connAckCode = 0;
	int connections = 0;
	bool closedByBridge = false;
	QList<Packet> received;
	std::optional<Connect> lastConnect;

private:
	QTcpServer m_server;
	QPointer<QTcpSocket> m_socket;
	PacketReader m_reader;
};

// Stands in for gui-v2.
class Client : public QObject {
public:
	explicit Client(quint16 bridgePort)
	{
		QObject::connect(&m_socket, &QTcpSocket::disconnected, this, [this] { closed = true; });
		QObject::connect(&m_socket, &QTcpSocket::readyRead, this, [this] {
			m_reader.append(m_socket.readAll());
			while (const auto packet = m_reader.next())
				received << *packet;
		});
		m_socket.connectToHost(QHostAddress::LocalHost, bridgePort);
	}

	void send(const Packet &packet) { m_socket.write(packet.serialize()); }

	void sendConnect()
	{
		Connect connect;
		connect.protocolName = "MQTT";
		connect.protocolLevel = 4;
		connect.keepAlive = 60;
		connect.clientId = "gui-v2-test";
		send(makeConnect(connect));
	}

	bool gotConnAck() const
	{
		return std::any_of(received.cbegin(), received.cend(),
			[](const Packet &p) { return p.type() == Type::ConnAck; });
	}

	QList<Packet> received;
	bool closed = false;

private:
	QTcpSocket m_socket;
	PacketReader m_reader;
};

// The bridge as main() wires it up, with a short heartbeat timeout and a
// clock setter that records instead of setting the host's clock.
struct Bridge {
	explicit Bridge(const Config &config)
		: display(config.backlightClassDir, config.stateDir + QStringLiteral("/display.json"))
		, pins(config.stateDir + QStringLiteral("/cerbo-tls.json"))
		, status(config.statusFile, config.expectedVenus)
		, clock([this](qint64 secs) {
			clockSets << secs;
			if (clockFails)
				errno = EPERM;
			return !clockFails;
		})
		, locator(config, &pins)
	{
		server.listen(QHostAddress::LocalHost, 0);
		QObject::connect(&server, &QTcpServer::newConnection, &server, [this, config] {
			while (QTcpSocket *socket = server.nextPendingConnection()) {
				auto *session = new ProxySession(socket, config, &locator, &pins, &display, &status, &clock, &server);
				session->setHeartbeatTimeout(heartbeatTimeoutMs);
			}
		});
	}

	quint16 port() const { return server.serverPort(); }

	DisplaySettings display;
	PinStore pins;
	StatusFile status;
	QList<qint64> clockSets;
	bool clockFails = false;
	CerboClock clock;
	CerboLocator locator;
	QTcpServer server;
};

// What SsdpDiscovery reports for a GX device that answered.
void announce(CerboLocator &locator, const QString &portalId, const QString &host = QStringLiteral("127.0.0.1"))
{
	auto *ssdp = locator.findChild<SsdpDiscovery *>();
	QVERIFY(ssdp);
	CerboInfo cerbo;
	cerbo.host = host;
	cerbo.portalId = portalId;
	cerbo.mqttOnLan = 1;
	Q_EMIT ssdp->deviceFound(cerbo);
}

// Pairs with a Cerbo, as a first TLS connection to it does.
void pair(PinStore &pins, const QString &portalId)
{
	pins.check(portalId, QString(), QByteArray(32, '\x01'));
}

QJsonObject readStatus(const Config &config)
{
	QFile file(config.statusFile);
	if (!file.open(QIODevice::ReadOnly))
		return {};
	return QJsonDocument::fromJson(file.readAll()).object();
}

QByteArray heartbeatPayload(qint64 secs)
{
	return "{\"value\":" + QByteArray::number(secs) + '}';
}

qint64 uptimeSeconds()
{
	QFile file(QStringLiteral("/proc/uptime"));
	if (!file.open(QIODevice::ReadOnly))
		return -1;
	return qint64(file.readAll().split(' ').value(0).toDouble());
}

} // namespace

class TestSession : public QObject {
	Q_OBJECT
private Q_SLOTS:
	void init();
	void relaysAndAddsCredentials();
	void displaySettingsAnsweredLocally();
	void cerboDisplayValuesReplaced();
	void qos1WriteAcknowledgedLocally();
	void withoutGxTouchSettingsGoToCerbo();
	void clientWaitsUntilCerboAnswers();
	void refusedLoginReachesClient();
	void refusedLoginStaysInStatus();
	void secondClientLeavingKeepsConnected();
	void heartbeatsKeepSessionAlive();
	void missingHeartbeatClosesSession();
	void noWatchdogWithoutHeartbeat();
	void heartbeatSetsClock();
	void clockSetFailureWarnedOnce();
	void guiActivityReported();
	void pairedCerboNeverGetsPlainMqtt();
	void plainFallbackBeforePairing();
	void locatorAcceptsAnyCerboBeforePairing();
	void locatorUsesOnlyPairedCerbo();
	void locatorWithPortalIdIgnoresPairing();

private:
	Config config(quint16 cerboPort, bool withBacklight);
	// CERBO_MQTT_TLS=auto with the Cerbo found by SSDP.
	Config discoveryConfig();
	void connectClient(Client &client, FakeCerbo &cerbo);

	std::unique_ptr<QTemporaryDir> m_dir;
};

void TestSession::init()
{
	m_dir = std::make_unique<QTemporaryDir>();
}

Config TestSession::config(quint16 cerboPort, bool withBacklight)
{
	Config config;
	config.cerboHost = QStringLiteral("127.0.0.1");
	config.tls = Config::Tls::Off;
	config.port = cerboPort;
	config.stateDir = m_dir->filePath(QStringLiteral("state"));
	config.statusFile = m_dir->filePath(QStringLiteral("status.json"));
	config.backlightClassDir = m_dir->filePath(QStringLiteral("backlight"));
	config.expectedVenus = QStringLiteral("v3.85");
	if (withBacklight) {
		const QString device = config.backlightClassDir + QStringLiteral("/gxdisp-2-0051");
		QDir().mkpath(device);
		static const std::pair<const char *, const char *> files[] = {
			{ "max_brightness", "15" }, { "brightness", "15" }, { "auto_brightness", "0" }, { "bl_power", "0" }
		};
		for (const auto &[name, value] : files) {
			QFile file(device + u'/' + QLatin1String(name));
			if (file.open(QIODevice::WriteOnly))
				file.write(value);
		}
	}
	return config;
}

void TestSession::connectClient(Client &client, FakeCerbo &cerbo)
{
	client.sendConnect();
	QTRY_VERIFY(client.gotConnAck());
	QVERIFY(cerbo.lastConnect);
	client.send(subscribePacket(QStringLiteral("N/%1/#").arg(portal)));
	QTRY_COMPARE(cerbo.received.last().type(), Type::Subscribe);
}

void TestSession::relaysAndAddsCredentials()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Config cfg = config(cerbo.port(), false);
	cfg.password = QStringLiteral("s3cr\"et pass");
	Bridge bridge(cfg);
	Client client(bridge.port());
	connectClient(client, cerbo);

	QCOMPARE(cerbo.lastConnect->username.value_or(QByteArray()), QByteArray("gxtouch"));
	QCOMPARE(cerbo.lastConnect->password.value_or(QByteArray()), cfg.password.toUtf8());
	QCOMPARE(cerbo.lastConnect->clientId, QByteArray("gui-v2-test"));

	const QString valueTopic = QStringLiteral("N/%1/system/0/Dc/Battery/Soc").arg(portal);
	cerbo.send(publishPacket(valueTopic, "{\"value\":87}"));
	QTRY_VERIFY(topicsIn(client.received).contains(valueTopic));

	const QString writeTopic = QStringLiteral("W/%1/vebus/276/Mode").arg(portal);
	client.send(publishPacket(writeTopic, "{\"value\":3}"));
	QTRY_VERIFY(topicsIn(cerbo.received).contains(writeTopic));
	QCOMPARE(publishesIn(cerbo.received).last().payload, QByteArray("{\"value\":3}"));
}

void TestSession::displaySettingsAnsweredLocally()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	const Config cfg = config(cerbo.port(), true);
	Bridge bridge(cfg);
	Client client(bridge.port());
	connectClient(client, cerbo);

	const QString writeTopic = QStringLiteral("W/%1/%2").arg(portal, brightnessPath);
	client.send(publishPacket(writeTopic, "{\"value\":5}"));
	// A later publish arriving proves the earlier one would have arrived too.
	const QString marker = QStringLiteral("W/%1/settings/0/Settings/Gui/DisplayOff").arg(portal);
	client.send(publishPacket(marker, "{\"value\":60}"));
	QTRY_VERIFY(topicsIn(cerbo.received).contains(marker));
	QVERIFY(!topicsIn(cerbo.received).contains(writeTopic));

	const QString notifyTopic = QStringLiteral("N/%1/%2").arg(portal, brightnessPath);
	QTRY_VERIFY(topicsIn(client.received).contains(notifyTopic));
	const auto answers = publishesIn(client.received);
	const auto answer = std::find_if(answers.cbegin(), answers.cend(),
		[&](const Publish &p) { return p.topic == notifyTopic; });
	const QJsonObject payload = QJsonDocument::fromJson(answer->payload).object();
	QCOMPARE(payload.value(QStringLiteral("value")).toInt(), 5);
	QCOMPARE(payload.value(QStringLiteral("max")).toInt(), 15);

	QFile sysfs(cfg.backlightClassDir + QStringLiteral("/gxdisp-2-0051/brightness"));
	QVERIFY(sysfs.open(QIODevice::ReadOnly));
	QCOMPARE(sysfs.readAll().trimmed(), QByteArray("5"));

	// A read request is answered locally too.
	client.received.clear();
	client.send(publishPacket(QStringLiteral("R/%1/%2").arg(portal, autoBrightnessPath), QByteArray()));
	QTRY_VERIFY(topicsIn(client.received).contains(QStringLiteral("N/%1/%2").arg(portal, autoBrightnessPath)));
}

void TestSession::cerboDisplayValuesReplaced()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), true));
	Client client(bridge.port());
	connectClient(client, cerbo);

	// What a Cerbo without a display registers: max_brightness unreadable.
	const QString brightness = QStringLiteral("N/%1/%2").arg(portal, brightnessPath);
	cerbo.send(publishPacket(brightness, "{\"max\":-1,\"min\":1,\"value\":-1}"));
	QTRY_VERIFY(topicsIn(client.received).contains(brightness));
	QCOMPARE(jsonValue(publishesIn(client.received).last().payload), 15);

	// Every full publish includes the local settings, before the completion marker.
	client.received.clear();
	const QString completed = QStringLiteral("N/%1/full_publish_completed").arg(portal);
	cerbo.send(publishPacket(completed, "{\"value\":1764000000}"));
	QTRY_VERIFY(topicsIn(client.received).contains(completed));
	QCOMPARE(topicsIn(client.received),
		QStringList({ brightness, QStringLiteral("N/%1/%2").arg(portal, autoBrightnessPath), completed }));
}

void TestSession::qos1WriteAcknowledgedLocally()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), true));
	Client client(bridge.port());
	connectClient(client, cerbo);

	client.send(publishPacket(QStringLiteral("W/%1/%2").arg(portal, autoBrightnessPath), "{\"value\":0}", 1, 77));
	QTRY_VERIFY(std::any_of(client.received.cbegin(), client.received.cend(), [](const Packet &p) {
		return p.type() == Type::PubAck && ackPacketId(p) == quint16(77);
	}));
	QVERIFY(!topicsIn(cerbo.received).contains(QStringLiteral("W/%1/%2").arg(portal, autoBrightnessPath)));
}

void TestSession::withoutGxTouchSettingsGoToCerbo()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	Client client(bridge.port());
	connectClient(client, cerbo);

	const QString writeTopic = QStringLiteral("W/%1/%2").arg(portal, brightnessPath);
	client.send(publishPacket(writeTopic, "{\"value\":5}"));
	QTRY_VERIFY(topicsIn(cerbo.received).contains(writeTopic));

	const QString brightness = QStringLiteral("N/%1/%2").arg(portal, brightnessPath);
	cerbo.send(publishPacket(brightness, "{\"max\":15,\"min\":1,\"value\":5}"));
	QTRY_VERIFY(topicsIn(client.received).contains(brightness));
	QCOMPARE(publishesIn(client.received).last().payload, QByteArray("{\"max\":15,\"min\":1,\"value\":5}"));
}

void TestSession::clientWaitsUntilCerboAnswers()
{
	QTcpServer probe;
	QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
	const quint16 cerboPort = probe.serverPort();
	probe.close();

	const Config cfg = config(cerboPort, false);
	Bridge bridge(cfg);
	Client client(bridge.port());
	client.sendConnect();
	QTest::qWait(700);
	QVERIFY(!client.gotConnAck());
	// gui-v2 sends nothing while it waits: the freeze watchdog must know.
	QTRY_VERIFY(readStatus(cfg).value(QStringLiteral("waitingForCerbo")).toBool());

	FakeCerbo cerbo;
	QVERIFY(cerbo.listen(cerboPort));
	QTRY_VERIFY_WITH_TIMEOUT(client.gotConnAck(), 12000);
	QVERIFY(cerbo.lastConnect);
	QTRY_VERIFY(!readStatus(cfg).value(QStringLiteral("waitingForCerbo")).toBool());
}

void TestSession::heartbeatsKeepSessionAlive()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	Client client(bridge.port());
	connectClient(client, cerbo);

	const QString heartbeat = QStringLiteral("N/%1/heartbeat").arg(portal.toUpper());
	QElapsedTimer elapsed;
	elapsed.start();
	while (elapsed.elapsed() < 3 * heartbeatTimeoutMs) {
		cerbo.send(publishPacket(heartbeat, "{\"value\":1764000000}"));
		QTest::qWait(heartbeatTimeoutMs / 4);
	}
	QVERIFY(!client.closed);
	QVERIFY(!cerbo.closedByBridge);
	QVERIFY(topicsIn(client.received).count(heartbeat) > 3);
}

void TestSession::missingHeartbeatClosesSession()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	Client client(bridge.port());
	connectClient(client, cerbo);

	QTest::ignoreMessage(QtWarningMsg,
		QRegularExpression(QStringLiteral("^no heartbeat from the Cerbo GX for 0\\.4 s - closing session \\d+$")));
	const QString heartbeat = QStringLiteral("N/%1/heartbeat").arg(portal.toUpper());
	cerbo.send(publishPacket(heartbeat, "{\"value\":1764000000}"));
	QTRY_VERIFY(topicsIn(client.received).contains(heartbeat));
	QElapsedTimer silent;
	silent.start();
	QTRY_VERIFY_WITH_TIMEOUT(client.closed, 3 * heartbeatTimeoutMs);
	QVERIFY2(silent.elapsed() > heartbeatTimeoutMs / 2, qPrintable(QString::number(silent.elapsed())));
	QTRY_VERIFY(cerbo.closedByBridge);
}

void TestSession::noWatchdogWithoutHeartbeat()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	Client client(bridge.port());
	connectClient(client, cerbo);

	const QString value = QStringLiteral("N/%1/system/0/Dc/Battery/Soc").arg(portal);
	cerbo.send(publishPacket(value, "{\"value\":87}"));
	// Not the heartbeat of the Cerbo this session is connected to.
	cerbo.send(publishPacket(QStringLiteral("N/c0619abfffff/heartbeat"), "{\"value\":1764000000}"));
	cerbo.send(publishPacket(QStringLiteral("N/%1/heartbeat/extra").arg(portal), "{\"value\":1}"));
	QTRY_VERIFY(topicsIn(client.received).contains(value));
	QTest::qWait(3 * heartbeatTimeoutMs);
	QVERIFY(!client.closed);
	QVERIFY(!cerbo.closedByBridge);
}

void TestSession::heartbeatSetsClock()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	Client client(bridge.port());
	connectClient(client, cerbo);

	const QString heartbeat = QStringLiteral("N/%1/heartbeat").arg(portal);
	const auto send = [&](const QByteArray &payload) { cerbo.send(publishPacket(heartbeat, payload)); };
	const qint64 now = QDateTime::currentSecsSinceEpoch();

	// Close enough, or not a time: the clock is left alone.
	send(heartbeatPayload(now + 1));
	send(heartbeatPayload(now - 1));
	send("{\"value\":\"" + QByteArray::number(now + 100) + "\"}");
	send("{\"value\":null}");
	send("{}");
	send("not json");
	send(heartbeatPayload(1000000));
	// More than 2 s off, either way: stepped.
	QTest::ignoreMessage(QtInfoMsg,
		QRegularExpression(QStringLiteral("^set the clock from the Cerbo GX: \\S+Z -> %1$")
				.arg(QRegularExpression::escape(QDateTime::fromSecsSinceEpoch(now + 100).toUTC().toString(Qt::ISODate)))));
	send(heartbeatPayload(now + 100));
	QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("^set the clock from the Cerbo GX: ")));
	send(heartbeatPayload(now - 100));

	QTRY_COMPARE(bridge.clockSets, (QList<qint64> { now + 100, now - 100 }));
	// All relayed unchanged.
	QTRY_COMPARE(topicsIn(client.received).count(heartbeat), 9);
}

void TestSession::clockSetFailureWarnedOnce()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	bridge.clockFails = true;
	Client client(bridge.port());
	connectClient(client, cerbo);

	const QString heartbeat = QStringLiteral("N/%1/heartbeat").arg(portal);
	const qint64 now = QDateTime::currentSecsSinceEpoch();
	QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("^cannot set the clock from the Cerbo GX: ")));
	cerbo.send(publishPacket(heartbeat, heartbeatPayload(now + 100)));
	QTRY_COMPARE(bridge.clockSets.size(), 1);

	QTest::failOnWarning(QRegularExpression(QStringLiteral("cannot set the clock")));
	cerbo.send(publishPacket(heartbeat, heartbeatPayload(now + 200)));
	QTRY_COMPARE(bridge.clockSets.size(), 2);
	// Still relaying.
	QTRY_COMPARE(topicsIn(client.received).count(heartbeat), 2);
	QVERIFY(!client.closed);
}

void TestSession::guiActivityReported()
{
	const QString key = QStringLiteral("guiLastActivityUptime");
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	const Config cfg = config(cerbo.port(), false);
	Bridge bridge(cfg);
	QTRY_VERIFY(!readStatus(cfg).isEmpty());
	QVERIFY(!readStatus(cfg).contains(key));

	Client client(bridge.port());
	connectClient(client, cerbo);
	QTRY_VERIFY(readStatus(cfg).value(key).toInteger() > 0);
	const qint64 first = readStatus(cfg).value(key).toInteger();
	QVERIFY2(qAbs(first - uptimeSeconds()) <= 2, qPrintable(QString::number(first)));

	// Traffic within the interval does not rewrite the file.
	const QString keepalive = QStringLiteral("R/%1/keepalive").arg(portal);
	QTest::qWait(1100);
	client.send(publishPacket(keepalive, QByteArray()));
	QTRY_VERIFY(topicsIn(cerbo.received).contains(keepalive));
	QTest::qWait(400);
	QCOMPARE(readStatus(cfg).value(key).toInteger(), first);

	// Once the value in the file is as old as the interval, it is updated.
	bridge.status.setGuiActivityInterval(1);
	client.send(publishPacket(keepalive, QByteArray()));
	QTRY_VERIFY(readStatus(cfg).value(key).toInteger() > first);
}

void TestSession::refusedLoginReachesClient()
{
	FakeCerbo cerbo;
	cerbo.connAckCode = 5;
	QVERIFY(cerbo.listen());
	Bridge bridge(config(cerbo.port(), false));
	Client client(bridge.port());
	client.sendConnect();
	QTRY_VERIFY(client.gotConnAck());
	QCOMPARE(connAckReturnCode(client.received.first()).value_or(0), quint8(5));
}

void TestSession::refusedLoginStaysInStatus()
{
	FakeCerbo cerbo;
	cerbo.connAckCode = 5;
	QVERIFY(cerbo.listen());
	Config cfg = config(cerbo.port(), false);
	cfg.username = QStringLiteral("token/gxtouchpi/abc123");
	cfg.password = QStringLiteral("revoked");
	Bridge bridge(cfg);
	Client client(bridge.port());
	client.sendConnect();
	QTRY_VERIFY(client.gotConnAck());
	// The Cerbo closes the connection after refusing it; the refusal is what
	// the status keeps.
	cerbo.close();
	QTRY_VERIFY(client.closed);
	QTest::qWait(400);
	const QJsonObject status = readStatus(cfg);
	QCOMPARE(status.value(QStringLiteral("connected")).toBool(true), false);
	const QString error = status.value(QStringLiteral("error")).toString();
	QVERIFY2(error.startsWith(QStringLiteral("login refused: the display's pairing was removed")), qPrintable(error));
}

void TestSession::secondClientLeavingKeepsConnected()
{
	FakeCerbo cerbo;
	QVERIFY(cerbo.listen());
	const Config cfg = config(cerbo.port(), false);
	Bridge bridge(cfg);
	Client gui(bridge.port());
	connectClient(gui, cerbo);
	QTRY_VERIFY(readStatus(cfg).value(QStringLiteral("connected")).toBool());

	{
		Client second(bridge.port());
		second.sendConnect();
		QTRY_VERIFY(second.gotConnAck());
		QCOMPARE(cerbo.connections, 2);
	}
	// The bridge closed the second client's connection to the Cerbo.
	QTRY_VERIFY(cerbo.closedByBridge);
	QTest::qWait(400);
	QVERIFY(!gui.closed);
	const QJsonObject status = readStatus(cfg);
	QCOMPARE(status.value(QStringLiteral("connected")).toBool(), true);
	QCOMPARE(status.value(QStringLiteral("error")).toString(), QString());
}

Config TestSession::discoveryConfig()
{
	Config cfg = config(0, false);
	cfg.cerboHost.clear();
	cfg.tls = Config::Tls::Auto;
	cfg.password = QStringLiteral("secret");
	return cfg;
}

void TestSession::pairedCerboNeverGetsPlainMqtt()
{
	FakeCerbo plain;
	if (!plain.listen(1883))
		QSKIP("port 1883 is in use");
	const Config cfg = discoveryConfig();
	Bridge bridge(cfg);
	pair(bridge.pins, portal);
	announce(bridge.locator, portal);
	QVERIFY(bridge.locator.current());

	// Nothing listens on 8883 (or something that is not the paired Cerbo).
	QTest::ignoreMessage(QtWarningMsg,
		QRegularExpression(QStringLiteral("^cannot reach the Cerbo GX: mqtts://127\\.0\\.0\\.1:8883")));
	Client client(bridge.port());
	client.sendConnect();
	QTRY_VERIFY(readStatus(cfg).value(QStringLiteral("error")).toString().startsWith(
		QStringLiteral("mqtts://127.0.0.1:8883")));
	QTest::qWait(300);
	QCOMPARE(plain.connections, 0);
	QVERIFY(!client.gotConnAck());
}

void TestSession::plainFallbackBeforePairing()
{
	FakeCerbo plain;
	if (!plain.listen(1883))
		QSKIP("port 1883 is in use");
	{
		QTcpServer probe;
		if (!probe.listen(QHostAddress::LocalHost, 8883))
			QSKIP("port 8883 is in use");
	}
	const Config cfg = discoveryConfig();
	Bridge bridge(cfg);
	announce(bridge.locator, portal);

	Client client(bridge.port());
	client.sendConnect();
	QTRY_VERIFY(client.gotConnAck());
	QVERIFY(plain.lastConnect);
	QCOMPARE(plain.lastConnect->password.value_or(QByteArray()), cfg.password.toUtf8());
	QVERIFY(bridge.pins.keys().isEmpty());
}

void TestSession::locatorAcceptsAnyCerboBeforePairing()
{
	const Config cfg = discoveryConfig();
	PinStore pins(cfg.stateDir + QStringLiteral("/cerbo-tls.json"));
	CerboLocator locator(cfg, &pins);
	announce(locator, portal, QStringLiteral("192.0.2.8"));
	QVERIFY(locator.current());
	QCOMPARE(locator.current()->portalId, portal);
}

void TestSession::locatorUsesOnlyPairedCerbo()
{
	const Config cfg = discoveryConfig();
	PinStore pins(cfg.stateDir + QStringLiteral("/cerbo-tls.json"));
	pair(pins, portal);
	CerboLocator locator(cfg, &pins);
	const QString other = QStringLiteral("c0619abfffff");

	QTest::ignoreMessage(QtWarningMsg,
		qPrintable(QStringLiteral("ignoring GX device %1 at %2: not the Cerbo this display is tied to (%3) - delete %4 "
			"to use another").arg(other, QStringLiteral("192.0.2.7"), portal, pins.file())));
	announce(locator, other, QStringLiteral("192.0.2.7"));
	QVERIFY(!locator.current());
	// Warned about once, not on every search round.
	QTest::failOnWarning(QRegularExpression(QStringLiteral("ignoring GX device")));
	announce(locator, other, QStringLiteral("192.0.2.7"));
	QVERIFY(!locator.current());

	announce(locator, portal.toUpper(), QStringLiteral("192.0.2.8"));
	QVERIFY(locator.current());
	QCOMPARE(locator.current()->host, QStringLiteral("192.0.2.8"));
}

void TestSession::locatorWithPortalIdIgnoresPairing()
{
	Config cfg = discoveryConfig();
	const QString other = QStringLiteral("c0619abfffff");
	cfg.portalId = other;
	PinStore pins(cfg.stateDir + QStringLiteral("/cerbo-tls.json"));
	pair(pins, portal);
	CerboLocator locator(cfg, &pins);

	announce(locator, portal, QStringLiteral("192.0.2.8"));
	QVERIFY(!locator.current());
	announce(locator, other, QStringLiteral("192.0.2.7"));
	QVERIFY(locator.current());
	QCOMPARE(locator.current()->portalId, other);
	// Not paired yet: pinned on first use, plain MQTT if it has no TLS.
	QVERIFY(!pins.hasPin(other));
}

QTEST_GUILESS_MAIN(TestSession)
#include "tst_session.moc"
