// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonGameStep.h"
#include "launch/LaunchTask.h"

#include <QDir>

#include <utility>

#include "horizon/HorizonElyDiscovery.h"
#include "horizon/HorizonGameLaunch.h"
#include "minecraft/MinecraftInstance.h"
#include "settings/SettingsObject.h"

HorizonGameStep::HorizonGameStep(LaunchTask* parent,
                                 MinecraftInstance* instance,
                                 Horizon::LaunchContextPtr context,
                                 AuthSessionPtr session,
                                 MinecraftTarget::Ptr target)
    : HorizonProcessStep(parent, QString(), QStringList(), QProcessEnvironment(), instance->gameRoot(), tr("Horizon")),
      m_instance(instance),
      m_context(std::move(context)),
      m_session(std::move(session)),
      m_target(std::move(target))
{}

HorizonGameStep::~HorizonGameStep() = default;

void HorizonGameStep::executeTask()
{
    m_parent->setDetails(tr("Запуск игры…"));
    if (m_context->gameBuild.isEmpty() || m_context->resources.isEmpty()) {
        const QString error = tr("No Horizon build was chosen for this launch.");
        emit logLine(error, MessageLevel::Fatal);
        emitFailed(error);
        return;
    }

    auto env = m_instance->createLaunchEnvironment();
    // Only this launcher's session applies: nothing from another Horizon launcher.
    for (const auto* key : { "HORIZON_LAUNCHER_HOME", "HORIZON_ACCOUNT_SESSIONS", "HORIZON_SESSION_FILE", "HORIZON_API_DISCOVERY",
                             "HORIZON_PLAYER_NAME", "HORIZON_HOME" }) {
        env.remove(QString::fromLatin1(key));
    }
    // Renderer workarounds meant for a launcher's own window leave the game on CPU rendering.
    for (const auto* key : { "LIBGL_ALWAYS_SOFTWARE", "GALLIUM_DRIVER", "WEBKIT_DISABLE_DMABUF_RENDERER", "WEBKIT_DISABLE_COMPOSITING_MODE" }) {
        env.remove(QString::fromLatin1(key));
    }
    if (!env.contains("PIPEWIRE_PROPS")) {
        env.insert("PIPEWIRE_PROPS", R"({ application.name = "Horizon" media.role = "Game" })");
    }

    const QString gameDir = m_instance->gameRoot();
    QStringList args{ "--resources", m_context->resources, "--game-dir", gameDir, "--home", gameDir };
    const auto settings = m_instance->settings();
    if (settings->get("LaunchMaximized").toBool()) {
        args << "--fullscreen";
    } else {
        args << "--width" << QString::number(settings->get("MinecraftWinWidth").toInt()) << "--height"
             << QString::number(settings->get("MinecraftWinHeight").toInt());
    }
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

    emit logLine(tr("Horizon build: %1").arg(m_context->buildTag), MessageLevel::Launcher);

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
    setCommand(QDir(m_context->gameBuild).filePath(Horizon::executableName("horizon-client")), args);
    HorizonProcessStep::executeTask();
}

void HorizonGameStep::finalize()
{
    m_discovery.reset();
    HorizonProcessStep::finalize();
}
