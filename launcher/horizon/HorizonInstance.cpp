// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonInstance.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#include "Application.h"
#include "FileSystem.h"
#include "horizon/HorizonGameStep.h"
#include "horizon/HorizonProcessStep.h"
#include "launch/LaunchTask.h"
#include "launch/steps/QuitAfterGameStop.h"
#include "minecraft/launch/ClaimAccount.h"
#include "launch/steps/TextPrint.h"
#include "minecraft/mod/ResourcePackFolderModel.h"
#include "minecraft/mod/ShaderPackFolderModel.h"
#include "settings/Setting.h"

HorizonInstance::HorizonInstance(SettingsObject* globalSettings, std::unique_ptr<SettingsObject> settings, const QString& rootDir)
    : BaseInstance(globalSettings, std::move(settings), rootDir)
{
    m_settings->registerSetting("HorizonVersion", "latest");
}

void HorizonInstance::loadSpecificSettings()
{
    if (isSpecificSettingsLoaded())
        return;
    if (auto global = globalSettings()) {
        auto misc = m_settings->registerSetting("OverrideMiscellaneous", false);
        m_settings->registerOverride(global->getSetting("QuitAfterGameStop"), misc);
    }
    setSpecificSettingsLoaded(true);
}

void HorizonInstance::saveNow()
{
    // INI settings are written on every change; nothing else to flush.
}

QString HorizonInstance::gameRoot() const
{
    return FS::PathCombine(instanceRoot(), "horizon");
}

QString HorizonInstance::backendRoot() const
{
    return FS::PathCombine(instanceRoot(), "horizon-backend");
}

QString HorizonInstance::modsRoot() const
{
    return FS::PathCombine(gameRoot(), "horizon-mods");
}

QString HorizonInstance::nativeModsRoot() const
{
    return FS::PathCombine(gameRoot(), "horizon-native-mods");
}

HorizonInstance::~HorizonInstance() = default;

QString HorizonInstance::installedHorizonCommit() const
{
    // Installed nightlies are folders named nightly-YYYY-MM-DD-<hex> with an .installed marker.
    static const QRegularExpression nightlyPattern(QStringLiteral("^nightly-(\\d{4}-\\d{2}-\\d{2})-([0-9a-f]{7,40})$"));
    const QDir versions(FS::PathCombine(backendRoot(), "versions"));
    QString newestDate;
    QString commit;
    for (const auto& name : versions.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto match = nightlyPattern.match(name);
        if (!match.hasMatch() || !QFileInfo::exists(versions.filePath(name + "/.installed")))
            continue;
        if (match.captured(1) >= newestDate) {
            newestDate = match.captured(1);
            commit = match.captured(2);
        }
    }
    return commit;
}

ResourcePackFolderModel* HorizonInstance::resourcePackList()
{
    if (!m_resourcePackList) {
        const bool isIndexed = !APPLICATION->settings()->get("ModMetadataDisabled").toBool();
        m_resourcePackList.reset(new ResourcePackFolderModel(QDir(resourcePacksRoot()), this, isIndexed, true));
    }
    return m_resourcePackList.get();
}

ShaderPackFolderModel* HorizonInstance::shaderPackList()
{
    if (!m_shaderPackList) {
        const bool isIndexed = !APPLICATION->settings()->get("ModMetadataDisabled").toBool();
        m_shaderPackList.reset(new ShaderPackFolderModel(QDir(shaderPacksRoot()), this, isIndexed, true));
    }
    return m_shaderPackList.get();
}

QString HorizonInstance::resourcePacksRoot() const
{
    return FS::PathCombine(gameRoot(), "resourcepacks");
}

QString HorizonInstance::shaderPacksRoot() const
{
    return FS::PathCombine(gameRoot(), "shaderpacks");
}

QString HorizonInstance::backendExecutable() const
{
    if (auto global = globalSettings()) {
        const auto configured = global->get("HorizonLauncherPath").toString();
        if (!configured.isEmpty())
            return configured;
    }
#ifdef Q_OS_WIN
    const QString name = QStringLiteral("horizon-launcher.exe");
#else
    const QString name = QStringLiteral("horizon-launcher");
#endif
    // Backend installed by the launcher itself into this instance.
    const auto local = FS::PathCombine(backendRoot(), "bin", name);
    if (QFileInfo(local).isExecutable())
        return local;
    const auto env = qEnvironmentVariable("HORIZON_LAUNCHER");
    if (!env.isEmpty())
        return env;
#ifdef Q_OS_WIN
    // Where Horizon's own Windows setup puts the launcher.
    const auto localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        const auto installed = FS::PathCombine(localAppData, "Programs", "Horizon Launcher", name);
        if (QFileInfo(installed).isFile())
            return installed;
    }
