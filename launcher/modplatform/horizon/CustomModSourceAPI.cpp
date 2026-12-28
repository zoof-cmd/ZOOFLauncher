// SPDX-License-Identifier: GPL-3.0-only

#include "horizon/HorizonComponent.h"
#include "CustomModSourceAPI.h"

#include <QDateTime>
#include <QObject>
#include <QTemporaryDir>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "horizon/HorizonGitHubRelease.h"
#include "horizon/HorizonModIndex.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "tasks/ConcurrentTask.h"

namespace {

using Horizon::HorizonMod;
using Horizon::HorizonModIndexData;
using Horizon::HorizonModKind;

//! The downloaded indexes, shared by every page and dialog; downloaded again after a while.
struct IndexCache {
    QList<HorizonModIndexData> data;
    QStringList urls;
    QDateTime fetched;
};

IndexCache& cache()
{
    static IndexCache instance;
    return instance;
}

constexpr qint64 cacheSeconds = 10 * 60;

bool kindMatches(HorizonModKind kind, ModPlatform::ResourceType type)
{
    switch (type) {
        case ModPlatform::ResourceType::Mod:
            return kind == HorizonModKind::Mod || kind == HorizonModKind::NativeMod;
        case ModPlatform::ResourceType::ResourcePack:
        case ModPlatform::ResourceType::TexturePack:
            return kind == HorizonModKind::ResourcePack;
        case ModPlatform::ResourceType::ShaderPack:
            return kind == HorizonModKind::Shader || kind == HorizonModKind::ShaderPack;
        case ModPlatform::ResourceType::DataPack:
            return kind == HorizonModKind::DataPack;
        default:
            return false;
    }
}

bool searchMatches(const HorizonMod& mod, const QString& search)
{
    if (search.isEmpty())
        return true;
    for (const auto& word : search.split(' ', Qt::SkipEmptyParts)) {
        const bool found = mod.name.contains(word, Qt::CaseInsensitive) || mod.id.contains(word, Qt::CaseInsensitive) ||
                           mod.summary.contains(word, Qt::CaseInsensitive) || mod.tags.contains(word, Qt::CaseInsensitive) ||
                           mod.categories.contains(word, Qt::CaseInsensitive) || mod.authors.contains(word, Qt::CaseInsensitive);
        if (!found)
            return false;
    }
    return true;
}

QString describe(const HorizonMod& mod)
{
    QStringList lines;
    if (!mod.summary.isEmpty())
        lines << mod.summary.toHtmlEscaped();
    if (mod.kind == HorizonModKind::NativeMod) {
        lines << QObject::tr(
            "<b>Native mod</b>: Rust source code that is compiled when the game is launched and runs without a "
            "sandbox.");
        if (mod.usesMixins)
            lines << QObject::tr("It changes the game's own code, so it works only with the Horizon build it was made for.");
    }
    if (!mod.license.isEmpty())
        lines << QObject::tr("License: %1").arg(mod.license.toHtmlEscaped());
    if (!mod.categories.isEmpty())
        lines << QObject::tr("Categories: %1").arg(mod.categories.join(", ").toHtmlEscaped());
    if (!mod.published.isEmpty())
        lines << QObject::tr("Published: %1").arg(mod.published.toHtmlEscaped());
    return lines.join("<br><br>");
}

ModPlatform::IndexedPack::Ptr toPack(const HorizonModIndexData& indexData, const HorizonMod& mod)
{
    auto pack = std::make_shared<ModPlatform::IndexedPack>();
    pack->addonId = mod.id;
    pack->provider = ModPlatform::ResourceProvider::HORIZON;
    pack->name = mod.name.isEmpty() ? mod.id : mod.name;
    pack->slug = mod.id;
    pack->description = mod.kind == HorizonModKind::NativeMod ? QObject::tr("[Native] %1").arg(mod.summary) : mod.summary;
    for (const auto& author : mod.authors)
        pack->authors.append({ author, {} });
    pack->extraDataLoaded = true;
    pack->extraData.body = describe(mod);

    ModPlatform::IndexedVersion version;
    version.addonId = mod.id;
    version.fileId = Horizon::toString(mod.kind);
    version.version = mod.version;
    version.version_number = mod.version;
    version.version_type = ModPlatform::IndexedVersionType::Release;
    version.mcVersion = mod.game.isEmpty() ? Horizon::supportedMinecraftVersions() : QStringList{ mod.game };
    // Build download URL from mirror_base
    version.downloadUrl = mod.fileUrl.isEmpty() ? indexData.mirrorBase + "/files/" + QUrl::toPercentEncoding(mod.file) : mod.fileUrl;
    version.date = mod.published;
    version.fileName = mod.file;
    if (mod.kind == HorizonModKind::Mod || mod.kind == HorizonModKind::NativeMod)
        version.loaders = ModPlatform::Horizon;
    version.hash_type = QStringLiteral("sha256");
    version.hash = mod.sha256;
    pack->versions = { version };
    pack->versionsLoaded = true;
    return pack;
}

}  // namespace

