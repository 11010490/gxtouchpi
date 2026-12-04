// Pairing with the Cerbo: a fake Cerbo with an MQTT broker (FlashMQ with
// dbus-flashmq and venus-platform's tokens) and the HTTPS pairing endpoint.

#include "pairing.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QTest>
#include <QUrlQuery>

#include <memory>

using namespace mqtt;

namespace {

const QString portal = QStringLiteral("c0619ab12345");
const QString deviceId = QStringLiteral("abc123");
const QString tokenName = QStringLiteral("token/gxtouchpi/abc123");
const QString tokenPassword = QStringLiteral("t0ken-pass");
const QString enableTopic = QStringLiteral("W/%1/platform/0/Tokens/Pairing/Enable").arg(portal);
const QString removeTopic = QStringLiteral("W/%1/platform/0/Tokens/Remove").arg(portal);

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

// The Cerbo: its MQTT broker and its web server.
class FakeCerbo : public QObject {
public:
	FakeCerbo(const QSslCertificate &certificate, const QSslKey &key)
	{
		QObject::connect(&m_mqtt, &QTcpServer::newConnection, this, [this] {
			while (QTcpSocket *socket = m_mqtt.nextPendingConnection())
				serveMqtt(socket);
		});
		QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
		tls.setLocalCertificate(certificate);
		tls.setPrivateKey(key);
		m_web.setSslConfiguration(tls);
		QObject::connect(&m_web, &QTcpServer::pendingConnectionAvailable, this, [this] {
			while (QTcpSocket *socket = m_web.nextPendingConnection())
				serveHttp(socket);
		});
	}

	bool listen() { return m_mqtt.listen(QHostAddress::LocalHost, 0) && m_web.listen(QHostAddress::LocalHost, 0); }
	quint16 mqttPort() const { return m_mqtt.serverPort(); }
	quint16 webPort() const { return m_web.serverPort(); }

	// Logins the broker accepts.
	QHash<QString, QString> users { { QStringLiteral("gxtouch"), QStringLiteral("secret") } };
	bool pairingMode = false;
	int httpStatus = 0;	// 0: 200 in pairing mode, else 403
	QList<Connect> connects;
	QList<Publish> writes;	// with R/ requests
	QStringList writers;	// who sent each of them
	QList<QUrlQuery> tokenRequests;

private:
	void serveMqtt(QTcpSocket *socket)
	{
		auto reader = std::make_shared<PacketReader>();
		auto user = std::make_shared<QString>();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, reader, user] {
			reader->append(socket->readAll());
			while (const auto packet = reader->next()) {
				if (packet->type() == Type::Connect) {
					const auto connect = parseConnect(*packet);
					connects << *connect;
					*user = QString::fromUtf8(connect->username.value_or(QByteArray()));
					const bool ok = users.value(*user) == QString::fromUtf8(connect->password.value_or(QByteArray("\n")));
					Packet connAck;
					connAck.header = quint8(Type::ConnAck) << 4;
					connAck.body = QByteArray(1, 0) + QByteArray(1, char(ok ? 0 : 5));
					socket->write(connAck.serialize());
				} else if (const auto subscribe = parseSubscribe(*packet)) {
					// dbus-flashmq always publishes the serial (the portal ID).
					if (subscribe->filters.contains(QStringLiteral("N/+/system/0/Serial")))
						socket->write(notification(QStringLiteral("system/0/Serial"), portal).serialize());
				} else if (const auto publish = parsePublish(*packet)) {
					writes << *publish;
					writers << *user;
					// venus-platform ignores token management from a paired device's login.
					const bool manager = !user->startsWith(u"token/");
					if (publish->topic == enableTopic && manager)
						pairingMode = true;
					if (publish->topic == removeTopic && manager)
						users.remove(QJsonDocument::fromJson(publish->payload).object().value(QStringLiteral("value")).toString());
					if (publish->qos == 1)
						socket->write(makeAck(Type::PubAck, publish->packetId).serialize());
					if (publish->topic == QStringLiteral("R/%1/platform/0/Tokens/Pairing/CountDown").arg(portal))
						socket->write(notification(QStringLiteral("platform/0/Tokens/Pairing/CountDown"),
							pairingMode ? 119 : 0).serialize());
					if (publish->topic == QStringLiteral("R/%1/platform/0/Tokens/Users").arg(portal))
						socket->write(notification(QStringLiteral("platform/0/Tokens/Users"), tokenUsers()).serialize());
				}
			}
		});
	}

	static Packet notification(const QString &path, const QJsonValue &value)
	{
		Publish publish;
		publish.topic = QStringLiteral("N/%1/%2").arg(portal, path);
		publish.payload = QJsonDocument(QJsonObject { { QStringLiteral("value"), value } }).toJson(QJsonDocument::Compact);
		return makePublish(publish);
	}

	// As venus-platform publishes it: a JSON list in a string.
	QString tokenUsers() const
	{
		QJsonArray list;
		for (const QString &name : users.keys()) {
			if (name.startsWith(u"token/"))
				list.append(QJsonObject { { QStringLiteral("token_name"), name } });
		}
		return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
	}

	void serveHttp(QTcpSocket *socket)
	{
		auto request = std::make_shared<QByteArray>();
		QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, request] {
			request->append(socket->readAll());
			const qsizetype end = request->indexOf("\r\n\r\n");
			if (end < 0)
				return;
			qsizetype length = 0;
			for (const QByteArray &line : request->left(end).split('\n')) {
				if (line.toLower().startsWith("content-length:"))
					length = line.mid(15).trimmed().toLongLong();
			}
			if (request->size() < end + 4 + length)
				return;
			tokenRequests << QUrlQuery(QString::fromUtf8(request->mid(end + 4, length)));
			const int status = httpStatus ? httpStatus : pairingMode ? 200 : 403;
			QByteArray body;
			if (status == 200) {
				users.insert(tokenName, tokenPassword);
				body = QJsonDocument(QJsonObject { { QStringLiteral("token_name"), tokenName },
					{ QStringLiteral("password"), tokenPassword } }).toJson(QJsonDocument::Compact);
			}
			socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\n"
				"Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
			socket->disconnectFromHost();
			request->clear();
		});
	}

	QTcpServer m_mqtt;
	QSslServer m_web;
};

