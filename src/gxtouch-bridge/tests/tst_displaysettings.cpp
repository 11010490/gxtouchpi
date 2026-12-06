#include "displaysettings.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace {

void writeFile(const QString &path, const QByteArray &content)
{
	QFile file(path);
	QVERIFY(file.open(QIODevice::WriteOnly));
	file.write(content);
}

QByteArray readFile(const QString &path)
{
	QFile file(path);
	return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray("<missing>");
}

QJsonObject json(const QByteArray &payload)
{
	return QJsonDocument::fromJson(payload).object();
}

// A fake /sys/class/backlight/gxdisp-2-0051 like victron-gxdisp-bl creates.
QString makeBacklight(const QTemporaryDir &dir, bool withLightSensor)
{
	const QString device = dir.filePath(QStringLiteral("class/gxdisp-2-0051"));
	QDir().mkpath(device);
	writeFile(device + QStringLiteral("/max_brightness"), "15\n");
	writeFile(device + QStringLiteral("/brightness"), "15\n");
	writeFile(device + QStringLiteral("/bl_power"), "0\n");
	if (withLightSensor)
		writeFile(device + QStringLiteral("/auto_brightness"), "0\n");
	return device;
}

} // namespace

class TestDisplaySettings : public QObject {
	Q_OBJECT
private Q_SLOTS:
	void passThroughWithoutBacklight();
	void defaultsAppliedWhenDisplayAppears();
	void writesAreClampedAppliedAndPersisted();
	void displayWithoutLightSensor();
	void attributesAddedAfterDeviceAppears();
	void touchPolledSlowlyWhileDisplayOff();
	void paths();
};

void TestDisplaySettings::passThroughWithoutBacklight()
{
	QTemporaryDir dir;
	DisplaySettings settings(dir.filePath(QStringLiteral("class")), dir.filePath(QStringLiteral("state/display.json")));
	QVERIFY(!settings.available());
}

void TestDisplaySettings::defaultsAppliedWhenDisplayAppears()
{
	QTemporaryDir dir;
	DisplaySettings settings(dir.filePath(QStringLiteral("class")), dir.filePath(QStringLiteral("state/display.json")));
	QSignalSpy changed(&settings, &DisplaySettings::changed);

	const QString device = makeBacklight(dir, true);
	settings.rescan();
	QVERIFY(settings.available());
	QCOMPARE(changed.count(), 1);

	// Same defaults and limits as venus-platform on a Cerbo GX.
	const QJsonObject brightness = json(settings.payload(DisplaySettings::Setting::Brightness));
	QCOMPARE(brightness.value(QStringLiteral("value")).toInt(), 15);
	QCOMPARE(brightness.value(QStringLiteral("min")).toInt(), 1);
	QCOMPARE(brightness.value(QStringLiteral("max")).toInt(), 15);
	const QJsonObject adaptive = json(settings.payload(DisplaySettings::Setting::AutoBrightness));
	QCOMPARE(adaptive.value(QStringLiteral("value")).toInt(), 1);
	QCOMPARE(adaptive.value(QStringLiteral("max")).toInt(), 1);

	QCOMPARE(readFile(device + QStringLiteral("/auto_brightness")), QByteArray("1"));
	QCOMPARE(readFile(device + QStringLiteral("/brightness")), QByteArray("15"));
}

void TestDisplaySettings::writesAreClampedAppliedAndPersisted()
{
	QTemporaryDir dir;
	const QString store = dir.filePath(QStringLiteral("state/display.json"));
	const QString device = makeBacklight(dir, true);
	{
		DisplaySettings settings(dir.filePath(QStringLiteral("class")), store);
		QSignalSpy changed(&settings, &DisplaySettings::changed);

		settings.write(DisplaySettings::Setting::AutoBrightness, "{\"value\":0}");
		settings.write(DisplaySettings::Setting::Brightness, "{\"value\":7}");
		QCOMPARE(changed.count(), 2);
		QCOMPARE(readFile(device + QStringLiteral("/auto_brightness")), QByteArray("0"));
		QCOMPARE(readFile(device + QStringLiteral("/brightness")), QByteArray("7"));

		settings.write(DisplaySettings::Setting::Brightness, "{\"value\":99}");
		QCOMPARE(json(settings.payload(DisplaySettings::Setting::Brightness)).value(QStringLiteral("value")).toInt(), 15);
		settings.write(DisplaySettings::Setting::Brightness, "{\"value\":0}");
		QCOMPARE(json(settings.payload(DisplaySettings::Setting::Brightness)).value(QStringLiteral("value")).toInt(), 1);
		settings.write(DisplaySettings::Setting::Brightness, "{\"value\":6.6}");

		// Garbage is ignored but still answered with the current value.
		settings.write(DisplaySettings::Setting::Brightness, "not json");
		QCOMPARE(changed.count(), 6);
		QCOMPARE(json(settings.payload(DisplaySettings::Setting::Brightness)).value(QStringLiteral("value")).toInt(), 7);
	}

	// A new bridge (reboot) restores and applies the stored values.
	writeFile(device + QStringLiteral("/brightness"), "15\n");
	writeFile(device + QStringLiteral("/auto_brightness"), "1\n");
	DisplaySettings restored(dir.filePath(QStringLiteral("class")), store);
	QCOMPARE(json(restored.payload(DisplaySettings::Setting::Brightness)).value(QStringLiteral("value")).toInt(), 7);
	QCOMPARE(json(restored.payload(DisplaySettings::Setting::AutoBrightness)).value(QStringLiteral("value")).toInt(), 0);
	QCOMPARE(readFile(device + QStringLiteral("/brightness")), QByteArray("7"));
	QCOMPARE(readFile(device + QStringLiteral("/auto_brightness")), QByteArray("0"));
}

