// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonComponent.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include "Application.h"
#include "FileSystem.h"
#include "InstanceList.h"
#include "horizon/HorizonBuilds.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/VersionFile.h"

namespace Horizon {

QString componentUid()
{
    return QStringLiteral("rs.horizon");
}

QString minecraftVersion()
{
    return QStringLiteral("26.4.1");
}

QString legacyMinecraftVersion()
{
    return QStringLiteral("26.3");
}

QStringList supportedMinecraftVersions()
{
    return { minecraftVersion(), legacyMinecraftVersion() };
}

bool isSupportedMinecraftVersion(const QString& version)
{
    return supportedMinecraftVersions().contains(version);
}

QString trait()
{
    return QStringLiteral("horizon");
}

QString autoBuild()
{
    return QStringLiteral("latest");
}

bool installComponent(PackProfile* profile, const QString& build, const QString& version)
{
    if (!profile)
        return false;
    const auto game = version.isEmpty() ? profile->getComponentVersion("net.minecraft") : version;
    if (!isSupportedMinecraftVersion(game))
        return false;
    auto file = std::make_shared<VersionFile>();
    file->name = QStringLiteral("Horizon");
    file->uid = componentUid();
    // The version is the release tag the instance stays on, or autoBuild(): the channel's newest build.
    file->version = build.isEmpty() ? autoBuild() : build;
    file->traits.insert(trait());
    Meta::Require minecraft;
    minecraft.uid = QStringLiteral("net.minecraft");
    minecraft.equalsVersion = game;
    file->m_requires.insert(minecraft);
    return profile->installLocalComponent(file);
}

bool setBuild(PackProfile* profile, const QString& build)
{
    // installLocalComponent rewrites the patch file; the component already in the profile picks it up on reload.
    if (!installComponent(profile, build))
        return false;
    profile->reload(Net::Mode::Offline);
    return true;
}

QString pinnedBuild(const MinecraftInstance* instance)
{
    if (!isHorizon(instance))
        return {};
    const QString version = instance->getPackProfile()->getComponentVersion(componentUid());
    return version == autoBuild() || !isSafeTag(version) ? QString() : version;
}

bool buildsInUse(const QString& launching, const QString& launchingBuild, QSet<QString>* builds)
{
    // Builds kept besides the newest ones: the one about to start, and those instances are set to. Read from each
    // instance's patch file, as its profile may not be loaded yet.
    QSet<QString> keep;
    if (!launchingBuild.isEmpty())
        keep.insert(launchingBuild);
    auto* instances = APPLICATION->instances();
    for (int i = 0; i < instances->count(); i++) {
        const auto* instance = instances->at(i);
        if (instance->isRunning() && instance->id() != launching)
            return false;
        QFile patch(FS::PathCombine(instance->instanceRoot(), "patches", componentUid() + ".json"));
        if (!patch.open(QIODevice::ReadOnly))
            continue;
        const QString version = QJsonDocument::fromJson(patch.readAll()).object().value("version").toString();
        if (!version.isEmpty() && version != autoBuild())
            keep.insert(version);
    }
    *builds = keep;
    return true;
}

QStringList pruneUnusedBuilds(const QString& launching, const QString& launchingBuild)
{
    QSet<QString> keep;
    if (!buildsInUse(launching, launchingBuild, &keep))
        return {};
    const auto pruned = pruneBuilds(keep, 3);
    if (!pruned.isEmpty())
        qInfo() << "Deleted old Horizon builds:" << pruned;
    return pruned;
}

bool isHorizon(const MinecraftInstance* instance)
{
    // The component, not the resolved launch profile's traits: those exist only once the profile is resolved.
    if (!instance || !instance->getPackProfile())
        return false;
    auto component = instance->getPackProfile()->getComponent(componentUid());
    return component && component->isEnabled();
}

}  // namespace Horizon