QStringList topicsOf(const QList<Publish> &publishes)
{
	QStringList topics;
	for (const Publish &p : publishes)
		topics << p.topic;
	return topics;
}

} // namespace

class TestPairing : public QObject {
	Q_OBJECT
private Q_SLOTS:
	void initTestCase();
	void init();
	void pairsWithCurrentLogin();
	void waitsForPairingModeWithoutLogin();
	void changedWebCertificateRefused();
	void olderVenusOsReported();
	void unpairRemovesTokenOnCerbo();
	void unpairWithoutPasswordNamesTheTokenToUnpair();

private:
	Config config(const FakeCerbo &cerbo);
	// finished(ok, message) of a pairing run.
	std::pair<bool, QString> run(const Config &config, bool pair);

	QTemporaryDir m_certDir;
	QSslCertificate m_cert, m_otherCert;
	QSslKey m_key, m_otherKey;
	std::unique_ptr<QTemporaryDir> m_dir;
};

void TestPairing::initTestCase()
{
	if (!QSslSocket::supportsSsl())
		QSKIP("Qt has no TLS backend");
	if (!makeCertificate(m_certDir.path(), QStringLiteral("a"), &m_cert, &m_key)
		|| !makeCertificate(m_certDir.path(), QStringLiteral("b"), &m_otherCert, &m_otherKey))
		QSKIP("openssl is needed to create test certificates");
}

void TestPairing::init()
{
	m_dir = std::make_unique<QTemporaryDir>();
}

Config TestPairing::config(const FakeCerbo &cerbo)
{
	Config config;
	config.cerboHost = QStringLiteral("127.0.0.1");
	config.portalId = portal;
	config.password = QStringLiteral("secret");
	config.tls = Config::Tls::Off;
	config.port = cerbo.mqttPort();
	config.webPort = cerbo.webPort();
	config.stateDir = m_dir->path();
	return config;
}

std::pair<bool, QString> TestPairing::run(const Config &config, bool pair)
{
	PinStore pins(config.stateDir + QStringLiteral("/cerbo-tls.json"));
	PinStore webPins(config.stateDir + QStringLiteral("/cerbo-web-tls.json"));
	CerboLocator locator(config, &pins);
	Pairing pairing(config, &locator, &pins, &webPins);
	pairing.setTiming(50, 5000);
	QSignalSpy finished(&pairing, &Pairing::finished);
	if (pair)
		pairing.pair(deviceId);
	else
		pairing.unpair();
	if (!QTest::qWaitFor([&] { return !finished.isEmpty(); }, 10000))
		return { false, QStringLiteral("no result") };
	return { finished.first().at(0).toBool(), finished.first().at(1).toString() };
}