void TestDisplaySettings::displayWithoutLightSensor()
{
	QTemporaryDir dir;
	makeBacklight(dir, false);
	DisplaySettings settings(dir.filePath(QStringLiteral("class")), dir.filePath(QStringLiteral("state/display.json")));
	QVERIFY(settings.available());
	// max 0 makes gui-v2 hide "Adaptive brightness".
	const QJsonObject adaptive = json(settings.payload(DisplaySettings::Setting::AutoBrightness));
	QCOMPARE(adaptive.value(QStringLiteral("max")).toInt(), 0);
	QCOMPARE(adaptive.value(QStringLiteral("value")).toInt(), 0);
}

void TestDisplaySettings::attributesAddedAfterDeviceAppears()
{
	// victron-gxdisp-bl registers the device, then sets max_brightness and
	// adds auto_brightness; a scan in between must not stick.
	QTemporaryDir dir;
	const QString device = dir.filePath(QStringLiteral("class/gxdisp-2-0051"));
	QDir().mkpath(device);
	writeFile(device + QStringLiteral("/max_brightness"), "0\n");
	writeFile(device + QStringLiteral("/brightness"), "0\n");
	DisplaySettings settings(dir.filePath(QStringLiteral("class")), dir.filePath(QStringLiteral("state/display.json")));
	QVERIFY(!settings.available());

	writeFile(device + QStringLiteral("/max_brightness"), "15\n");
	writeFile(device + QStringLiteral("/auto_brightness"), "0\n");
	settings.rescan();
	QVERIFY(settings.available());
	QCOMPARE(json(settings.payload(DisplaySettings::Setting::AutoBrightness)).value(QStringLiteral("max")).toInt(), 1);
	QCOMPARE(json(settings.payload(DisplaySettings::Setting::Brightness)).value(QStringLiteral("value")).toInt(), 15);
	QCOMPARE(readFile(device + QStringLiteral("/auto_brightness")), QByteArray("1"));
}

void TestDisplaySettings::touchPolledSlowlyWhileDisplayOff()
{
	// As in sysfs: the backlight's device link leads to its I2C client, next
	// to the touch controller's.
	QTemporaryDir dir;
	const QString device = makeBacklight(dir, true);
	const QString bus = dir.filePath(QStringLiteral("devices/i2c-2"));
	QDir().mkpath(bus + QStringLiteral("/2-0051"));
	QDir().mkpath(bus + QStringLiteral("/2-0038"));
	const QString poll = bus + QStringLiteral("/2-0038/poll_interval_ms");
	writeFile(poll, "17\n");
	QVERIFY(QFile::link(bus + QStringLiteral("/2-0051"), device + QStringLiteral("/device")));
	DisplaySettings settings(dir.filePath(QStringLiteral("class")), dir.filePath(QStringLiteral("state/display.json")));
	QCOMPARE(readFile(poll), QByteArray("17"));

	// Off for one scan could be the moment a touch wakes it: not yet.
	writeFile(device + QStringLiteral("/bl_power"), "1\n");
	settings.rescan();
	QCOMPARE(readFile(poll), QByteArray("17"));
	settings.rescan();
	QCOMPARE(readFile(poll), QByteArray("100"));

	// A touch (the driver resets to 17) that did not wake the display: slow again.
	writeFile(poll, "17\n");
	settings.rescan();
	QCOMPARE(readFile(poll), QByteArray("100"));

	// Woken: full speed at the next scan.
	writeFile(device + QStringLiteral("/bl_power"), "0\n");
	settings.rescan();
	QCOMPARE(readFile(poll), QByteArray("17"));
}

void TestDisplaySettings::paths()
{
	QVERIFY(DisplaySettings::fromPath(u"settings/0/Settings/Gui/Brightness") == DisplaySettings::Setting::Brightness);
	QVERIFY(DisplaySettings::fromPath(u"settings/0/Settings/Gui/AutoBrightness")
		== DisplaySettings::Setting::AutoBrightness);
	QVERIFY(!DisplaySettings::fromPath(u"settings/0/Settings/Gui/DisplayOff"));
	QVERIFY(DisplaySettings::isParentPath(u"settings/0/Settings"));
	QVERIFY(!DisplaySettings::isParentPath(u"settings/0/Settings/Gui/DisplayOff"));
}

QTEST_GUILESS_MAIN(TestDisplaySettings)
#include "tst_displaysettings.moc"