//! Downloads all custom indexes and answers one search from them.
class CustomModSourceSearchTask : public Task {
   public:
    CustomModSourceSearchTask(ResourceAPI::SearchArgs args, ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks)
        : m_args(std::move(args)), m_callbacks(std::move(callbacks))
    {}

    CustomModSourceSearchTask(ResourceAPI::SearchArgs args,
                              ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks,
                              QStringList urls,
                              QNetworkAccessManager* network)
        : m_args(std::move(args)), m_callbacks(std::move(callbacks)), m_urls(std::move(urls)), m_network(network), m_useCache(false)
    {}

    bool canAbort() const override { return true; }
    bool abort() override
    {
        if (!isRunning())
            return false;
        m_cancelled = true;
        if (m_job)
            m_job->abort();
        emitAborted();
        if (m_callbacks.on_abort)
            m_callbacks.on_abort();
        return true;
    }

   protected:
    void executeTask() override
    {
        m_cancelled = false;
        const QStringList urls = m_useCache ? APPLICATION->settings()->get("HorizonCustomModSources").toStringList() : m_urls;
        if (urls.isEmpty()) {
            answer({});
            return;
        }

        auto& cached = cache();
        if (m_useCache && !cached.data.isEmpty() && cached.urls == urls &&
            cached.fetched.secsTo(QDateTime::currentDateTimeUtc()) < cacheSeconds) {
            answer(cached.data);
            return;
        }

        setStatus(tr("Loading custom Horizon mod sources..."));
        m_job = makeShared<NetJob>(tr("Custom Horizon mod sources"), m_useCache ? APPLICATION->network() : m_network);
        m_job->setAskRetry(false);
        struct Response {
            Net::NetRequest::Ptr request;
            QByteArray* body;
            QString source;
            bool githubRelease;
        };
        auto responses = std::make_shared<QList<Response>>();

        for (const auto& url : urls) {
            const QString apiUrl = HorizonGitHubRelease::releaseApiUrl(url);
            const bool isRelease = !apiUrl.isEmpty();
            auto [download, response] = Net::Download::makeByteArray(QUrl(isRelease ? apiUrl : url));
            responses->append({ download, response, url, isRelease });
            m_job->addNetAction(download);
        }

        auto finish = [this, urls, responses] {
            if (m_cancelled)
                return;
            QList<HorizonModIndexData> dataList;
            QList<HorizonGitHubRelease::ReleaseAsset> releaseAssets;
            const auto failed = m_job->getFailedActions();
            int failures = 0;
            for (const auto& item : *responses) {
                if (failed.contains(item.request.get())) {
                    ++failures;
                    continue;
                }
                if (item.githubRelease) {
                    QString error;
                    auto repositoryParts = QUrl(item.source).path().split('/', Qt::SkipEmptyParts).mid(0, 2);
                    if (repositoryParts.size() == 2 && repositoryParts.last().endsWith(QLatin1String(".git")))
                        repositoryParts.last().chop(4);
                    const QString repository = repositoryParts.join('/');
                    auto assets = HorizonGitHubRelease::parseReleaseAssets(*item.body, repository, &error,
                                                                          HorizonGitHubRelease::isPinnedReleaseUrl(item.source));
                    if (assets.isEmpty()) {
                        ++failures;
                        logWarning(tr("Could not load GitHub release from %1: %2").arg(item.source, error));
                    } else {
                        releaseAssets.append(assets);
                    }
                } else {
                    auto index = std::make_shared<Horizon::HorizonModIndex>();
                    if (!index->load(*item.body)) {
                        ++failures;
                        continue;
                    }
                    dataList.append(index->data());
                }
            }
            if (dataList.isEmpty() && releaseAssets.isEmpty()) {
                fail(tr("Could not load any custom mod sources. Check the URLs and source availability."));
                return;
            }
            m_pendingData = std::move(dataList);
            m_pendingAssets = std::move(releaseAssets);
            m_failures = failures;
            m_sourceCount = urls.size();
            downloadReleaseAssets(urls);
        };
        connect(m_job.get(), &Task::succeeded, this, finish);
        connect(m_job.get(), &Task::failed, this, [finish](const QString&) { finish(); });
        m_job->start();
    }

