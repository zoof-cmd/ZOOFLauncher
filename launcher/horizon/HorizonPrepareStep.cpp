// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonPrepareStep.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include "Application.h"
#include "launch/LaunchTask.h"
#include "FileSystem.h"
#include "meta/Index.h"
#include "minecraft/MinecraftInstance.h"
#include "net/ChecksumValidator.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

namespace {

QString sha1Of(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha1);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

bool isSha1(const QString& value)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{40}$"));
    return hex.match(value).hasMatch();
}

}  // namespace

HorizonPrepareStep::HorizonPrepareStep(LaunchTask* parent, MinecraftInstance* instance, Horizon::LaunchContextPtr context, Net::Mode mode)
    : LaunchStep(parent), m_instance(instance), m_context(std::move(context)), m_mode(mode)
{}

HorizonPrepareStep::~HorizonPrepareStep()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

QString HorizonPrepareStep::program() const
{
    return QDir(Horizon::buildDir(m_context->buildTag)).filePath(Horizon::executableName("horizon-prepare"));
}

bool HorizonPrepareStep::abort()
{
    if (m_download)
        m_download->abort();
    if (m_process && m_process->state() != QProcess::NotRunning)
        m_process->kill();
    emitAborted();
    return true;
}

void HorizonPrepareStep::executeTask()
{
    m_parent->setDetails(tr("Подготовка ресурсов Horizon… (сборка %1)").arg(m_context->buildTag));
    if (m_context->buildTag.isEmpty()) {
        fail(tr("No Horizon build was chosen for this launch."));
        return;
    }

    // What this build needs, from its research-lock.json: the Minecraft version and Mojang's pinned files.
    QFile lockFile(QDir(Horizon::buildDir(m_context->buildTag)).filePath("research-lock.json"));
    if (lockFile.open(QIODevice::ReadOnly)) {
        const auto minecraft = QJsonDocument::fromJson(lockFile.readAll()).object().value("minecraft").toObject();
        m_minecraftVersion = minecraft.value("version").toString();
        m_manifestSha1 = minecraft.value("manifest_sha1").toString().toLower();
        m_serverSha1 = minecraft.value("server_sha1").toString().toLower();
    }
    if (m_minecraftVersion.isEmpty() || m_minecraftVersion != m_context->minecraftVersion) {
        fail(tr("The Horizon build does not match Minecraft %1.").arg(m_context->minecraftVersion));
        return;
    }

    FS::ensureFolderPathExists(m_context->resources);
    runCheck();
}

void HorizonPrepareStep::runCheck()
{
    emit logLine(tr("Checking Horizon's resources in %1").arg(m_context->resources), MessageLevel::Launcher);
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(Horizon::buildDir(m_context->buildTag));
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::finished, this, &HorizonPrepareStep::checkFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(tr("Could not start %1: %2").arg(program(), m_process->errorString()));
    });
    m_process->start(program(), { "--check", "--output", m_context->resources });
}

void HorizonPrepareStep::checkFinished(int exitCode, QProcess::ExitStatus status)
{
    const QString output = QString::fromUtf8(m_process->readAll()).trimmed();
    m_process->deleteLater();
    m_process = nullptr;
    if (status == QProcess::NormalExit && exitCode == 0) {
        emit logLine(tr("Horizon's resources are ready."), MessageLevel::Launcher);
        emitSucceeded();
        return;
    }
    if (status != QProcess::NormalExit || exitCode != 1) {
        fail(tr("horizon-prepare --check failed (exit code %1): %2").arg(exitCode).arg(output));
        return;
    }
    emit logLine(tr("Horizon's resources need preparing. The first time takes a few minutes."), MessageLevel::Launcher);
    ensureMinecraftMeta();
}

void HorizonPrepareStep::ensureMinecraftMeta()
{
    // horizon-prepare reads Minecraft's version JSON where this launcher keeps it (meta/net.minecraft/<version>.json, with
    // --prism-dir). A metadata download that failed, say while the launcher still asked a server that is down, leaves it
    // missing even though the instance resolved: fetch it again first.
    const QString file = QDir("meta").absoluteFilePath(QStringLiteral("net.minecraft/%1.json").arg(m_minecraftVersion));
    if (QFileInfo(file).isFile() || m_mode == Net::Mode::Offline) {
        ensureServerJar();
        return;
    }
    emit logLine(tr("Downloading Minecraft %1's metadata").arg(m_minecraftVersion), MessageLevel::Launcher);
    m_download = APPLICATION->metadataIndex()->loadVersion("net.minecraft", m_minecraftVersion, Net::Mode::Online, true);
    connect(m_download.get(), &Task::failed, this,
            [this](const QString& reason) { fail(tr("Could not download Minecraft %1's metadata: %2").arg(m_minecraftVersion, reason)); });
    connect(m_download.get(), &Task::succeeded, this, [this, file] {
        if (!QFileInfo(file).isFile()) {
            fail(tr("Minecraft %1's metadata was downloaded but not saved to %2.").arg(m_minecraftVersion, file));
            return;
        }
        ensureServerJar();
    });
    if (!m_download->isRunning())
        m_download->start();
}

