// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonGameLaunch.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef Q_OS_UNIX
#include <unistd.h>
#include <sys/stat.h>
#endif

namespace Horizon {

namespace {

bool isValidVersionTag(const QString& tag)
{
    if (tag.isEmpty())
        return false;
    if (tag.contains('/') || tag.contains('\\'))
        return false;
    if (tag == "." || tag == "..")
        return false;
    return true;
}

QString readFileContent(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(file.readAll());
}

bool writeFileContent(const QString& path, const QByteArray& data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    return file.write(data) == data.size();
}

bool copyFileWithFallback(const QString& src, const QString& dst)
{
#ifdef Q_OS_UNIX
    if (::link(QFile::encodeName(src).constData(), QFile::encodeName(dst).constData()) == 0)
        return true;
    // Fallback to copy
#elif defined(Q_OS_WIN)
    const QString nativeSrc = QDir::toNativeSeparators(src);
    const QString nativeDst = QDir::toNativeSeparators(dst);
    if (CreateHardLinkW(reinterpret_cast<LPCWSTR>(nativeDst.utf16()), reinterpret_cast<LPCWSTR>(nativeSrc.utf16()), nullptr))
        return true;
    // Fallback to copy (e.g. FAT32 or another volume)
#endif
    if (!QFile::copy(src, dst))
        return false;
#ifdef Q_OS_UNIX
    QFileInfo srcInfo(src);
    QFile::setPermissions(dst, srcInfo.permissions());
#endif
    return true;
}

bool copySymlink(const QString& src, const QString& dst)
{
#ifdef Q_OS_UNIX
    char buffer[4096];
    const ssize_t len = ::readlink(src.toUtf8().constData(), buffer, sizeof(buffer) - 1);
    if (len >= 0) {
        buffer[len] = '\0';
        return ::symlink(buffer, dst.toUtf8().constData()) == 0;
    }
#endif
    // On non-Unix or readlink failure, copy the target
    QFileInfo srcInfo(src);
    if (srcInfo.isDir()) {
        return QDir(src).mkpath(dst);
    }
    return QFile::copy(src, dst);
}

bool mirrorRecursive(const QString& srcDir, const QString& dstDir, const QString& topLevelSkip1, const QString& topLevelSkip2, bool isTopLevel)
{
    QDir srcDirObj(srcDir);
    if (!srcDirObj.exists())
        return false;

    QDir dstDirObj(dstDir);
    if (!dstDirObj.mkpath("."))
        return false;

    const auto entries = srcDirObj.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& entry : entries) {
        const QString name = entry.fileName();
        if (isTopLevel && (name == topLevelSkip1 || name == topLevelSkip2))
            continue;

        const QString srcPath = entry.absoluteFilePath();
        const QString dstPath = QDir(dstDir).filePath(name);

        if (entry.isSymLink()) {
            if (!copySymlink(srcPath, dstPath))
                return false;
        } else if (entry.isDir()) {
            if (!mirrorRecursive(srcPath, dstPath, topLevelSkip1, topLevelSkip2, false))
                return false;
        } else if (entry.isFile()) {
            if (!copyFileWithFallback(srcPath, dstPath))
                return false;
        }
    }
    return true;
}

} // namespace

QString clientExecutableName()
{
#ifdef Q_OS_WIN
    return QStringLiteral("horizon-client.exe");
#else
    return QStringLiteral("horizon-client");
#endif
}

