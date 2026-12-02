// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022,2023 flowln <flowlnlnln@gmail.com>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "tasks/Task.h"
#include "LoggedProcess.h"
#include <QString>
#include <QStringList>
#include <QProcessEnvironment>

/*!
 * \brief Task for asynchronous launching of a program via LoggedProcess.
 *
 * Launches a program with given arguments and environment, captures stdout/stderr,
 * and emits succeeded/failed based on exit code. Supports user abort.
 */
class HorizonCliTask : public Task {
    Q_OBJECT
   public:
    /*!
     * \brief Constructs a new HorizonCliTask.
     * \param program The program to execute.
     * \param arguments Command-line arguments for the program.
     * \param environment Process environment to use.
     * \param workingDirectory Working directory for the process.
     * \param description Human-readable description of the task.
     * \param parent Parent QObject.
     */
    HorizonCliTask(QString program, QStringList arguments, QProcessEnvironment environment,
                   QString workingDirectory, QString description, QObject* parent = nullptr);
    ~HorizonCliTask() override;

    /*!
     * \brief Subclass must implement this method. This method is called to start running the task.
     * The task is not finished when this method returns; the subclass must manually
     * call emitSucceeded() or emitFailed() instead.
     */
    void executeTask() override;

    /*!
     * \brief Returns whether the task can be aborted by the user.
     * Returns true if the process is running or starting.
     */
    bool canAbort() const override;

    /*!
     * \brief Aborts the running process.
     * kills the underlying LoggedProcess and signals the task as aborted.
     */
    bool abort() override;

   signals:
    // Inherited signals from Task: started(), progressed(), finished(), succeeded(),
    // aborted(), failed(QString), status(QString), details(QString), warningLogged(const QString&),
    // stepProgress(TaskStepProgress const&), abortStatusChanged(bool)

   private:
    QString m_program;
    QStringList m_arguments;
    QProcessEnvironment m_environment;
    QString m_workingDirectory;
    QString m_description;
    QPointer<LoggedProcess> m_process;
    QString m_lastErrorMessage;
    bool m_wasAbortedByUser = false;
};
