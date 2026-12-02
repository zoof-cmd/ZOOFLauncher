// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonComponent.h"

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

bool installComponent(PackProfile* profile)
{
    if (!profile)
        return false;
    auto file = std::make_shared<VersionFile>();
    file->name = QStringLiteral("Horizon");
    file->uid = componentUid();
    // Horizon follows its newest build; the build actually installed is recorded in the instance settings.
    file->version = QStringLiteral("latest");
    file->traits.insert(trait());
    Meta::Require minecraft;
    minecraft.uid = QStringLiteral("net.minecraft");
    minecraft.equalsVersion = minecraftVersion();
    file->m_requires.insert(minecraft);
    return profile->installLocalComponent(file);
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