   private:
    void answer(const QList<HorizonModIndexData>& dataList)
    {
        auto packs = CustomModSourceAPI::packsFrom(dataList, m_args.type, m_args.search.value_or(QString()),
                                                   m_args.sorting ? m_args.sorting->name : QString(), m_args.offset,
                                                   HorizonMirrorAPI::gameFilter(m_args));
        if (m_callbacks.on_succeed)
            m_callbacks.on_succeed(packs);
        emitSucceeded();
    }

    void fail(const QString& reason)
    {
        if (m_callbacks.on_fail)
            m_callbacks.on_fail(reason, CustomModSourceAPI::SourceFailureCode);
        emitFailed(reason);
    }

    void downloadReleaseAssets(const QStringList& urls)
    {
        if (m_cancelled)
            return;
        if (m_pendingAssets.isEmpty()) {
            finishResults(urls);
            return;
        }
        m_tempDir = std::make_shared<QTemporaryDir>();
        if (!m_tempDir->isValid()) {
            fail(tr("Could not create a temporary folder for GitHub mod packages."));
            return;
        }
        setStatus(tr("Reading .hmod packages from GitHub Releases..."));
        m_job = makeShared<NetJob>(tr("GitHub .hmod packages"), m_useCache ? APPLICATION->network() : m_network);
        m_job->setAskRetry(false);
        struct AssetDownload {
            Net::NetRequest::Ptr request;
            HorizonGitHubRelease::ReleaseAsset asset;
            QString path;
        };
        auto downloads = std::make_shared<QList<AssetDownload>>();
        int index = 0;
        for (const auto& asset : m_pendingAssets) {
            const QString path = m_tempDir->filePath(QStringLiteral("%1-%2.hmod").arg(index++).arg(asset.name));
            auto download = Net::Download::makeFile(QUrl(asset.url), path);
            downloads->append({ download, asset, path });
            m_job->addNetAction(download);
        }
        auto finish = [this, downloads, urls] {
            if (m_cancelled)
                return;
            const auto failed = m_job->getFailedActions();
            for (const auto& item : *downloads) {
                if (failed.contains(item.request.get())) {
                    ++m_failures;
                    continue;
                }
                QString error;
                auto mod = HorizonGitHubRelease::modFromAsset(item.asset, item.path, &error);
                if (!mod) {
                    ++m_failures;
                    logWarning(tr("Could not read %1 from GitHub release: %2").arg(item.asset.name, error));
                    continue;
                }
                HorizonModIndexData data;
                data.mods.append(*mod);
                m_pendingData.append(std::move(data));
            }
            finishResults(urls);
        };
        connect(m_job.get(), &Task::succeeded, this, finish);
        connect(m_job.get(), &Task::failed, this, [finish](const QString&) { finish(); });
        m_job->start();
    }

