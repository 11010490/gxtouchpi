#include "displaysettings.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

namespace {

const QString brightnessPath = QStringLiteral("settings/0/Settings/Gui/Brightness");
const QString autoBrightnessPath = QStringLiteral("settings/0/Settings/Gui/AutoBrightness");

int readInt(const QString &file, int fallback)
{
	QFile f(file);
	if (!f.open(QIODevice::ReadOnly))
		return fallback;
	bool ok = false;
	const int value = f.readAll().trimmed().toInt(&ok);
	return ok ? value : fallback;
}

void writeInt(const QString &file, int value)
{
	QFile f(file);
	if (!f.open(QIODevice::WriteOnly) || f.write(QByteArray::number(value)) < 0 || !f.flush())
		qWarning().noquote() << "cannot write" << value << "to" << file << ":" << f.errorString();
}

} // namespace

DisplaySettings::DisplaySettings(const QString &backlightClassDir, const QString &storeFile, QObject *parent)
	: QObject(parent)
	, m_classDir(backlightClassDir)
	, m_storeFile(storeFile)
{
	load();
	m_scanTimer.setInterval(2000);
	connect(&m_scanTimer, &QTimer::timeout, this, &DisplaySettings::rescan);
	m_scanTimer.start();
	rescan();
}

QString DisplaySettings::path(Setting setting)
{
	return setting == Setting::Brightness ? brightnessPath : autoBrightnessPath;
}

std::optional<DisplaySettings::Setting> DisplaySettings::fromPath(QStringView path)
{
	if (path == brightnessPath)
		return Setting::Brightness;
	if (path == autoBrightnessPath)
		return Setting::AutoBrightness;
	return {};
}

bool DisplaySettings::isParentPath(QStringView path)
{
	return path == u"settings" || path == u"settings/0" || path == u"settings/0/Settings"
		|| path == u"settings/0/Settings/Gui";
}

QByteArray DisplaySettings::payload(Setting setting) const
{
	QJsonObject object;
	if (setting == Setting::Brightness) {
		object.insert(QStringLiteral("min"), 1);
		object.insert(QStringLiteral("max"), m_maxBrightness);
		object.insert(QStringLiteral("value"), m_brightness);
	} else {
		// max 0 tells gui-v2 the display has no light sensor (venus-platform does the same).
		object.insert(QStringLiteral("min"), 0);
		object.insert(QStringLiteral("max"), m_hasAutoBrightness ? 1 : 0);
		object.insert(QStringLiteral("value"), m_hasAutoBrightness ? m_autoBrightness : 0);
	}
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

void DisplaySettings::write(Setting setting, const QByteArray &payload)
{
	const QJsonValue value = QJsonDocument::fromJson(payload).object().value(QStringLiteral("value"));
	std::optional<int> requested;
	if (value.isBool())
		requested = value.toBool() ? 1 : 0;
	else if (value.isDouble())
		requested = int(std::lround(value.toDouble()));

	if (requested && available()) {
		if (setting == Setting::Brightness) {
			m_brightness = std::clamp(*requested, 1, std::max(1, m_maxBrightness));
		} else if (m_hasAutoBrightness) {
			m_autoBrightness = *requested ? 1 : 0;
		}
		save();
		apply();
	} else {
		qWarning().noquote() << "ignoring write to" << path(setting) << ":" << payload;
	}
	// Always answer, so the GUI shows the value that is actually in effect.
	Q_EMIT changed();
}

void DisplaySettings::rescan()
{
	findBacklight();
	updateTouchPolling();
}

void DisplaySettings::findBacklight()
{
	QString found;
	const QDir dir(m_classDir);
	const QStringList entries = dir.entryList({ QStringLiteral("gxdisp-*") },
		QDir::Dirs | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
	for (const QString &entry : entries) {
		if (QFileInfo::exists(dir.filePath(entry) + QStringLiteral("/max_brightness"))) {
			found = dir.filePath(entry);
			break;
		}
	}
	// The driver registers the device before it sets max_brightness and adds
	// auto_brightness, so keep re-reading them while the device is present.
	const int maxBrightness = found.isEmpty() ? 0 : readInt(found + QStringLiteral("/max_brightness"), 0);
	const bool hasAutoBrightness = !found.isEmpty() && QFileInfo::exists(found + QStringLiteral("/auto_brightness"));
	if (found == m_device && maxBrightness == m_maxBrightness && hasAutoBrightness == m_hasAutoBrightness)
		return;

	m_device = found;
	m_maxBrightness = maxBrightness;
	m_hasAutoBrightness = hasAutoBrightness;
	if (m_device.isEmpty()) {
		qInfo() << "GX Touch backlight is gone";
	} else if (m_maxBrightness > 0) {
		// Defaults as venus-platform registers them: full brightness, adaptive on.
		if (m_brightness < 1 || m_brightness > m_maxBrightness)
			m_brightness = m_maxBrightness;
		if (m_autoBrightness < 0)
			m_autoBrightness = 1;
		qInfo().noquote() << "GX Touch backlight" << m_device << "max" << m_maxBrightness
			<< (m_hasAutoBrightness ? "with light sensor" : "without light sensor")
			<< "- brightness" << m_brightness << "adaptive" << m_autoBrightness;
		apply();
	}
	Q_EMIT changed();
}

void DisplaySettings::updateTouchPolling()
{
	// Off for two scans in a row: not the moment a touch is waking it.
	const bool off = !m_device.isEmpty() && readInt(m_device + QStringLiteral("/bl_power"), 0) != 0;
	const bool asleep = off && m_displayWasOff;
	m_displayWasOff = off;
	if (m_device.isEmpty())
		return;
	// The touch controller is on the backlight's I2C bus (gxtouch.dtbo).
	const QString client = QFileInfo(m_device + QStringLiteral("/device")).canonicalFilePath();
	if (client.isEmpty())
		return;
	const QDir bus(QFileInfo(client).absolutePath());
	for (const QString &sibling : bus.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
		const QString file = bus.filePath(sibling) + QStringLiteral("/poll_interval_ms");
		if (!QFileInfo::exists(file))
			continue;
		const int wanted = asleep ? touchPollAsleepMs : touchPollAwakeMs;
		if (readInt(file, wanted) != wanted)
			writeInt(file, wanted);
	}
}

void DisplaySettings::load()
{
	QFile file(m_storeFile);
	if (!file.open(QIODevice::ReadOnly))
		return;
	const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
	m_brightness = object.value(QStringLiteral("brightness")).toInt(-1);
	m_autoBrightness = object.value(QStringLiteral("autoBrightness")).toInt(-1);
}

void DisplaySettings::save() const
{
	QDir().mkpath(QFileInfo(m_storeFile).absolutePath());
	QSaveFile file(m_storeFile);
	QJsonObject object;
	object.insert(QStringLiteral("brightness"), m_brightness);
	object.insert(QStringLiteral("autoBrightness"), m_autoBrightness);
	if (!file.open(QIODevice::WriteOnly)
		|| file.write(QJsonDocument(object).toJson()) < 0
		|| !file.commit()) {
		qWarning().noquote() << "cannot save display settings to" << m_storeFile << ":" << file.errorString();
	}
}

void DisplaySettings::apply() const
{
	if (m_device.isEmpty())
		return;
	writeInt(m_device + QStringLiteral("/brightness"), m_brightness);
	if (m_hasAutoBrightness)
		writeInt(m_device + QStringLiteral("/auto_brightness"), m_autoBrightness);
}
