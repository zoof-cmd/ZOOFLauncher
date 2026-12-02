// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QFuture>
#include <QFutureWatcher>
#include <QString>

#include <atomic>

#include "tasks/Task.h"

class HorizonRuntimeInstallTask : public Task {
    Q_OBJECT

   public:
    explicit HorizonRuntimeInstallTask(QString offlineArchivePath, QString backendRoot, QObject* parent = nullptr);
    ~HorizonRuntimeInstallTask() override;

    void setExpectedSha256(QString expectedSha256) { m_expectedSha256 = expectedSha256.trimmed(); }
    QString executablePath() const;

   public slots:
    bool abort() override;

   protected:
    void executeTask() override;

   private:
    struct WorkResult {
        bool success = false;
        bool cancelled = false;
        QString error;
    };

    WorkResult install();
    void finish();

   private:
    QString m_offlineArchivePath;
    QString m_backendRoot;
    QString m_expectedSha256;
    QString m_nightly;

    std::atomic_bool m_abortRequested{ false };
    QFuture<WorkResult> m_future;
    QFutureWatcher<WorkResult> m_watcher;
};
