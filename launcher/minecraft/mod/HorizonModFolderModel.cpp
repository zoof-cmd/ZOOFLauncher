// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonModFolderModel.h"

#include <QDebug>
#include <QDir>
#include <QThread>

#include "Application.h"
#include "FileSystem.h"
#include "settings/SettingsObject.h"
#include "horizon/HorizonModFiles.h"
#include "horizon/HorizonModManifest.h"
#include "minecraft/mod/ModDetails.h"

HorizonMod::HorizonMod(const QFileInfo& file) : Mod(file)
{
    m_enabled = false;
    if (!file.isFile() || file.suffix() != QLatin1String("hmod"))
        return;
    // An .hmod is a zip: listing it as one lets the usual icon loader read its icon.
    m_type = ResourceType::ZIPFILE;

    QString error;
    const auto manifest = Horizon::readHorizonModManifest(file.absoluteFilePath(), &error);
    if (!manifest) {
        qWarning() << "Horizon mod" << file.fileName() << "has no usable horizon-mod.toml:" << error;
        m_issues.append(QT_TR_NOOP("This file has no usable horizon-mod.toml; Horizon will ignore it."));
        return;
    }
    m_native = manifest->isNative;

    ModDetails details;
    details.mod_id = manifest->id;
    details.name = manifest->name.isEmpty() ? manifest->id : manifest->name;
    details.version = manifest->version;
    details.description = manifest->description;
    details.authors = manifest->authors;
    details.icon_file = manifest->icon;
    details.homeurl = manifest->homepage;
    details.mcversion = QStringLiteral("26.3");
    for (const auto& dependency : manifest->dependencies) {
        if (!dependency.optional)
            details.dependencies.append(dependency.id);
    }
    setDetails(details);

    m_enabled = HorizonModFiles::isEnabled(gameRoot(), manifest->id);
}

QString HorizonMod::gameRoot() const
{
    return QFileInfo(fileinfo().absolutePath()).absolutePath();
}

bool HorizonMod::enable(EnableAction action)
{
    const QString id = mod_id();
    if (id.isEmpty())
        return false;
    const bool enable = action == EnableAction::ENABLE ? true : action == EnableAction::DISABLE ? false : !enabled();
    if (enable == enabled())
        return false;
    QString error;
    if (!HorizonModFiles::setEnabled(gameRoot(), id, enable, &error)) {
        qWarning() << "Could not turn Horizon mod" << id << (enable ? "on:" : "off:") << error;
        return false;
    }
    m_enabled = enable;
    return true;
}

HorizonModsLoadTask::HorizonModsLoadTask(const QList<QDir>& dirs, std::function<Resource*(const QFileInfo&)> create_function)
    : Task(false), m_dirs(dirs), m_create(std::move(create_function)), m_thread(thread()), m_result(new ResourceFolderLoadTask::Result())
{}

void HorizonModsLoadTask::executeTask()
{
    if (thread() != m_thread)
        connect(this, &Task::finished, this->thread(), &QThread::quit);

    for (QDir dir : m_dirs) {
        dir.setFilter(QDir::Files | QDir::Readable | QDir::NoDotAndDotDot);
        dir.setNameFilters({ QStringLiteral("*.hmod") });
        dir.setSorting(QDir::Name | QDir::IgnoreCase);
        dir.refresh();
        for (const auto& entry : dir.entryInfoList()) {
            Resource* resource = m_create(entry);
            resource->setStatus(ResourceStatus::NO_METADATA);
            m_result->resources[resource->internal_id()].reset(resource);
        }
    }
    for (auto& resource : m_result->resources)
        resource->moveToThread(m_thread);

    if (m_aborted)
        emit finished();
    else
        emitSucceeded();
}

HorizonModFolderModel::HorizonModFolderModel(const QDir& dir, BaseInstance* instance, QObject* parent)
    : ModFolderModel(dir, instance, false, true, parent)
{}

void HorizonModFolderModel::setCombinedFolder(const QDir& other)
{
    m_other_dir = other;
    m_combined = true;
    FS::ensureFolderPathExists(other.absolutePath());
}

Task* HorizonModFolderModel::createUpdateTask()
{
    if (!m_combined)
        return ModFolderModel::createUpdateTask();
    return new HorizonModsLoadTask({ dir(), m_other_dir }, [this](const QFileInfo& file) { return createResource(file); });
}

void HorizonModFolderModel::onUpdateSucceeded()
{
    if (!m_combined) {
        ModFolderModel::onUpdateSucceeded();
        return;
    }
    auto results = static_cast<HorizonModsLoadTask*>(m_current_update_task.get())->result();
    auto& newResources = results->resources;

    const auto currentList = m_resources_index.keys();
    QSet<QString> currentSet(currentList.begin(), currentList.end());
    const auto newList = newResources.keys();
    QSet<QString> newSet(newList.begin(), newList.end());
    applyUpdates(currentSet, newSet, newResources);
}

bool HorizonModFolderModel::startWatching()
{
    if (!m_combined)
        return ModFolderModel::startWatching();
    return ResourceFolderModel::startWatching({ dir().absolutePath(), m_other_dir.absolutePath() });
}

bool HorizonModFolderModel::stopWatching()
{
    if (!m_combined)
        return ModFolderModel::stopWatching();
    return ResourceFolderModel::stopWatching({ dir().absolutePath(), m_other_dir.absolutePath() });
}

bool HorizonModFolderModel::installResource(QString path)
{
    const auto manifest = Horizon::readHorizonModManifest(path);
    if (!manifest) {
        qWarning() << path << "is not a Horizon mod (no usable horizon-mod.toml).";
        return false;
    }
    const QString gameRoot = QFileInfo(dir().absolutePath()).absolutePath();
    if (manifest->isNative && !(m_askNativeConsent ? m_askNativeConsent() : HorizonModFolderModel::nativeModsAllowed())) {
        qWarning() << "Not installing native Horizon mod" << manifest->id << ": native mods are not allowed.";
        return false;
    }

    // Horizon leaves a new mod off; one installed on purpose should play. Turned on before it is copied, since
    // installing refreshes the list, which reads horizon-mods.txt.
    QString error;
    if (!HorizonModFiles::setEnabled(gameRoot, manifest->id, true, &error))
        qWarning() << "Could not turn on Horizon mod" << manifest->id << ":" << error;

    if (QFileInfo(dir().absolutePath()).fileName() == folderFor(manifest->isNative))
        return ModFolderModel::installResource(path);

    // Dropped on the other list: it still belongs in its own folder, which the other page shows.
    const QString target = FS::PathCombine(gameRoot, folderFor(manifest->isNative), QFileInfo(path).fileName());
    if (!FS::ensureFolderPathExists(QFileInfo(target).absolutePath()))
        return false;
    if (QFileInfo::exists(target) && !FS::deletePath(target))
        return false;
    if (!QFile::copy(path, target)) {
        qWarning() << "Could not copy" << path << "to" << target;
        return false;
    }
    return true;
}

bool HorizonModFolderModel::nativeModsAllowed()
{
    return APPLICATION_DYN && APPLICATION->settings()->get("HorizonNativeModsAllowed").toBool();
}
