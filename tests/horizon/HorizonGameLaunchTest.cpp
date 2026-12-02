// SPDX-FileCopyrightText: 2026 ElyHorizon contributors
//
// SPDX-License-Identifier: GPL-3.0-only

/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2026 ElyHorizon contributors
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
 *  along with this program; if not, see <https://www.gnu.org/licenses/>.
 */

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include <horizon/HorizonGameLaunch.h>

#ifdef Q_OS_UNIX
#include <unistd.h>
#include <sys/stat.h>
#endif

using namespace Horizon;

namespace {

bool writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}

bool makeExecutable(const QString& path)
{
    QFile file(path);
    if (!file.exists() && !writeFile(path, QByteArrayLiteral("#!/bin/sh\n")))
        return false;
    return file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
                               QFile::ReadGroup | QFile::ExeGroup |
                               QFile::ReadOther | QFile::ExeOther);
}

bool fileExists(const QString& path)
{
    return QFileInfo::exists(path);
}

QString readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(file.readAll());
}

bool dirExists(const QString& path)
{
    return QDir(path).exists();
}

bool inodesEqual(const QString& path1, const QString& path2)
{
#ifdef Q_OS_UNIX
    struct stat st1, st2;
    if (::stat(path1.toUtf8().constData(), &st1) != 0)
        return false;
    if (::stat(path2.toUtf8().constData(), &st2) != 0)
        return false;
    return st1.st_ino == st2.st_ino && st1.st_dev == st2.st_dev;
#else
    Q_UNUSED(path1);
    Q_UNUSED(path2);
    return false;
#endif
}

void createInstalledVersion(const QString& backendRoot, const QString& versionTag, bool withInstalled = true)
{
    const QString versionDir = QDir(backendRoot).filePath("versions/" + versionTag);
    QVERIFY(QDir().mkpath(versionDir));
    QVERIFY(makeExecutable(QDir(versionDir).filePath(clientExecutableName())));
    if (withInstalled)
        QVERIFY(writeFile(QDir(versionDir).filePath(".installed"), QByteArray()));
}

void createNightlyVersion(const QString& backendRoot, const QString& date, const QString& hex, bool withInstalled = true)
{
    createInstalledVersion(backendRoot, QStringLiteral("nightly-%1-%2").arg(date, hex), withInstalled);
}

void createNativeVersion(const QString& backendRoot, const QString& nativeTag, const QString& baseTag)
{
    const QString versionDir = QDir(backendRoot).filePath("versions/" + nativeTag);
    QVERIFY(QDir().mkpath(versionDir));
    QVERIFY(makeExecutable(QDir(versionDir).filePath(clientExecutableName())));
    QVERIFY(writeFile(QDir(versionDir).filePath(".installed"), QByteArray()));
    const QString nativeMods = QStringLiteral("{\"base\":\"%1\",\"horizon\":\"f1bb66f\"}").arg(baseTag);
    QVERIFY(writeFile(QDir(versionDir).filePath("native-mods.json"), nativeMods.toUtf8()));
}

void createResearchLock(const QString& versionDir, const QString& mcVersion)
{
    const QString lockJson = QStringLiteral("{\"minecraft\":{\"version\":\"%1\"}}").arg(mcVersion);
    QVERIFY(writeFile(QDir(versionDir).filePath("research-lock.json"), lockJson.toUtf8()));
}

void createResources(const QString& versionDir, const QString& mcVersion)
{
    const QString resourcesDir = QDir(versionDir).filePath(".local/horizon-client/" + mcVersion);
    QVERIFY(QDir().mkpath(resourcesDir));
    QVERIFY(writeFile(QDir(resourcesDir).filePath("dummy.txt"), QByteArray("resources")));
}

void createInstancesJson(const QString& backendRoot, const QJsonObject& instances)
{
    QJsonObject root;
    root["instances"] = instances;
    QJsonDocument doc(root);
    QVERIFY(writeFile(QDir(backendRoot).filePath("instances.json"), doc.toJson(QJsonDocument::Compact)));
}

void selectVersionInSettings(const QString& backendRoot, const QString& versionTag)
{
    const QJsonObject settings{ { QStringLiteral("selected"), versionTag } };
    QVERIFY(writeFile(QDir(backendRoot).filePath("settings.json"), QJsonDocument(settings).toJson(QJsonDocument::Compact)));
}

void setInstalledTime(const QString& backendRoot, const QString& versionTag, const QDateTime& time)
{
    QFile marker(QDir(backendRoot).filePath("versions/" + versionTag + "/.installed"));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    QVERIFY(marker.setFileTime(time, QFileDevice::FileModificationTime));
}

} // namespace

