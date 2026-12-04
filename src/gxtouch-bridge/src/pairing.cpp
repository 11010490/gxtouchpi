#include "pairing.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QSaveFile>
#include <QSslCertificate>
#include <QUrlQuery>

#include <algorithm>
#include <memory>

using mqtt::Type;

namespace {

const QString serialTopicFilter = QStringLiteral("N/+/system/0/Serial");
constexpr quint16 writePacketId = 1;

mqtt::Packet subscribePacket(const QString &filter)
{
	const QByteArray f = filter.toUtf8();
	mqtt::Packet packet;
	packet.header = quint8(Type::Subscribe) << 4 | 0x02;
	packet.body = QByteArray::fromHex("0001");
	packet.body.append(char(f.size() >> 8)).append(char(f.size() & 0xff)).append(f).append(char(0));
	return packet;
}

bool isDeviceId(const QString &id)
{
	return !id.isEmpty() && id.size() <= 64 && std::all_of(id.cbegin(), id.cend(), [](QChar c) {
		return c.isDigit() || (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z');
	});
}

bool hasLineBreak(const QString &value)
{
	return value.contains(u'\n') || value.contains(u'\r');
}

} // namespace

CerboLogin::CerboLogin(const Config &config, const CerboInfo &cerbo, PinStore *pins, QObject *parent)
	: QObject(parent)
	, m_config(config)
	, m_cerbo(cerbo)
	, m_pins(pins)
	, m_portalId(cerbo.portalId)
{
	m_timeout.setSingleShot(true);
	m_timeout.setInterval(20000);
	connect(&m_timeout, &QTimer::timeout, this, [this] {
		switch (m_state) {
		case State::AwaitPortalId:
			done(QStringLiteral("the Cerbo's portal ID is unknown: set CERBO_PORTAL_ID in gxtouch.txt"));
			break;
		case State::AwaitConfirmation:
			done(QStringLiteral("the Cerbo did not carry out the request"));
			break;
		default:
			done(QStringLiteral("the Cerbo GX did not answer in time"));
		}
	});
}

void CerboLogin::confirmWith(const QString &path, Confirmed confirmed)
{
	m_confirmPath = path;
	m_confirmed = std::move(confirmed);
}

void CerboLogin::start(const QString &username, const QString &password, const QString &writePath,
	const QByteArray &payload)
{
	m_writePath = writePath;
	m_payload = payload;
	mqtt::Connect packet;
	packet.protocolName = "MQTT";
	packet.protocolLevel = 4;
	packet.keepAlive = 60;
	packet.clientId = "gxtouch-pair";
	packet.username = username.toUtf8();
	packet.password = password.toUtf8();
	m_connect = mqtt::makeConnect(packet).serialize();

	m_timeout.start();
	m_connector = new UpstreamConnector(endpointsFor(m_cerbo, m_config, m_pins->hasPin(m_portalId)), m_portalId,
		m_pins, this);
	connect(m_connector, &UpstreamConnector::connected, this, [this] {
		m_socket = m_connector->takeSocket();
		m_connector->deleteLater();
		m_socket->setParent(this);
		connect(m_socket, &QTcpSocket::readyRead, this, &CerboLogin::onData);
		connect(m_socket, &QTcpSocket::disconnected, this,
			[this] { done(QStringLiteral("the Cerbo GX closed the connection")); });
		m_state = State::AwaitConnAck;
		m_socket->write(m_connect);
		if (m_socket->bytesAvailable())
			onData();
	});
	connect(m_connector, &UpstreamConnector::failed, this, [this](const QString &reason) {
		m_connector->deleteLater();
		done(reason);
	});
	m_connector->start();
}

void CerboLogin::onData()
{
	m_reader.append(m_socket->readAll());
	while (const auto packet = m_reader.next()) {
		switch (m_state) {
		case State::AwaitConnAck: {
			const auto code = mqtt::connAckReturnCode(*packet);
			if (!code) {
				done(QStringLiteral("the Cerbo GX did not answer CONNECT"));
				return;
			}
			if (*code == 4 || *code == 5) {
				done(QStringLiteral("login refused"));
				return;
			}
			if (*code != 0) {
				done(QStringLiteral("refused with code %1").arg(*code));
				return;
			}
			if (m_writePath.isEmpty()) {
				done({});
				return;
			}
			if (m_portalId.isEmpty()) {
				m_state = State::AwaitPortalId;
				m_socket->write(subscribePacket(serialTopicFilter).serialize());
			} else {
				write();
			}
			break;
		}
		case State::AwaitPortalId:
			if (const auto publish = mqtt::parsePublish(*packet);
				publish && mqtt::topicMatches(serialTopicFilter, publish->topic)) {
				m_portalId = publish->topic.section(u'/', 1, 1);
				write();
			}
			break;
		case State::AwaitPubAck:
			if (packet->type() != Type::PubAck || mqtt::ackPacketId(*packet) != writePacketId)
				break;
			if (!m_confirmed) {
				done({});
				return;
			}
			{
				m_state = State::AwaitConfirmation;
				m_timeout.start(confirmationTimeoutMs);
				m_socket->write(subscribePacket(QStringLiteral("N/%1/%2").arg(m_portalId, m_confirmPath)).serialize());
				mqtt::Publish read;
				read.topic = QStringLiteral("R/%1/%2").arg(m_portalId, m_confirmPath);
				m_socket->write(mqtt::makePublish(read).serialize());
			}
			break;
		case State::AwaitConfirmation:
			if (const auto publish = mqtt::parsePublish(*packet);
				publish && publish->topic == QStringLiteral("N/%1/%2").arg(m_portalId, m_confirmPath)
				&& m_confirmed(QJsonDocument::fromJson(publish->payload).object().value(QStringLiteral("value")))) {
				done({});
				return;
			}
			break;
		case State::Connecting:
		case State::Done:
			return;
		}
	}
	if (m_reader.hasError())
		done(QStringLiteral("malformed MQTT from the Cerbo GX"));
}

void CerboLogin::write()
{
	mqtt::Publish publish;
	publish.topic = QStringLiteral("W/%1/%2").arg(m_portalId, m_writePath);
	publish.payload = m_payload;
	publish.qos = 1;
	publish.packetId = writePacketId;
	m_state = State::AwaitPubAck;
	m_socket->write(mqtt::makePublish(publish).serialize());
}

void CerboLogin::done(const QString &error)
{
	if (m_state == State::Done)
		return;
	m_state = State::Done;
	m_timeout.stop();
	if (m_connector)
		m_connector->disconnect(this);
	if (m_socket) {
		m_socket->disconnect(this);
		mqtt::Packet disconnect;
		disconnect.header = quint8(Type::Disconnect) << 4;
		m_socket->write(disconnect.serialize());
		m_socket->disconnectFromHost();
	}
	Q_EMIT finished(error);
}

Pairing::Pairing(const Config &config, CerboLocator *locator, PinStore *mqttPins, PinStore *webPins, QObject *parent)
	: QObject(parent)
	, m_config(config)
	, m_locator(locator)
	, m_mqttPins(mqttPins)
	, m_webPins(webPins)
{
	m_retryTimer.setSingleShot(true);
	m_retryTimer.setInterval(3000);
	connect(&m_retryTimer, &QTimer::timeout, this, &Pairing::requestToken);
	m_findTimer.setSingleShot(true);
	m_findTimer.setInterval(30000);
}

QString Pairing::file(const Config &config)
{
	return config.stateDir + QStringLiteral("/cerbo-pairing.conf");
}

void Pairing::pair(const QString &deviceId)
{
	if (!isDeviceId(deviceId)) {
		finish(false, QStringLiteral("the device ID must be 1 to 64 letters and digits"));
		return;
	}
	m_deviceId = deviceId;
	whenCerboFound(&Pairing::enablePairingMode);
}

void Pairing::loadPairing()
{
	Config paired = m_config;
	QString error;
	if (QFile::exists(file(m_config)) && paired.loadFile(file(m_config), &error)
		&& paired.username.startsWith(u"token/")) {
		m_tokenName = paired.username;
		m_tokenPassword = paired.password;
	}
}

std::pair<QString, QString> Pairing::managementLogin() const
{
	if (!m_config.password.isEmpty())
		return { m_config.username, m_config.password };
	return { m_tokenName, m_tokenPassword };
}

void Pairing::unpair()
{
	if (!QFile::exists(file(m_config))) {
		finish(true, QStringLiteral("the display is not paired"));
		return;
	}
	loadPairing();
	if (m_tokenName.isEmpty()) {
		forget(QStringLiteral("no paired login in %1").arg(file(m_config)));
		return;
	}
	whenCerboFound(&Pairing::removeToken);
}

void Pairing::whenCerboFound(void (Pairing::*next)())
{
	const auto found = [this, next] {
		m_cerbo = *m_locator->current();
		if (m_cerbo.portalId.isEmpty())
			m_cerbo.portalId = m_config.portalId;
		(this->*next)();
	};
	if (m_locator->current()) {
		found();
		return;
	}
	qInfo().noquote() << "looking for the Cerbo GX";
	auto connection = std::make_shared<QMetaObject::Connection>();
	*connection = connect(m_locator, &CerboLocator::currentChanged, this, [this, found, connection] {
		if (!m_locator->current())
			return;
		disconnect(*connection);
		m_findTimer.stop();
		found();
	});
	connect(&m_findTimer, &QTimer::timeout, this, [this, next, connection] {
		disconnect(*connection);
		const QString reason = QStringLiteral("the Cerbo GX was not found: set CERBO_HOST in gxtouch.txt");
		if (next == &Pairing::removeToken)
			forget(reason);
		else
			finish(false, reason);
	});
	m_findTimer.start();
}

void Pairing::enablePairingMode()
{
	loadPairing();
	const auto [username, password] = managementLogin();
	if (password.isEmpty()) {
		m_window.start();
		requestToken();
		return;
	}
	auto *login = new CerboLogin(m_config, m_cerbo, m_mqttPins, this);
	login->confirmWith(QStringLiteral("platform/0/Tokens/Pairing/CountDown"),
		[](const QJsonValue &value) { return value.toDouble() > 0; });
	connect(login, &CerboLogin::finished, this, [this, login](const QString &error) {
		login->deleteLater();
		if (error.isEmpty()) {
			m_enabledPairingMode = true;
			if (m_cerbo.portalId.isEmpty())
				m_cerbo.portalId = login->portalId();
			qInfo().noquote() << "switched the Cerbo's pairing mode on";
		} else {
			qInfo().noquote() << "could not switch the Cerbo's pairing mode on:" << error;
		}
		m_window.start();
		requestToken();
	});
	login->start(username, password, QStringLiteral("platform/0/Tokens/Pairing/Enable"), "{\"value\":\"\"}");
}

void Pairing::requestToken()
{
	if (m_finished)
		return;
	QUrl url;
	url.setScheme(QStringLiteral("https"));
	url.setHost(m_cerbo.host);
	url.setPort(m_config.webPort);
	url.setPath(QStringLiteral("/auth/generate-token/"));
	QNetworkRequest request(url);
	request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
	request.setTransferTimeout(15000);
	QUrlQuery form;
	form.addQueryItem(QStringLiteral("role"), QString::fromLatin1(role));
	form.addQueryItem(QStringLiteral("device_id"), m_deviceId);

	m_certificateError.clear();
	QNetworkReply *reply = m_network.post(request, form.query(QUrl::FullyEncoded).toUtf8());
	// The answer carries a password: only accept the pinned certificate,
	// checked before the request is sent (sslErrors: the self-signed one;
	// encrypted: any other).
	connect(reply, &QNetworkReply::sslErrors, this, [this, reply] {
		if (checkWebCertificate(reply))
			reply->ignoreSslErrors();
	});
	connect(reply, &QNetworkReply::encrypted, this, [this, reply] { checkWebCertificate(reply); });
	connect(reply, &QNetworkReply::finished, this, [this, reply] {
		reply->deleteLater();
		onTokenReply(reply);
	});
}

bool Pairing::checkWebCertificate(QNetworkReply *reply)
{
	const QSslCertificate certificate = reply->sslConfiguration().peerCertificate();
	if (certificate.isNull()) {
		m_certificateError = QStringLiteral("the Cerbo's web server sent no TLS certificate");
		reply->abort();
		return false;
	}
	const QByteArray digest = certificate.digest(QCryptographicHash::Sha256);
	switch (m_webPins->check(m_cerbo.portalId, m_cerbo.host, digest)) {
	case PinStore::Result::Pinned:
		qInfo().noquote() << "pinned the web server certificate of"
			<< (m_cerbo.portalId.isEmpty() ? m_cerbo.host : m_cerbo.portalId) << "sha256" << digest.toHex(':');
		return true;
	case PinStore::Result::Matched:
		return true;
	case PinStore::Result::Mismatch:
		break;
	}
	m_certificateError = QStringLiteral("the Cerbo's web server certificate changed (sha256 %1). If the Cerbo "
		"was reset or replaced, delete %2 on the display")
		.arg(QString::fromLatin1(digest.toHex(':')), m_webPins->file());
	reply->abort();
	return false;
}

void Pairing::onTokenReply(QNetworkReply *reply)
{
	if (m_finished)
		return;
	if (!m_certificateError.isEmpty()) {
		finish(false, m_certificateError);
		return;
	}
	const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (status == 200) {
		const QJsonObject answer = QJsonDocument::fromJson(reply->readAll()).object();
		const QString name = answer.value(QStringLiteral("token_name")).toString();
		const QString password = answer.value(QStringLiteral("password")).toString();
		if (!name.startsWith(u"token/") || password.isEmpty() || hasLineBreak(name) || hasLineBreak(password)) {
			finish(false, QStringLiteral("the Cerbo's answer has no login in it"));
			return;
		}
		storeAfterLogin(name, password);
		return;
	}
	if (status == 404) {
		finish(false, QStringLiteral("this Cerbo GX cannot pair devices: that needs Venus OS 3.80 or later"));
		return;
	}
	if (status == 0) {
		finish(false, QStringLiteral("cannot reach the Cerbo's web server: %1").arg(reply->errorString()));
		return;
	}
	// 403: pairing mode is off.
	if (m_window.hasExpired(m_windowMs)) {
		finish(false, QStringLiteral("the Cerbo did not hand out a login (HTTP %1). Switch pairing mode on at the "
			"Cerbo (Settings > Integrations > MQTT Devices > Pairing mode) and try again").arg(status));
		return;
	}
	if (!m_enabledPairingMode && !m_waitingLogged) {
		m_waitingLogged = true;
		qInfo().noquote() << "waiting for pairing mode: switch it on at the Cerbo within 2 minutes "
			"(Settings > Integrations > MQTT Devices > Pairing mode)";
	}
	m_retryTimer.start();
}

void Pairing::storeAfterLogin(const QString &username, const QString &password)
{
	auto *login = new CerboLogin(m_config, m_cerbo, m_mqttPins, this);
	connect(login, &CerboLogin::finished, this, [this, login, username, password](const QString &error) {
		login->deleteLater();
		if (!error.isEmpty()) {
			finish(false, QStringLiteral("the Cerbo handed out %1, but logging in with it failed: %2").arg(username, error));
			return;
		}
		QDir().mkpath(m_config.stateDir);
		QSaveFile file(Pairing::file(m_config));
		const QByteArray content = "# The display's own login on the Cerbo GX, made by gxtouch-pair.\n"
			"# The Cerbo can lock it out: Settings > Integrations > MQTT Devices > Unpair.\n"
			"CERBO_MQTT_USER=" + username.toUtf8() + "\nCERBO_PASSWORD=" + password.toUtf8() + '\n';
		if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
			|| file.write(content) != content.size() || !file.commit()) {
			finish(false, QStringLiteral("cannot write %1: %2").arg(file.fileName(), file.errorString()));
			return;
		}
		finish(true, QStringLiteral("paired: the display logs in to the Cerbo as %1").arg(username));
	});
	login->start(username, password);
}

