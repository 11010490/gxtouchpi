#include "mqtt.h"

#include <QRandomGenerator>
#include <QTest>

using namespace mqtt;

class TestMqtt : public QObject {
	Q_OBJECT
private Q_SLOTS:
	void readerSplitsStreamAtAnyChunking();
	void readerRejectsOverlongLength();
	void publishRoundTrip_data();
	void publishRoundTrip();
	void connectGetsCredentials();
	void subscribeFilters();
	void acks();
	void topicMatching_data();
	void topicMatching();
};

void TestMqtt::readerSplitsStreamAtAnyChunking()
{
	// Remaining lengths of 1, 2 and 3 bytes plus an empty body.
	QList<Packet> packets;
	packets << makePublish({ QStringLiteral("N/abc/system/0/Serial"), "{\"value\":\"abc\"}", 0, true, false, 0 });
	packets << makePublish({ QStringLiteral("N/abc/x"), QByteArray(200, 'a'), 1, false, false, 42 });
	packets << makePublish({ QStringLiteral("N/abc/y"), QByteArray(20000, 'b'), 0, false, false, 0 });
	Packet ping;
	ping.header = quint8(Type::PingReq) << 4;
	packets << ping;

	QByteArray stream;
	for (const Packet &p : packets)
		stream += p.serialize();

	for (int round = 0; round < 50; ++round) {
		PacketReader reader;
		QList<Packet> out;
		qsizetype pos = 0;
		while (pos < stream.size()) {
			const qsizetype chunk = round == 0 ? 1 : QRandomGenerator::global()->bounded(1, 5000);
			reader.append(stream.mid(pos, chunk));
			pos += chunk;
			while (const auto p = reader.next())
				out << *p;
		}
		QVERIFY(!reader.hasError());
		QCOMPARE(out.size(), packets.size());
		for (int i = 0; i < packets.size(); ++i) {
			QCOMPARE(out[i].header, packets[i].header);
			QCOMPARE(out[i].body, packets[i].body);
		}
	}
}

void TestMqtt::readerRejectsOverlongLength()
{
	PacketReader reader;
	reader.append(QByteArray::fromHex("30ffffffff7f"));
	QVERIFY(!reader.next());
	QVERIFY(reader.hasError());

	PacketReader small(10);
	small.append(QByteArray::fromHex("3020"));	// 32 bytes > limit
	QVERIFY(!small.next());
	QVERIFY(small.hasError());
}

void TestMqtt::publishRoundTrip_data()
{
	QTest::addColumn<int>("qos");
	QTest::addColumn<bool>("retain");
	QTest::newRow("qos0") << 0 << false;
	QTest::newRow("qos1 retained") << 1 << true;
	QTest::newRow("qos2") << 2 << false;
}

void TestMqtt::publishRoundTrip()
{
	QFETCH(int, qos);
	QFETCH(bool, retain);
	const Publish in { QStringLiteral("W/c0619ab1/settings/0/Settings/Gui/Brightness"), "{\"value\":7}",
		quint8(qos), retain, false, quint16(qos ? 1234 : 0) };
	const auto out = parsePublish(makePublish(in));
	QVERIFY(out);
	QCOMPARE(out->topic, in.topic);
	QCOMPARE(out->payload, in.payload);
	QCOMPARE(out->qos, in.qos);
	QCOMPARE(out->retain, in.retain);
	QCOMPARE(out->packetId, in.packetId);
}

void TestMqtt::connectGetsCredentials()
{
	Connect in;
	in.protocolName = "MQTT";
	in.protocolLevel = 4;
	in.keepAlive = 60;
	in.clientId = "gui-v2-xyz";
	in.hasWill = true;
	in.willQos = 1;
	in.willTopic = "W/x";
	in.willMessage = "gone";

	auto parsed = parseConnect(makeConnect(in));
	QVERIFY(parsed);
	QVERIFY(!parsed->username);
	QVERIFY(!parsed->password);

	parsed->username = "gxtouch";
	parsed->password = "p@ss word";
	const auto out = parseConnect(makeConnect(*parsed));
	QVERIFY(out);
	QCOMPARE(out->clientId, in.clientId);
	QCOMPARE(out->keepAlive, in.keepAlive);
	QVERIFY(out->cleanSession);
	QVERIFY(out->hasWill);
	QCOMPARE(out->willQos, quint8(1));
	QCOMPARE(out->willTopic, in.willTopic);
	QCOMPARE(out->willMessage, in.willMessage);
	QCOMPARE(out->username.value_or(QByteArray()), QByteArray("gxtouch"));
	QCOMPARE(out->password.value_or(QByteArray()), QByteArray("p@ss word"));
}

void TestMqtt::subscribeFilters()
{
	Packet packet;
	packet.header = quint8(Type::Subscribe) << 4 | 0x02;
	packet.body = QByteArray::fromHex("0007") + QByteArray::fromHex("0007") + "N/abc/#" + QByteArray::fromHex("00")
		+ QByteArray::fromHex("0013") + "N/+/system/0/Serial" + QByteArray::fromHex("01");
	const auto subscribe = parseSubscribe(packet);
	QVERIFY(subscribe);
	QCOMPARE(subscribe->packetId, quint16(7));
	QCOMPARE(subscribe->filters, QStringList({ QStringLiteral("N/abc/#"), QStringLiteral("N/+/system/0/Serial") }));

	packet.body.chop(1);	// QoS byte missing
	QVERIFY(!parseSubscribe(packet));
}

void TestMqtt::acks()
{
	const Packet rel = makeAck(Type::PubRel, 513);
	QCOMPARE(rel.serialize(), QByteArray::fromHex("62020201"));
	QCOMPARE(ackPacketId(rel).value_or(0), quint16(513));
	QVERIFY(!ackPacketId(makePublish({})));

	Packet connAck;
	connAck.header = quint8(Type::ConnAck) << 4;
	connAck.body = QByteArray::fromHex("0005");
	QCOMPARE(connAckReturnCode(connAck).value_or(0), quint8(5));
}

void TestMqtt::topicMatching_data()
{
	QTest::addColumn<QString>("filter");
	QTest::addColumn<QString>("topic");
	QTest::addColumn<bool>("matches");
	QTest::newRow("exact") << "N/a/b" << "N/a/b" << true;
	QTest::newRow("hash") << "N/abc/#" << "N/abc/settings/0/Settings/Gui/Brightness" << true;
	QTest::newRow("hash parent") << "N/abc/#" << "N/abc" << true;
	QTest::newRow("hash other portal") << "N/abc/#" << "N/abd/x" << false;
	QTest::newRow("plus") << "N/+/system/0/Serial" << "N/abc/system/0/Serial" << true;
	QTest::newRow("plus one level only") << "N/+/Serial" << "N/abc/system/Serial" << false;
	QTest::newRow("shorter topic") << "N/abc/x/y" << "N/abc/x" << false;
	QTest::newRow("longer topic") << "N/abc/x" << "N/abc/x/y" << false;
	QTest::newRow("dollar") << "#" << "$SYS/broker" << false;
}

void TestMqtt::topicMatching()
{
	QFETCH(QString, filter);
	QFETCH(QString, topic);
	QFETCH(bool, matches);
	QCOMPARE(topicMatches(filter, topic), matches);
}

QTEST_GUILESS_MAIN(TestMqtt)
#include "tst_mqtt.moc"