class HorizonGameLaunchTest : public QObject {
    Q_OBJECT

private slots:
    void test_planGameLaunch_nativeWithBase();
    void test_planGameLaunch_nightlyNoInstances();
    void test_planGameLaunch_developerSelectedInSettings();
    void test_planGameLaunch_newestInstalledFallback();
    void test_planGameLaunch_noResources_error();
    void test_planGameLaunch_noInstalled_error();
    void test_planGameLaunch_invalidTag_error();
    void test_mirrorVersion_basic();
    void test_mirrorVersion_skipLocalAndLastUsed();
    void test_mirrorVersion_unixHardLinks();
    void test_mirrorVersion_reuseMirror();
    void test_mirrorVersion_rebuildOnMtimeChange();
    void test_mirrorVersion_removesOldSiblings();
    void test_sessionJson_format();
};

void HorizonGameLaunchTest::test_planGameLaunch_nativeWithBase()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    // Create base nightly version with research-lock and resources
    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString baseDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    createResearchLock(baseDir, "26.3");
    createResources(baseDir, "26.3");

    // Create native version pointing to base
    createNativeVersion(backendRoot, "native-f1bb66f-55aedf3b4eed", "nightly-2026-11-22-f1bb66f");

    // Create instances.json pointing to native
    QJsonObject horizonInstance;
    horizonInstance["version"] = QStringLiteral("native-f1bb66f-55aedf3b4eed");
    QJsonObject instances;
    instances["horizon"] = horizonInstance;
    createInstancesJson(backendRoot, instances);

    const GameLaunchPlan plan = planGameLaunch(backendRoot);

    QVERIFY(plan.error.isEmpty());
    QCOMPARE(plan.versionTag, QStringLiteral("native-f1bb66f-55aedf3b4eed"));
    QCOMPARE(plan.versionDir, QDir(backendRoot).filePath("versions/native-f1bb66f-55aedf3b4eed"));
    QCOMPARE(plan.resources, QDir(baseDir).filePath(".local/horizon-client/26.3"));
}

void HorizonGameLaunchTest::test_planGameLaunch_nightlyNoInstances()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    // Create two nightly versions, older without .installed, newer with
    createNightlyVersion(backendRoot, "2026-11-20", "aaa1111", false); // no .installed
    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f", true);  // with .installed
    const QString newerDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    createResearchLock(newerDir, "26.4");
    createResources(newerDir, "26.4");

    // No instances.json

    const GameLaunchPlan plan = planGameLaunch(backendRoot);

    QVERIFY(plan.error.isEmpty());
    QCOMPARE(plan.versionTag, QStringLiteral("nightly-2026-11-22-f1bb66f"));
    QCOMPARE(plan.versionDir, newerDir);
    QCOMPARE(plan.resources, QDir(newerDir).filePath(".local/horizon-client/26.4"));
}

void HorizonGameLaunchTest::test_planGameLaunch_developerSelectedInSettings()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();
    const QString developerTag = QStringLiteral("developer-c14e64922b97ace0fccfa035c229f4525ad5764499f535bec0e9b4c3b3aef641");

    createInstalledVersion(backendRoot, developerTag);
    const QString developerDir = QDir(backendRoot).filePath("versions/" + developerTag);
    createResearchLock(developerDir, QStringLiteral("26.3"));
    createResources(developerDir, QStringLiteral("26.3"));
    selectVersionInSettings(backendRoot, developerTag);

    const GameLaunchPlan plan = planGameLaunch(backendRoot);
    QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
    QCOMPARE(plan.versionTag, developerTag);
    QCOMPARE(plan.versionDir, developerDir);
    QCOMPARE(plan.resources, QDir(developerDir).filePath(QStringLiteral(".local/horizon-client/26.3")));
}

void HorizonGameLaunchTest::test_planGameLaunch_newestInstalledFallback()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();
    const QString oldTag = QStringLiteral("nightly-2026-11-22-f1bb66f");
    const QString newTag = QStringLiteral("developer-c14e64922b97ace0fccfa035c229f4525ad5764499f535bec0e9b4c3b3aef641");

    createInstalledVersion(backendRoot, oldTag);
    createInstalledVersion(backendRoot, newTag);
    createInstalledVersion(backendRoot, QStringLiteral("developer-incomplete"), false);
    const QDateTime now = QDateTime::currentDateTime();
    setInstalledTime(backendRoot, oldTag, now.addSecs(-60));
    setInstalledTime(backendRoot, newTag, now);

    const QString newDir = QDir(backendRoot).filePath("versions/" + newTag);
    createResearchLock(newDir, QStringLiteral("26.3"));
    createResources(newDir, QStringLiteral("26.3"));

    const GameLaunchPlan plan = planGameLaunch(backendRoot);
    QVERIFY2(plan.error.isEmpty(), qPrintable(plan.error));
    QCOMPARE(plan.versionTag, newTag);
    QCOMPARE(plan.versionDir, newDir);
}

