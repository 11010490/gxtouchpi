// Connecting to the Cerbo: certificate pinning and the plain-MQTT fallback.

#include "upstream.h"

#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>

namespace {

// Self-signed like the one Venus OS creates in /data/keys.
bool makeCertificate(const QString &dir, const QString &name, QSslCertificate *certificate, QSslKey *key)
{
	const QString certFile = dir + u'/' + name + QStringLiteral(".crt");
	const QString keyFile = dir + u'/' + name + QStringLiteral(".key");
	const int rc = QProcess::execute(QStringLiteral("openssl"),
		{ QStringLiteral("req"), QStringLiteral("-x509"), QStringLiteral("-newkey"), QStringLiteral("rsa:2048"),
			QStringLiteral("-nodes"), QStringLiteral("-days"), QStringLiteral("1"),
			QStringLiteral("-subj"), QStringLiteral("/CN=venus.local"),
			QStringLiteral("-keyout"), keyFile, QStringLiteral("-out"), certFile });
	if (rc != 0)
		return false;
	QFile c(certFile), k(keyFile);
	if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly))
		return false;
	*certificate = QSslCertificate(c.readAll());
	*key = QSslKey(k.readAll(), QSsl::Rsa);
	return !certificate->isNull() && !key->isNull();
}

quint16 closedPort()
{
	QTcpServer probe;
	probe.listen(QHostAddress::LocalHost, 0);
	return probe.serverPort();
}

} // namespace

class TestUpstream : public QObject {
	Q_OBJECT
private Q_SLOTS:
	void initTestCase();
	void endpointsForTlsMode_data();
	void endpointsForTlsMode();
	void certificatePinnedOnFirstUseAndChangeRefused();
	void unidentifiedCerboMustMatchPin();
	void plainFallbackWhenTlsPortClosed();
	void noPlainFallbackAfterTlsFailure();

private:
	QString connectTls(bool certificateA, const QString &portalId, PinStore *pins);

	QTemporaryDir m_dir;
	QSslCertificate m_certA, m_certB;
	QSslKey m_keyA, m_keyB;
};

void TestUpstream::initTestCase()
{
	if (!QSslSocket::supportsSsl())
		QSKIP("Qt has no TLS backend");
	if (!makeCertificate(m_dir.path(), QStringLiteral("a"), &m_certA, &m_keyA)
		|| !makeCertificate(m_dir.path(), QStringLiteral("b"), &m_certB, &m_keyB))
		QSKIP("openssl is needed to create test certificates");
}

// Connects to a TLS server with certificate A or B: an empty string when
// connected, else the failure reason.
QString TestUpstream::connectTls(bool certificateA, const QString &portalId, PinStore *pins)
{
	QSslServer server;
	QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
	tls.setLocalCertificate(certificateA ? m_certA : m_certB);
	tls.setPrivateKey(certificateA ? m_keyA : m_keyB);
	server.setSslConfiguration(tls);
	if (!server.listen(QHostAddress::LocalHost, 0))
		return QStringLiteral("cannot listen");

	UpstreamConnector connector({ { QStringLiteral("127.0.0.1"), server.serverPort(), true } }, portalId, pins);
	QSignalSpy connected(&connector, &UpstreamConnector::connected);
	QSignalSpy failed(&connector, &UpstreamConnector::failed);
	connector.start();
	if (!QTest::qWaitFor([&] { return connected.count() + failed.count() > 0; }, 10000))
		return QStringLiteral("no result");
	if (!failed.isEmpty())
		return failed.first().first().toString();
	delete connector.takeSocket();
	return {};
}

void TestUpstream::endpointsForTlsMode_data()
{
	QTest::addColumn<int>("tls");
	QTest::addColumn<int>("port");
	QTest::addColumn<bool>("pinned");
	QTest::addColumn<QString>("expected");

	const int autoTls = int(Config::Tls::Auto);
	QTest::newRow("auto, not paired") << autoTls << 0 << false
									  << QStringLiteral("mqtts://cerbo:8883 mqtt://cerbo:1883");
	QTest::newRow("auto, paired") << autoTls << 0 << true << QStringLiteral("mqtts://cerbo:8883");
	QTest::newRow("auto, paired, port 1883") << autoTls << 1883 << true << QStringLiteral("mqtts://cerbo:8883");
	QTest::newRow("auto, paired, port 8884") << autoTls << 8884 << true << QStringLiteral("mqtts://cerbo:8884");
	QTest::newRow("auto, not paired, port 1883") << autoTls << 1883 << false << QStringLiteral("mqtt://cerbo:1883");
	QTest::newRow("on") << int(Config::Tls::On) << 0 << false << QStringLiteral("mqtts://cerbo:8883");
	QTest::newRow("off, paired") << int(Config::Tls::Off) << 0 << true << QStringLiteral("mqtt://cerbo:1883");
}

