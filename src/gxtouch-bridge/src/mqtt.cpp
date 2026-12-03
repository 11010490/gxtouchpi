#include "mqtt.h"

namespace mqtt {

namespace {

void appendU16(QByteArray &out, quint16 value)
{
	out.append(char(value >> 8));
	out.append(char(value & 0xff));
}

void appendString(QByteArray &out, const QByteArray &string)
{
	appendU16(out, quint16(string.size()));
	out.append(string);
}

void appendRemainingLength(QByteArray &out, quint32 length)
{
	do {
		quint8 byte = length % 128;
		length /= 128;
		if (length > 0)
			byte |= 0x80;
		out.append(char(byte));
	} while (length > 0);
}

// Bounds-checked reader over a packet body.
class Cursor {
public:
	explicit Cursor(const QByteArray &data) : m_data(data) {}

	qsizetype remaining() const { return m_data.size() - m_pos; }

	std::optional<quint8> u8()
	{
		if (remaining() < 1)
			return {};
		return quint8(m_data[m_pos++]);
	}

	std::optional<quint16> u16()
	{
		if (remaining() < 2)
			return {};
		const quint16 value = quint16(quint8(m_data[m_pos]) << 8 | quint8(m_data[m_pos + 1]));
		m_pos += 2;
		return value;
	}

	std::optional<QByteArray> string()
	{
		const auto length = u16();
		if (!length || remaining() < *length)
			return {};
		QByteArray s = m_data.mid(m_pos, *length);
		m_pos += *length;
		return s;
	}

