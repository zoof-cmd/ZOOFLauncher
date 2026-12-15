// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "horizon/HorizonGitHubRelease.h"
#include "horizon/HorizonModIndex.h"
#include "modplatform/CheckUpdateTask.h"
#include "modplatform/horizon/HorizonMirrorAPI.h"
#include "net/NetJob.h"

#include <QTemporaryDir>

#include <optional>

class HorizonCheckUpdate : public CheckUpdateTask {
    Q_OBJECT

   public:
    HorizonCheckUpdate(QList<Resource*>& resources,
                       std::vector<Version>& mcVersions,
                       QList<ModPlatform::ModLoaderType> loadersList,
                       ResourceFolderModel* resourceModel);

   public slots:
    bool abort() override;

   protected slots:
    void executeTask() override;
    void checkVersionsResponse();

   private:
    NetJob::Ptr m_job = nullptr;
    QHash<QString, Resource*> m_mappings;
    QList<std::shared_ptr<Horizon::HorizonModIndex>> m_indexes;
    QList<Horizon::HorizonMod> m_releaseMods;
    std::shared_ptr<QTemporaryDir> m_tempDir;
    std::optional<Horizon::HorizonMod> m_worldAtlas;
};