void TestUpstream::endpointsForTlsMode()
{
	QFETCH(int, tls);
	QFETCH(int, port);
	QFETCH(bool, pinned);
	QFETCH(QString, expected);

	Config config;
	config.tls = Config::Tls(tls);
	config.port = quint16(port);
	CerboInfo cerbo;
	cerbo.host = QStringLiteral("cerbo");
	QStringList endpoints;
	for (const Endpoint &endpoint : endpointsFor(cerbo, config, pinned))
		endpoints << endpoint.toString();
	QCOMPARE(endpoints.join(u' '), expected);
}

void TestUpstream::certificatePinnedOnFirstUseAndChangeRefused()
{
	PinStore pins(m_dir.filePath(QStringLiteral("pins.json")));
	const QString portal = QStringLiteral("c0619ab12345");

	QVERIFY(!pins.hasPin(portal));
	QCOMPARE(connectTls(true, portal, &pins), QString());
	QVERIFY(pins.hasPin(portal));
	QCOMPARE(connectTls(true, portal, &pins), QString());
	const QString error = connectTls(false, portal, &pins);
	QVERIFY2(error.contains(QStringLiteral("certificate changed")), qPrintable(error));
}

void TestUpstream::unidentifiedCerboMustMatchPin()
{
	// Before pairing, a Cerbo without known portal ID (venus.local) is pinned
	// under its host name.
	PinStore fresh(m_dir.filePath(QStringLiteral("pins-unidentified-fresh.json")));
	QVERIFY(!fresh.hasPin(QString()));
	QCOMPARE(connectTls(true, QString(), &fresh), QString());
	QCOMPARE(fresh.keys(), QStringList { QStringLiteral("127.0.0.1") });
	QVERIFY(fresh.hasPin(QString()));

	// Once paired, it has to be a paired Cerbo, and it gets no pin of its own.
	PinStore pins(m_dir.filePath(QStringLiteral("pins-unidentified.json")));
	const QString portal = QStringLiteral("c0619ab12345");
	QCOMPARE(connectTls(true, portal, &pins), QString());
	QVERIFY(pins.hasPin(QString()));
	QVERIFY(pins.hasPin(portal.toUpper()));
	QVERIFY(!pins.hasPin(QStringLiteral("c0619ab99999")));
	QCOMPARE(connectTls(true, QString(), &pins), QString());
	const QString error = connectTls(false, QString(), &pins);
	QVERIFY2(error.contains(QStringLiteral("certificate changed")), qPrintable(error));
	QCOMPARE(pins.keys(), QStringList { portal });
}

void TestUpstream::plainFallbackWhenTlsPortClosed()
{
	PinStore pins(m_dir.filePath(QStringLiteral("pins-fallback.json")));
	QTcpServer plain;
	QVERIFY(plain.listen(QHostAddress::LocalHost, 0));

	UpstreamConnector connector({ { QStringLiteral("127.0.0.1"), closedPort(), true },
									{ QStringLiteral("127.0.0.1"), plain.serverPort(), false } },
		QStringLiteral("x"), &pins);
	QSignalSpy connected(&connector, &UpstreamConnector::connected);
	connector.start();
	QTRY_COMPARE(connected.count(), 1);
	const auto endpoint = connected.first().first().value<Endpoint>();
	QCOMPARE(endpoint.port, plain.serverPort());
	QVERIFY(!endpoint.tls);
	delete connector.takeSocket();
}

void TestUpstream::noPlainFallbackAfterTlsFailure()
{
	PinStore pins(m_dir.filePath(QStringLiteral("pins-nofallback.json")));
	// Something answers on the TLS port, but not with TLS.
	QTcpServer notTls;
	QVERIFY(notTls.listen(QHostAddress::LocalHost, 0));
	connect(&notTls, &QTcpServer::newConnection, this, [&notTls] {
		QTcpSocket *socket = notTls.nextPendingConnection();
		socket->write("HTTP/1.0 400 Bad Request\r\n\r\n");
		socket->disconnectFromHost();
	});
	QTcpServer plain;
	QVERIFY(plain.listen(QHostAddress::LocalHost, 0));

	UpstreamConnector connector({ { QStringLiteral("127.0.0.1"), notTls.serverPort(), true },
									{ QStringLiteral("127.0.0.1"), plain.serverPort(), false } },
		QStringLiteral("y"), &pins);
	QSignalSpy connected(&connector, &UpstreamConnector::connected);
	QSignalSpy failed(&connector, &UpstreamConnector::failed);
	connector.start();
	QTRY_COMPARE(failed.count(), 1);
	QTest::qWait(200);
	QCOMPARE(connected.count(), 0);
	QVERIFY(!plain.hasPendingConnections());
}

QTEST_GUILESS_MAIN(TestUpstream)
#include "tst_upstream.moc"
