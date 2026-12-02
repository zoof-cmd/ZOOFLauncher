// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonModFiles.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>

namespace HorizonModFiles {
namespace {

QString settingsPath(const QString& gameRoot)
{
    return QDir(gameRoot).filePath("horizon-mods.txt");
}

QString keyFor(const QString& id)
{
    return QString("mod.%1:").arg(id);
}

}  // namespace

bool isValidId(const QString& id)
{
    static const QRegularExpression pattern("^[a-z0-9_]{1,64}$");
    return pattern.match(id).hasMatch();
}

bool isEnabled(const QString& gameRoot, const QString& id)
{
    if (!isValidId(id)) {
        return false;
    }
    QFile file(settingsPath(gameRoot));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    const auto key = keyFor(id).toUtf8();
    while (!file.atEnd()) {
        const auto line = file.readLine().trimmed();
        if (line.startsWith(key)) {
            return line.mid(key.size()).trimmed() == "true";
        }
    }
    return false;
}

bool setEnabled(const QString& gameRoot, const QString& id, bool enabled, QString* error)
{
    if (gameRoot.isEmpty() || !isValidId(id)) {
        if (error) {
            *error = QObject::tr("Invalid Horizon mod id or game folder.");
        }
        return false;
    }
    if (!QDir().mkpath(gameRoot)) {
        if (error) {
            *error = QObject::tr("Could not create the Horizon game folder.");
        }
        return false;
    }

    const auto path = settingsPath(gameRoot);
    QByteArrayList lines;
    QFile input(path);
    if (input.exists()) {
        if (!input.open(QIODevice::ReadOnly | QIODevice::Text)) {
            if (error) {
                *error = QObject::tr("Could not read %1: %2").arg(path, input.errorString());
            }
            return false;
        }
        while (!input.atEnd()) {
            lines.append(input.readLine());
        }
        // Windows can't replace a file that is still open, so QSaveFile::commit() below would fail.
        input.close();
    }

    const auto key = keyFor(id).toUtf8();
    const auto value = QByteArray("mod.") + id.toUtf8() + (enabled ? ":true\n" : ":false\n");
    bool found = false;
    for (auto& line : lines) {
        if (line.trimmed().startsWith(key)) {
            line = value;
            found = true;
        }
    }
    if (!found) {
        if (!lines.isEmpty() && !lines.constLast().endsWith('\n')) {
            lines.last().append('\n');
        }
        lines.append(value);
    }

    QSaveFile output(path);
    // Binary: Horizon writes this file with \n; Text mode would turn it into \r\n on Windows.
    if (!output.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = QObject::tr("Could not write %1: %2").arg(path, output.errorString());
        }
        return false;
    }
    for (const auto& line : lines) {
        if (output.write(line) != line.size()) {
            if (error) {
                *error = QObject::tr("Could not write %1: %2").arg(path, output.errorString());
            }
            return false;
        }
    }
    if (!output.commit()) {
        if (error) {
            *error = QObject::tr("Could not save %1: %2").arg(path, output.errorString());
        }
        return false;
    }
    return true;
}

}  // namespace HorizonModFiles
