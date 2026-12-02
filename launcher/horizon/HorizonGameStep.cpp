// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonGameStep.h"

#include <QDir>

#include <utility>

#include "FileSystem.h"
#include "horizon/HorizonElyDiscovery.h"
#include "horizon/HorizonGameLaunch.h"
#include "horizon/HorizonInstance.h"

HorizonGameStep::HorizonGameStep(LaunchTask* parent, HorizonInstance* instance, AuthSessionPtr session, MinecraftTarget::Ptr target)
    : HorizonProcessStep(parent, QString(), QStringList(), QProcessEnvironment(), instance->gameRoot(), tr("Horizon")),
      m_instance(instance),
      m_session(std::move(session)),
      m_target(std::move(target))
{}

HorizonGameStep::~HorizonGameStep() = default;

void HorizonGameStep::executeTask()
{
    const auto plan = Horizon::planGameLaunch(m_instance->backendRoot());
    if (!plan.error.isEmpty()) {
        emit logLine(plan.error, MessageLevel::Fatal);
        emitFailed(plan.error);
        return;
    }

    // The game refuses to start from inside horizon-launcher's data folder unless that launcher registered it, so it
    // runs from a mirror of hard links next to the instance.
    const QString runDir = FS::PathCombine(m_instance->instanceRoot(), "horizon-run", plan.versionTag);
    QString mirrorError;
    if (!Horizon::mirrorVersion(plan.versionDir, runDir, &mirrorError)) {
        const QString error = tr("Could not set up Horizon %1 to run: %2").arg(plan.versionTag, mirrorError);
        emit logLine(error, MessageLevel::Fatal);
        emitFailed(error);
        return;
    }

    auto env = m_instance->backendEnvironment(false);
    // The game is not horizon-launcher's: no run records, leases or other accounts of it apply.
    env.remove("HORIZON_LAUNCHER_HOME");
    env.remove("HORIZON_LAUNCHER_NO_SELF_UPDATE");
    env.remove("HORIZON_ACCOUNT_SESSIONS");
    env.remove("HORIZON_SESSION_FILE");
    env.remove("HORIZON_API_DISCOVERY");
    env.remove("HORIZON_PLAYER_NAME");
    // Renderer workarounds meant for a launcher's own window leave the game on CPU rendering (horizon-launcher strips
    // them too).
    for (const auto* key : { "LIBGL_ALWAYS_SOFTWARE", "GALLIUM_DRIVER", "WEBKIT_DISABLE_DMABUF_RENDERER", "WEBKIT_DISABLE_COMPOSITING_MODE" }) {
        env.remove(QString::fromLatin1(key));
    }
    if (!env.contains("PIPEWIRE_PROPS")) {
        env.insert("PIPEWIRE_PROPS", R"({ application.name = "Horizon" media.role = "Game" })");
    }

    QStringList args{ "--resources", plan.resources, "--game-dir", m_instance->gameRoot(), "--home", m_instance->gameRoot() };
    if (m_target) {
        if (!m_target->world.isEmpty()) {
            args << "--quickPlaySingleplayer" << m_target->world;
        } else if (!m_target->address.isEmpty()) {
            QString address = m_target->address;
            // MinecraftTarget drops the brackets of an IPv6 literal; host:port needs them back.
            if (address.contains(QLatin1Char(':')) && !address.startsWith(QLatin1Char('[')))
                address = QLatin1Char('[') + address + QLatin1Char(']');
            args << "--quickPlayMultiplayer" << (m_target->port ? QString("%1:%2").arg(address).arg(m_target->port) : address);
        }
    }

    emit logLine(tr("Horizon version: %1").arg(plan.versionTag), MessageLevel::Launcher);

    const auto& session = m_session;
    const bool offline = !session || session->launchMode != LaunchMode::Normal || session->access_token.isEmpty() ||
                         session->access_token == "0" || session->user_type == "offline";
    if (offline) {
        const QString name = session ? session->player_name : QString();
        if (!name.isEmpty()) {
            env.insert("HORIZON_PLAYER_NAME", name);
        }
        emit logLine(tr("Account: %1 (offline: single player, LAN and offline-mode servers)").arg(name.isEmpty() ? tr("Horizon's own name") : name),
                     MessageLevel::Launcher);
    } else {
        // horizon-client reads the session only when told to; the token never goes on the command line.
        args << "--session-stdin";
        setStdinPayload(Horizon::sessionJson(session->player_name, session->uuid, session->access_token));
        if (session->isEly) {
            m_discovery = std::make_unique<Horizon::ElyDiscoveryServer>();
            QString error;
            if (!m_discovery->start(&error)) {
                const QString message = tr("Could not start the Ely.by services document for Horizon: %1").arg(error);
                emit logLine(message, MessageLevel::Fatal);
                emitFailed(message);
                return;
            }
            env.insert("HORIZON_API_DISCOVERY", m_discovery->url().toString());
            emit logLine(tr("Account: %1 (Ely.by)").arg(session->player_name), MessageLevel::Launcher);
        } else {
            emit logLine(tr("Account: %1 (Microsoft)").arg(session->player_name), MessageLevel::Launcher);
        }
    }

    setEnvironment(env);
    setCommand(QDir(runDir).filePath(Horizon::clientExecutableName()), args);
    HorizonProcessStep::executeTask();
}

void HorizonGameStep::finalize()
{
    m_discovery.reset();
    HorizonProcessStep::finalize();
}
