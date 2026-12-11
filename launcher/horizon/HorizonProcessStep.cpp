// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonProcessStep.h"
#include "launch/LaunchTask.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <utility>

namespace {

constexpr qint64 kHorizonLogTailBytes = 64 * 1024;
constexpr qsizetype kHorizonLogTailLines = 20;

//! Finds the stderr.log Horizon wrote for this run (in $HORIZON_LAUNCHER_HOME/run-records/<id>/), returns its last
//! lines in tailLinesOut and the last line that names why the run stopped ("refused" or "error:"), without "Horizon: ".
QString findLatestHorizonError(const QProcessEnvironment& environment,
                               const QDateTime& startTime,
                               QString& stderrPathOut,
                               QStringList& tailLinesOut)
{
    stderrPathOut.clear();
    tailLinesOut.clear();

    const QString homeDir = environment.value(QStringLiteral("HORIZON_LAUNCHER_HOME"));
    if (homeDir.isEmpty()) {
        return {};
    }
    const QDir runRecordsDir(QDir(homeDir).filePath(QStringLiteral("run-records")));
    if (!runRecordsDir.exists()) {
        return {};
    }

    // Newest stderr.log among the immediate subfolders, written during this run.
    QDateTime newest;
    for (const auto& subDir : runRecordsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QFileInfo stderrInfo(QDir(subDir.absoluteFilePath()).filePath(QStringLiteral("stderr.log")));
        if (!stderrInfo.isFile()) {
            continue;
        }
        const QDateTime modified = stderrInfo.lastModified().toUTC();
        if (modified < startTime || (newest.isValid() && modified <= newest)) {
            continue;
        }
        newest = modified;
        stderrPathOut = stderrInfo.absoluteFilePath();
    }
    if (stderrPathOut.isEmpty()) {
        return {};
    }

    QFile file(stderrPathOut);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    if (file.size() > kHorizonLogTailBytes) {
        file.seek(file.size() - kHorizonLogTailBytes);
    }
    const QString text = QString::fromUtf8(file.readAll());

    QStringList lines;
    for (const auto& rawLine : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const QString line = rawLine.trimmed();
        if (!line.isEmpty()) {
            lines.append(line);
        }
    }
    if (lines.size() > kHorizonLogTailLines) {
        lines = lines.mid(lines.size() - kHorizonLogTailLines);
    }
    tailLinesOut = lines;

    for (auto it = lines.crbegin(); it != lines.crend(); ++it) {
        if (!it->contains(QStringLiteral("refused"), Qt::CaseInsensitive) && !it->contains(QStringLiteral("error:"), Qt::CaseInsensitive)) {
            continue;
        }
        QString cause = *it;
        const QString prefix = QStringLiteral("Horizon: ");
        const auto prefixPos = cause.indexOf(prefix);
        if (prefixPos >= 0) {
            cause = cause.mid(prefixPos + prefix.size());
        }
        return cause.trimmed();
    }
    return {};
}

}  // namespace

HorizonProcessStep::HorizonProcessStep(LaunchTask* parent,
                                       QString program,
                                       QStringList arguments,
                                       QProcessEnvironment environment,
                                       QString workingDirectory,
                                       QString description)
    : LaunchStep(parent), m_program(std::move(program)), m_arguments(std::move(arguments)), m_description(std::move(description))
{
    m_process.setProcessEnvironment(environment);
    m_process.setWorkingDirectory(workingDirectory);
    connect(&m_process, &LoggedProcess::log, this, &HorizonProcessStep::logLines);
    connect(&m_process, &LoggedProcess::stateChanged, this, &HorizonProcessStep::onStateChanged);
}

void HorizonProcessStep::setCommand(QString program, QStringList arguments)
{
    m_program = std::move(program);
    m_arguments = std::move(arguments);
}

void HorizonProcessStep::setEnvironment(const QProcessEnvironment& environment)
{
    m_process.setProcessEnvironment(environment);
}

void HorizonProcessStep::setStdinPayload(QByteArray payload)
{
    m_stdinPayload = std::move(payload);
    m_usesStdin = true;
}

void HorizonProcessStep::executeTask()
{
    if (m_program.isEmpty()) {
        emitFailed(tr("The Horizon program to run was not found. Launch the instance again to reinstall its Horizon build."));
        return;
    }
    emit logLine(tr("Running %1: %2").arg(m_description, m_program), MessageLevel::Launcher);
    m_startTimeUtc = QDateTime::currentDateTimeUtc().addSecs(-2);
    // Without a payload stdin is closed at once, so nothing waits on it.
    m_process.start(m_program, m_arguments);
    if (!m_usesStdin) {
        m_process.closeWriteChannel();
    }
}

void HorizonProcessStep::onStateChanged(LoggedProcess::State state)
{
    switch (state) {
        case LoggedProcess::Finished:
            if (m_process.exitCode() == 0) {
                emitSucceeded();
            } else {
                const auto error = tr("%1 exited with code %2.").arg(m_description).arg(m_process.exitCode());
                emit logLine(error, MessageLevel::Fatal);
                QString stderrPath;
                QStringList tailLines;
                const QString cause = findLatestHorizonError(m_process.processEnvironment(), m_startTimeUtc, stderrPath, tailLines);
                if (!stderrPath.isEmpty()) {
                    emit logLine(tr("Horizon log (%1):").arg(stderrPath), MessageLevel::Launcher);
                    emit logLines(tailLines, MessageLevel::Error);
                }
                QString reason = error;
                if (!cause.isEmpty()) {
                    reason = tr("%1: %2").arg(error.chopped(1), cause);
                }
                emitFailed(reason);
            }
            return;
        case LoggedProcess::FailedToStart: {
            const auto error = tr("Could not start %1: %2").arg(m_description, m_process.errorString());
            emit logLine(error, MessageLevel::Fatal);
            emitFailed(error);
            return;
        }
        case LoggedProcess::Crashed: {
            const auto error = tr("%1 crashed.").arg(m_description);
            emit logLine(error, MessageLevel::Fatal);
            QString stderrPath;
            QStringList tailLines;
            const QString cause = findLatestHorizonError(m_process.processEnvironment(), m_startTimeUtc, stderrPath, tailLines);
            if (!stderrPath.isEmpty()) {
                emit logLine(tr("Horizon log (%1):").arg(stderrPath), MessageLevel::Launcher);
                emit logLines(tailLines, MessageLevel::Error);
            }
            QString reason = error;
            if (!cause.isEmpty()) {
                reason = tr("%1: %2").arg(error.chopped(1), cause);
            }
            emitFailed(reason);
            return;
        }
        case LoggedProcess::Aborted:
            emitFailed(tr("%1 was stopped by the user.").arg(m_description));
            return;
        case LoggedProcess::Running:
            m_parent->setDetails(tr("Процесс Horizon запущен"));
            if (m_usesStdin) {
                m_process.write(m_stdinPayload);
                m_process.closeWriteChannel();
                // The payload may hold a token: keep no copy once it is written.
                m_stdinPayload.fill('\0');
                m_stdinPayload.clear();
                m_usesStdin = false;
            }
            return;
        case LoggedProcess::NotRunning:
        case LoggedProcess::Starting:
            return;
    }
}

bool HorizonProcessStep::abort()
{
    const auto state = m_process.state();
    if (state == LoggedProcess::Running || state == LoggedProcess::Starting) {
        m_process.kill();
    }
    return true;
}
