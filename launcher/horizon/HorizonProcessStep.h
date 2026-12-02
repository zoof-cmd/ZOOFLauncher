// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include "LoggedProcess.h"
#include "launch/LaunchStep.h"

class HorizonProcessStep : public LaunchStep {
    Q_OBJECT

   public:
    HorizonProcessStep(LaunchTask* parent,
                       QString program,
                       QStringList arguments,
                       QProcessEnvironment environment,
                       QString workingDirectory,
                       QString description);

    void executeTask() override;
    bool abort() override;
    bool canAbort() const override { return true; }

   protected:
    //! For steps that work out what to run when they execute (before calling HorizonProcessStep::executeTask).
    void setCommand(QString program, QStringList arguments);
    void setEnvironment(const QProcessEnvironment& environment);
    //! Written to the process's stdin once it runs, which is then closed. Never logged.
    void setStdinPayload(QByteArray payload);

   private slots:
    void onStateChanged(LoggedProcess::State state);

   private:
    LoggedProcess m_process;
    QString m_program;
    QStringList m_arguments;
    QString m_description;
    QDateTime m_startTimeUtc;
    QByteArray m_stdinPayload;
    bool m_usesStdin = false;
};
