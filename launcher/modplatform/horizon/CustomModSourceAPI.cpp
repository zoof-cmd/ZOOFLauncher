// SPDX-License-Identifier: GPL-3.0-only

#include "CustomModSourceAPI.h"

#include <QDateTime>
#include <QObject>

#include <algorithm>
#include <memory>

#include "Application.h"
#include "horizon/HorizonModIndex.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"
#include "tasks/ConcurrentTask.h"

namespace {

using Horizon::HorizonMod;
using Horizon::HorizonModKind;
using Horizon::HorizonModIndexData;

//! The downloaded indexes, shared by every page and dialog; downloaded again after a while.
struct IndexCache {
    QList<std::shared_ptr<Horizon::HorizonModIndex>> indexes;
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
    version.mcVersion = { mod.game.isEmpty() ? QStringLiteral("26.3") : mod.game };
    // Build download URL from mirror_base
    version.downloadUrl = indexData.mirrorBase + "/files/" + QUrl::toPercentEncoding(mod.file);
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
        const QStringList urls = APPLICATION->settings()->get("HorizonCustomModSources").toStringList();
        if (urls.isEmpty()) {
            answer({});
            return;
        }

        auto& cached = cache();
        if (!cached.indexes.isEmpty() && cached.urls == urls && cached.fetched.secsTo(QDateTime::currentDateTimeUtc()) < cacheSeconds) {
            QList<HorizonModIndexData> dataList;
            for (const auto& idx : cached.indexes)
                dataList.append(idx->data());
            answer(dataList);
            return;
        }

        setStatus(tr("Downloading custom mod indexes..."));
        m_job = makeShared<NetJob>(tr("Custom mod indexes"), APPLICATION->network());
        auto responses = std::make_shared<QHash<QString, QByteArray*>>();

        for (const auto& url : urls) {
            auto [download, response] = Net::Download::makeByteArray(QUrl(url));
            (*responses)[url] = response;
            m_job->addNetAction(download);
        }

        connect(m_job.get(), &Task::succeeded, this, [this, urls, responses] {
            QList<std::shared_ptr<Horizon::HorizonModIndex>> indexes;
            QList<HorizonModIndexData> dataList;
            for (const auto& url : urls) {
                auto index = std::make_shared<Horizon::HorizonModIndex>();
                QString error;
                if (!index->load(*(*responses)[url], &error)) {
                    qWarning() << "Failed to load custom mod index from" << url << ":" << error;
                    continue;
                }
                indexes.append(index);
                dataList.append(index->data());
            }
            cache() = { indexes, urls, QDateTime::currentDateTimeUtc() };
            answer(dataList);
        });
        connect(m_job.get(), &Task::failed, this, [this](const QString& reason) { fail(reason); });
        m_job->start();
    }

   private:
    void answer(const QList<HorizonModIndexData>& dataList)
    {
        auto packs = CustomModSourceAPI::packsFrom(dataList, m_args.type, m_args.search.value_or(QString()),
                                                   m_args.sorting ? m_args.sorting->name : QString(), m_args.offset);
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
};

QList<ModPlatform::IndexedPack::Ptr> CustomModSourceAPI::packsFrom(const QList<HorizonModIndexData>& dataList,
                                                                   ModPlatform::ResourceType type,
                                                                   const QString& search,
                                                                   const QString& sorting,
                                                                   int offset)
{
    QList<const HorizonMod*> found;
    QList<const HorizonModIndexData*> sources;
    for (const auto& data : dataList) {
        for (const auto& mod : data.mods) {
            if (kindMatches(mod.kind, type) && searchMatches(mod, search.trimmed())) {
                found.append(&mod);
                sources.append(&data);
            }
        }
    }
    if (sorting == QLatin1String("newest")) {
        std::stable_sort(found.begin(), found.end(), [](const HorizonMod* a, const HorizonMod* b) { return a->published > b->published; });
    } else {
        std::stable_sort(found.begin(), found.end(),
                         [](const HorizonMod* a, const HorizonMod* b) { return QString::compare(a->name, b->name, Qt::CaseInsensitive) < 0; });
    }

    QList<ModPlatform::IndexedPack::Ptr> page;
    for (int i = std::max(offset, 0); i < found.size() && page.size() < 50; i++)
        page.append(toPack(*sources.at(i), *found.at(i)));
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

Task::Ptr CustomModSourceAPI::getProjectInfo(ProjectInfoArgs&&, Callback<ModPlatform::IndexedPack::Ptr>&&, bool) const
{
    return nullptr;
}

Task::Ptr CustomModSourceAPI::getDependencyVersion(DependencySearchArgs&&, Callback<ModPlatform::IndexedVersion>&&) const
{
    return nullptr;
}
