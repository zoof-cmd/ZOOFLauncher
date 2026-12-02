// SPDX-FileCopyrightText: 2026 ElyHorizon contributors
//
// SPDX-License-Identifier: GPL-3.0-only

/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2026 ElyHorizon contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 *  This file incorporates work covered by the following copyright and
 *  permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the GNU General Public License for the specific language governing
 *      permissions and limitations under the License.
 */

#include <QByteArray>
#include <QCryptographicHash>
#include <QFile>
#include <QIODevice>
#include <QSysInfo>
#include <QTest>
#include <QTemporaryDir>

#include <horizon/HorizonRuntimeInstallTask.h>
#include <tasks/Task.h>

#include <string>

namespace {
//! The offline installer runs only on Linux x86_64; elsewhere it fails at once with a reason naming x86_64.
bool installerSupported()
{
#ifdef Q_OS_LINUX
    return QSysInfo::currentCpuArchitecture() == QStringLiteral("x86_64");
#else
    return false;
#endif
}
}  // namespace

class HorizonRuntimeInstallTaskTest : public QObject {
    Q_OBJECT

   private slots:
    void test_missingArchiveFailsWithReason();
    void test_wrongSha256Fails();
    void test_invalidSha256Fails();

   private:
    bool waitUntilFinished(HorizonRuntimeInstallTask& task);
};

bool HorizonRuntimeInstallTaskTest::waitUntilFinished(HorizonRuntimeInstallTask& task)
{
    // The task finishes through its QFutureWatcher -> finish() -> emit* chain; poll the task state.
    return QTest::qWaitFor([&task]() { return task.isFinished(); }, 10000);
}

void HorizonRuntimeInstallTaskTest::test_missingArchiveFailsWithReason()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString archivePath = tempDir.filePath(QStringLiteral("missing-horizon-offline.tar.gz"));
    HorizonRuntimeInstallTask task(archivePath, tempDir.path());
    task.start();
    QVERIFY(QTest::qWaitFor([&task]() { return task.isFinished(); }, 10000));
    QVERIFY(!task.wasSuccessful());
    QVERIFY(!task.failReason().isEmpty());

    // The Linux x86_64 architecture gate runs before any archive/checksum handling,
    // so the failure reason depends on the architecture of the host running the tests.
    if (installerSupported()) {
        QVERIFY(task.failReason().contains(QStringLiteral("does not exist or is not a file")));
    } else {
        QVERIFY(task.failReason().contains(QStringLiteral("x86_64")));
    }
}

void HorizonRuntimeInstallTaskTest::test_wrongSha256Fails()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString archivePath = tempDir.filePath(QStringLiteral("horizon-offline.tar.gz"));
    QFile file(archivePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray payload = "horizon runtime install task payload";
    QVERIFY(file.write(payload) == payload.size());
    file.close();

    const QByteArray digest = QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();
    std::string wrongHex = digest.toStdString();
    wrongHex[0] = (wrongHex[0] == '0') ? '1' : '0';
    const QString wrongSha256 = QString::fromLatin1(wrongHex.c_str());

    HorizonRuntimeInstallTask task(archivePath, tempDir.path());
    task.setExpectedSha256(wrongSha256);
    task.start();
    QVERIFY(QTest::qWaitFor([&task]() { return task.isFinished(); }, 10000));
    QVERIFY(!task.wasSuccessful());

    // Checksum verification is only reached on Linux x86_64 hosts; elsewhere the
    // architecture gate fails first with a reason that mentions the CPU architecture.
    if (installerSupported()) {
        QVERIFY(task.failReason().contains(QStringLiteral("SHA256 mismatch")));
    } else {
        QVERIFY(task.failReason().contains(QStringLiteral("x86_64")));
    }
}

void HorizonRuntimeInstallTaskTest::test_invalidSha256Fails()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString archivePath = tempDir.filePath(QStringLiteral("horizon-offline.tar.gz"));
    QFile file(archivePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    const QByteArray payload = "horizon runtime install task payload";
    QVERIFY(file.write(payload) == payload.size());
    file.close();

    HorizonRuntimeInstallTask task(archivePath, tempDir.path());
    task.setExpectedSha256(QStringLiteral("not-a-valid-sha256"));
    task.start();
    QVERIFY(QTest::qWaitFor([&task]() { return task.isFinished(); }, 10000));
    QVERIFY(!task.wasSuccessful());

    // The task does not validate the expected SHA-256 shape itself; a non-64-hex
    // string simply never matches the computed digest and fails with a mismatch.
    if (installerSupported()) {
        QVERIFY(task.failReason().contains(QStringLiteral("SHA256 mismatch")));
    } else {
        QVERIFY(task.failReason().contains(QStringLiteral("x86_64")));
    }
}

QTEST_GUILESS_MAIN(HorizonRuntimeInstallTaskTest)

#include "HorizonRuntimeInstallTaskTest.moc"