	QByteArray rest()
	{
		QByteArray r = m_data.mid(m_pos);
		m_pos = m_data.size();
		return r;
	}

private:
	const QByteArray &m_data;
	qsizetype m_pos = 0;
};

std::optional<Subscribe> parseFilterList(const Packet &packet, Type type, bool withQos)
{
	if (packet.type() != type)
		return {};
	Cursor c(packet.body);
	const auto packetId = c.u16();
	if (!packetId)
		return {};
	Subscribe result;
	result.packetId = *packetId;
	while (c.remaining() > 0) {
		const auto filter = c.string();
		if (!filter)
			return {};
		if (withQos && !c.u8())
			return {};
		result.filters.append(QString::fromUtf8(*filter));
	}
	return result;
}

} // namespace

QByteArray Packet::serialize() const
{
	QByteArray out;
	out.reserve(body.size() + 5);
	out.append(char(header));
	appendRemainingLength(out, quint32(body.size()));
	out.append(body);
	return out;
}

PacketReader::PacketReader(qsizetype maxPacketSize)
	: m_maxPacketSize(maxPacketSize)
{
}

void PacketReader::append(const QByteArray &data)
{
	// Drop consumed bytes now and then instead of after every packet.
	if (m_offset > 0 && m_offset >= m_buffer.size() / 2) {
		m_buffer.remove(0, m_offset);
		m_offset = 0;
	}
	m_buffer.append(data);
}

std::optional<Packet> PacketReader::next()
{
	if (m_error)
		return {};
	const qsizetype available = m_buffer.size() - m_offset;
	if (available < 2)
		return {};

	quint32 length = 0;
	quint32 multiplier = 1;
	qsizetype i = 1;
	for (;; ++i) {
		if (i > 4) {
			m_error = true;
			return {};
		}
		if (i >= available)
			return {};
		const quint8 byte = quint8(m_buffer[m_offset + i]);
		length += (byte & 0x7f) * multiplier;
		multiplier *= 128;
		if (!(byte & 0x80))
			break;
	}
	if (qsizetype(length) > m_maxPacketSize) {
		m_error = true;
		return {};
	}

	const qsizetype headerSize = i + 1;
	if (available < headerSize + qsizetype(length))
		return {};

	Packet packet;
	packet.header = quint8(m_buffer[m_offset]);
	packet.body = m_buffer.mid(m_offset + headerSize, length);
	m_offset += headerSize + length;
	if (m_offset == m_buffer.size()) {
		m_buffer.clear();
		m_offset = 0;
	}
	return packet;
}

std::optional<Publish> parsePublish(const Packet &packet)
{
	if (packet.type() != Type::Publish)
		return {};
	Publish publish;
	publish.dup = packet.flags() & 0x08;
	publish.qos = (packet.flags() >> 1) & 0x03;
	publish.retain = packet.flags() & 0x01;
	if (publish.qos > 2)
		return {};

	Cursor c(packet.body);
	const auto topic = c.string();
	if (!topic)
		return {};
	publish.topic = QString::fromUtf8(*topic);
	if (publish.qos > 0) {
		const auto packetId = c.u16();
		if (!packetId)
			return {};
		publish.packetId = *packetId;
	}
	publish.payload = c.rest();
	return publish;
}

Packet makePublish(const Publish &publish)
{
	Packet packet;
	packet.header = quint8(quint8(Type::Publish) << 4
		| (publish.dup ? 0x08 : 0)
		| (publish.qos & 0x03) << 1
		| (publish.retain ? 0x01 : 0));
	appendString(packet.body, publish.topic.toUtf8());
	if (publish.qos > 0)
		appendU16(packet.body, publish.packetId);
	packet.body.append(publish.payload);
	return packet;
}

std::optional<Connect> parseConnect(const Packet &packet)
{
	if (packet.type() != Type::Connect)
		return {};
	Cursor c(packet.body);
	const auto name = c.string();
	const auto level = c.u8();
	const auto flags = c.u8();
	const auto keepAlive = c.u16();
	if (!name || !level || !flags || !keepAlive)
		return {};

	Connect connect;
	connect.protocolName = *name;
	connect.protocolLevel = *level;
	connect.keepAlive = *keepAlive;
	connect.cleanSession = *flags & 0x02;
	connect.hasWill = *flags & 0x04;
	connect.willQos = (*flags >> 3) & 0x03;
	connect.willRetain = *flags & 0x20;

	const auto clientId = c.string();
	if (!clientId)
		return {};
	connect.clientId = *clientId;
	if (connect.hasWill) {
		const auto topic = c.string();
		const auto message = c.string();
		if (!topic || !message)
			return {};
		connect.willTopic = *topic;
		connect.willMessage = *message;
	}
	if (*flags & 0x80) {
		const auto username = c.string();
		if (!username)
			return {};
		connect.username = *username;
	}
	if (*flags & 0x40) {
		const auto password = c.string();
		if (!password)
			return {};
		connect.password = *password;
	}
	return connect;
}

Packet makeConnect(const Connect &connect)
{
	Packet packet;
	packet.header = quint8(Type::Connect) << 4;
	appendString(packet.body, connect.protocolName);
	packet.body.append(char(connect.protocolLevel));
	quint8 flags = 0;
	if (connect.cleanSession)
		flags |= 0x02;
	if (connect.hasWill) {
		flags |= 0x04 | (connect.willQos & 0x03) << 3;
		if (connect.willRetain)
			flags |= 0x20;
	}
	if (connect.username)
		flags |= 0x80;
	if (connect.password)
		flags |= 0x40;
	packet.body.append(char(flags));
	appendU16(packet.body, connect.keepAlive);
	appendString(packet.body, connect.clientId);
	if (connect.hasWill) {
		appendString(packet.body, connect.willTopic);
		appendString(packet.body, connect.willMessage);
	}
	if (connect.username)
		appendString(packet.body, *connect.username);
	if (connect.password)
		appendString(packet.body, *connect.password);
	return packet;
}

std::optional<Subscribe> parseSubscribe(const Packet &packet)
{
	return parseFilterList(packet, Type::Subscribe, true);
}

std::optional<Subscribe> parseUnsubscribe(const Packet &packet)
{
	return parseFilterList(packet, Type::Unsubscribe, false);
}

Packet makeAck(Type type, quint16 packetId)
{
	Packet packet;
	packet.header = quint8(quint8(type) << 4 | (type == Type::PubRel ? 0x02 : 0));
	appendU16(packet.body, packetId);
	return packet;
}

std::optional<quint16> ackPacketId(const Packet &packet)
{
	switch (packet.type()) {
	case Type::PubAck:
	case Type::PubRec:
	case Type::PubRel:
	case Type::PubComp:
		break;
	default:
		return {};
	}
	return Cursor(packet.body).u16();
}

std::optional<quint8> connAckReturnCode(const Packet &packet)
{
	if (packet.type() != Type::ConnAck || packet.body.size() < 2)
		return {};
	return quint8(packet.body[1]);
}

bool topicMatches(QStringView filter, QStringView topic)
{
	// Wildcards at the first level do not match topics starting with '$'.
	if (topic.startsWith(u'$') && (filter.startsWith(u'+') || filter.startsWith(u'#')))
		return false;

	const auto filterLevels = filter.split(u'/');
	const auto topicLevels = topic.split(u'/');
	qsizetype i = 0;
	for (; i < filterLevels.size(); ++i) {
		if (filterLevels[i] == u"#")
			return true;
		if (i >= topicLevels.size())
			return false;
		if (filterLevels[i] != u"+" && filterLevels[i] != topicLevels[i])
			return false;
	}
	return i == topicLevels.size();
}

} // namespace mqtt