GameLaunchPlan planGameLaunch(const QString& backendRoot)
{
    GameLaunchPlan plan;

    // 1. Try to read instances.json
    const QString instancesPath = QDir(backendRoot).filePath("instances.json");
    QString versionTag;

    if (QFileInfo::exists(instancesPath)) {
        const QString jsonContent = readFileContent(instancesPath);
        if (!jsonContent.isEmpty()) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(jsonContent.toUtf8(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
                const QJsonObject root = doc.object();
                if (root.contains("instances") && root["instances"].isObject()) {
                    const QJsonObject instances = root["instances"].toObject();
                    // Prefer "horizon" key
                    if (instances.contains("horizon") && instances["horizon"].isObject()) {
                        const QJsonObject horizon = instances["horizon"].toObject();
                        if (horizon.contains("version") && horizon["version"].isString()) {
                            versionTag = horizon["version"].toString();
                        }
                    } else if (instances.size() == 1) {
                        // Only one entry, use it
                        const auto it = instances.begin();
                        if (it.value().isObject()) {
                            const QJsonObject instance = it.value().toObject();
                            if (instance.contains("version") && instance["version"].isString()) {
                                versionTag = instance["version"].toString();
                            }
                        }
                    }
                }
            }
        }
    }

    // 2. A backend without an instances record still stores the selected version in settings.json.
    if (versionTag.isEmpty()) {
        const QJsonDocument settings = QJsonDocument::fromJson(readFileContent(QDir(backendRoot).filePath("settings.json")).toUtf8());
        if (settings.isObject())
            versionTag = settings.object().value(QStringLiteral("selected")).toString();
    }

    // 3. Last resort: the newest completely installed version. This also covers developer-* and native-* builds.
    if (versionTag.isEmpty()) {
        const QDir versionsDir(QDir(backendRoot).filePath(QStringLiteral("versions")));
        QDateTime newestInstall;
        for (const QFileInfo& version : versionsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString name = version.fileName();
            const QFileInfo installed(versionsDir.filePath(name + QStringLiteral("/.installed")));
            if (!installed.isFile() || !QFileInfo(QDir(versionsDir.filePath(name)).filePath(clientExecutableName())).isExecutable())
                continue;
            const QDateTime modified = installed.lastModified();
            if (versionTag.isEmpty() || modified > newestInstall || (modified == newestInstall && name > versionTag)) {
                newestInstall = modified;
                versionTag = name;
            }
        }
    }

    // 4. Validate versionTag
    if (versionTag.isEmpty()) {
        plan.error = QStringLiteral("No installed Horizon version was found. Install one on the Horizon Backend page.");
        return plan;
    }
    if (!isValidVersionTag(versionTag)) {
        plan.error = QStringLiteral("Invalid version tag: %1").arg(versionTag);
        return plan;
    }

    // 4. Check versionDir
    const QString versionDir = QDir(backendRoot).filePath("versions/" + versionTag);
    if (!QDir(versionDir).exists()) {
        plan.error = QStringLiteral("Version directory does not exist: %1").arg(versionDir);
        return plan;
    }

    const QString installedMarker = QDir(versionDir).filePath(".installed");
    if (!QFileInfo::exists(installedMarker)) {
        plan.error = QStringLiteral("Version not installed (missing .installed): %1").arg(versionTag);
        return plan;
    }

    const QString horizonClient = QDir(versionDir).filePath(clientExecutableName());
    if (!QFileInfo(horizonClient).isExecutable()) {
        plan.error = QStringLiteral("%1 not found or not executable in: %2").arg(clientExecutableName(), versionDir);
        return plan;
    }

    // 5. Determine base directory for resources
    QString baseDir = versionDir;
    const QString nativeModsJson = QDir(versionDir).filePath("native-mods.json");
    if (QFileInfo::exists(nativeModsJson)) {
        const QString jsonContent = readFileContent(nativeModsJson);
        if (!jsonContent.isEmpty()) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(jsonContent.toUtf8(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
                const QJsonObject obj = doc.object();
                if (obj.contains("base") && obj["base"].isString()) {
                    const QString baseTag = obj["base"].toString();
                    if (isValidVersionTag(baseTag)) {
                        const QString candidateBaseDir = QDir(backendRoot).filePath("versions/" + baseTag);
                        if (QDir(candidateBaseDir).exists()) {
                            baseDir = candidateBaseDir;
                        }
                    }
                }
            }
        }
    }

    // 6. Get Minecraft version from research-lock.json in baseDir
    QString minecraftVersion = QStringLiteral("26.3");
    const QString researchLockJson = QDir(baseDir).filePath("research-lock.json");
    if (QFileInfo::exists(researchLockJson)) {
        const QString jsonContent = readFileContent(researchLockJson);
        if (!jsonContent.isEmpty()) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(jsonContent.toUtf8(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isObject()) {
                const QJsonObject root = doc.object();
                if (root.contains("minecraft") && root["minecraft"].isObject()) {
                    const QJsonObject mc = root["minecraft"].toObject();
                    if (mc.contains("version") && mc["version"].isString()) {
                        minecraftVersion = mc["version"].toString();
                    }
                }
            }
        }
    }

    // 7. Resources directory
    const QString resourcesDir = QDir(baseDir).filePath(".local/horizon-client/" + minecraftVersion);
    if (!QDir(resourcesDir).exists()) {
        plan.error = QStringLiteral("Horizon's game files are not prepared for %1. Run Prepare on the Horizon Backend page.").arg(versionTag);
        return plan;
    }

    plan.versionTag = versionTag;
    plan.versionDir = versionDir;
    plan.resources = resourcesDir;
    return plan;
}

