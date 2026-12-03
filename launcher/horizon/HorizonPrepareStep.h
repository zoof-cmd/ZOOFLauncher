// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QProcess>
#include <QString>

#include "horizon/HorizonBuilds.h"
#include "launch/LaunchStep.h"
#include "net/Mode.h"
#include "tasks/Task.h"

class MinecraftInstance;

/*!
 * Makes sure the build's prepared resources are complete and current (Horizon's launch guide, steps 4 and 5).
 *
 * `horizon-prepare --check` runs before every start. When it asks for preparing, Mojang's server jar is fetched once
 * (pinned by the build's research-lock.json) and `horizon-prepare --prepare` builds the resources from the Minecraft
 * files this launcher already downloaded for the instance (--prism-dir) with the instance's Java.
 */
class HorizonPrepareStep : public LaunchStep {
    Q_OBJECT
   public:
    HorizonPrepareStep(LaunchTask* parent, MinecraftInstance* instance, Horizon::LaunchContextPtr context, Net::Mode mode);
    ~HorizonPrepareStep() override;

    void executeTask() override;
    bool canAbort() const override { return true; }
    bool abort() override;

   private:
    void runCheck();
    void checkFinished(int exitCode, QProcess::ExitStatus status);
    void ensureMinecraftMeta();
    void ensureServerJar();
    void runPrepare();
    void prepareOutput();
    void prepareFinished(int exitCode, QProcess::ExitStatus status);
    void fail(const QString& reason);
    QString program() const;

    MinecraftInstance* m_instance;
    Horizon::LaunchContextPtr m_context;
    Net::Mode m_mode;
    QProcess* m_process = nullptr;
    Task::Ptr m_download;
    QByteArray m_stdoutBuffer;
    QString m_lastError;
    QString m_minecraftVersion;
    QString m_manifestSha1;
    QString m_serverSha1;
    QByteArray* m_manifestJson = nullptr;  // owned by the download in m_download
};
