// Minimal MQTT 3.1 / 3.1.1 packet handling for a transparent proxy: split a
// byte stream into packets, and decode/encode the few packet types the bridge
// looks into (CONNECT, PUBLISH, SUBSCRIBE, UNSUBSCRIBE, acknowledgements).
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace mqtt {

enum class Type : quint8 {
	Connect = 1,
	ConnAck = 2,
	Publish = 3,
	PubAck = 4,
	PubRec = 5,
	PubRel = 6,
	PubComp = 7,
	Subscribe = 8,
	SubAck = 9,
	Unsubscribe = 10,
	UnsubAck = 11,
	PingReq = 12,
	PingResp = 13,
	Disconnect = 14,
};

struct Packet {
	quint8 header = 0;	// packet type (high nibble) and flags (low nibble)
	QByteArray body;	// variable header and payload

	Type type() const { return Type(header >> 4); }
	quint8 flags() const { return header & 0x0f; }
	QByteArray serialize() const;
};

// Splits a TCP byte stream into MQTT packets.
class PacketReader {
public:
	explicit PacketReader(qsizetype maxPacketSize = 64 * 1024 * 1024);

	void append(const QByteArray &data);
	// The next complete packet, or nothing if more data is needed or the
	// stream is malformed (check hasError()).
	std::optional<Packet> next();
	bool hasError() const { return m_error; }

private:
	QByteArray m_buffer;
	qsizetype m_offset = 0;
	qsizetype m_maxPacketSize;
	bool m_error = false;
};

struct Publish {
	QString topic;
	QByteArray payload;
	quint8 qos = 0;
	bool retain = false;
	bool dup = false;
	quint16 packetId = 0;
};

std::optional<Publish> parsePublish(const Packet &packet);
Packet makePublish(const Publish &publish);

struct Connect {
	QByteArray protocolName;	// "MQTT" (3.1.1) or "MQIsdp" (3.1)
	quint8 protocolLevel = 4;
	bool cleanSession = true;
	quint16 keepAlive = 0;
	QByteArray clientId;
	bool hasWill = false;
	quint8 willQos = 0;
	bool willRetain = false;
	QByteArray willTopic;
	QByteArray willMessage;
	std::optional<QByteArray> username;
	std::optional<QByteArray> password;
};

std::optional<Connect> parseConnect(const Packet &packet);
Packet makeConnect(const Connect &connect);

struct Subscribe {
	quint16 packetId = 0;
	QStringList filters;
};

// SUBSCRIBE and UNSUBSCRIBE share the layout apart from the QoS bytes.
std::optional<Subscribe> parseSubscribe(const Packet &packet);
std::optional<Subscribe> parseUnsubscribe(const Packet &packet);

// PUBACK, PUBREC, PUBREL and PUBCOMP.
Packet makeAck(Type type, quint16 packetId);
std::optional<quint16> ackPacketId(const Packet &packet);

// CONNACK return code, or nothing if the packet is not a valid CONNACK.
std::optional<quint8> connAckReturnCode(const Packet &packet);

// MQTT topic filter matching with '+' and '#' wildcards.
bool topicMatches(QStringView filter, QStringView topic);

} // namespace mqtt