bool mirrorVersion(const QString& versionDir, const QString& runDir, QString* error)
{
    // Check for existing valid mirror
    const QString mirrorOfPath = QDir(runDir).filePath(".mirror-of");
    if (QFileInfo::exists(mirrorOfPath) && QFileInfo::exists(QDir(runDir).filePath(clientExecutableName()))) {
        const QString content = readFileContent(mirrorOfPath);
        const QStringList lines = content.split('\n', Qt::SkipEmptyParts);
        if (lines.size() >= 2) {
            const QString storedVersionDir = lines[0];
            const qint64 storedMtime = lines[1].toLongLong();

            const QString installedMarker = QDir(versionDir).filePath(".installed");
            const qint64 currentMtime = QFileInfo(installedMarker).lastModified().toMSecsSinceEpoch();

            if (storedVersionDir == QDir(versionDir).absolutePath() && storedMtime == currentMtime) {
                return true;
            }
        }
    }

    // Build in temporary directory
    const QString partialDir = runDir + ".partial";
    QDir partialDirObj(partialDir);
    if (partialDirObj.exists()) {
        if (!partialDirObj.removeRecursively()) {
            if (error) *error = QStringLiteral("Failed to remove old partial directory: %1").arg(partialDir);
            return false;
        }
    }

    // Mirror versionDir to partialDir, skipping .local and .last-used at top level
    if (!mirrorRecursive(versionDir, partialDir, QStringLiteral(".local"), QStringLiteral(".last-used"), true)) {
        if (error) *error = QStringLiteral("Failed to mirror version directory: %1").arg(versionDir);
        partialDirObj.removeRecursively();
        return false;
    }

    // Write .mirror-of file
    const QString installedMarker = QDir(versionDir).filePath(".installed");
    const qint64 mtime = QFileInfo(installedMarker).lastModified().toMSecsSinceEpoch();
    const QByteArray mirrorOfContent = QDir(versionDir).absolutePath().toUtf8() + '\n' + QByteArray::number(mtime) + '\n';
    if (!writeFileContent(QDir(partialDir).filePath(".mirror-of"), mirrorOfContent)) {
        if (error) *error = QStringLiteral("Failed to write .mirror-of file in: %1").arg(partialDir);
        partialDirObj.removeRecursively();
        return false;
    }

    // Remove old runDir and rename partial to runDir
    QDir runDirObj(runDir);
    if (runDirObj.exists()) {
        if (!runDirObj.removeRecursively()) {
            if (error) *error = QStringLiteral("Failed to remove old run directory: %1").arg(runDir);
            partialDirObj.removeRecursively();
            return false;
        }
    }

    if (!QDir().rename(partialDir, runDir)) {
        if (error) *error = QStringLiteral("Failed to rename partial directory to run directory: %1 -> %2").arg(partialDir, runDir);
        partialDirObj.removeRecursively();
        return false;
    }

    // Remove sibling directories (older mirrors)
    const QString runDirParent = QFileInfo(runDir).absolutePath();
    QDir parentDir(runDirParent);
    const QString runDirName = QFileInfo(runDir).fileName();
    for (const QFileInfo& sibling : parentDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (sibling.fileName() != runDirName) {
            QDir siblingDir(sibling.absoluteFilePath());
            siblingDir.removeRecursively();
        }
    }

    return true;
}

QByteArray sessionJson(const QString& name, const QString& uuid, const QString& accessToken)
{
    QString cleanUuid = uuid;
    cleanUuid.remove('-');
    cleanUuid = cleanUuid.toLower();

    QJsonObject obj;
    obj["name"] = name;
    obj["uuid"] = cleanUuid;
    obj["access_token"] = accessToken;
    obj["user_type"] = QStringLiteral("msa");

    QJsonDocument doc(obj);
    return doc.toJson(QJsonDocument::Compact);
}

} // namespace Horizon