#endif
    return QStandardPaths::findExecutable(QStringLiteral("horizon-launcher"));
}

QProcessEnvironment HorizonInstance::backendEnvironment(bool nativeBuild) const
{
    auto env = QProcessEnvironment::systemEnvironment();
    // Never forward Java-launcher credentials to Horizon.
    for (const auto& key : env.keys()) {
        if (key.startsWith("INST_") || key.contains("TOKEN", Qt::CaseInsensitive) || key.contains("PASSWORD", Qt::CaseInsensitive) ||
            key.contains("SECRET", Qt::CaseInsensitive))
            env.remove(key);
    }
    env.insert("HORIZON_HOME", gameRoot());
    env.insert("HORIZON_LAUNCHER_HOME", backendRoot());
    env.insert("HORIZON_LAUNCHER_NO_SELF_UPDATE", "1");
    if (nativeBuild) {
        QString sdk = "https://horizon-mirror.nikitagrimm.de";
        if (auto global = globalSettings()) {
            const auto configured = global->get("HorizonSdkMirror").toString();
            if (!configured.isEmpty())
                sdk = configured;
        }
        env.insert("HORIZON_SDK_BASE", sdk);
    }
    return env;
}

QProcessEnvironment HorizonInstance::createEnvironment()
{
    return backendEnvironment(false);
}

QProcessEnvironment HorizonInstance::createLaunchEnvironment()
{
    return backendEnvironment(false);
}

LaunchTask* HorizonInstance::createLaunchTask(AuthSessionPtr session, MinecraftTarget::Ptr targetToJoin)
{
    auto process = LaunchTask::create(this);
    auto pptr = process.get();

    FS::ensureFolderPathExists(gameRoot());
    FS::ensureFolderPathExists(backendRoot());

    process->appendStep(makeShared<TextPrint>(pptr, "Horizon folder is:\n  " + gameRoot() + "\n", MessageLevel::Launcher));

    const bool usePrismAccount = globalSettings() && globalSettings()->get("HorizonUsePrismAccounts").toBool();
    if (usePrismAccount) {
        // While the game holds the session, background refreshes must leave this account's token alone.
        if (session && session->launchMode != LaunchMode::Offline) {
            process->appendStep(makeShared<ClaimAccount>(pptr, session));
        }
        process->appendStep(makeShared<HorizonGameStep>(pptr, this, std::move(session), std::move(targetToJoin)));
        if (m_settings->get("QuitAfterGameStop").toBool()) {
            process->appendStep(makeShared<QuitAfterGameStop>(pptr));
        }
        m_launchProcess = std::move(process);
        emit launchTaskChanged(m_launchProcess.get());
        return m_launchProcess.get();
    }

    const auto program = backendExecutable();
    if (program.isEmpty()) {
        process->appendStep(makeShared<TextPrint>(
            pptr,
            tr("horizon-launcher was not found. Set its path in Settings or install the Horizon backend for this instance."),
            MessageLevel::Fatal));
    }
    // Keep the step even without a program: it fails to start and marks the launch as failed.
    process->appendStep(
        makeShared<HorizonProcessStep>(pptr, program, QStringList{ "play" }, createLaunchEnvironment(), gameRoot(), tr("Horizon")));

    if (m_settings->get("QuitAfterGameStop").toBool()) {
        process->appendStep(makeShared<QuitAfterGameStop>(pptr));
    }
    m_launchProcess = std::move(process);
    emit launchTaskChanged(m_launchProcess.get());
    return m_launchProcess.get();
}

QStringList HorizonInstance::getLogFileSearchPaths()
{
    return { FS::PathCombine(gameRoot(), "logs") };
}

QString HorizonInstance::getStatusbarDescription()
{
    return tr("Horizon (Minecraft 26.3, Rust) - %1").arg(m_settings->get("HorizonVersion").toString());
}

QMap<QString, QString> HorizonInstance::getVariables()
{
    QMap<QString, QString> out;
    out.insert("INST_NAME", name());
    out.insert("INST_ID", id());
    out.insert("INST_DIR", QDir::toNativeSeparators(QDir(instanceRoot()).absolutePath()));
    out.insert("INST_MC_DIR", QDir::toNativeSeparators(QDir(gameRoot()).absolutePath()));
    out.insert("HORIZON_HOME", QDir::toNativeSeparators(QDir(gameRoot()).absolutePath()));
    return out;
}

QStringList HorizonInstance::verboseDescription(AuthSessionPtr, MinecraftTarget::Ptr)
{
    return {
        "Instance type: Horizon",
        "Backend: " + backendExecutable(),
        "HORIZON_HOME: " + gameRoot(),
        "HORIZON_LAUNCHER_HOME: " + backendRoot(),
        "Version: " + m_settings->get("HorizonVersion").toString(),
    };
}
