// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuilds.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSysInfo>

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

QString newestInstalledBuild()
{
    static const QRegularExpression nightly(QStringLiteral("^nightly-(\\d{4}-\\d{2}-\\d{2})"));
    const QDir builds(buildsRoot());
    QString best;
    QString bestKey;
    for (const auto& tag : builds.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!isInstalledBuild(builds.filePath(tag)))
            continue;
        // Nightlies sort by their date, then by when they were installed; other tags only by the latter.
        const auto match = nightly.match(tag);
        const QString installed =
            QFileInfo(builds.filePath(tag + "/.installed")).lastModified().toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss"));
        const QString key = (match.hasMatch() ? match.captured(1) : QStringLiteral("0000-00-00")) + installed;
        if (key > bestKey) {
            bestKey = key;
            best = tag;
        }
    }
    return best;
}

QString installedCommit()
{
    static const QRegularExpression commit(QStringLiteral("-([0-9a-f]{7,40})$"));
    const auto match = commit.match(newestInstalledBuild());
    return match.hasMatch() ? match.captured(1) : QString();
}

}  // namespace Horizon
