// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonCheckUpdate.h"
#include "Application.h"
#include "ResourceDownloadTask.h"
#include "horizon/HorizonModIndex.h"
#include "modplatform/ModIndex.h"
#include "modplatform/horizon/HorizonMirrorAPI.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "tasks/ConcurrentTask.h"

HorizonCheckUpdate::HorizonCheckUpdate(QList<Resource*>& resources,
                                       std::vector<Version>& mcVersions,
                                       QList<ModPlatform::ModLoaderType> loadersList,
                                       ResourceFolderModel* resourceModel)
    : CheckUpdateTask(resources, mcVersions, std::move(loadersList), resourceModel)
{}

bool HorizonCheckUpdate::abort()
{
    if (m_job) {
        return m_job->abort();
    }
    return true;
}

void HorizonCheckUpdate::executeTask()
{
    setStatus(tr("Preparing resources for Horizon..."));
    setProgress(0, 2);

    // Build a map of mod id -> resource for quick lookup
    for (auto* resource : m_resources) {
        if (resource->metadata() && resource->metadata()->provider == ModPlatform::ResourceProvider::HORIZON) {
            m_mappings.insert(resource->metadata()->project_id.toString(), resource);
        }
    }

    if (m_mappings.isEmpty()) {
        emitSucceeded();
        return;
    }

    // Download the index (or use cache)
    const QString url = APPLICATION->settings()->get("HorizonModIndexUrl").toString().trimmed();
    m_job = makeShared<NetJob>(tr("Horizon mod index"), APPLICATION->network());
    auto [download, response] = Net::Download::makeByteArray(QUrl(url));
    m_job->addNetAction(download);
    connect(m_job.get(), &Task::succeeded, this, [this, response] {
        m_index = std::make_shared<Horizon::HorizonModIndex>();
        QString error;
        if (!m_index->load(*response, &error)) {
            emitFailed(tr("Horizon's mod index is unreadable: %1").arg(error));
            return;
        }
        checkVersionsResponse();
    });
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) { emitFailed(reason); });
    m_job->start();
}

void HorizonCheckUpdate::checkVersionsResponse()
{
    setStatus(tr("Checking for updates..."));
    setProgress(1, 2);

    for (auto it = m_mappings.begin(); it != m_mappings.end();) {
        const QString modId = it.key();
        Resource* resource = it.value();

        // Find the mod in the index
        const Horizon::HorizonMod* found = nullptr;
        for (const auto& mod : m_index->data().mods) {
            if (mod.id == modId) {
                found = &mod;
                break;
            }
        }

        if (!found) {
            // Mod not found in index - might have been removed
            qDebug() << "Mod" << resource->name() << "not found in Horizon index";
            ++it;
            continue;
        }

        // Check if there's a newer version
        const QString currentHash = resource->metadata()->hash;
        const QString currentVersion = resource->metadata()->version_number;

        // Compare by hash first, then by version
        bool hasUpdate = false;
        if (!currentHash.isEmpty() && !found->sha256.isEmpty()) {
            hasUpdate = (currentHash != found->sha256);
        } else if (!currentVersion.isEmpty() && !found->version.isEmpty()) {
            hasUpdate = (currentVersion != found->version);
        }

        if (hasUpdate || resource->status() == ResourceStatus::NOT_INSTALLED) {
            // Create a fake pack for the download task
            auto pack = std::make_shared<ModPlatform::IndexedPack>();
            pack->name = resource->name();
            pack->slug = resource->metadata()->slug;
            pack->addonId = resource->metadata()->project_id;
            pack->provider = ModPlatform::ResourceProvider::HORIZON;

            // Create version info from the index
            ModPlatform::IndexedVersion version;
            version.addonId = found->id;
            version.fileId = Horizon::toString(found->kind);
            version.version = found->version;
            version.version_number = found->version;
            version.version_type = ModPlatform::IndexedVersionType::Release;
            version.mcVersion = { found->game.isEmpty() ? QStringLiteral("26.3") : found->game };
            version.downloadUrl = m_index->downloadUrl(*found);
            version.date = found->published;
            version.fileName = found->file;
            if (found->kind == Horizon::HorizonModKind::Mod || found->kind == Horizon::HorizonModKind::NativeMod)
                version.loaders = ModPlatform::Horizon;
            version.hash_type = QStringLiteral("sha256");
            version.hash = found->sha256;

            auto downloadTask = makeShared<ResourceDownloadTask>(pack, version, m_resourceModel, true, "update");

            QString oldVersion = currentVersion;
            if (oldVersion.isEmpty()) {
                if (resource->status() == ResourceStatus::NOT_INSTALLED) {
                    oldVersion = tr("Not installed");
                } else {
                    oldVersion = tr("Unknown");
                }
            }

            m_updates.emplace_back(pack->name, currentHash, oldVersion, found->version, version.version_type,
                                   QString(), ModPlatform::ResourceProvider::HORIZON, downloadTask, resource->enabled());
        }

        it = m_mappings.erase(it);
    }

    // Report mods that were not found
    for (auto* resource : m_mappings) {
        emit checkFailed(resource, tr("Mod not found in Horizon's mod index"));
    }

    emitSucceeded();
}
