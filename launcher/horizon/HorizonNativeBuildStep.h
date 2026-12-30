// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QProcess>
#include <QString>

#include "horizon/HorizonBuilds.h"
#include "launch/LaunchStep.h"
#include "net/Mode.h"
#include "tasks/Task.h"

class MinecraftInstance;
class NetJob;

/*!
 * Builds the instance's native mods into the game, between preparing the resources and starting it.
 *
 * Legacy builds can compile with a cached SDK and source. Current official archives lack horizon-native-build.
 *
 * Without enabled native mods this step is skipped. Without consent it stops the launch.
 */
class HorizonNativeBuildStep : public LaunchStep {
    Q_OBJECT
   public:
    HorizonNativeBuildStep(LaunchTask* parent, MinecraftInstance* instance, Horizon::LaunchContextPtr context, Net::Mode mode);
    ~HorizonNativeBuildStep() override;

    void executeTask() override;
    bool canAbort() const override { return true; }
    bool abort() override;

    //! The ids of the native mods turned on in the game folder `gameRoot` (horizon-native-mods/, horizon-mods.txt).
    static QStringList enabledNativeMods(const QString& gameRoot);

   private:
    //! Puts horizon-mixins in the build's home when it isn't there yet, then runs the build.
    void prepareMixins();
    void runBuild();
    void buildOutput();
    void buildFinished(int exitCode, QProcess::ExitStatus status);
    void fail(const QString& reason);
    void cleanup();
    QString program() const;
    bool haveInputs() const;

    MinecraftInstance* m_instance;
    Horizon::LaunchContextPtr m_context;
    Net::Mode m_mode;
    QProcess* m_process = nullptr;
    shared_qobject_ptr<NetJob> m_job;
    Task::Ptr m_extract;
    Task::Ptr m_official;
    QString m_downloadDir;
    QByteArray m_stdoutBuffer;
    QString m_lastError;
    QString m_built;
};
