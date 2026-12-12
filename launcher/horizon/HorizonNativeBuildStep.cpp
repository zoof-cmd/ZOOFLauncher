// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonNativeBuildStep.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>

#include "Application.h"
#include "launch/LaunchTask.h"
#include "FileSystem.h"
#include "archive/ExtractZipTask.h"
#include "horizon/HorizonComponent.h"
#include "horizon/HorizonModFiles.h"
#include "horizon/HorizonModManifest.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/mod/HorizonModFolderModel.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

#ifdef Q_OS_LINUX
// After the rest: on Windows it brings windows.h, whose macros break other headers.
#include "java/JavaUtils.h"
#endif

namespace {
const QString sourceAsset = QStringLiteral("horizon-source.tar.gz");
const QString prebuiltIdentity = QStringLiteral("horizon-prebuilt.json");

// horizon-mixins, the tool that builds native mods with [[native.mixin]] (skins_3d and others). Horizon's build fetches
// it from Horizon's own GitHub releases, which are gone; the mod mirror (HorizonSdkMirror) carries the build Horizon
// pins (revision e59da9094f0c, patch 52eaeef7cac1). Only these exact archives, for Linux x86_64 and Windows x64.
struct MixinsArchive {
    QString asset;   //!< on the mirror
    QString sha256;  //!< of the asset
    QString inside;  //!< the tool's path inside the archive
};
//! Where the build looks for the tool of its pin, under its home.
const QString mixinsTool = QStringLiteral("native/tools/e59da9094f0c/patched-52eaeef7cac1/bin/horizon-mixins");

//! The mirror's archive for this computer, or none (empty asset).
MixinsArchive mixinsArchive()
{
    const QString platform = Horizon::platformAsset();
    if (platform == QLatin1String("horizon-linux-x86_64.tar.gz"))
        return { QStringLiteral("Horizon-Mixins-Linux-x64.tar.gz"),
                 QStringLiteral("4f3ec9d24deaa626840cdd09eb821a5173f93a299fbaaf0b26408999cbe92d81"), mixinsTool };
    if (platform == QLatin1String("horizon-windows-x64.zip"))
        return { QStringLiteral("Horizon-Mixins-Windows-x64.zip"),
                 QStringLiteral("f1dac4d9d4d64dc7f70e5eaacf763dd37ff1086d023267862257360cc7d9d038"), QStringLiteral("horizon-mixins.exe") };
    return {};
}

#ifdef Q_OS_LINUX
//! On NixOS, the system's development files a Linux native build needs (pkg-config, ALSA's and libudev's) are visible
//! only inside a shell that provides them, as Horizon's build says: the nix-shell to run the build in, or empty.
QString nixShell()
{
#ifdef Q_OS_LINUX
    QFile osRelease(QStringLiteral("/etc/os-release"));
    if (!osRelease.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    static const QRegularExpression nixos(QStringLiteral("^ID=\"?nixos\"?$"), QRegularExpression::MultilineOption);
    if (!nixos.match(QString::fromUtf8(osRelease.readAll())).hasMatch())
        return {};
    for (const auto& candidate : { QStandardPaths::findExecutable(QStringLiteral("nix-shell")), QStringLiteral("/run/current-system/sw/bin/nix-shell") })
        if (!candidate.isEmpty() && QFileInfo(candidate).isExecutable())
            return candidate;
#endif
    return {};
}

//! `text` as one POSIX shell word.
QString shellQuoted(QString text)
{
    return '\'' + text.replace('\'', QStringLiteral("'\\''")) + '\'';
}
#endif
}  // namespace

HorizonNativeBuildStep::HorizonNativeBuildStep(LaunchTask* parent,
                                               MinecraftInstance* instance,
                                               Horizon::LaunchContextPtr context,
                                               Net::Mode mode)
    : LaunchStep(parent), m_instance(instance), m_context(std::move(context)), m_mode(mode)
{}

HorizonNativeBuildStep::~HorizonNativeBuildStep()
{
    if (m_offer)
        m_offer->deleteLater();
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->kill();
        m_process->waitForFinished(3000);
    }
}

