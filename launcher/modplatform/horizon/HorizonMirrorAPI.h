// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QJsonArray>

#include "modplatform/ResourceAPI.h"

namespace Horizon {
class HorizonModIndex;
struct HorizonMod;
}

/*!
 * Horizon's mod index (setting HorizonModIndexUrl) as a mod platform of the download dialogs.
 *
 * The index is one JSON file listing every mod, native mod, resource pack, shader and data pack with its one
 * current version. It is downloaded once in a while and searched here: there are no search, version or
 * dependency endpoints to call.
 */
class HorizonMirrorAPI : public ResourceAPI {
   public:
    static QString indexUrl(const QString& configured, const QString& game);
    static QString gameFilter(const SearchArgs& args);
    //! The page of the projects of `type` in `index` matching `search`, sorted by `sorting` ("name" or "newest"),
    //! starting at `offset`; a page holds at most pageSize projects, each with its one version already loaded.
    static QList<ModPlatform::IndexedPack::Ptr> packsFrom(const Horizon::HorizonModIndex& index,
                                                          ModPlatform::ResourceType type,
                                                          const QString& search,
                                                          const QString& sorting,
                                                          int offset,
                                                          const Horizon::HorizonMod* extraMod = nullptr,
                                                          const QString& game = {});
    static constexpr int pageSize = 25;

    //! Forgets the downloaded index, so the next search downloads it again.
    static void clearCache();

    auto getSortingMethods() const -> QList<SortingMethod> override;

    Task::Ptr searchProjects(SearchArgs&&, Callback<QList<ModPlatform::IndexedPack::Ptr>>&&) const override;
    //! Every project arrives complete with the search: nothing more to ask for.
    Task::Ptr getProjectInfo(ProjectInfoArgs&&, Callback<ModPlatform::IndexedPack::Ptr>&&, bool askRetry = true) const override;
    Task::Ptr getDependencyVersion(DependencySearchArgs&&, Callback<ModPlatform::IndexedVersion>&&) const override;
    std::pair<Task::Ptr, QByteArray*> getProjects(QStringList) const override { return { nullptr, nullptr }; }

    auto getSearchURL(const SearchArgs&) const -> std::optional<QString> override { return std::nullopt; }
    auto getInfoURL(const QString&) const -> std::optional<QString> override { return std::nullopt; }
    auto getVersionsURL(const VersionSearchArgs&) const -> std::optional<QString> override { return std::nullopt; }
    auto getDependencyURL(const DependencySearchArgs&) const -> std::optional<QString> override { return std::nullopt; }
    void loadIndexedPack(ModPlatform::IndexedPack&, QJsonObject&) const override {}
    ModPlatform::IndexedVersion loadIndexedPackVersion(QJsonObject&, ModPlatform::ResourceType) const override { return {}; }
    QJsonArray documentToArray(QJsonDocument&) const override { return {}; }
    void loadExtraPackInfo(ModPlatform::IndexedPack&, QJsonObject&) const override {}
};