void HorizonPrepareStep::ensureServerJar()
{
    const QString jar = Horizon::serverJarPath(m_minecraftVersion);
    if (QFileInfo(jar).isFile() && (m_serverSha1.isEmpty() || sha1Of(jar) == m_serverSha1)) {
        runPrepare();
        return;
    }
    if (m_mode == Net::Mode::Offline) {
        fail(tr("Preparing Horizon needs Minecraft %1's server jar, which is downloaded online. Launch online once.").arg(m_minecraftVersion));
        return;
    }
    if (!isSha1(m_manifestSha1) || !isSha1(m_serverSha1)) {
        fail(tr("Horizon %1 has no pinned Minecraft version manifest in research-lock.json.").arg(m_context->buildTag));
        return;
    }

    // Mojang's version JSON at exactly the pinned revision names the server jar.
    emit logLine(tr("Downloading Minecraft %1's server jar from Mojang").arg(m_minecraftVersion), MessageLevel::Launcher);
    auto job = makeShared<NetJob>(tr("Minecraft %1 version").arg(m_minecraftVersion), APPLICATION->network());
    auto [manifest, response] = Net::Download::makeByteArray(
        QUrl(QStringLiteral("https://piston-meta.mojang.com/v1/packages/%1/%2.json").arg(m_manifestSha1, m_minecraftVersion)));
    manifest->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, m_manifestSha1));
    m_manifestJson = response;
    job->addNetAction(manifest);
    m_download = job;
    connect(job.get(), &Task::failed, this, [this](const QString& reason) { fail(tr("Could not download the Minecraft version manifest: %1").arg(reason)); });
    connect(job.get(), &Task::succeeded, this, [this] {
        const auto server = QJsonDocument::fromJson(*m_manifestJson).object().value("downloads").toObject().value("server").toObject();
        const QUrl url(server.value("url").toString());
        if (!url.isValid() || url.scheme() != QLatin1String("https")) {
            fail(tr("Minecraft %1's version manifest names no server jar.").arg(m_minecraftVersion));
            return;
        }
        const QString jar = Horizon::serverJarPath(m_minecraftVersion);
        FS::ensureFolderPathExists(QFileInfo(jar).absolutePath());
        auto job = makeShared<NetJob>(tr("Minecraft %1 server jar").arg(m_minecraftVersion), APPLICATION->network());
        auto download = Net::Download::makeFile(url, jar);
        download->addValidator(new Net::ChecksumValidator(QCryptographicHash::Sha1, m_serverSha1));
        job->addNetAction(download);
        m_download = job;
        connect(job.get(), &Task::progress, this, &Task::setProgress);
        connect(job.get(), &Task::failed, this, [this](const QString& reason) { fail(tr("Could not download the server jar: %1").arg(reason)); });
        connect(job.get(), &Task::succeeded, this, &HorizonPrepareStep::runPrepare);
        job->start();
    });
    job->start();
}

void HorizonPrepareStep::runPrepare()
{
    m_download.reset();
    QStringList args{ "--prepare",  "--server-jar", Horizon::serverJarPath(m_minecraftVersion),
                      "--prism-dir", m_instance->instanceRoot(), "--output", m_context->resources, "--complete", "--progress", "json" };
    // The launcher's own Java of Minecraft's version (AutoInstallJava, Horizon mode); without one, horizon-prepare looks
    // for Java itself. The instance's Java settings don't apply to Horizon.
    if (!m_context->javaHome.isEmpty())
        args << "--java-home" << m_context->javaHome;

    setStatus(tr("Preparing Horizon's resources..."));
    m_stdoutBuffer.clear();
    m_lastError.clear();
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(Horizon::buildDir(m_context->buildTag));
    connect(m_process, &QProcess::readyReadStandardOutput, this, &HorizonPrepareStep::prepareOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        for (const auto& line : QString::fromUtf8(m_process->readAllStandardError()).split('\n', Qt::SkipEmptyParts))
            emit logLine(line, MessageLevel::Launcher);
    });
    connect(m_process, &QProcess::finished, this, &HorizonPrepareStep::prepareFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(tr("Could not start %1: %2").arg(program(), m_process->errorString()));
    });
    m_process->start(program(), args);
}

void HorizonPrepareStep::prepareOutput()
{
    m_stdoutBuffer += m_process->readAllStandardOutput();
    int newline;
    while ((newline = m_stdoutBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_stdoutBuffer.left(newline).trimmed();
        m_stdoutBuffer.remove(0, newline + 1);
        if (line.isEmpty())
            continue;
        // --progress json: one object per line, {"message"}, {"fraction"} or, last on failure, {"error"}.
        const auto object = QJsonDocument::fromJson(line).object();
        if (object.contains("fraction")) {
            setProgress(qRound(object.value("fraction").toDouble() * 1000), 1000);
        } else if (object.contains("message")) {
            setStatus(object.value("message").toString());
            emit logLine(object.value("message").toString(), MessageLevel::Launcher);
        } else if (object.contains("error")) {
            m_lastError = object.value("error").toString();
            emit logLine(m_lastError, MessageLevel::Error);
        } else {
            emit logLine(QString::fromUtf8(line), MessageLevel::Launcher);
        }
    }
}

void HorizonPrepareStep::prepareFinished(int exitCode, QProcess::ExitStatus status)
{
    prepareOutput();
    // The last line may end without a newline: it is often the one that matters ({"error"}).
    if (!m_stdoutBuffer.trimmed().isEmpty()) {
        m_stdoutBuffer += '\n';
        prepareOutput();
    }
    m_process->deleteLater();
    m_process = nullptr;
    if (status == QProcess::NormalExit && exitCode == 0) {
        emit logLine(tr("Horizon's resources are ready."), MessageLevel::Launcher);
        emitSucceeded();
        return;
    }
    fail(m_lastError.isEmpty() ? tr("Preparing Horizon's resources failed (exit code %1).").arg(exitCode)
                               : tr("Preparing Horizon's resources failed: %1").arg(m_lastError));
}

void HorizonPrepareStep::fail(const QString& reason)
{
    if (isFinished())
        return;
    emit logLine(reason, MessageLevel::Fatal);
    emitFailed(reason);
}
