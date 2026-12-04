// Pairing the display with the Cerbo GX (Venus OS 3.80 and later).
//
// Paired, the display logs in to the Cerbo as "token/gxtouchpi/<device id>"
// with a password the Cerbo made for it, instead of the security profile
// password. The Cerbo lists it under Settings > Integrations > MQTT Devices,
// where Unpair locks it out, and the login also works with MQTT Access set
// to "Paired devices only".
//
// Pairing (gxtouch-bridge --pair <device id>):
//  1. switch the Cerbo's pairing mode on with the current login
//     (W/<portal id>/platform/0/Tokens/Pairing/Enable). Without a login that
//     works, someone switches it on at the Cerbo (MQTT Devices > Pairing
//     mode); the pairing waits for that;
//  2. POST role=gxtouchpi and device_id to https://<cerbo>/auth/generate-token/.
//     While pairing mode is on (2 minutes) the Cerbo answers with
//     {"token_name": ..., "password": ...}, else with 403;
//  3. log in with it once, then store it in <state dir>/cerbo-pairing.conf
//     (CERBO_MQTT_USER and CERBO_PASSWORD), which the bridge reads after its
//     other config files.
// The Cerbo's web server has a self-signed certificate of its own, not the
// MQTT one. It is pinned on first use in cerbo-web-tls.json, so a later
// pairing only sends its request to the same Cerbo.
//
// Unpairing (--unpair): log in as the paired device, remove its token on the
// Cerbo (W/<portal id>/platform/0/Tokens/Remove), delete the file.
#pragma once

#include "config.h"
#include "discovery.h"
#include "mqtt.h"
#include "upstream.h"

#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QJsonValue>
#include <QTimer>

#include <functional>
#include <utility>

class QNetworkReply;

// One MQTT login to the Cerbo, optionally followed by one W/ message (QoS 1).
// Without a portal ID it is learnt from N/<portal id>/system/0/Serial first.
// The broker acknowledges writes the Cerbo then ignores (venus-platform
// ignores token management from a paired device's login), so a write can
// wait for its effect: a value of N/<portal id>/<confirmation path>.
class CerboLogin : public QObject {
	Q_OBJECT
public:
	using Confirmed = std::function<bool(const QJsonValue &value)>;

	CerboLogin(const Config &config, const CerboInfo &cerbo, PinStore *pins, QObject *parent = nullptr);

	// After the write, finish once N/<portal id>/<path> has a value for which
	// confirmed() is true (read with R/ and followed for a few seconds).
	void confirmWith(const QString &path, Confirmed confirmed);
	// writePath: after W/<portal id>/; empty to only log in.
	void start(const QString &username, const QString &password, const QString &writePath = {},
		const QByteArray &payload = {});
	QString portalId() const { return m_portalId; }

	static constexpr int confirmationTimeoutMs = 6000;

Q_SIGNALS:
	// Empty error: logged in (and written, and confirmed).
	void finished(const QString &error);

private:
	enum class State { Connecting, AwaitConnAck, AwaitPortalId, AwaitPubAck, AwaitConfirmation, Done };

	void onData();
	void write();
	void done(const QString &error);

	const Config m_config;
	const CerboInfo m_cerbo;
	PinStore *const m_pins;
	QString m_portalId;
	QString m_writePath;
	QByteArray m_payload;
	QString m_confirmPath;
	Confirmed m_confirmed;
	QByteArray m_connect;
	State m_state = State::Connecting;
	QPointer<UpstreamConnector> m_connector;
	QPointer<QTcpSocket> m_socket;
	mqtt::PacketReader m_reader;
	QTimer m_timeout;
};

class Pairing : public QObject {
	Q_OBJECT
public:
	static constexpr const char *role = "gxtouchpi";
	// How long the Cerbo's pairing mode stays on.
	static constexpr int pairingWindowMs = 120000;

	Pairing(const Config &config, CerboLocator *locator, PinStore *mqttPins, PinStore *webPins,
		QObject *parent = nullptr);

	// <state dir>/cerbo-pairing.conf
	static QString file(const Config &config);

	// device id: letters and digits, e.g. the Pi's serial number.
	void pair(const QString &deviceId);
	void unpair();

	// Shortened by the tests.
	void setTiming(int retryMs, int windowMs)
	{
		m_retryTimer.setInterval(retryMs);
		m_windowMs = windowMs;
	}

Q_SIGNALS:
	void finished(bool ok, const QString &message);

private:
	void whenCerboFound(void (Pairing::*next)());
	// The stored pairing, if any, into m_tokenName and m_tokenPassword.
	void loadPairing();
	// For switching pairing mode on and removing tokens: the security
	// profile password if there is one, else the paired login.
	std::pair<QString, QString> managementLogin() const;
	void enablePairingMode();
	void requestToken();
	bool checkWebCertificate(QNetworkReply *reply);
	void onTokenReply(QNetworkReply *reply);
	void storeAfterLogin(const QString &username, const QString &password);
	void removeToken();
	void forget(const QString &cerboError);
	void finish(bool ok, const QString &message);

	const Config m_config;
	CerboLocator *const m_locator;
	PinStore *const m_mqttPins;
	PinStore *const m_webPins;
	CerboInfo m_cerbo;
	QString m_deviceId;
	QString m_tokenName;
	QString m_tokenPassword;
	bool m_enabledPairingMode = false;
	bool m_waitingLogged = false;
	QString m_certificateError;
	QNetworkAccessManager m_network;
	QElapsedTimer m_window;
	int m_windowMs = pairingWindowMs + 10000;
	QTimer m_retryTimer;
	QTimer m_findTimer;
	bool m_finished = false;
};
