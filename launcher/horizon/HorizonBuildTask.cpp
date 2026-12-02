// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuildTask.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include "Application.h"
#include "FileSystem.h"
#include "archive/ExtractZipTask.h"
#include "net/ChecksumValidator.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

namespace {

//! The SHA-256 SHA256SUMS lists for `fileName`, lowercase, or empty.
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

//! A release tag that is safe as one folder name.
bool isSafeTag(const QString& tag)
{
    static const QRegularExpression safe(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,127}$"));
    return safe.match(tag).hasMatch();
}

}  // namespace

HorizonBuildTask::HorizonBuildTask(Horizon::LaunchContextPtr context, Net::Mode mode) : m_context(std::move(context)), m_mode(mode) {}

HorizonBuildTask::~HorizonBuildTask() = default;

bool HorizonBuildTask::abort()
{
    if (m_job)
        m_job->abort();
    if (m_extract)
        m_extract->abort();
    if (!m_stagingDir.isEmpty())
        FS::deletePath(m_stagingDir);
    emitAborted();
    return true;
}

void HorizonBuildTask::executeTask()
{
    if (Horizon::platformAsset().isEmpty()) {
        fail(tr("Horizon has no build for this computer. It runs on Windows x64 and Linux x86_64."));
        return;
    }
    if (m_mode == Net::Mode::Offline) {
        useInstalled(tr("Offline: the newest installed Horizon build plays."));
        return;
    }

    const QString repo = APPLICATION->settings()->get("HorizonBuildsRepo").toString().trimmed();
    if (repo.isEmpty() || repo.count('/') != 1) {
        useInstalled(tr("No Horizon builds repository is set (Settings > APIs)."));
        return;
    }

    setStatus(tr("Looking for the newest Horizon build..."));
    m_job = makeShared<NetJob>(tr("Horizon release"), APPLICATION->network());
    auto [download, response] = Net::Download::makeByteArray(QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(repo)));
    m_releaseJson = response;
    m_job->addNetAction(download);
    connect(m_job.get(), &Task::succeeded, this, &HorizonBuildTask::releaseFetched);
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) {
        useInstalled(tr("Could not reach the Horizon builds repository: %1").arg(reason));
    });
    m_job->start();
}

void HorizonBuildTask::releaseFetched()
{
    QJsonParseError parseError;
    const auto release = QJsonDocument::fromJson(*m_releaseJson, &parseError).object();
    m_tag = release.value("tag_name").toString();
    if (parseError.error != QJsonParseError::NoError || !isSafeTag(m_tag)) {
        useInstalled(tr("The Horizon builds repository returned no usable release."));
        return;
    }
    if (Horizon::isInstalledBuild(Horizon::buildDir(m_tag))) {
        finishWith(m_tag);
        return;
    }

    const QString assetName = Horizon::platformAsset();
    QString archiveUrl;
    QString sumsUrl;
    for (const auto& value : release.value("assets").toArray()) {
        const auto asset = value.toObject();
        if (asset.value("name").toString() == assetName)
            archiveUrl = asset.value("browser_download_url").toString();
        else if (asset.value("name").toString() == QLatin1String("SHA256SUMS"))
            sumsUrl = asset.value("browser_download_url").toString();
    }
    if (archiveUrl.isEmpty() || sumsUrl.isEmpty()) {
        useInstalled(tr("Horizon %1 has no %2 or SHA256SUMS.").arg(m_tag, assetName));
        return;
    }

    m_downloadDir = FS::PathCombine(Horizon::buildsRoot(), ".download", m_tag);
    if (!FS::ensureFolderPathExists(m_downloadDir)) {
        fail(tr("Could not create %1.").arg(m_downloadDir));
        return;
    }
    setStatus(tr("Downloading Horizon %1...").arg(m_tag));
    m_job = makeShared<NetJob>(tr("Horizon %1").arg(m_tag), APPLICATION->network());
    m_job->addNetAction(Net::Download::makeFile(QUrl(sumsUrl), FS::PathCombine(m_downloadDir, "SHA256SUMS")));
    m_job->addNetAction(Net::Download::makeFile(QUrl(archiveUrl), FS::PathCombine(m_downloadDir, assetName)));
    connect(m_job.get(), &Task::progress, this, &Task::setProgress);
    connect(m_job.get(), &Task::succeeded, this, &HorizonBuildTask::downloadsFinished);
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) {
        useInstalled(tr("Could not download Horizon %1: %2").arg(m_tag, reason));
    });
    m_job->start();
}

