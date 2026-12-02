// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonRuntimeInstallTask.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTextStream>
#include <QtConcurrent/QtConcurrent>

#include <optional>
#include <utility>

#include "archive/ExtractZipTask.h"

namespace {

QString sha256File(const QString& path, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error = HorizonRuntimeInstallTask::tr("Cannot open %1 for SHA256 verification: %2").arg(path, file.errorString());
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray data = file.read(1024 * 1024);
        if (data.isEmpty() && file.error() != QFileDevice::NoError) {
            error = HorizonRuntimeInstallTask::tr("Cannot read %1 for SHA256 verification: %2").arg(path, file.errorString());
            return {};
        }
        hash.addData(data);
    }

    return QString::fromLatin1(hash.result().toHex());
}

bool verifySha256(const QString& path, const QString& expected, QString& error)
{
    const QString actual = sha256File(path, error);
    if (actual.isEmpty())
        return false;
    if (actual.compare(expected.trimmed(), Qt::CaseInsensitive) != 0) {
        error = HorizonRuntimeInstallTask::tr("SHA256 mismatch for %1: expected %2, got %3").arg(path, expected, actual);
        return false;
    }
    return true;
}

QString expectedFromSums(const QString& sumsPath, const QString& fileName, QString& error)
{
    QFile file(sumsPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        error = HorizonRuntimeInstallTask::tr("Cannot open checksum file %1: %2").arg(sumsPath, file.errorString());
        return {};
    }

    static const QRegularExpression linePattern(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
    QTextStream stream(&file);
    while (!stream.atEnd()) {
        const auto match = linePattern.match(stream.readLine().trimmed());
        if (match.hasMatch() && match.captured(2).trimmed() == fileName)
            return match.captured(1).toLower();
    }

    error = HorizonRuntimeInstallTask::tr("Checksum file %1 has no SHA256 entry for %2").arg(sumsPath, fileName);
    return {};
}

std::optional<QString> extractArchive(const QString& archivePath, const QString& outputPath)
{
    MMCZip::ExtractZipTask task(archivePath, QDir(outputPath));
    QEventLoop loop;
    std::optional<QString> failure;

    QObject::connect(&task, &Task::succeeded, &loop, &QEventLoop::quit);
    QObject::connect(&task, &Task::failed, &loop, [&failure, &loop](const QString& reason) {
        failure = reason;
        loop.quit();
    });
    QObject::connect(&task, &Task::aborted, &loop, [&failure, &loop] {
        failure = HorizonRuntimeInstallTask::tr("Archive extraction was aborted");
        loop.quit();
    });

    task.start();
    if (task.isRunning())
        loop.exec();

    if (!task.wasSuccessful() && !failure)
        failure = task.failReason().isEmpty() ? HorizonRuntimeInstallTask::tr("Unknown archive extraction error") : task.failReason();
    return failure;
}

bool writeFile(const QString& path, const QByteArray& contents, QString& error)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        error = HorizonRuntimeInstallTask::tr("Cannot create %1: %2").arg(path, file.errorString());
        return false;
    }
    if (!contents.isEmpty() && file.write(contents) != contents.size()) {
        error = HorizonRuntimeInstallTask::tr("Cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    if (!file.flush()) {
        error = HorizonRuntimeInstallTask::tr("Cannot flush %1: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

}  // namespace

HorizonRuntimeInstallTask::HorizonRuntimeInstallTask(QString offlineArchivePath, QString backendRoot, QObject* parent)
    : Task(), m_offlineArchivePath(std::move(offlineArchivePath)), m_backendRoot(std::move(backendRoot))
{
    setParent(parent);
    connect(&m_watcher, &QFutureWatcher<WorkResult>::finished, this, &HorizonRuntimeInstallTask::finish);
}

HorizonRuntimeInstallTask::~HorizonRuntimeInstallTask()
{
    // install() runs on a pool thread and captures this; never let it outlive the task.
    m_abortRequested.store(true);
    m_watcher.disconnect(this);
    if (m_future.isRunning())
        m_future.waitForFinished();
}

QString HorizonRuntimeInstallTask::executablePath() const
{
#ifdef Q_OS_WIN
    return QDir(m_backendRoot).filePath(QStringLiteral("bin/horizon-launcher.exe"));
#else
    return QDir(m_backendRoot).filePath(QStringLiteral("bin/horizon-launcher"));
#endif
}

bool HorizonRuntimeInstallTask::abort()
{
    if (!canAbort() || !isRunning())
        return false;
    m_abortRequested.store(true);
    setStatus(tr("Cancelling Horizon runtime installation after the current step..."));
    return true;
}

void HorizonRuntimeInstallTask::executeTask()
{
#if !defined(Q_OS_LINUX)
    emitFailed(tr("The Horizon offline runtime installer supports only Linux x86_64. On Windows, install Horizon Launcher with "
                  "its official setup (it is found automatically) or set its path in Settings > Horizon, then use Install online."));
#else
    // No early return before this point on Windows: MSVC treats the code after it as unreachable (C4702, an error here).
    if (QSysInfo::currentCpuArchitecture() != QLatin1String("x86_64")) {
        emitFailed(tr("The Horizon offline runtime installer supports only Linux x86_64 (current CPU architecture: %1).")
                       .arg(QSysInfo::currentCpuArchitecture()));
        return;
    }

    if (m_backendRoot.trimmed().isEmpty()) {
        emitFailed(tr("The Horizon backend root directory is empty."));
        return;
    }

    m_abortRequested.store(false);
    setAbortable(true);
    setStatus(tr("Installing the Horizon runtime..."));
    m_future = QtConcurrent::run([this] { return install(); });
    m_watcher.setFuture(m_future);
#endif
}

HorizonRuntimeInstallTask::WorkResult HorizonRuntimeInstallTask::install()
{
    const QDir root(QDir(m_backendRoot).absolutePath());
    const QString stagePath = root.filePath(QStringLiteral(".stage"));

    auto fail = [&stagePath](const QString& message) {
        QDir(stagePath).removeRecursively();
        return WorkResult{ false, false, message };
    };
    auto cancelled = [&stagePath] {
        QDir(stagePath).removeRecursively();
        return WorkResult{ false, true, {} };
    };

    if (m_abortRequested.load())
        return cancelled();

    if (!root.mkpath(QStringLiteral(".")))
        return fail(tr("Cannot create Horizon backend root directory %1.").arg(root.absolutePath()));
    if (QFileInfo::exists(stagePath) && !QDir(stagePath).removeRecursively())
        return fail(tr("Cannot remove old Horizon staging directory %1.").arg(stagePath));
    if (!root.mkpath(QStringLiteral(".stage")))
        return fail(tr("Cannot create Horizon staging directory %1.").arg(stagePath));

    QString error;
    if (!QFileInfo(m_offlineArchivePath).isFile())
        return fail(tr("Horizon offline archive does not exist or is not a file: %1").arg(m_offlineArchivePath));
    if (!m_expectedSha256.isEmpty() && !verifySha256(m_offlineArchivePath, m_expectedSha256, error))
        return fail(error);

    if (m_abortRequested.load())
        return cancelled();

    if (const auto extractionError = extractArchive(m_offlineArchivePath, stagePath))
        return fail(tr("Cannot extract Horizon offline archive: %1").arg(*extractionError));

    if (m_abortRequested.load())
        return cancelled();

    const QDir bundleRoot(QDir(stagePath).filePath(QStringLiteral("Horizon-Offline-Linux-x64")));
    const QDir assets(bundleRoot.filePath(QStringLiteral("assets")));
    const QString launcherName = QStringLiteral("horizon-launcher-linux-x86_64.tar.gz");
    const QString gameName = QStringLiteral("horizon-linux-x86_64.tar.gz");
    const QString launcherArchive = assets.filePath(launcherName);
    const QString gameArchive = assets.filePath(gameName);

    const QString launcherSha = expectedFromSums(assets.filePath(QStringLiteral("launcher-SHA256SUMS")), launcherName, error);
    if (launcherSha.isEmpty())
        return fail(error);
    const QString gameSha = expectedFromSums(assets.filePath(QStringLiteral("game-SHA256SUMS")), gameName, error);
    if (gameSha.isEmpty())
        return fail(error);
    if (!verifySha256(launcherArchive, launcherSha, error))
        return fail(error);
    if (!verifySha256(gameArchive, gameSha, error))
        return fail(error);

    QString readMePath = bundleRoot.filePath(QStringLiteral("README.txt"));
    if (!QFileInfo(readMePath).isFile())
        readMePath = assets.filePath(QStringLiteral("README.txt"));
    QFile readMe(readMePath);
    if (!readMe.open(QIODevice::ReadOnly | QIODevice::Text))
        return fail(tr("Cannot open Horizon README.txt: %1").arg(readMe.errorString()));

    static const QRegularExpression nightlyPattern(QStringLiteral("nightly-[0-9]{4}-[0-9]{2}-[0-9]{2}-[0-9a-f]{7,40}"));
    const auto nightlyMatch = nightlyPattern.match(QString::fromUtf8(readMe.readLine()));
    if (!nightlyMatch.hasMatch())
        return fail(tr("Cannot find a nightly version on the first line of %1.").arg(readMePath));
    m_nightly = nightlyMatch.captured(0);

    const QDir versions(root.filePath(QStringLiteral("versions")));
    const QString versionPath = versions.filePath(m_nightly);
    if (QFileInfo(QDir(versionPath).filePath(QStringLiteral(".installed"))).isFile() && QFileInfo(executablePath()).isFile()) {
        QDir(stagePath).removeRecursively();
        return { true, false, {} };
    }

    if (m_abortRequested.load())
        return cancelled();

    if (!root.mkpath(QStringLiteral("bin")))
        return fail(tr("Cannot create Horizon launcher directory %1.").arg(root.filePath(QStringLiteral("bin"))));
    if (const auto extractionError = extractArchive(launcherArchive, root.filePath(QStringLiteral("bin"))))
        return fail(tr("Cannot extract the Horizon launcher: %1").arg(*extractionError));

    const QFileDevice::Permissions executablePermissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                                           QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther |
                                                           QFileDevice::ExeOther;
    if (!QFileInfo(executablePath()).isFile() || !QFile::setPermissions(executablePath(), executablePermissions))
        return fail(tr("Cannot make Horizon launcher executable: %1").arg(executablePath()));

    if (m_abortRequested.load())
        return cancelled();

    if (const auto extractionError = extractArchive(gameArchive, stagePath))
        return fail(tr("Cannot extract the Horizon game runtime: %1").arg(*extractionError));

    if (m_abortRequested.load())
        return cancelled();

    if (!versions.mkpath(QStringLiteral(".")))
        return fail(tr("Cannot create Horizon versions directory %1.").arg(versions.absolutePath()));
    if (QFileInfo::exists(versionPath))
        return fail(tr("Horizon version directory already exists and is incomplete: %1").arg(versionPath));

    const QString extractedGamePath = QDir(stagePath).filePath(QStringLiteral("horizon-linux-x86_64"));
    if (!QFileInfo(extractedGamePath).isDir())
        return fail(tr("Extracted Horizon game directory is missing: %1").arg(extractedGamePath));
    if (!QDir().rename(extractedGamePath, versionPath))
        return fail(tr("Cannot move Horizon game runtime to %1.").arg(versionPath));

    if (!writeFile(QDir(versionPath).filePath(QStringLiteral(".horizon-game-architecture.json")),
                   QByteArrayLiteral("{\"requested\":\"x64\",\"binary\":\"x64\"}\n"), error))
        return fail(error);
    if (!writeFile(QDir(versionPath).filePath(QStringLiteral(".installed")), {}, error))
        return fail(error);

    QDir(stagePath).removeRecursively();
    return { true, false, {} };
}

void HorizonRuntimeInstallTask::finish()
{
    setAbortable(false);
    const WorkResult result = m_future.result();
    if (result.cancelled) {
        emitAborted();
    } else if (!result.success) {
        emitFailed(result.error);
    } else {
        emitSucceeded();
    }
}
