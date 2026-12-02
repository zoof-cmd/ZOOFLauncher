// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuilds.h"

#include <QDateTime>
#include <QDir>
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