QStringList HorizonNativeBuildStep::enabledNativeMods(const QString& gameRoot)
{
    QStringList ids;
    const QDir folder(FS::PathCombine(gameRoot, HorizonModFolderModel::folderFor(true)));
    for (const auto& file : folder.entryInfoList({ "*.hmod" }, QDir::Files, QDir::Name)) {
        const auto manifest = Horizon::readHorizonModManifest(file.absoluteFilePath());
        if (manifest && HorizonModFiles::isEnabled(gameRoot, manifest->id))
            ids << manifest->id;
    }
    return ids;
}

QString HorizonNativeBuildStep::program() const
{
    return QDir(Horizon::buildDir(m_context->buildTag)).filePath(Horizon::executableName("horizon-native-build"));
}

bool HorizonNativeBuildStep::haveInputs() const
{
    return QFileInfo(FS::PathCombine(Horizon::sdkDir(m_context->buildTag), prebuiltIdentity)).isFile() &&
           QFileInfo(Horizon::sourceArchive(m_context->buildTag)).isFile();
}

bool HorizonNativeBuildStep::abort()
{
    if (m_offer) {
        m_offer->disconnect(this);
        m_offer->close();
    }
    if (m_job) {
        m_job->disconnect(this);
        m_job->abort();
    }
    if (m_extract)
        m_extract->abort();
    if (m_process && m_process->state() != QProcess::NotRunning)
        m_process->kill();
    cleanup();
    emitAborted();
    return true;
}

void HorizonNativeBuildStep::executeTask()
{
    const QStringList mods = enabledNativeMods(m_instance->gameRoot());
    if (mods.isEmpty()) {
        emitSucceeded();
        return;
    }
    emit logLine(tr("Native mods turned on: %1").arg(mods.join(", ")), MessageLevel::Launcher);
    m_parent->setDetails(tr("Подготовка нативных модов: %1").arg(mods.size()));

    if (!APPLICATION->settings()->get("HorizonNativeModsAllowed").toBool()) {
        fail(tr("Native mods run without a sandbox and aren't allowed yet. Install a native mod from the instance's "
                "Native Mods page to allow them, or turn the native mods off."));
        return;
    }
    if (!Horizon::isSafeTag(m_context->buildTag) || Horizon::sdkAsset().isEmpty()) {
        fail(tr("Не удалось определить сборку Horizon или платформу для загрузки SDK."));
        return;
    }
    if (QFileInfo(program()).isFile() && haveInputs()) {
        prepareMixins();
        return;
    }
    if (m_mode == Net::Mode::Offline) {
        fail(tr("Для нативных модов нужны SDK и инструменты этой сборки. Запустите Horizon с подключением к сети или отключите нативные моды."));
        return;
    }
    fetchRelease();
}

