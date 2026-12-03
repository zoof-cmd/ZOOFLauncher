// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonComponent.h"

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
    return QStringLiteral("26.3");
}

QString trait()
{
    return QStringLiteral("horizon");
}

QString autoBuild()
{
    return QStringLiteral("latest");
}

bool installComponent(PackProfile* profile, const QString& build)
{
    if (!profile)
        return false;
    auto file = std::make_shared<VersionFile>();
    file->name = QStringLiteral("Horizon");
    file->uid = componentUid();
    // The version is the release tag the instance stays on, or autoBuild(): the channel's newest build.
    file->version = build.isEmpty() ? autoBuild() : build;
    file->traits.insert(trait());
    Meta::Require minecraft;
    minecraft.uid = QStringLiteral("net.minecraft");
    minecraft.equalsVersion = minecraftVersion();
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

bool isHorizon(const MinecraftInstance* instance)
{
    // The component, not the resolved launch profile's traits: those exist only once the profile is resolved.
    if (!instance || !instance->getPackProfile())
        return false;
    auto component = instance->getPackProfile()->getComponent(componentUid());
    return component && component->isEnabled();
}

}  // namespace Horizon
