// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuilds.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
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

QString repoSlug(const QString& value)
{
    QString repo = value.trimmed();
    if (repo.contains(QLatin1String("://"))) {
        const QUrl url(repo);
        if (url.host() != QLatin1String("github.com") && url.host() != QLatin1String("www.github.com"))
            return {};
        const auto parts = url.path().split('/', Qt::SkipEmptyParts);
        repo = parts.size() >= 2 ? parts.at(0) + QLatin1Char('/') + parts.at(1) : QString();
    }
    while (repo.endsWith('/'))
        repo.chop(1);
    if (repo.endsWith(QLatin1String(".git")))
        repo.chop(4);
    static const QRegularExpression pattern(QStringLiteral("\\A[A-Za-z0-9-]+/[A-Za-z0-9_.-]+\\z"));
    if (!pattern.match(repo).hasMatch() || repo.endsWith(QLatin1String("/.")) || repo.endsWith(QLatin1String("/..")))
        return {};
    return repo;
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

namespace {
QString uniqueAssetUrl(const QJsonObject& release, const QString& repo, const QString& tag, const QString& name)
{
    static const QRegularExpression repository(QStringLiteral("\\A[A-Za-z0-9_-][A-Za-z0-9_.-]*/[A-Za-z0-9_-][A-Za-z0-9_.-]*\\z"));
    static const QRegularExpression fileName(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9._-]*\\z"));
    if (!repository.match(repo).hasMatch() || !fileName.match(name).hasMatch())
        return {};
    const QString expected = QStringLiteral("https://github.com/") + repo + QStringLiteral("/releases/download/") + tag
                             + QLatin1Char('/') + name;
    QString result;
    int count = 0;
    for (const auto& value : release.value("assets").toArray()) {
        const auto asset = value.toObject();
        if (asset.value("name").toString() != name)
            continue;
        ++count;
        if (asset.value("browser_download_url").toString() == expected)
            result = expected;
    }
    return count == 1 ? result : QString();
}
}  // namespace

std::optional<SdkAssets> sdkAssetsForRelease(const QJsonObject& release, const QString& tag, const QString& repo, const QString& sdkName)
{
    if (!isSafeTag(tag) || release.value("tag_name").toString() != tag || release.value("draft").toBool()
        || sdkName == QLatin1String("horizon-source.tar.gz") || sdkName == QLatin1String("SHA256SUMS"))
        return std::nullopt;
    SdkAssets assets { uniqueAssetUrl(release, repo, tag, sdkName),
                       uniqueAssetUrl(release, repo, tag, QStringLiteral("horizon-source.tar.gz")),
                       uniqueAssetUrl(release, repo, tag, QStringLiteral("SHA256SUMS")) };
    if (assets.sdkUrl.isEmpty() || assets.sourceUrl.isEmpty() || assets.sumsUrl.isEmpty())
        return std::nullopt;
    return assets;
}

QString newestSdkNightly(const QJsonArray& releases, const QString& repo, const QString& platformName, const QString& sdkName,
                         const QString& excludedTag)
{
    QString newest;
    QDateTime latest;
    for (const auto& value : releases) {
        const auto release = value.toObject();
        const QString tag = release.value("tag_name").toString();
        if (!tag.startsWith(QLatin1String("nightly-")) || tag == excludedTag
            || !sdkAssetsForRelease(release, tag, repo, sdkName)
            || platformName == sdkName || platformName == QLatin1String("horizon-source.tar.gz")
            || platformName == QLatin1String("SHA256SUMS") || uniqueAssetUrl(release, repo, tag, platformName).isEmpty())
            continue;
        const QString timestamp = release.value("published_at").toString();
        static const QRegularExpression zone(QStringLiteral("(?:Z|[+-]\\d{2}:\\d{2})\\z"));
        const QDateTime published = QDateTime::fromString(timestamp, Qt::ISODate);
        if (!zone.match(timestamp).hasMatch() || !published.isValid())
            continue;
        if (!latest.isValid() || published.toUTC() > latest) {
            latest = published.toUTC();
            newest = tag;
        }
    }
    return newest;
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