void HorizonGameLaunchTest::test_planGameLaunch_noResources_error()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    createResearchLock(versionDir, "26.3");
    // Do NOT create resources directory

    QJsonObject horizonInstance;
    horizonInstance["version"] = QStringLiteral("nightly-2026-11-22-f1bb66f");
    QJsonObject instances;
    instances["horizon"] = horizonInstance;
    createInstancesJson(backendRoot, instances);

    const GameLaunchPlan plan = planGameLaunch(backendRoot);

    QVERIFY(!plan.error.isEmpty());
    QVERIFY(plan.error.contains(QStringLiteral("Prepare")));
}

void HorizonGameLaunchTest::test_planGameLaunch_noInstalled_error()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f", false); // no .installed
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    createResearchLock(versionDir, "26.3");
    createResources(versionDir, "26.3");

    QJsonObject horizonInstance;
    horizonInstance["version"] = QStringLiteral("nightly-2026-11-22-f1bb66f");
    QJsonObject instances;
    instances["horizon"] = horizonInstance;
    createInstancesJson(backendRoot, instances);

    const GameLaunchPlan plan = planGameLaunch(backendRoot);

    QVERIFY(!plan.error.isEmpty());
    QVERIFY(plan.error.contains(QStringLiteral(".installed")));
}

void HorizonGameLaunchTest::test_planGameLaunch_invalidTag_error()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    // Create version with invalid tag containing "/"
    const QString invalidTag = QStringLiteral("nightly-2026-11-22-f1bb66f/subdir");
    const QString versionDir = QDir(backendRoot).filePath("versions/" + invalidTag);
    QVERIFY(QDir().mkpath(versionDir));
    QVERIFY(makeExecutable(QDir(versionDir).filePath(clientExecutableName())));
    QVERIFY(writeFile(QDir(versionDir).filePath(".installed"), QByteArray()));
    createResearchLock(versionDir, "26.3");
    createResources(versionDir, "26.3");

    QJsonObject horizonInstance;
    horizonInstance["version"] = invalidTag;
    QJsonObject instances;
    instances["horizon"] = horizonInstance;
    createInstancesJson(backendRoot, instances);

    const GameLaunchPlan plan = planGameLaunch(backendRoot);

    QVERIFY(!plan.error.isEmpty());
    QVERIFY(plan.error.contains(QStringLiteral("Invalid version tag")));

    // Also test "." and ".." tags
    QTemporaryDir tempDir2;
    QVERIFY(tempDir2.isValid());
    const QString backendRoot2 = tempDir2.path();

    const QString dotTag = QStringLiteral(".");
    QJsonObject horizonInstance2;
    horizonInstance2["version"] = dotTag;
    QJsonObject instances2;
    instances2["horizon"] = horizonInstance2;
    createInstancesJson(backendRoot2, instances2);

    const GameLaunchPlan plan2 = planGameLaunch(backendRoot2);
    QVERIFY(!plan2.error.isEmpty());
    QVERIFY(plan2.error.contains(QStringLiteral("Invalid version tag")));
}

void HorizonGameLaunchTest::test_mirrorVersion_basic()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    // Add some files and subdirectories
    QVERIFY(writeFile(QDir(versionDir).filePath("file1.txt"), QByteArray("content1")));
    QVERIFY(QDir().mkpath(QDir(versionDir).filePath("subdir")));
    QVERIFY(writeFile(QDir(versionDir).filePath("subdir/file2.txt"), QByteArray("content2")));

    const QString runDir = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f");

    QString error;
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // Check files exist in mirror
    QVERIFY(fileExists(QDir(runDir).filePath(clientExecutableName())));
    QVERIFY(fileExists(QDir(runDir).filePath("file1.txt")));
    QVERIFY(fileExists(QDir(runDir).filePath("subdir/file2.txt")));
    QCOMPARE(readFile(QDir(runDir).filePath("file1.txt")), QStringLiteral("content1"));
    QCOMPARE(readFile(QDir(runDir).filePath("subdir/file2.txt")), QStringLiteral("content2"));

    // Check .mirror-of exists
    QVERIFY(fileExists(QDir(runDir).filePath(".mirror-of")));
    const QString mirrorOfContent = readFile(QDir(runDir).filePath(".mirror-of"));
    QVERIFY(mirrorOfContent.contains(QDir(versionDir).absolutePath()));
}

void HorizonGameLaunchTest::test_mirrorVersion_skipLocalAndLastUsed()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    QVERIFY(QDir().mkpath(QDir(versionDir).filePath(".local/something")));
    QVERIFY(writeFile(QDir(versionDir).filePath(".local/something/file.txt"), QByteArray("local")));
    QVERIFY(writeFile(QDir(versionDir).filePath(".last-used"), QByteArray("timestamp")));

    const QString runDir = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f");

    QString error;
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // .local and .last-used should NOT be mirrored
    QVERIFY(!dirExists(QDir(runDir).filePath(".local")));
    QVERIFY(!fileExists(QDir(runDir).filePath(".last-used")));
}

