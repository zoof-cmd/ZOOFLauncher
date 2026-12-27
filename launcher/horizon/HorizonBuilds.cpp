// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuilds.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTimeZone>
#include <QUrl>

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
    QString result;
    for (const auto& raw : sums.split('\n')) {
        const auto match = line.match(QString::fromUtf8(raw).trimmed());
        if (match.hasMatch() && match.captured(2).trimmed() == fileName) {
            if (!result.isEmpty())
                return {};
            result = match.captured(1).toLower();
        }
    }
    return result;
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

bool matchesReleaseChecksum(const QByteArray& sums, const QString& path)
{
    const auto expected = expectedSha256(sums, QFileInfo(path).fileName());
    return !expected.isEmpty() && sha256Of(path) == expected;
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

QString buildMinecraftVersion(const QString& dir)
{
    QFile file(QDir(dir).filePath("research-lock.json"));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object().value("minecraft").toObject().value("version").toString();
}

QStringList installedBuilds(const QString& game)
{
    static const QRegularExpression dated(QStringLiteral("^(?:nightly|stable)-(\\d{4}-\\d{2}-\\d{2})"));
    const QDir builds(buildsRoot());
    QList<std::pair<QString, QString>> keyed;  // sort key, tag
    for (const auto& tag : builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!isSafeTag(tag) || !isInstalledBaseBuild(builds.filePath(tag)) ||
            (!game.isEmpty() && buildMinecraftVersion(builds.filePath(tag)) != game))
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

QString newestInstalledBuild(const QString& game)
{
    const auto tags = installedBuilds(game);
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

QStringList staleBuildsPerVersion(const QSet<QString>& keep, int keepNewest)
{
    QMap<QString, QStringList> groups;
    for (const auto& tag : installedBuilds())
        groups[buildMinecraftVersion(buildDir(tag))] << tag;
    QStringList stale;
    for (const auto& tags : std::as_const(groups))
        stale << staleBuilds(tags, keep, keepNewest);
    return stale;
}

QStringList pruneBuilds(const QSet<QString>& keep, int keepNewest)
{
    const auto stale = staleBuildsPerVersion(keep, keepNewest);
    for (const auto& tag : stale) {
        if (!isSafeTag(tag))
            continue;
        removeBuild(tag);
    }
    return stale;
}

QStringList buildPaths(const QString& tag)
{
    return { buildDir(tag), resourcesDir(tag), sdkDir(tag), sourceArchive(tag) };
}

void removeBuild(const QString& tag)
{
    if (!isSafeTag(tag))
        return;
    // The build first: without its .installed it no longer counts, even if the rest can't be removed.
    FS::deletePath(buildDir(tag));
    FS::deletePath(resourcesDir(tag));
    FS::deletePath(sdkDir(tag));
    QFile::remove(sourceArchive(tag));
}

qint64 pathSize(const QString& path)
{
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists())
        return 0;
    if (!info.isDir())
        return info.size();
    qint64 total = 0;
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
    }
    return total;
}

QStringList orphanedPaths()
{
    QStringList orphans;
    // A build folder that never got its .installed: an interrupted download or unpacking.
    const QDir builds(buildsRoot());
    QSet<QString> present;
    for (const auto& tag : builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!isSafeTag(tag))
            continue;
        if (isInstalledBuild(builds.filePath(tag)))
            present.insert(tag);
        else
            orphans << builds.filePath(tag);
    }
    // Resources, SDKs and source archives are named after their build's tag.
    const QList<std::pair<QString, QString>> kinds = { { FS::PathCombine(dataRoot(), "resources"), QString() },
                                                       { FS::PathCombine(dataRoot(), "sdk"), QString() },
                                                       { FS::PathCombine(dataRoot(), "source"), QStringLiteral(".tar.gz") } };
    for (const auto& [folder, suffix] : kinds) {
        const QDir dir(folder);
        for (const auto& entry : dir.entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) {
            QString tag = entry;
            if (!suffix.isEmpty()) {
                if (!tag.endsWith(suffix))
                    continue;
                tag.chop(suffix.size());
            }
            if (isSafeTag(tag) && !present.contains(tag))
                orphans << dir.filePath(entry);
        }
    }
    return orphans;
}

bool isSafeTag(const QString& tag)
{
    static const QRegularExpression safe(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._-]{0,127}\\z"));
    return safe.match(tag).hasMatch();
}

}  // namespace Horizon
