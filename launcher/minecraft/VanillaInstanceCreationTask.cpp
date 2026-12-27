#include "VanillaInstanceCreationTask.h"

#include <utility>

#include "FileSystem.h"
#include "minecraft/MinecraftInstance.h"
#include "horizon/HorizonComponent.h"
#include "minecraft/PackProfile.h"
#include "settings/INISettingsObject.h"

VanillaCreationTask::VanillaCreationTask(BaseVersion::Ptr version, QString loader, BaseVersion::Ptr loader_version)
    : InstanceCreationTask()
    , m_version(std::move(version))
    , m_using_loader(true)
    , m_loader(std::move(loader))
    , m_loader_version(std::move(loader_version))
{}

std::unique_ptr<MinecraftInstance> VanillaCreationTask::createInstance()
{
    setStatus(tr("Creating instance from version %1").arg(m_version->name()));

    auto inst = std::make_unique<MinecraftInstance>(m_globalSettings, std::make_unique<INISettingsObject>(FS::PathCombine(m_stagingPath, "instance.cfg")),
                           m_stagingPath);
    SettingsObject::Lock lock(inst->settings());

    auto components = inst->getPackProfile();
    components->buildingFromScratch();
    components->setComponentVersion("net.minecraft", m_version->descriptor(), true);
    if (m_using_loader && m_loader == Horizon::componentUid()) {
        // Horizon component version is the selected build, or "Automatic" (autoBuild()).
        const QString build = m_loader_version ? m_loader_version->descriptor() : QString();
        if (!Horizon::installComponent(components, build, m_version->descriptor()))
            qWarning() << "Could not add the Horizon component to" << name();
    } else if (m_using_loader) {
        components->setComponentVersion(m_loader, m_loader_version->descriptor());
    }

    inst->setName(name());
    inst->setIconKey(m_instIcon);

    return inst;
}
