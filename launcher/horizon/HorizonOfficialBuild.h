// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "HorizonBuilds.h"
#include "net/Mode.h"
#include "tasks/Task.h"
#include <QLockFile>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QPointer>

namespace Horizon {
// Private installation of Horizon's signed CLI. Only its native-build subcommand is used.
class OfficialBuild : public Task {
    Q_OBJECT
   public:
    OfficialBuild(LaunchContextPtr context, QString game, QString cache, QUrl list, QNetworkAccessManager* network, Net::Mode mode,
                  bool consent);
    bool canAbort() const override { return true; }
    bool abort() override;
    void executeTask() override;

   signals:
    void output(QString line);

   private:
    void fetch(const QUrl& url, qint64 limit, std::function<void(QByteArray)> next,
               std::function<void(QString)> onError = {});
    void bootstrap(QByteArray envelope);
    void prepare();
    void compile();
    void drain();
    void finish(int code, QProcess::ExitStatus status);
    void fail(QString reason);
    void report(const QString& line);
    QString checkResult(const QString& version) const;
    LaunchContextPtr m_context;
    QString m_game, m_root, m_tool, m_revision, m_key, m_error;
    QStringList m_ids;
    QUrl m_url;
    QNetworkAccessManager* m_network;
    Net::Mode m_mode;
    bool m_consent;
    QLockFile m_lock;
    QPointer<QNetworkReply> m_reply;
    QProcess m_process;
    QByteArray m_buffer;
};
}