void HorizonNativeBuildStep::fetchRelease()
{
    m_repo = APPLICATION->settings()->get("HorizonBuildsRepo").toString().trimmed();
    static const QRegularExpression repoPattern(QStringLiteral("^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$"));
    if (!repoPattern.match(m_repo).hasMatch() || m_repo.endsWith("/.") || m_repo.endsWith("/..")) {
        fail(tr("No Horizon builds repository is set (Settings > APIs)."));
        return;
    }
    if (!QFileInfo(program()).isFile()) {
        findSdkNightly();
        return;
    }
    setStatus(tr("Looking for Horizon %1's mod SDK...").arg(m_context->buildTag));
    m_job = makeShared<NetJob>(tr("Horizon release"), APPLICATION->network());
    m_job->setAskRetry(false);
    auto [download, response] = Net::Download::makeByteArray(
        QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/tags/%2").arg(m_repo, m_context->buildTag)));
    m_releaseJson = response;
    m_job->addNetAction(download);
    connect(m_job.get(), &Task::succeeded, this, &HorizonNativeBuildStep::releaseFetched);
    connect(m_job.get(), &Task::failed, this, [this, download](const QString&) {
        if (download->replyStatusCode() == 404)
            findSdkNightly();
        else
            fail(tr("Не удалось проверить SDK сборки %1. Проверьте подключение к GitHub и повторите запуск.").arg(m_context->buildTag));
    });
    m_job->start();
}

void HorizonNativeBuildStep::releaseFetched()
{
    const auto release = QJsonDocument::fromJson(*m_releaseJson).object();
    const QString sdkAsset = Horizon::sdkAsset();
    if (release.value("tag_name").toString() != m_context->buildTag || !release.value("assets").isArray() ||
        release.value("draft").toBool()) {
        fail(tr("GitHub не подтвердил релиз выбранной сборки Horizon. Загрузка SDK остановлена."));
        return;
    }
    const auto inputs = Horizon::sdkAssetsForRelease(release, m_context->buildTag, m_repo, sdkAsset);
    if (!inputs) {
        findSdkNightly();
        return;
    }

    m_downloadDir = FS::PathCombine(Horizon::dataRoot(), ".download", "sdk-" + m_context->buildTag);
    if (!FS::ensureFolderPathExists(m_downloadDir)) {
        fail(tr("Could not create %1.").arg(m_downloadDir));
        return;
    }
    setStatus(tr("Downloading Horizon %1's mod SDK...").arg(m_context->buildTag));
    emit logLine(tr("Downloading Horizon %1's mod SDK and source (once per build)").arg(m_context->buildTag), MessageLevel::Launcher);
    m_job = makeShared<NetJob>(tr("Horizon %1 mod SDK").arg(m_context->buildTag), APPLICATION->network());
    m_job->addNetAction(Net::Download::makeFile(QUrl(inputs->sumsUrl), FS::PathCombine(m_downloadDir, "SHA256SUMS")));
    m_job->addNetAction(Net::Download::makeFile(QUrl(inputs->sdkUrl), FS::PathCombine(m_downloadDir, sdkAsset)));
    m_job->addNetAction(Net::Download::makeFile(QUrl(inputs->sourceUrl), FS::PathCombine(m_downloadDir, sourceAsset)));
    connect(m_job.get(), &Task::progress, this, &Task::setProgress);
    connect(m_job.get(), &Task::succeeded, this, &HorizonNativeBuildStep::downloadsFinished);
    connect(m_job.get(), &Task::failed, this,
            [this](const QString& reason) { fail(tr("Could not download Horizon %1's mod SDK: %2").arg(m_context->buildTag, reason)); });
    m_job->start();
}

void HorizonNativeBuildStep::findSdkNightly(int page)
{
    if (!isRunning())
        return;
    const auto unavailable = tr("В этой сборке нет SDK — обновитесь до nightly, где он есть.");
    m_parent->setDetails(tr("Поиск Nightly с SDK…"));
    m_job = makeShared<NetJob>(tr("Поиск Nightly с SDK"), APPLICATION->network());
    m_job->setAskRetry(false);
    auto [download, response] = Net::Download::makeByteArray(
        QUrl(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=100&page=%2").arg(m_repo).arg(page)));
    m_job->addNetAction(download);
    connect(m_job.get(), &Task::failed, this, [this, unavailable](const QString&) {
        fail(unavailable + tr(" Не удалось получить список релизов GitHub."));
    });
    connect(m_job.get(), &Task::succeeded, this, [this, page, data = response, unavailable] {
        if (!isRunning())
            return;
        const auto document = QJsonDocument::fromJson(*data);
        if (!document.isArray()) {
            fail(unavailable + tr(" GitHub вернул некорректный список релизов."));
            return;
        }
        const auto releases = document.array();
        // Retain only the best candidate so far: full release notes can be large.
        auto candidates = releases;
        if (!m_bestNightly.isEmpty())
            candidates.append(m_bestNightly);
        const auto candidate = Horizon::newestSdkNightly(candidates, m_repo, Horizon::platformAsset(), Horizon::sdkAsset(),
                                                         m_context->buildTag);
        if (releases.size() == 100) {
            for (const auto& release : releases) {
                if (!candidate.isEmpty() && release.toObject().value("tag_name").toString() == candidate)
                    m_bestNightly = release.toObject();
            }
            findSdkNightly(page + 1);
            return;
        }
        if (candidate.isEmpty()) {
            const auto message = tr("В этой сборке нет SDK для нативных модов. Nightly с SDK для вашей платформы пока нет. "
                                    "Отключите нативные моды или дождитесь выхода Nightly с SDK.");
            m_parent->setDetails(message);
            fail(message);
            return;
        }
        offerSdkNightly(candidate);
    });
    m_job->start();
}

void HorizonNativeBuildStep::offerSdkNightly(const QString& tag)
{
    const auto hint = tr("В этой сборке нет SDK — обновитесь до nightly, где он есть.");
    auto* box = new QMessageBox(QMessageBox::Question, tr("Нативные моды Horizon"), hint, QMessageBox::Cancel,
                                QApplication::activeWindow());
    m_offer = box;
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::PlainText);
    box->setInformativeText(tr("Экземпляр: %1\nТекущая сборка: %2\nПоследний Nightly с SDK: %3\n\n"
                               "Эта версия может быть старше текущей. Закрепить её для этого экземпляра? "
                               "Затем повторите запуск для загрузки сборки и SDK.")
                                .arg(m_instance->name(), m_context->buildTag, tag));
    auto* accept = box->addButton(tr("Перейти на Nightly"), QMessageBox::AcceptRole);
    box->setDefaultButton(QMessageBox::Cancel);
    connect(box, &QMessageBox::finished, this, [this, box, accept, tag, hint](int) {
        m_offer.clear();
        if (!isRunning())
            return;
        if (box->clickedButton() != accept) {
            fail(hint);
            return;
        }
        if (m_repo != APPLICATION->settings()->get("HorizonBuildsRepo").toString().trimmed() ||
            !Horizon::isHorizon(m_instance) || !Horizon::setBuild(m_instance->getPackProfile(), tag)) {
            fail(tr("Не удалось закрепить Nightly. Проверьте настройки экземпляра и повторите запуск."));
            return;
        }
        emit logLine(tr("Выбрана сборка %1 с SDK. Повторите запуск.").arg(tag), MessageLevel::Launcher);
        emitAborted();
    });
    box->setWindowModality(Qt::ApplicationModal);
    box->show();
}

void HorizonNativeBuildStep::downloadsFinished()
{
    m_job.reset();
    QFile sumsFile(FS::PathCombine(m_downloadDir, "SHA256SUMS"));
    if (!sumsFile.open(QIODevice::ReadOnly)) {
        fail(tr("Could not read the checksums of Horizon %1.").arg(m_context->buildTag));
        return;
    }
    const QByteArray sums = sumsFile.readAll();
    sumsFile.close();
    for (const auto& name : { Horizon::sdkAsset(), sourceAsset }) {
        if (!Horizon::matchesReleaseChecksum(sums, FS::PathCombine(m_downloadDir, name))) {
            FS::deletePath(m_downloadDir);
            fail(tr("The download of %1 is damaged: its SHA-256 doesn't match SHA256SUMS.").arg(name));
            return;
        }
    }

    const QString source = Horizon::sourceArchive(m_context->buildTag);
    FS::ensureFolderPathExists(QFileInfo(source).absolutePath());
    QFile::remove(source);
    if (!QFile::rename(FS::PathCombine(m_downloadDir, sourceAsset), source)) {
        fail(tr("Could not move the source of Horizon %1 into %2.").arg(m_context->buildTag, source));
        return;
    }
    unpackSdk();
}

void HorizonNativeBuildStep::unpackSdk()
{
    setStatus(tr("Unpacking Horizon %1's mod SDK...").arg(m_context->buildTag));
    m_sdkStaging = FS::PathCombine(Horizon::dataRoot(), "sdk", ".staging-" + m_context->buildTag);
    FS::deletePath(m_sdkStaging);
    if (!FS::ensureFolderPathExists(m_sdkStaging)) {
        fail(tr("Could not create %1.").arg(m_sdkStaging));
        return;
    }
    m_extract = makeShared<MMCZip::ExtractZipTask>(FS::PathCombine(m_downloadDir, Horizon::sdkAsset()), QDir(m_sdkStaging));
    connect(m_extract.get(), &Task::failed, this, [this](const QString& reason) {
        FS::deletePath(m_sdkStaging);
        fail(tr("Could not unpack Horizon %1's mod SDK: %2").arg(m_context->buildTag, reason));
    });
    connect(m_extract.get(), &Task::succeeded, this, [this] {
        m_extract.reset();
        // The archive holds the prebuilt game in one folder (prebuilt/); accept its files at the root too.
        QString root = m_sdkStaging;
        const QDir staging(m_sdkStaging);
        const auto entries = staging.entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
        if (!QFileInfo::exists(staging.filePath(prebuiltIdentity)) && entries.size() == 1)
            root = staging.filePath(entries.first());
        if (!QFileInfo::exists(QDir(root).filePath(prebuiltIdentity))) {
            FS::deletePath(m_sdkStaging);
            fail(tr("Horizon %1's mod SDK has no %2.").arg(m_context->buildTag, prebuiltIdentity));
            return;
        }
        const QString target = Horizon::sdkDir(m_context->buildTag);
        FS::deletePath(target);
        if (!QDir().rename(root, target)) {
            FS::deletePath(m_sdkStaging);
            fail(tr("Could not move Horizon %1's mod SDK into %2.").arg(m_context->buildTag, target));
            return;
        }
        FS::deletePath(m_sdkStaging);
        m_sdkStaging.clear();
        FS::deletePath(m_downloadDir);
        m_downloadDir.clear();
        prepareMixins();
    });
    m_extract->start();
}

void HorizonNativeBuildStep::prepareMixins()
{
    // Without the tool, native mods that don't use mixins still build; those that do say what is missing.
    const MixinsArchive source = mixinsArchive();
    const QString tool = FS::PathCombine(Horizon::nativeWorkDir(), Horizon::executableName(mixinsTool));
    const QString mirror = APPLICATION->settings()->get("HorizonSdkMirror").toString().trimmed();
    if (source.asset.isEmpty() || QFileInfo(tool).isFile() || m_mode == Net::Mode::Offline || mirror.isEmpty()) {
        runBuild();
        return;
    }
#ifdef Q_OS_WIN
    // On Windows the build moves its home to an ASCII folder of ProgramData when this one has other letters or spaces,
    // and looks for the tool there; this launcher doesn't follow it.
    static const QRegularExpression toolSafe(QStringLiteral("^[\\x21-\\x7e]+$"));
    if (!toolSafe.match(Horizon::nativeWorkDir()).hasMatch()) {
        emit logLine(tr("The launcher's data folder has letters other than English or spaces, so horizon-mixins isn't put "
                        "in place. Native mods with mixins won't build."),
                     MessageLevel::Warning);
        runBuild();
        return;
    }
#endif
    m_downloadDir = FS::PathCombine(Horizon::dataRoot(), ".download", "mixins");
    if (!FS::ensureFolderPathExists(m_downloadDir)) {
        fail(tr("Could not create %1.").arg(m_downloadDir));
        return;
    }
    setStatus(tr("Downloading horizon-mixins..."));
    emit logLine(tr("Downloading horizon-mixins, the tool for native mods with mixins, from %1 (once)").arg(mirror), MessageLevel::Launcher);
    const QString archive = FS::PathCombine(m_downloadDir, source.asset);
    m_job = makeShared<NetJob>(tr("horizon-mixins"), APPLICATION->network());
    m_job->addNetAction(Net::Download::makeFile(QUrl(mirror + '/' + source.asset), archive));
    connect(m_job.get(), &Task::progress, this, &Task::setProgress);
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) {
        emit logLine(tr("Could not download horizon-mixins: %1. Native mods with mixins won't build.").arg(reason), MessageLevel::Warning);
        FS::deletePath(m_downloadDir);
        m_downloadDir.clear();
        runBuild();
    });
    connect(m_job.get(), &Task::succeeded, this, [this, archive, tool, source] {
        m_job.reset();
        if (Horizon::sha256Of(archive) != source.sha256) {
            emit logLine(tr("The mirror's horizon-mixins is not the one this launcher knows (its SHA-256 differs), so it isn't "
                            "used. Native mods with mixins won't build."),
                         MessageLevel::Warning);
            FS::deletePath(m_downloadDir);
            m_downloadDir.clear();
            runBuild();
            return;
        }
        // Unpacked beside the archive, then only the tool is moved into the build's home.
        const QString staging = FS::PathCombine(m_downloadDir, "unpacked");
        m_extract = makeShared<MMCZip::ExtractZipTask>(archive, QDir(staging));
        connect(m_extract.get(), &Task::failed, this, [this](const QString& reason) {
            emit logLine(tr("Could not unpack horizon-mixins: %1. Native mods with mixins won't build.").arg(reason), MessageLevel::Warning);
            FS::deletePath(m_downloadDir);
            m_downloadDir.clear();
            runBuild();
        });
        connect(m_extract.get(), &Task::succeeded, this, [this, staging, tool, source] {
            m_extract.reset();
            const QString unpacked = FS::PathCombine(staging, source.inside);
            FS::ensureFolderPathExists(QFileInfo(tool).absolutePath());
            QFile::remove(tool);
            if (!QFileInfo(unpacked).isFile() || !QFile::rename(unpacked, tool))
                emit logLine(tr("The horizon-mixins archive holds no %1. Native mods with mixins won't build.").arg(source.inside),
                             MessageLevel::Warning);
            else
                QFile::setPermissions(tool, QFile::permissions(tool) | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
            FS::deletePath(m_downloadDir);
            m_downloadDir.clear();
            runBuild();
        });
        m_extract->start();
    });
    m_job->start();
}

void HorizonNativeBuildStep::runBuild()
{
    m_parent->setDetails(tr("Сборка нативных модов: %1").arg(enabledNativeMods(m_instance->gameRoot()).size()));
    const QString tag = m_context->buildTag;
    const QStringList args{ "--build",  Horizon::buildDir(tag),        "--resources", m_context->resources,
                            "--sdk",    Horizon::sdkDir(tag),          "--source",    Horizon::sourceArchive(tag),
                            "--home",   m_instance->gameRoot(),        "--work",      Horizon::nativeWorkDir() };
    setStatus(tr("Building native mods..."));
    emit logLine(tr("Building native mods. The first build downloads Rust and compiles for a few minutes; later ones "
                    "take seconds when nothing changed."),
                 MessageLevel::Launcher);
    m_stdoutBuffer.clear();
    m_lastError.clear();
    m_built.clear();
    FS::ensureFolderPathExists(Horizon::nativeWorkDir());
    m_process = new QProcess(this);
    m_process->setWorkingDirectory(Horizon::nativeWorkDir());
    connect(m_process, &QProcess::readyReadStandardOutput, this, &HorizonNativeBuildStep::buildOutput);
    connect(m_process, &QProcess::readyReadStandardError, this, [this] {
        for (const auto& line : QString::fromUtf8(m_process->readAllStandardError()).split('\n', Qt::SkipEmptyParts))
            emit logLine(line, MessageLevel::Launcher);
    });
    connect(m_process, &QProcess::finished, this, &HorizonNativeBuildStep::buildFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(tr("Could not start %1: %2").arg(program(), m_process->errorString()));
    });
#ifdef Q_OS_LINUX
    if (const QString shell = nixShell(); !shell.isEmpty()) {
        // Run inside `nix-shell -p`, whose setup puts the packages' pkg-config files on PKG_CONFIG_PATH. Without the
        // AppImage's libraries on LD_LIBRARY_PATH, which would break Nix's programs.
        QStringList command{ shellQuoted(program()) };
        for (const auto& arg : args)
            command << shellQuoted(arg);
        emit logLine(tr("NixOS: building inside nix-shell, which provides pkg-config, ALSA and libudev (fetched once)."),
                     MessageLevel::Launcher);
        auto env = CleanEnviroment();
        QStringList shellArgs{ "--extra-experimental-features", "nix-command flakes" };
        // Without a nixpkgs on NIX_PATH (common on flake systems), the flake registry's.
        if (!env.value(QStringLiteral("NIX_PATH")).contains(QLatin1String("nixpkgs=")))
            shellArgs << "-I" << "nixpkgs=flake:nixpkgs";
        shellArgs << "-p" << "pkg-config" << "alsa-lib" << "systemd" << "--run" << "exec " + command.join(' ');
        m_process->setProcessEnvironment(env);
        m_process->start(shell, shellArgs);
        return;
    }
#endif
    m_process->start(program(), args);
}