    void finishResults(const QStringList& urls)
    {
        if (m_pendingData.isEmpty()) {
            fail(tr("Could not load any valid Horizon mods from the configured sources."));
            return;
        }
        if (m_failures)
            logWarning(tr("Could not load %1 of %2 custom mod sources or release assets; results may be incomplete.")
                           .arg(m_failures)
                           .arg(std::max<qsizetype>(m_sourceCount, m_pendingAssets.size())));
        if (m_useCache && m_failures == 0)
            cache() = { m_pendingData, urls, QDateTime::currentDateTimeUtc() };
        answer(m_pendingData);
    }

    ResourceAPI::SearchArgs m_args;
    ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> m_callbacks;
    NetJob::Ptr m_job;
    QStringList m_urls;
    QNetworkAccessManager* m_network = nullptr;
    bool m_useCache = true;
    bool m_cancelled = false;
    std::shared_ptr<QTemporaryDir> m_tempDir;
    QList<HorizonModIndexData> m_pendingData;
    QList<HorizonGitHubRelease::ReleaseAsset> m_pendingAssets;
    int m_failures = 0;
    int m_sourceCount = 0;
};

QList<ModPlatform::IndexedPack::Ptr> CustomModSourceAPI::packsFrom(const QList<HorizonModIndexData>& dataList,
                                                                   ModPlatform::ResourceType type,
                                                                   const QString& search,
                                                                   const QString& sorting,
                                                                   int offset,
                                                                   const QString& game)
{
    QList<std::pair<const HorizonMod*, const HorizonModIndexData*>> found;
    for (const auto& data : dataList) {
        for (const auto& mod : data.mods) {
            if (!game.isEmpty() && !mod.game.isEmpty() && mod.game != game)
                continue;
            if (kindMatches(mod.kind, type) && searchMatches(mod, search.trimmed())) {
                found.append({ &mod, &data });
            }
        }
    }
    if (sorting == QLatin1String("newest")) {
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first->published > b.first->published; });
    } else {
        std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
            return QString::compare(a.first->name, b.first->name, Qt::CaseInsensitive) < 0;
        });
    }

    QList<ModPlatform::IndexedPack::Ptr> page;
    for (int i = std::max(offset, 0); i < found.size() && page.size() < HorizonMirrorAPI::pageSize; i++)
        page.append(toPack(*found.at(i).second, *found.at(i).first));
    return page;
}

void CustomModSourceAPI::clearCache()
{
    cache() = {};
}

QList<ResourceAPI::SortingMethod> CustomModSourceAPI::getSortingMethods() const
{
    return { { 0, "name", QObject::tr("Name") }, { 1, "newest", QObject::tr("Newest") } };
}

Task::Ptr CustomModSourceAPI::searchProjects(SearchArgs&& args, Callback<QList<ModPlatform::IndexedPack::Ptr>>&& callbacks) const
{
    return makeShared<CustomModSourceSearchTask>(std::move(args), std::move(callbacks));
}

Task::Ptr CustomModSourceAPI::searchSources(SearchArgs args,
                                            Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks,
                                            QStringList urls,
                                            QNetworkAccessManager* network)
{
    return makeShared<CustomModSourceSearchTask>(std::move(args), std::move(callbacks), std::move(urls), network);
}

Task::Ptr CustomModSourceAPI::getProjectInfo(ProjectInfoArgs&&, Callback<ModPlatform::IndexedPack::Ptr>&&, bool) const
{
    return nullptr;
}

Task::Ptr CustomModSourceAPI::getDependencyVersion(DependencySearchArgs&&, Callback<ModPlatform::IndexedVersion>&&) const
{
    return nullptr;
}
