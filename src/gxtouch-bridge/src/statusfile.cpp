#include "statusfile.h"

#include "discovery.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

#include <ctime>

namespace {

const QString guiActivityKey = QStringLiteral("guiLastActivityUptime");

qint64 bootTimeSeconds()
{
	timespec now {};
	clock_gettime(CLOCK_BOOTTIME, &now);
	return now.tv_sec;
}

} // namespace

StatusFile::StatusFile(const QString &path, const QString &expectedVenus, QObject *parent)
	: QObject(parent)
	, m_path(path)
	, m_expectedVenus(expectedVenus)
{
	m_writeTimer.setSingleShot(true);
	m_writeTimer.setInterval(200);
	connect(&m_writeTimer, &QTimer::timeout, this, &StatusFile::write);
	m_status.insert(QStringLiteral("guiBuiltForVenus"), m_expectedVenus);
	set(QStringLiteral("connected"), false);
}

void StatusFile::setCerbo(const CerboInfo &cerbo)
{
	set(QStringLiteral("cerboHost"), cerbo.host);
	if (!cerbo.portalId.isEmpty())
		set(QStringLiteral("portalId"), cerbo.portalId);
	if (!cerbo.venusVersion.isEmpty())
		setVenusVersion(cerbo.venusVersion);
}

void StatusFile::setConnection(bool connected, const QString &endpoint, const QString &error)
{
	set(QStringLiteral("connected"), connected);
	set(QStringLiteral("endpoint"), endpoint);
	set(QStringLiteral("error"), error);
}

void StatusFile::setVenusVersion(const QString &version)
{
	set(QStringLiteral("venusVersion"), version);
	if (!m_expectedVenus.isEmpty() && !version.isEmpty() && version != m_expectedVenus
		&& version != m_warnedVersion) {
		m_warnedVersion = version;
		qWarning().noquote() << "The Cerbo runs Venus OS" << version << "but this image's gui-v2 is from"
			<< m_expectedVenus << "- rebuild with: scripts/venus-gui-version.sh" << version;
	}
}

void StatusFile::setWaitingForCerbo(bool waiting)
{
	set(QStringLiteral("waitingForCerbo"), waiting);
}

void StatusFile::guiActive()
{
	m_guiActivity = bootTimeSeconds();
	if (m_guiActivity - m_status.value(guiActivityKey).toInteger() >= m_guiActivityInterval)
		set(guiActivityKey, m_guiActivity);
}

void StatusFile::set(const QString &key, const QJsonValue &value)
{
	if (m_status.value(key) == value)
		return;
	m_status.insert(key, value);
	m_status.insert(QStringLiteral("updated"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
	m_writeTimer.start();
}

void StatusFile::write()
{
	if (m_path.isEmpty())
		return;
	if (m_guiActivity)
		m_status.insert(guiActivityKey, m_guiActivity);
	QDir().mkpath(QFileInfo(m_path).absolutePath());
	QSaveFile file(m_path);
	if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(m_status).toJson()) < 0 || !file.commit())
		qWarning().noquote() << "cannot write" << m_path << ":" << file.errorString();
}
