// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonBuildTask.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

#include "Application.h"
#include "FileSystem.h"
#include "horizon/HorizonComponent.h"
#include "archive/ExtractZipTask.h"
#include "net/ChecksumValidator.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

HorizonBuildTask::HorizonBuildTask(Horizon::LaunchContextPtr context, Net::Mode mode, QString pinned, QString instanceId)
    : m_context(std::move(context)), m_mode(mode), m_pinned(std::move(pinned)), m_instanceId(std::move(instanceId))
{}

HorizonBuildTask::~HorizonBuildTask() = default;

bool HorizonBuildTask::abort()
{
    if (m_job)
        m_job->abort();
    if (m_extract)
        m_extract->abort();
    // ExtractZipTask runs in the background; deleting staging immediately after abort() may race with
    // the extraction. We accept this risk for simplicity.
    cleanup();
    emitAborted();
    return true;
}

void HorizonBuildTask::executeTask()
{
    setDetails(tr("Выбор сборки Horizon…"));
    if (Horizon::platformAsset().isEmpty()) {
        fail(tr("Horizon has no build for this computer. It runs on Windows x64 and Linux x86_64."));
        return;
    }
    // An instance set to one build plays it as soon as it is installed, without asking the repository.
    if (!m_pinned.isEmpty() && Horizon::isInstalledBaseBuild(Horizon::buildDir(m_pinned))) {
        finishWith(m_pinned);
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

    const bool stable = APPLICATION->settings()->get("HorizonChannel").toString() != QLatin1String("nightly");
    if (!m_pinned.isEmpty())
        setStatus(tr("Looking for Horizon %1...").arg(m_pinned));
    else
        setStatus(stable ? tr("Looking for the Stable Horizon build...") : tr("Looking for the newest Nightly Horizon build..."));
    m_job = makeShared<NetJob>(tr("Horizon release"), APPLICATION->network());
    const QString path = m_pinned.isEmpty() ? QStringLiteral("releases?per_page=50") : QStringLiteral("releases/tags/") + m_pinned;
    auto [download, response] = Net::Download::makeByteArray(QUrl(QStringLiteral("https://api.github.com/repos/%1/%2").arg(repo, path)));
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
    const auto document = QJsonDocument::fromJson(*m_releaseJson, &parseError);
    const bool stable = APPLICATION->settings()->get("HorizonChannel").toString() != QLatin1String("nightly");
    QJsonArray releases;
    if (m_pinned.isEmpty()) {
        releases = document.array();
        m_tag = Horizon::pickRelease(releases, stable, Horizon::platformAsset(), QDateTime::currentDateTimeUtc());
    } else {
        // releases/tags/<tag> answers with that one release.
        releases.append(document.object());
        const auto playable = Horizon::playableReleases(releases, Horizon::platformAsset());
        m_tag = !playable.isEmpty() && playable.first().tag == m_pinned ? m_pinned : QString();
    }
    if (parseError.error != QJsonParseError::NoError || m_tag.isEmpty()) {
        useInstalled(m_pinned.isEmpty()
                         ? tr("The Horizon builds repository has no usable %1 build.").arg(stable ? tr("Stable") : tr("Nightly"))
                         : tr("The Horizon builds repository has no usable build %1 for this computer.").arg(m_pinned));
        return;
    }
    QJsonObject release;
    for (const auto& value : releases)
        if (value.toObject().value("tag_name").toString() == m_tag)
            release = value.toObject();
    if (Horizon::isInstalledBaseBuild(Horizon::buildDir(m_tag))) {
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
    const QString expected = Horizon::expectedSha256(sumsFile.readAll(), assetName);
    sumsFile.close();
    const QString actual = Horizon::sha256Of(archive);
    if (expected.isEmpty() || actual != expected) {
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
            fail(tr("Horizon %1 has no %2.").arg(m_tag, QString::fromLatin1(tool)));
            return;
        }
#ifndef Q_OS_WIN
        QFile::setPermissions(path, QFile::permissions(path) | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
#endif
    }

    QSaveFile marker(build.filePath(".installed"));
    if (!marker.open(QIODevice::WriteOnly) || marker.write(m_tag.toUtf8()) < 0 || !marker.commit()) {
        fail(tr("Could not finish installing Horizon %1.").arg(m_tag));
        return;
    }

    const QString target = Horizon::buildDir(m_tag);
    FS::deletePath(target);
    if (!QDir().rename(root, target)) {
        fail(tr("Could not move Horizon %1 into %2.").arg(m_tag, target));
        return;
    }
    // Successful installation: clean up temporary directories.
    FS::deletePath(m_stagingDir);
    m_stagingDir.clear();
    FS::deletePath(m_downloadDir);
    m_downloadDir.clear();
    // A new build is in place: the old ones beyond the newest few go, unless an instance is set to them.
    Horizon::pruneUnusedBuilds(m_instanceId, m_tag);
    finishWith(m_tag);
}

void HorizonBuildTask::useInstalled(const QString& reason)
{
    cleanup();
    if (!m_pinned.isEmpty()) {
        // The instance is set to this build: another one would not be what the player chose.
        fail(tr("%1 Horizon %2, which this instance is set to, is not installed. Choose another build in Version, or "
                "\"Automatic\" to follow the channel.")
                 .arg(reason, m_pinned));
        return;
    }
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
    const QString dir = Horizon::buildDir(tag);
    if (!Horizon::isInstalledBaseBuild(dir)) {
        fail(tr("The selected Horizon build %1 is missing or incomplete in %2.").arg(tag, dir));
        return;
    }
    m_context->buildTag = tag;
    m_context->gameBuild = dir;
    m_context->resources = Horizon::resourcesDir(tag);
    setStatus(tr("Horizon %1").arg(tag));
    setDetails(tr("Выбрана сборка Horizon: %1").arg(tag));
    emitSucceeded();
}

void HorizonBuildTask::fail(const QString& reason)
{
    cleanup();
    emitFailed(reason);
}

void HorizonBuildTask::cleanup()
{
    if (!m_stagingDir.isEmpty()) {
        FS::deletePath(m_stagingDir);
        m_stagingDir.clear();
    }
    if (!m_downloadDir.isEmpty()) {
        FS::deletePath(m_downloadDir);
        m_downloadDir.clear();
    }
}
