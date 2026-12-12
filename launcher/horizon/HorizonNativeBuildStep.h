// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QProcess>
#include <QPointer>
#include <QJsonObject>
#include <QString>

#include "horizon/HorizonBuilds.h"
#include "launch/LaunchStep.h"
#include "net/Mode.h"
#include "tasks/Task.h"

class MinecraftInstance;
class NetJob;
class QMessageBox;

/*!
 * Builds the instance's native mods into the game, between preparing the resources and starting it.
 *
 * Native mods are Rust source compiled against the game: Horizon's own native build does it, shipped in each game
 * build as `horizon-native-build`. It needs the build's prebuilt game (<data>/horizon/sdk/<tag>) and source
 * (<data>/horizon/source/<tag>.tar.gz), downloaded here from the build's release the first time. The result is a
 * game build with the mods (under <data>/horizon/native), started instead of the plain build; with nothing new to
 * compile it is found again in seconds.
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
    void fetchRelease();
    void releaseFetched();
    void findSdkNightly(int page = 1);
    void offerSdkNightly(const QString& tag);
    void downloadsFinished();
    void unpackSdk();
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
    QByteArray* m_releaseJson = nullptr;  // owned by the download in m_job
    QString m_repo;
    QJsonObject m_bestNightly;
    QPointer<QMessageBox> m_offer;
    QString m_downloadDir;
    QString m_sdkStaging;
    QByteArray m_stdoutBuffer;
    QString m_lastError;
    QString m_built;
};
