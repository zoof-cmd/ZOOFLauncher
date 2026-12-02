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
 * Makes sure the newest Horizon build is installed and picks it for this launch.
 *
 * Online, it asks the builds repository (setting HorizonBuildsRepo, GitHub Releases) for its latest release and
 * installs it when it isn't yet: the platform's archive is checked against the release's SHA256SUMS, unpacked into a
 * staging folder and moved into place whole. Offline, or when the repository can't be reached, the newest build
 * already installed plays.
 */
class HorizonBuildTask : public Task {
    Q_OBJECT
   public:
    HorizonBuildTask(Horizon::LaunchContextPtr context, Net::Mode mode);
    ~HorizonBuildTask() override;

    bool canAbort() const override { return true; }
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    void releaseFetched();
    void downloadsFinished();
    void extractionFinished();
    //! Plays the newest installed build; `reason` explains why the latest release isn't used (empty when it is).
    void useInstalled(const QString& reason);
    void finishWith(const QString& tag);
    void fail(const QString& reason);

    Horizon::LaunchContextPtr m_context;
    Net::Mode m_mode;
    shared_qobject_ptr<NetJob> m_job;
    Task::Ptr m_extract;
    QByteArray* m_releaseJson = nullptr;  // owned by the download in m_job
    QString m_tag;
    QString m_downloadDir;
    QString m_stagingDir;
};
