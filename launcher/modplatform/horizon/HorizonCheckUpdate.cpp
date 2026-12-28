// SPDX-License-Identifier: GPL-3.0-only

#include "horizon/HorizonComponent.h"
#include "HorizonCheckUpdate.h"
#include "Application.h"
#include "ResourceDownloadTask.h"
#include "horizon/HorizonGitHubRelease.h"
#include "horizon/HorizonModIndex.h"
#include "modplatform/ModIndex.h"
#include "modplatform/horizon/HorizonMirrorAPI.h"
#include "minecraft/mod/Mod.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "tasks/ConcurrentTask.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTimer>

#include <utility>

namespace {
//! A Horizon mod is known by its provider metadata or, without it, by the id in its horizon-mod.toml.
QString modIdOf(Resource* resource)
{
    if (resource->metadata() && resource->metadata()->provider == ModPlatform::ResourceProvider::HORIZON)
        return resource->metadata()->project_id.toString();
    if (auto* mod = dynamic_cast<Mod*>(resource); mod && resource->fileinfo().suffix() == QLatin1String("hmod"))
        return mod->mod_id();
    return {};
}

QString fileSha256(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return QString::fromLatin1(hash.result().toHex());
}
}  // namespace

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
        const QString id = modIdOf(resource);
        if (!id.isEmpty())
            m_mappings.insert(id, resource);
    }

    if (m_mappings.isEmpty()) {
        emitSucceeded();
        return;
    }

    // Check the official index and every configured custom index. Installed mods from
    // custom sources keep the same Horizon provider and project id metadata.
    QStringList urls;
    const auto officialUrl = HorizonMirrorAPI::indexUrl(APPLICATION->settings()->get("HorizonModIndexUrl").toString(),
                                                       m_gameVersions.empty() ? QString() : m_gameVersions.front().toString());
    if (!officialUrl.isEmpty())
        urls.append(officialUrl);
    for (const auto& url : APPLICATION->settings()->get("HorizonCustomModSources").toStringList()) {
        const QString trimmed = url.trimmed();
        if (!trimmed.isEmpty() && !urls.contains(trimmed))
            urls.append(trimmed);
    }
    const QString releaseUrl = HorizonGitHubRelease::worldAtlasLatestReleaseUrl();
    if (!urls.contains(releaseUrl))
        urls.append(releaseUrl);
    m_job = makeShared<NetJob>(tr("Horizon mod index"), APPLICATION->network());
    struct IndexResponse {
        Net::NetRequest::Ptr request;
        QByteArray* response;
        bool worldAtlasRelease;
        bool githubRelease;
        QString source;
    };
    auto responses = std::make_shared<QList<IndexResponse>>();
    for (const auto& url : urls) {
        const QString apiUrl = HorizonGitHubRelease::releaseApiUrl(url);
        const bool githubRelease = !apiUrl.isEmpty();
        auto [download, response] = Net::Download::makeByteArray(QUrl(githubRelease ? apiUrl : url));
        responses->append({ download, response, url == releaseUrl, githubRelease, url });
        m_job->addNetAction(download);
    }
    auto finish = [this, responses] {
        m_indexes.clear();
        m_releaseMods.clear();
        m_worldAtlas.reset();
        const auto failed = m_job->getFailedActions();
        int failures = 0;
        QList<HorizonGitHubRelease::ReleaseAsset> releaseAssets;
        for (const auto& item : *responses) {
            if (failed.contains(item.request.get())) {
                ++failures;
                continue;
            }
            if (item.worldAtlasRelease) {
                QString error;
                m_worldAtlas = HorizonGitHubRelease::parseWorldAtlas(*item.response, &error);
                if (!m_worldAtlas)
                    ++failures;
                continue;
            }
            if (item.githubRelease) {
                QString error;
                auto repositoryParts = QUrl(item.source).path().split('/', Qt::SkipEmptyParts).mid(0, 2);
                if (repositoryParts.size() == 2 && repositoryParts.last().endsWith(QLatin1String(".git")))
                    repositoryParts.last().chop(4);
                const auto assets = HorizonGitHubRelease::parseReleaseAssets(*item.response, repositoryParts.join('/'), &error,
                                                                            HorizonGitHubRelease::isPinnedReleaseUrl(item.source));
                if (assets.isEmpty()) {
                    ++failures;
                    logWarning(tr("Could not load GitHub release from %1: %2").arg(item.source, error));
                } else {
                    releaseAssets.append(assets);
                }
                continue;
            }
            auto index = std::make_shared<Horizon::HorizonModIndex>();
            if (!index->load(*item.response)) {
                ++failures;
                continue;
            }
            m_indexes.append(index);
        }
        if (releaseAssets.isEmpty()) {
            if (m_indexes.isEmpty() && !m_worldAtlas) {
                emitFailed(tr("Could not load any Horizon mod indexes or GitHub releases."));
                return;
            }
            if (failures)
                logWarning(tr("Could not load %1 Horizon mod source(s); update results may be incomplete.").arg(failures));
            checkVersionsResponse();
            return;
        }

        m_tempDir = std::make_shared<QTemporaryDir>();
        if (!m_tempDir->isValid()) {
            emitFailed(tr("Could not create a temporary folder for GitHub mod packages."));
            return;
        }
        // This runs inside the finished index job's signal: replacing m_job here would free that job under its own
        // emit. Keep it alive until control returns to the event loop.
        QTimer::singleShot(0, this, [old = m_job] {});
        m_job = makeShared<NetJob>(tr("Horizon GitHub mod packages"), APPLICATION->network());
        m_job->setAskRetry(false);
        struct AssetDownload {
            Net::NetRequest::Ptr request;
            HorizonGitHubRelease::ReleaseAsset asset;
            QString path;
        };
        auto downloads = std::make_shared<QList<AssetDownload>>();
        int assetNumber = 0;
        for (const auto& asset : releaseAssets) {
            const QString path = m_tempDir->filePath(QStringLiteral("%1-%2").arg(assetNumber++).arg(asset.name));
            auto download = Net::Download::makeFile(QUrl(asset.url), path);
            downloads->append({ download, asset, path });
            m_job->addNetAction(download);
        }
        auto readAssets = [this, downloads, failures] {
            const auto failedAssets = m_job->getFailedActions();
            int assetFailures = failures;
            for (const auto& item : *downloads) {
                if (failedAssets.contains(item.request.get())) {
                    ++assetFailures;
                    continue;
                }
                QString error;
                const auto mod = HorizonGitHubRelease::modFromAsset(item.asset, item.path, &error);
                if (!mod) {
                    ++assetFailures;
                    logWarning(tr("Could not read %1 from GitHub release: %2").arg(item.asset.name, error));
                } else {
                    m_releaseMods.append(*mod);
                }
            }
            if (m_indexes.isEmpty() && m_releaseMods.isEmpty() && !m_worldAtlas) {
                emitFailed(tr("Could not load any Horizon mod indexes or GitHub releases."));
                return;
            }
            if (assetFailures)
                logWarning(
                    tr("Could not load %1 Horizon source(s) or release asset(s); update results may be incomplete.").arg(assetFailures));
            checkVersionsResponse();
        };
        connect(m_job.get(), &Task::succeeded, this, readAssets);
        connect(m_job.get(), &Task::failed, this, [readAssets](const QString&) { readAssets(); });
        m_job->start();
    };
    connect(m_job.get(), &Task::succeeded, this, finish);
    connect(m_job.get(), &Task::failed, this, [finish](const QString&) { finish(); });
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
        const Horizon::HorizonModIndex* foundIndex = nullptr;
        for (const auto& index : m_indexes) {
            for (const auto& mod : index->data().mods) {
                if (mod.id == modId && (m_gameVersions.empty() || mod.game.isEmpty() || mod.game == m_gameVersions.front().toString())) {
                    found = &mod;
                    foundIndex = index.get();
                    break;
                }
            }
            if (found)
                break;
        }
        if (!found) {
            for (const auto& mod : m_releaseMods) {
                if (mod.id == modId) {
                    found = &mod;
                    break;
                }
            }
        }
        if (modId == QLatin1String("world_atlas") && m_worldAtlas) {
            found = &*m_worldAtlas;
            foundIndex = nullptr;
        }

        if (!found) {
            // Mod not found in index - might have been removed
            qDebug() << "Mod" << resource->name() << "not found in Horizon index";
            ++it;
            continue;
        }

        // Check if there's a newer version
        const QString currentHash = resource->metadata() ? resource->metadata()->hash : fileSha256(resource->fileinfo().absoluteFilePath());
        QString currentVersion = resource->metadata() ? resource->metadata()->version_number : QString();
        if (currentVersion.isEmpty()) {
            if (auto* mod = dynamic_cast<Mod*>(resource))
                currentVersion = mod->version();
        }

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
            pack->slug = resource->metadata() ? resource->metadata()->slug : modId;
            pack->addonId = modId;
            pack->provider = ModPlatform::ResourceProvider::HORIZON;

            // Create version info from the index
            ModPlatform::IndexedVersion version;
            version.addonId = found->id;
            version.fileId = Horizon::toString(found->kind);
            version.version = found->version;
            version.version_number = found->version;
            version.version_type = ModPlatform::IndexedVersionType::Release;
            version.mcVersion = found->game.isEmpty() ? Horizon::supportedMinecraftVersions() : QStringList{ found->game };
            version.downloadUrl = foundIndex ? foundIndex->downloadUrl(*found) : found->fileUrl;
            version.date = found->published;
            version.fileName = found->file;
            if (found->kind == Horizon::HorizonModKind::Mod || found->kind == Horizon::HorizonModKind::NativeMod)
                version.loaders = ModPlatform::Horizon;
            version.hash_type = QStringLiteral("sha256");
            version.hash = found->sha256;

            auto downloadTask = makeShared<ResourceDownloadTask>(pack, version, m_resourceModel, resource->metadata() != nullptr, "update");

            QString oldVersion = currentVersion;
            if (oldVersion.isEmpty()) {
                if (resource->status() == ResourceStatus::NOT_INSTALLED) {
                    oldVersion = tr("Not installed");
                } else {
                    oldVersion = tr("Unknown");
                }
            }

            m_updates.emplace_back(pack->name, currentHash, oldVersion, found->version, version.version_type, QString(),
                                   ModPlatform::ResourceProvider::HORIZON, downloadTask, resource->enabled());
        }

        it = m_mappings.erase(it);
    }

    // Report mods that were not found
    for (auto* resource : m_mappings) {
        emit checkFailed(resource, tr("Mod not found in Horizon's mod index"));
    }

    emitSucceeded();
}
