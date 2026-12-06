// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuilds.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTimeZone>

#include <algorithm>

#include "Application.h"
#include "FileSystem.h"

namespace Horizon {

QString dataRoot()
{
    return FS::PathCombine(APPLICATION->dataRoot(), "horizon");
}

QString buildsRoot()
{
    return FS::PathCombine(dataRoot(), "builds");
}

QString buildDir(const QString& tag)
{
    return FS::PathCombine(buildsRoot(), tag);
}

QString resourcesDir(const QString& tag)
{
    return FS::PathCombine(dataRoot(), "resources", tag);
}

QString serverJarPath(const QString& minecraftVersion)
{
    return FS::PathCombine(dataRoot(), "server", minecraftVersion, "server.jar");
}

QString platformAsset()
{
    const QString arch = QSysInfo::currentCpuArchitecture();
#if defined(Q_OS_WIN)
    if (arch == QLatin1String("x86_64"))
        return QStringLiteral("horizon-windows-x64.zip");
#elif defined(Q_OS_LINUX)
    if (arch == QLatin1String("x86_64"))
        return QStringLiteral("horizon-linux-x86_64.tar.gz");
#endif
    return {};
}

QString expectedSha256(const QByteArray& sums, const QString& fileName)
{
    static const QRegularExpression line(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
    for (const auto& raw : sums.split('\n')) {
        const auto match = line.match(QString::fromUtf8(raw).trimmed());
        if (match.hasMatch() && match.captured(2).trimmed() == fileName)
            return match.captured(1).toLower();
    }
    return {};
}

QString sha256Of(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

QString sdkAsset()
{
    QString platform = platformAsset();
    if (platform.isEmpty())
        return {};
    // horizon-linux-x86_64.tar.gz -> horizon-sdk-linux-x86_64.tar.gz; horizon-windows-x64.zip -> horizon-sdk-windows-x64.tar.gz
    platform.remove(QRegularExpression(QStringLiteral("\\.(tar\\.gz|zip)$")));
    return QStringLiteral("horizon-sdk-") + platform.mid(QStringLiteral("horizon-").size()) + QStringLiteral(".tar.gz");
}

QString sdkDir(const QString& tag)
{
    return FS::PathCombine(dataRoot(), "sdk", tag);
}

QString sourceArchive(const QString& tag)
{
    return FS::PathCombine(dataRoot(), "source", tag + ".tar.gz");
}

QString nativeWorkDir()
{
    return FS::PathCombine(dataRoot(), "native");
}

QString executableName(const QString& tool)
{
#ifdef Q_OS_WIN
    return tool + QStringLiteral(".exe");
#else
    return tool;
#endif
}

bool isInstalledBuild(const QString& dir)
{
    const QDir build(dir);
    return QFileInfo(build.filePath(".installed")).isFile() && QFileInfo(build.filePath(executableName("horizon-client"))).isFile();
}

bool isInstalledBaseBuild(const QString& dir)
{
    return isInstalledBuild(dir) && QFileInfo(QDir(dir).filePath(executableName("horizon-prepare"))).isFile();
}

QStringList installedBuilds()
{
    static const QRegularExpression dated(QStringLiteral("^(?:nightly|stable)-(\\d{4}-\\d{2}-\\d{2})"));
    const QDir builds(buildsRoot());
    QList<std::pair<QString, QString>> keyed;  // sort key, tag
    for (const auto& tag : builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!isInstalledBaseBuild(builds.filePath(tag)))
            continue;
        // Nightly and Stable builds sort by their date, then by when they were installed; other tags (test-<branch>-<sha>)
        // by the day they were installed, as if built then, rather than as older than every dated build.
        const auto match = dated.match(tag);
        const QString installed =
            QFileInfo(builds.filePath(tag + "/.installed")).lastModified().toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
        keyed.append({ (match.hasMatch() ? match.captured(1) : installed.left(10)) + installed, tag });
    }
    std::stable_sort(keyed.begin(), keyed.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    QStringList tags;
    for (const auto& [key, tag] : keyed)
        tags << tag;
    return tags;
}

QString newestInstalledBuild()
{
    const auto tags = installedBuilds();
    return tags.isEmpty() ? QString() : tags.first();
}

QStringList staleBuilds(const QStringList& newestFirst, const QSet<QString>& keep, int keepNewest)
{
    QStringList stale;
    for (qsizetype i = keepNewest; i < newestFirst.size(); i++)
        if (!keep.contains(newestFirst.at(i)))
            stale << newestFirst.at(i);
    return stale;
}

QStringList pruneBuilds(const QSet<QString>& keep, int keepNewest)
{
    const auto stale = staleBuilds(installedBuilds(), keep, keepNewest);
    for (const auto& tag : stale) {
        if (!isSafeTag(tag))
            continue;
        // The build first: without its .installed it no longer counts, even if the rest can't be removed.
        FS::deletePath(buildDir(tag));
        FS::deletePath(resourcesDir(tag));
        FS::deletePath(sdkDir(tag));
        QFile::remove(sourceArchive(tag));
    }
    return stale;
}

bool isSafeTag(const QString& tag)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$"));
    return safe.match(tag).hasMatch();
}

QList<Release> playableReleases(const QJsonArray& releases, const QString& platformAsset)
{
    QList<Release> playable;
    for (const auto& value : releases) {
        const auto release = value.toObject();
        const QString tag = release.value("tag_name").toString();
        if (release.value("draft").toBool() || !isSafeTag(tag))
            continue;
        bool hasBuild = false, hasSums = false;
        for (const auto& asset : release.value("assets").toArray()) {
            const QString name = asset.toObject().value("name").toString();
            hasBuild = hasBuild || name == platformAsset;
            hasSums = hasSums || name == QLatin1String("SHA256SUMS");
        }
        const auto published = QDateTime::fromString(release.value("published_at").toString(), Qt::ISODate);
        if (!hasBuild || !hasSums || !published.isValid())
            continue;
        playable.append({ tag, published.toUTC(), tag.startsWith(QLatin1String("stable-")) && !release.value("prerelease").toBool() });
    }
    std::stable_sort(playable.begin(), playable.end(), [](const Release& a, const Release& b) { return a.published > b.published; });
    return playable;
}

QString pickRelease(const QJsonArray& releases, bool stable, const QString& platformAsset, const QDateTime& now)
{
    const auto candidates = playableReleases(releases, platformAsset);
    if (candidates.isEmpty())
        return {};
    if (!stable)
        return candidates.first().tag;

    // Stable: the newest build checked by hand (stable-*), else the newest one from before this week, else the newest.
    for (const auto& candidate : candidates)
        if (candidate.verified)
            return candidate.tag;
    const QDate today = now.toUTC().date();
    const QDateTime weekStart(today.addDays(1 - today.dayOfWeek()), QTime(0, 0), QTimeZone::utc());
    for (const auto& candidate : candidates)
        if (candidate.published < weekStart)
            return candidate.tag;
    return candidates.first().tag;
}

}  // namespace Horizon
