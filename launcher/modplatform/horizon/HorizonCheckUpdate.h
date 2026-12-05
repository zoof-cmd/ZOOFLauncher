// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "modplatform/CheckUpdateTask.h"
#include "modplatform/horizon/HorizonMirrorAPI.h"
#include "net/NetJob.h"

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
    std::shared_ptr<Horizon::HorizonModIndex> m_index;
};
