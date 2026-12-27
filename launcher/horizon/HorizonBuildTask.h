// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include "horizon/HorizonBuilds.h"
#include "net/Mode.h"
#include "tasks/Task.h"

class NetJob;

/*!
 * Makes sure the Horizon build this launch plays is installed: the build the instance is set to, or else its
 * channel's newest one.
 *
 * Downloads require a signed release list and matching checksums. Offline builds must match the instance.
 */
class HorizonBuildTask : public Task {
    Q_OBJECT
   public:
    //! `pinned`: the release tag the instance is set to, or empty to follow the channel (HorizonChannel).
    //! `instanceId`: the launching instance, which old builds are deleted around (Horizon::pruneUnusedBuilds).
    HorizonBuildTask(Horizon::LaunchContextPtr context, Net::Mode mode, QString pinned = {}, QString instanceId = {});
    ~HorizonBuildTask() override;

    bool canAbort() const override { return true; }
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void releaseFetched();
    void sumsFetched();
    void downloadsFinished();
    void extractionFinished();
    //! Plays the newest installed build; `reason` explains why the latest release isn't used (empty when it is).
    void useInstalled(const QString& reason);
    void finishWith(const QString& tag);
    void fail(const QString& reason);
    void cleanup();

    Horizon::LaunchContextPtr m_context;
    Net::Mode m_mode;
    QString m_pinned;
    QString m_instanceId;
    shared_qobject_ptr<NetJob> m_job;
    Task::Ptr m_extract;
    QByteArray* m_response = nullptr;  // owned by the download in m_job
    Horizon::Release m_release;
    QUrl m_archiveUrl;
    QString m_tag;
    QString m_downloadDir;
    QString m_stagingDir;
};