void HorizonNativeBuildStep::buildOutput()
{
    m_stdoutBuffer += m_process->readAllStandardOutput();
    int newline;
    while ((newline = m_stdoutBuffer.indexOf('\n')) >= 0) {
        const QByteArray line = m_stdoutBuffer.left(newline).trimmed();
        m_stdoutBuffer.remove(0, newline + 1);
        if (line.isEmpty())
            continue;
        // One object per line: {"label", "stage", "fraction"}, then {"built"} or, on failure, {"error"}.
        const auto object = QJsonDocument::fromJson(line).object();
        if (object.contains("built")) {
            m_built = object.value("built").toString();
        } else if (object.contains("error")) {
            m_lastError = object.value("error").toString();
            emit logLine(m_lastError, MessageLevel::Error);
        } else if (object.contains("label")) {
            const QString label = object.value("label").toString();
            if (label != getStatus()) {
                setStatus(label);
                emit logLine(label, MessageLevel::Launcher);
            }
            if (object.value("fraction").isDouble())
                setProgress(qRound(object.value("fraction").toDouble() * 1000), 1000);
        } else {
            emit logLine(QString::fromUtf8(line), MessageLevel::Launcher);
        }
    }
}

void HorizonNativeBuildStep::buildFinished(int exitCode, QProcess::ExitStatus status)
{
    buildOutput();
    // The last line may end without a newline: it is the one that matters ({"built"} or {"error"}).
    if (!m_stdoutBuffer.trimmed().isEmpty()) {
        m_stdoutBuffer += '\n';
        buildOutput();
    }
    m_process->deleteLater();
    m_process = nullptr;
    if (status == QProcess::NormalExit && exitCode == 0 && Horizon::isInstalledBuild(m_built)) {
        emit logLine(tr("Native mods built: %1").arg(m_built), MessageLevel::Launcher);
        m_context->gameBuild = m_built;
        emitSucceeded();
        return;
    }
    fail(m_lastError.isEmpty() ? tr("Building native mods failed (exit code %1).").arg(exitCode)
                               : tr("Building native mods failed: %1").arg(m_lastError));
}

void HorizonNativeBuildStep::fail(const QString& reason)
{
    if (isFinished())
        return;
    cleanup();
    emit logLine(reason, MessageLevel::Fatal);
    emitFailed(reason);
}

void HorizonNativeBuildStep::cleanup()
{
    if (!m_sdkStaging.isEmpty()) {
        FS::deletePath(m_sdkStaging);
        m_sdkStaging.clear();
    }
    if (!m_downloadDir.isEmpty()) {
        FS::deletePath(m_downloadDir);
        m_downloadDir.clear();
    }
}