void TestPairing::pairsWithCurrentLogin()
{
	FakeCerbo cerbo(m_cert, m_key);
	QVERIFY(cerbo.listen());
	Config cfg = config(cerbo);
	cfg.portalId.clear();	// learnt from N/<portal id>/system/0/Serial
	const auto [ok, message] = run(cfg, true);
	QVERIFY2(ok, qPrintable(message));

	QVERIFY(topicsOf(cerbo.writes).contains(enableTopic));
	QCOMPARE(cerbo.tokenRequests.size(), 1);
	QCOMPARE(cerbo.tokenRequests.first().queryItemValue(QStringLiteral("role")), QStringLiteral("gxtouchpi"));
	QCOMPARE(cerbo.tokenRequests.first().queryItemValue(QStringLiteral("device_id")), deviceId);
	// The new login was tried before it was kept.
	QCOMPARE(cerbo.connects.last().username.value_or(QByteArray()), tokenName.toUtf8());

	QFile file(Pairing::file(cfg));
	QCOMPARE(file.permissions() & ~(QFileDevice::ReadUser | QFileDevice::WriteUser),
		QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	Config stored;
	QString error;
	QVERIFY2(stored.loadFile(file.fileName(), &error), qPrintable(error));
	QCOMPARE(stored.username, tokenName);
	QCOMPARE(stored.password, tokenPassword);
	QVERIFY(PinStore(cfg.stateDir + QStringLiteral("/cerbo-web-tls.json")).hasPin(portal));
}

void TestPairing::waitsForPairingModeWithoutLogin()
{
	FakeCerbo cerbo(m_cert, m_key);
	QVERIFY(cerbo.listen());
	Config cfg = config(cerbo);
	cfg.password.clear();
	// Someone switches pairing mode on at the Cerbo a little later.
	QTimer::singleShot(300, &cerbo, [&] { cerbo.pairingMode = true; });
	const auto [ok, message] = run(cfg, true);
	QVERIFY2(ok, qPrintable(message));
	QVERIFY(cerbo.tokenRequests.size() > 1);
	QVERIFY(!topicsOf(cerbo.writes).contains(enableTopic));
	QVERIFY(QFile::exists(Pairing::file(cfg)));
}

void TestPairing::changedWebCertificateRefused()
{
	FakeCerbo cerbo(m_cert, m_key);
	QVERIFY(cerbo.listen());
	const Config cfg = config(cerbo);
	PinStore(cfg.stateDir + QStringLiteral("/cerbo-web-tls.json"))
		.check(portal, QString(), m_otherCert.digest(QCryptographicHash::Sha256));
	const auto [ok, message] = run(cfg, true);
	QVERIFY(!ok);
	QVERIFY2(message.contains(QStringLiteral("certificate changed")), qPrintable(message));
	QVERIFY(cerbo.tokenRequests.isEmpty());
	QVERIFY(!QFile::exists(Pairing::file(cfg)));
}

void TestPairing::olderVenusOsReported()
{
	FakeCerbo cerbo(m_cert, m_key);
	QVERIFY(cerbo.listen());
	cerbo.httpStatus = 404;
	const auto [ok, message] = run(config(cerbo), true);
	QVERIFY(!ok);
	QVERIFY2(message.contains(QStringLiteral("Venus OS 3.80")), qPrintable(message));
}

void TestPairing::unpairRemovesTokenOnCerbo()
{
	FakeCerbo cerbo(m_cert, m_key);
	QVERIFY(cerbo.listen());
	const Config cfg = config(cerbo);
	QVERIFY(run(cfg, true).first);

	const auto [ok, message] = run(cfg, false);
	QVERIFY2(ok, qPrintable(message));
	QVERIFY2(message.startsWith(QStringLiteral("unpaired")), qPrintable(message));
	// With the password: the Cerbo ignores a token removing tokens.
	const qsizetype remove = topicsOf(cerbo.writes).indexOf(removeTopic);
	QVERIFY(remove >= 0);
	QCOMPARE(cerbo.writers.at(remove), QStringLiteral("gxtouch"));
	QVERIFY(!cerbo.users.contains(tokenName));
	QVERIFY(!QFile::exists(Pairing::file(cfg)));
}

void TestPairing::unpairWithoutPasswordNamesTheTokenToUnpair()
{
	FakeCerbo cerbo(m_cert, m_key);
	QVERIFY(cerbo.listen());
	Config cfg = config(cerbo);
	QVERIFY(run(cfg, true).first);
	cfg.password.clear();	// removed from the SD card after pairing

	const auto [ok, message] = run(cfg, false);
	QVERIFY(ok);
	// The Cerbo acknowledged the request but kept the token: the display says
	// so, and which one to unpair there.
	QVERIFY(cerbo.users.contains(tokenName));
	QVERIFY2(message.contains(QStringLiteral("not on the Cerbo")) && message.contains(tokenName)
			&& message.contains(QStringLiteral("Unpair")),
		qPrintable(message));
	QVERIFY(!QFile::exists(Pairing::file(cfg)));
}

QTEST_GUILESS_MAIN(TestPairing)
#include "tst_pairing.moc"