void HorizonGameLaunchTest::test_mirrorVersion_unixHardLinks()
{
#ifdef Q_OS_UNIX
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    QVERIFY(writeFile(QDir(versionDir).filePath("testfile.txt"), QByteArray("hardlink test")));

    const QString runDir = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f");

    QString error;
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // On Unix, files should be hard-linked (same inode)
    const QString srcFile = QDir(versionDir).filePath("testfile.txt");
    const QString dstFile = QDir(runDir).filePath("testfile.txt");
    QVERIFY(inodesEqual(srcFile, dstFile));
#else
    QSKIP("Hard link test only runs on Unix");
#endif
}

void HorizonGameLaunchTest::test_mirrorVersion_reuseMirror()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    QVERIFY(writeFile(QDir(versionDir).filePath("marker.txt"), QByteArray("original")));

    const QString runDir = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f");

    // First call
    QString error;
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // Add a marker file in runDir after first mirror
    QVERIFY(writeFile(QDir(runDir).filePath("user-marker.txt"), QByteArray("user data")));

    // Second call should reuse mirror (not rebuild)
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // User marker should still exist (mirror was not rebuilt)
    QVERIFY(fileExists(QDir(runDir).filePath("user-marker.txt")));
    QCOMPARE(readFile(QDir(runDir).filePath("user-marker.txt")), QStringLiteral("user data"));
}

void HorizonGameLaunchTest::test_mirrorVersion_rebuildOnMtimeChange()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");
    QVERIFY(writeFile(QDir(versionDir).filePath("marker.txt"), QByteArray("original")));

    const QString runDir = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f");

    // First call
    QString error;
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // Add a marker file in runDir
    QVERIFY(writeFile(QDir(runDir).filePath("user-marker.txt"), QByteArray("user data")));

    // Change .installed mtime
    const QString installedMarker = QDir(versionDir).filePath(".installed");
    QFile installedFile(installedMarker);
    QVERIFY(installedFile.open(QIODevice::WriteOnly));
    const QDateTime newTime = QDateTime::currentDateTime().addSecs(10);
    QVERIFY(installedFile.setFileTime(newTime, QFileDevice::FileModificationTime));
    installedFile.close();

    // Third call should rebuild because mtime changed
    QVERIFY(mirrorVersion(versionDir, runDir, &error));
    QVERIFY(error.isEmpty());

    // User marker should be gone (mirror was rebuilt)
    QVERIFY(!fileExists(QDir(runDir).filePath("user-marker.txt")));
}

void HorizonGameLaunchTest::test_mirrorVersion_removesOldSiblings()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString backendRoot = tempDir.path();

    createNightlyVersion(backendRoot, "2026-11-22", "f1bb66f");
    const QString versionDir = QDir(backendRoot).filePath("versions/nightly-2026-11-22-f1bb66f");

    const QString runDir1 = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f-1");
    const QString runDir2 = QDir(backendRoot).filePath("run/nightly-2026-11-22-f1bb66f-2");

    // Create first mirror
    QString error;
    QVERIFY(mirrorVersion(versionDir, runDir1, &error));
    QVERIFY(error.isEmpty());
    QVERIFY(dirExists(runDir1));

    // Create second mirror (should remove first)
    QVERIFY(mirrorVersion(versionDir, runDir2, &error));
    QVERIFY(error.isEmpty());
    QVERIFY(dirExists(runDir2));
    QVERIFY(!dirExists(runDir1)); // Old sibling removed
}

void HorizonGameLaunchTest::test_sessionJson_format()
{
    const QString name = QStringLiteral("TestUser");
    const QString uuid = QStringLiteral("123E4567-E89B-12D3-A456-426614174000"); // With dashes and uppercase
    const QString accessToken = QStringLiteral("access_token_123");

    const QByteArray json = sessionJson(name, uuid, accessToken);

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    QVERIFY(parseError.error == QJsonParseError::NoError);
    QVERIFY(doc.isObject());

    const QJsonObject obj = doc.object();
    QCOMPARE(obj["name"].toString(), name);
    QCOMPARE(obj["uuid"].toString(), QStringLiteral("123e4567e89b12d3a456426614174000")); // No dashes, lowercase
    QCOMPARE(obj["access_token"].toString(), accessToken);
    QCOMPARE(obj["user_type"].toString(), QStringLiteral("msa"));
}

QTEST_GUILESS_MAIN(HorizonGameLaunchTest)

#include "HorizonGameLaunchTest.moc"
