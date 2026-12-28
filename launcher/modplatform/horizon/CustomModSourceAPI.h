// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "modplatform/ResourceAPI.h"
#include "modplatform/horizon/HorizonMirrorAPI.h"
#include "horizon/HorizonModIndex.h"

class QNetworkAccessManager;

class CustomModSourceAPI : public ResourceAPI {
   public:
    CustomModSourceAPI() = default;
    ~CustomModSourceAPI() override = default;

    inline QString debugName() const { return "CustomModSource"; }
    inline QString metaEntryBase() const { return "CustomModSource"; }

    Task::Ptr searchProjects(SearchArgs&& args, Callback<QList<ModPlatform::IndexedPack::Ptr>>&& callbacks) const override;
    Task::Ptr getProjectInfo(ProjectInfoArgs&&, Callback<ModPlatform::IndexedPack::Ptr>&&, bool) const override;
    Task::Ptr getDependencyVersion(DependencySearchArgs&&, Callback<ModPlatform::IndexedVersion>&&) const override;

    //! Forgets the downloaded custom indexes, so the next search downloads them again.
    static void clearCache();

    static constexpr int SourceFailureCode = -2;

    //! Runs against explicitly provided sources without using the shared cache.
    static Task::Ptr searchSources(SearchArgs args, Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks,
                                   QStringList urls, QNetworkAccessManager* network);

    QList<SortingMethod> getSortingMethods() const override;

    static QList<ModPlatform::IndexedPack::Ptr> packsFrom(const QList<Horizon::HorizonModIndexData>& sources,
                                                          ModPlatform::ResourceType type,
                                                          const QString& search,
                                                          const QString& sorting,
                                                          int offset,
                                                          const QString& game = {});

    // Pure virtual stubs - custom sources don't support these operations
    std::pair<Task::Ptr, QByteArray*> getProjects(QStringList) const override { return { nullptr, nullptr }; }
    auto getSearchURL(const SearchArgs&) const -> std::optional<QString> override { return {}; }
    auto getInfoURL(const QString&) const -> std::optional<QString> override { return {}; }
    auto getVersionsURL(const VersionSearchArgs&) const -> std::optional<QString> override { return {}; }
    auto getDependencyURL(const DependencySearchArgs&) const -> std::optional<QString> override { return {}; }
    void loadIndexedPack(ModPlatform::IndexedPack&, QJsonObject&) const override {}
    ModPlatform::IndexedVersion loadIndexedPackVersion(QJsonObject&, ModPlatform::ResourceType) const override { return {}; }
    QJsonArray documentToArray(QJsonDocument&) const override { return {}; }
    void loadExtraPackInfo(ModPlatform::IndexedPack&, QJsonObject&) const override {}
};
