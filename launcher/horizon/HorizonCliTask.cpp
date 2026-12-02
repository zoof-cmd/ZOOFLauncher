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

#include "HorizonCliTask.h"
#include "LoggedProcess.h"

#include <QDebug>
#include <QProcessEnvironment>

HorizonCliTask::HorizonCliTask(QString program, QStringList arguments, QProcessEnvironment environment,
                               QString workingDirectory, QString description, QObject* parent)
    : Task(false)
    , m_program(std::move(program))
    , m_arguments(std::move(arguments))
    , m_environment(std::move(environment))
    , m_workingDirectory(std::move(workingDirectory))
    , m_description(std::move(description))
{
    setObjectName(QString("%1 (%2)").arg(m_program, m_description));
    if (parent) {
        setParent(parent);
    }
}

HorizonCliTask::~HorizonCliTask()
{
    if (m_process) {
        m_process->kill();
        // LoggedProcess has this task as parent; it will be auto-deleted.
    }
}

void HorizonCliTask::executeTask()
{
    m_process = new LoggedProcess(QStringConverter::System, this);

    m_wasAbortedByUser = false;
    m_lastErrorMessage.clear();

    // Connect log signals from LoggedProcess to task logging
    connect(m_process.data(), &LoggedProcess::log, this, [this](const QStringList& lines, MessageLevel level) {
        Q_UNUSED(level);
        for (const auto& line : lines) {
            logWarning(line);  // Uses Task::logWarning which emits warningLogged
            // Track error-level messages for failure reporting
            if (level == MessageLevel::Error || level == MessageLevel::Fatal) {
                if (m_lastErrorMessage.isEmpty()) {
                    m_lastErrorMessage = line;
                }
            }
        }
    });

    // Connect state changes from LoggedProcess
    connect(m_process.data(), &LoggedProcess::stateChanged, this, [this](LoggedProcess::State state) {
        QString statusText;
        switch (state) {
            case LoggedProcess::Starting:
                statusText = tr("Starting...");
                break;
            case LoggedProcess::Running:
                statusText = tr("Running...");
                break;
            case LoggedProcess::Finished:
                statusText = tr("Finished");
                break;
            case LoggedProcess::Crashed:
                statusText = tr("Crashed");
                break;
            case LoggedProcess::FailedToStart:
                statusText = tr("Failed to start");
                break;
            case LoggedProcess::Aborted:
                statusText = tr("Aborted by user");
                m_wasAbortedByUser = true;
                break;
            default:
                statusText = tr("Unknown state");
                break;
        }
        setStatus(statusText);

        // Handle task completion based on state
        if (state == LoggedProcess::Finished) {
            if (m_wasAbortedByUser) {
                emitAborted();
            } else if (m_process->exitCode() == 0) {
                emitSucceeded();
            } else if (!m_lastErrorMessage.isEmpty()) {
                emitFailed(m_lastErrorMessage);
            } else {
                emitFailed(tr("The process exited with code %1.").arg(m_process->exitCode()));
            }
        } else if (state == LoggedProcess::Aborted) {
            emitAborted();
        } else if (state == LoggedProcess::Crashed || state == LoggedProcess::FailedToStart) {
            if (!m_wasAbortedByUser) {
                if (!m_lastErrorMessage.isEmpty()) {
                    emitFailed(m_lastErrorMessage);
                } else {
                    // Provide a sensible default error message based on state
                    if (state == LoggedProcess::FailedToStart) {
                        emitFailed(tr("The process failed to start: %1").arg(m_process->errorString()));
                    } else {
                        emitFailed(tr("Process crashed."));
                    }
                }
            } else {
                // Task was aborted while in error state; signal aborted
                emitAborted();
            }
        }
    });

    // Setup and start the process (without shell)
    m_process->setProcessEnvironment(m_environment);
    m_process->setWorkingDirectory(m_workingDirectory);
    m_process->start(m_program, m_arguments);
}

bool HorizonCliTask::canAbort() const
{
    if (m_process) {
        // Can abort if process is starting or running
        return m_process->state() == LoggedProcess::Starting ||
               m_process->state() == LoggedProcess::Running;
    }
    return false;
}

bool HorizonCliTask::abort()
{
    if (!canAbort()) {
        return false;
    }
    m_wasAbortedByUser = true;
    m_process->kill();
    return true;
}
