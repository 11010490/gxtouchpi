// The GX Touch display settings that the Cerbo cannot provide when the
// display is not attached to it: Settings/Gui/Brightness and
// Settings/Gui/AutoBrightness.
//
// On a Cerbo, venus-platform registers these from its local backlight device
// and writes changes to sysfs. Here the backlight is on the Pi, so the bridge
// answers for these two settings itself, with the same JSON the Cerbo's
// dbus-flashmq would send, and applies them to /sys/class/backlight/gxdisp-*.
//
// It also polls the touch controller slowly while the display is off
// (gui-v2 blanks it through bl_power): the controller has no IRQ line on the
// Pi, so the driver otherwise reads it every 17 ms. The driver goes back to
// full speed by itself on a touch (br2-external/patches/linux).
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <array>
#include <optional>

class DisplaySettings : public QObject {
	Q_OBJECT
public:
	enum class Setting { Brightness, AutoBrightness };
	static constexpr std::array<Setting, 2> allSettings { Setting::Brightness, Setting::AutoBrightness };

	DisplaySettings(const QString &backlightClassDir, const QString &storeFile, QObject *parent = nullptr);

	// MQTT path below N/<portal id>/, e.g. "settings/0/Settings/Gui/Brightness".
	static QString path(Setting setting);
	static std::optional<Setting> fromPath(QStringView path);
	// True for paths above the settings, like "settings/0/Settings", so a read
	// request for the subtree also covers them.
	static bool isParentPath(QStringView path);

	// A GX Touch backlight is present; otherwise the Cerbo's values pass through.
	bool available() const { return !m_device.isEmpty() && m_maxBrightness > 0; }
	QString device() const { return m_device; }

	// {"max":..,"min":..,"value":..}, like dbus-flashmq publishes settings.
	QByteArray payload(Setting setting) const;
	// Handles a W/ request payload ({"value": ...}).
	void write(Setting setting, const QByteArray &payload);

	// Looks for the backlight and adjusts touch polling now; also runs every
	// two seconds.
	void rescan();

	static constexpr int touchPollAwakeMs = 17;
	// The controller reports a finger only while it is on the glass: slower
	// than this and a quick tap on the sleeping display could be missed.
	static constexpr int touchPollAsleepMs = 50;

Q_SIGNALS:
	// A value, its limits or the availability changed.
	void changed();

private:
	void findBacklight();
	void updateTouchPolling();
	void load();
	void save() const;
	void apply() const;

	QString m_classDir;
	QString m_storeFile;
	QString m_device;
	int m_maxBrightness = 0;
	bool m_hasAutoBrightness = false;
	int m_brightness = -1;		// -1: not set yet, defaults to max
	int m_autoBrightness = -1;	// -1: not set yet, defaults to on
	bool m_displayWasOff = false;
	QTimer m_scanTimer;
};
