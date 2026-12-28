// SPDX-License-Identifier: GPL-3.0-only

#include "horizon/HorizonComponent.h"
#include "HorizonMirrorAPI.h"

#include <QDateTime>
#include <QObject>

#include <algorithm>
#include <memory>
#include <optional>

#include "Application.h"
#include "horizon/HorizonGitHubRelease.h"
#include "horizon/HorizonModIndex.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

namespace {

using Horizon::HorizonMod;
using Horizon::HorizonModKind;

//! The downloaded index, shared by every page and dialog; downloaded again after a while.
struct IndexCache {
    std::shared_ptr<Horizon::HorizonModIndex> index;
    QString url;
    QDateTime fetched;
    std::optional<Horizon::HorizonMod> worldAtlas;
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
        lines << QObject::tr("<b>Native mod</b>: Rust source code that is compiled when the game is launched and runs without a "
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

ModPlatform::IndexedPack::Ptr toPack(const Horizon::HorizonModIndex& index, const HorizonMod& mod)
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
    // The kind tells the download where the file goes (horizon-mods/ or horizon-native-mods/).
    version.fileId = Horizon::toString(mod.kind);
    version.version = mod.version;
    version.version_number = mod.version;
    version.version_type = ModPlatform::IndexedVersionType::Release;
    version.mcVersion = mod.game.isEmpty() ? Horizon::supportedMinecraftVersions() : QStringList{ mod.game };
    version.downloadUrl = index.downloadUrl(mod);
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

//! Downloads the index (or takes it from the cache) and answers one search from it.
class HorizonSearchTask : public Task {
   public:
    HorizonSearchTask(ResourceAPI::SearchArgs args, ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks)
        : m_args(std::move(args)), m_callbacks(std::move(callbacks))
    {}

    bool canAbort() const override { return true; }
    bool abort() override
    {
        if (m_job)
            m_job->abort();
        if (m_callbacks.on_abort)
            m_callbacks.on_abort();
        emitAborted();
        return true;
    }

   protected:
    void executeTask() override
    {
        const auto url = HorizonMirrorAPI::indexUrl(APPLICATION->settings()->get("HorizonModIndexUrl").toString(),
                                                    HorizonMirrorAPI::gameFilter(m_args));
        auto& cached = cache();
        if (cached.index && cached.url == url && cached.fetched.secsTo(QDateTime::currentDateTimeUtc()) < cacheSeconds) {
            m_worldAtlas = cached.worldAtlas;
            answer(*cached.index);
            return;
        }
        m_worldAtlas = cached.url == url ? cached.worldAtlas : std::nullopt;

        setStatus(tr("Downloading Horizon's mod index..."));
        m_job = makeShared<NetJob>(tr("Horizon mod index"), APPLICATION->network());
        auto [download, response] = Net::Download::makeByteArray(QUrl(url));
        auto [releaseDownload, releaseResponse] = Net::Download::makeByteArray(QUrl(HorizonGitHubRelease::worldAtlasLatestReleaseUrl()));
        m_job->addNetAction(download);
        m_job->addNetAction(releaseDownload);
        auto finish = [this, url, download, response, releaseDownload, releaseResponse] {
            const auto failed = m_job->getFailedActions();
            QString error;
            if (!failed.contains(releaseDownload.get())) {
                const auto releaseMod = HorizonGitHubRelease::parseWorldAtlas(*releaseResponse, &error);
                if (releaseMod)
                    m_worldAtlas = releaseMod;
                else
                    logWarning(tr("Could not load World Atlas from GitHub Releases: %1").arg(error));
            }

            auto index = std::make_shared<Horizon::HorizonModIndex>();
            const bool hasIndex = !failed.contains(download.get()) && index->load(*response, &error);
            if (!hasIndex && !m_worldAtlas) {
                fail(failed.contains(download.get()) ? tr("Could not download Horizon's mod index.")
                                                     : tr("Horizon's mod index is unreadable: %1").arg(error));
                return;
            }
            if (hasIndex)
                cache() = { index, url, QDateTime::currentDateTimeUtc(), m_worldAtlas };
            answer(*index);
        };
        connect(m_job.get(), &Task::succeeded, this, finish);
        connect(m_job.get(), &Task::failed, this, [finish, this](const QString& reason) {
            if (m_job->getFailedActions().isEmpty())
                fail(reason);
            else
                finish();
        });
        m_job->start();
    }

   private:
    void answer(const Horizon::HorizonModIndex& index)
    {
        auto packs = HorizonMirrorAPI::packsFrom(index, m_args.type, m_args.search.value_or(QString()),
                                                 m_args.sorting ? m_args.sorting->name : QString(), m_args.offset,
                                                 m_worldAtlas ? &*m_worldAtlas : nullptr, HorizonMirrorAPI::gameFilter(m_args));
        if (m_callbacks.on_succeed)
            m_callbacks.on_succeed(packs);
        emitSucceeded();
    }

    void fail(const QString& reason)
    {
        if (m_callbacks.on_fail)
            m_callbacks.on_fail(reason, -1);
        emitFailed(reason);
    }

    ResourceAPI::SearchArgs m_args;
    ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> m_callbacks;
    NetJob::Ptr m_job;
    std::optional<Horizon::HorizonMod> m_worldAtlas;
};

}  // namespace

QString HorizonMirrorAPI::indexUrl(const QString& configured, const QString& game)
{
    const auto url = configured.trimmed();
    if (!url.isEmpty())
        return url;
    return game == Horizon::legacyMinecraftVersion() ? QStringLiteral("https://horizon-mirror.nikitagrimm.de/mods/index.json")
                                                     : QStringLiteral("https://horizon-rust.github.io/horizon-mods/index.json");
}

QString HorizonMirrorAPI::gameFilter(const SearchArgs& args)
{
    return args.versions && args.versions->size() == 1 ? args.versions->front().toString() : QString();
}

QList<ModPlatform::IndexedPack::Ptr> HorizonMirrorAPI::packsFrom(const Horizon::HorizonModIndex& index,
                                                                 ModPlatform::ResourceType type,
                                                                 const QString& search,
                                                                 const QString& sorting,
                                                                 int offset,
                                                                 const Horizon::HorizonMod* extraMod,
                                                                 const QString& game)
{
    QList<const HorizonMod*> found;
    for (const auto& mod : index.data().mods) {
        if (!game.isEmpty() && !mod.game.isEmpty() && mod.game != game)
            continue;
        if (kindMatches(mod.kind, type) && searchMatches(mod, search.trimmed()))
            found.append(&mod);
    }
    if (extraMod && kindMatches(extraMod->kind, type) && searchMatches(*extraMod, search.trimmed()) &&
        std::none_of(found.cbegin(), found.cend(), [extraMod](const HorizonMod* mod) { return mod->id == extraMod->id; })) {
        found.append(extraMod);
    }
    if (sorting == QLatin1String("newest")) {
        std::stable_sort(found.begin(), found.end(), [](const HorizonMod* a, const HorizonMod* b) { return a->published > b->published; });
    } else {
        std::stable_sort(found.begin(), found.end(),
                         [](const HorizonMod* a, const HorizonMod* b) { return QString::compare(a->name, b->name, Qt::CaseInsensitive) < 0; });
    }

    QList<ModPlatform::IndexedPack::Ptr> page;
    for (int i = std::max(offset, 0); i < found.size() && page.size() < pageSize; i++)
        page.append(toPack(index, *found.at(i)));
    return page;
}

void HorizonMirrorAPI::clearCache()
{
    cache() = {};
}

auto HorizonMirrorAPI::getSortingMethods() const -> QList<SortingMethod>
{
    return { { 0, "name", QObject::tr("Name") }, { 1, "newest", QObject::tr("Newest") } };
}

Task::Ptr HorizonMirrorAPI::searchProjects(SearchArgs&& args, Callback<QList<ModPlatform::IndexedPack::Ptr>>&& callbacks) const
{
    return makeShared<HorizonSearchTask>(std::move(args), std::move(callbacks));
}

Task::Ptr HorizonMirrorAPI::getProjectInfo(ProjectInfoArgs&&, Callback<ModPlatform::IndexedPack::Ptr>&&, bool) const
{
    return nullptr;
}

Task::Ptr HorizonMirrorAPI::getDependencyVersion(DependencySearchArgs&&, Callback<ModPlatform::IndexedVersion>&&) const
{
    return nullptr;
}