void Pairing::removeToken()
{
	// With the security profile password if the display still has it: the
	// Cerbo ignores a paired device's request to remove a token.
	const auto [username, password] = managementLogin();
	auto *login = new CerboLogin(m_config, m_cerbo, m_mqttPins, this);
	login->confirmWith(QStringLiteral("platform/0/Tokens/Users"), [name = m_tokenName](const QJsonValue &value) {
		// Empty or null while venus-platform is not there: not a list without the token.
		const QJsonDocument list = QJsonDocument::fromJson(value.toString().toUtf8());
		if (!list.isArray())
			return false;
		const QJsonArray users = list.array();
		return std::none_of(users.cbegin(), users.cend(), [&](const QJsonValue &user) {
			return user.toObject().value(QStringLiteral("token_name")).toString() == name;
		});
	});
	connect(login, &CerboLogin::finished, this, [this, login](const QString &error) {
		login->deleteLater();
		forget(error);
	});
	login->start(username, password, QStringLiteral("platform/0/Tokens/Remove"),
		QJsonDocument(QJsonObject { { QStringLiteral("value"), m_tokenName } }).toJson(QJsonDocument::Compact));
}

void Pairing::forget(const QString &cerboError)
{
	if (!QFile::remove(file(m_config)) && QFile::exists(file(m_config))) {
		finish(false, QStringLiteral("cannot delete %1").arg(file(m_config)));
		return;
	}
	if (cerboError.isEmpty()) {
		finish(true, QStringLiteral("unpaired: removed the display's login on the Cerbo and on the display"));
		return;
	}
	const QString name = m_tokenName.isEmpty() ? QStringLiteral("the display") : m_tokenName;
	finish(true, QStringLiteral("removed the display's login on the display, but not on the Cerbo (%1). "
		"Remove %2 there: Settings > Integrations > MQTT Devices > Unpair").arg(cerboError, name));
}

void Pairing::finish(bool ok, const QString &message)
{
	if (m_finished)
		return;
	m_finished = true;
	m_retryTimer.stop();
	m_findTimer.stop();
	Q_EMIT finished(ok, message);
}
