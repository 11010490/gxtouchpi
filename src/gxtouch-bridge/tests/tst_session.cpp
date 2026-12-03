// End-to-end tests: a raw MQTT client (standing in for gui-v2) talks to the
// bridge, which relays to a fake Cerbo broker.

#include "session.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace mqtt;

namespace {

const QString portal = QStringLiteral("c0619ab12345");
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
			m_socket = m_server.nextPendingConnection();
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

	quint8 connAckCode = 0;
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

private:
	QTcpSocket m_socket;
	PacketReader m_reader;
};

// The bridge as main() wires it up.
struct Bridge {
	explicit Bridge(const Config &config)
		: display(config.backlightClassDir, config.stateDir + QStringLiteral("/display.json"))
		, pins(config.stateDir + QStringLiteral("/cerbo-tls.json"))
		, status(config.statusFile, config.expectedVenus)
		, locator(config)
	{
		server.listen(QHostAddress::LocalHost, 0);
		QObject::connect(&server, &QTcpServer::newConnection, &server, [this, config] {
			while (QTcpSocket *socket = server.nextPendingConnection())
				new ProxySession(socket, config, &locator, &pins, &display, &status, &server);
		});
	}

	quint16 port() const { return server.serverPort(); }

	DisplaySettings display;
	PinStore pins;
	StatusFile status;
	CerboLocator locator;
	QTcpServer server;
};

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

private:
	Config config(quint16 cerboPort, bool withBacklight);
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

	Bridge bridge(config(cerboPort, false));
	Client client(bridge.port());
	client.sendConnect();
	QTest::qWait(700);
	QVERIFY(!client.gotConnAck());

	FakeCerbo cerbo;
	QVERIFY(cerbo.listen(cerboPort));
	QTRY_VERIFY_WITH_TIMEOUT(client.gotConnAck(), 12000);
	QVERIFY(cerbo.lastConnect);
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

QTEST_GUILESS_MAIN(TestSession)
#include "tst_session.moc"