void HorizonBuildTask::downloadsFinished()
{
    const QString assetName = Horizon::platformAsset();
    const QString archive = FS::PathCombine(m_downloadDir, assetName);
    QFile sumsFile(FS::PathCombine(m_downloadDir, "SHA256SUMS"));
    if (!sumsFile.open(QIODevice::ReadOnly)) {
        fail(tr("Could not read the checksums of Horizon %1.").arg(m_tag));
        return;
    }
    const QString expected = expectedSha256(sumsFile.readAll(), assetName);
    sumsFile.close();
    const QString actual = sha256Of(archive);
    if (expected.isEmpty() || actual != expected) {
        FS::deletePath(m_downloadDir);
        fail(tr("The download of Horizon %1 is damaged: its SHA-256 doesn't match SHA256SUMS.").arg(m_tag));
        return;
    }

    setStatus(tr("Unpacking Horizon %1...").arg(m_tag));
    m_stagingDir = FS::PathCombine(Horizon::buildsRoot(), ".staging-" + m_tag);
    FS::deletePath(m_stagingDir);
    if (!FS::ensureFolderPathExists(m_stagingDir)) {
        fail(tr("Could not create %1.").arg(m_stagingDir));
        return;
    }
    m_extract = makeShared<MMCZip::ExtractZipTask>(archive, QDir(m_stagingDir));
    connect(m_extract.get(), &Task::succeeded, this, &HorizonBuildTask::extractionFinished);
    connect(m_extract.get(), &Task::failed, this, [this](const QString& reason) {
        FS::deletePath(m_stagingDir);
        fail(tr("Could not unpack Horizon %1: %2").arg(m_tag, reason));
    });
    m_extract->start();
}

void HorizonBuildTask::extractionFinished()
{
    // Official archives hold the build's files at their root; accept one wrapping folder too.
    QString root = m_stagingDir;
    const QDir staging(m_stagingDir);
    const auto entries = staging.entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    if (!QFileInfo::exists(staging.filePath(Horizon::executableName("horizon-client"))) && entries.size() == 1 &&
        QFileInfo(staging.filePath(entries.first())).isDir())
        root = staging.filePath(entries.first());

    const QDir build(root);
    for (const auto* tool : { "horizon-client", "horizon-prepare" }) {
        const QString path = build.filePath(Horizon::executableName(QString::fromLatin1(tool)));
        if (!QFileInfo(path).isFile()) {
            FS::deletePath(m_stagingDir);
            fail(tr("Horizon %1 has no %2.").arg(m_tag, QString::fromLatin1(tool)));
            return;
        }
#ifndef Q_OS_WIN
        QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
#endif
    }

    QSaveFile marker(build.filePath(".installed"));
    if (!marker.open(QIODevice::WriteOnly) || marker.write(m_tag.toUtf8()) < 0 || !marker.commit()) {
        FS::deletePath(m_stagingDir);
        fail(tr("Could not finish installing Horizon %1.").arg(m_tag));
        return;
    }

    const QString target = Horizon::buildDir(m_tag);
    FS::deletePath(target);
    if (!QDir().rename(root, target)) {
        FS::deletePath(m_stagingDir);
        fail(tr("Could not move Horizon %1 into %2.").arg(m_tag, target));
        return;
    }
    FS::deletePath(m_stagingDir);
    FS::deletePath(m_downloadDir);
    finishWith(m_tag);
}

void HorizonBuildTask::useInstalled(const QString& reason)
{
    const QString tag = Horizon::newestInstalledBuild();
    if (tag.isEmpty()) {
        fail(reason.isEmpty() ? tr("No Horizon build is installed.") : tr("%1 No Horizon build is installed yet.").arg(reason));
        return;
    }
    if (!reason.isEmpty())
        logWarning(reason);
    finishWith(tag);
}

void HorizonBuildTask::finishWith(const QString& tag)
{
    m_context->buildTag = tag;
    m_context->gameBuild = Horizon::buildDir(tag);
    m_context->resources = Horizon::resourcesDir(tag);
    setStatus(tr("Horizon %1").arg(tag));
    emitSucceeded();
}

void HorizonBuildTask::fail(const QString& reason)
{
    emitFailed(reason);
}
