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
	void certificatePinnedOnFirstUseAndChangeRefused();
	void plainFallbackWhenTlsPortClosed();
	void noPlainFallbackAfterTlsFailure();

private:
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

void TestUpstream::certificatePinnedOnFirstUseAndChangeRefused()
{
	PinStore pins(m_dir.filePath(QStringLiteral("pins.json")));
	const QString portal = QStringLiteral("c0619ab12345");

	for (const bool sameCertificate : { true, true, false }) {
		QSslServer server;
		QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
		tls.setLocalCertificate(sameCertificate ? m_certA : m_certB);
		tls.setPrivateKey(sameCertificate ? m_keyA : m_keyB);
		server.setSslConfiguration(tls);
		QVERIFY(server.listen(QHostAddress::LocalHost, 0));

		UpstreamConnector connector({ { QStringLiteral("127.0.0.1"), server.serverPort(), true } }, portal, &pins);
		QSignalSpy connected(&connector, &UpstreamConnector::connected);
		QSignalSpy failed(&connector, &UpstreamConnector::failed);
		connector.start();
		QTRY_VERIFY(connected.count() + failed.count() == 1);
		if (sameCertificate) {
			QCOMPARE(connected.count(), 1);
			delete connector.takeSocket();
		} else {
			QCOMPARE(failed.count(), 1);
			QVERIFY2(failed.first().first().toString().contains(QStringLiteral("certificate changed")),
				qPrintable(failed.first().first().toString()));
		}
	}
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
