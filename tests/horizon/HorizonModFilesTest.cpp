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
#include <QDir>
#include <QFile>
#include <QIODevice>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QTemporaryDir>
#include <QTest>

#include <horizon/HorizonModFiles.h>

using namespace HorizonModFiles;

namespace {
QByteArray readFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

bool writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}
}  // namespace

class HorizonModFilesTest : public QObject {
    Q_OBJECT

   private slots:
    void test_isValidId_valid();
    void test_isValidId_invalid();
    void test_isEnabled_noFile();
    void test_setEnabled_createsFile();
    void test_setEnabled_toggles();
    void test_setEnabled_preservesOtherStrings();
    void test_setEnabled_idPrefixNotConfused();
    void test_setEnabled_invalidId();
    void test_fileWithoutTrailingNewline();
};



void HorizonModFilesTest::test_isValidId_valid()
{
    QCOMPARE(isValidId(QString("a_b1")), true);
    // 64-char ID consisting of lowercase letters and digits - 64 'a's is valid since [a-z0-9]{1,64}
    QCOMPARE(isValidId(QString(64, 'a')), true);
}

void HorizonModFilesTest::test_isValidId_invalid()
{
    QCOMPARE(isValidId(QString()), false);
    // 65 chars - too long
    QCOMPARE(isValidId(QString(65, 'a')), false);
    QCOMPARE(isValidId(QString("A")), false);
    QCOMPARE(isValidId(QString("a-b")), false);
    QCOMPARE(isValidId(QString("../x")), false);
}

void HorizonModFilesTest::test_isEnabled_noFile()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    // "someid" is valid but file doesn't exist → false
    QVERIFY(!isEnabled(tempDir.path(), QString("someid")));
}

void HorizonModFilesTest::test_setEnabled_createsFile()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    QVERIFY(setEnabled(tempDir.path(), QString("testmod"), true));
    QVERIFY(isEnabled(tempDir.path(), QString("testmod")));
}

void HorizonModFilesTest::test_setEnabled_toggles()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString path = tempDir.filePath("horizon-mods.txt");

    QVERIFY(setEnabled(tempDir.path(), QString("togglemod"), true));
    QCOMPARE(readFile(path), QByteArray("mod.togglemod:true\n"));
    QVERIFY(isEnabled(tempDir.path(), QString("togglemod")));

    QVERIFY(setEnabled(tempDir.path(), QString("togglemod"), false));
    QCOMPARE(readFile(path), QByteArray("mod.togglemod:false\n"));
    QVERIFY(!isEnabled(tempDir.path(), QString("togglemod")));
}

void HorizonModFilesTest::test_setEnabled_preservesOtherStrings()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString path = tempDir.filePath("horizon-mods.txt");
    QVERIFY(writeFile(path, "other.setting: 1\nmod.other:true\n"));

    QVERIFY(setEnabled(tempDir.path(), QString("newmod"), true));
    QCOMPARE(readFile(path), QByteArray("other.setting: 1\nmod.other:true\nmod.newmod:true\n"));
    QVERIFY(isEnabled(tempDir.path(), QString("other")));
}

void HorizonModFilesTest::test_setEnabled_idPrefixNotConfused()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    // Set "ab" enabled first
    QVERIFY(setEnabled(tempDir.path(), QString("ab"), true));
    QVERIFY(isEnabled(tempDir.path(), QString("ab")));
    // "abc" should not be enabled yet
    QVERIFY(!isEnabled(tempDir.path(), QString("abc")));

    // Now set "abc" enabled
    QVERIFY(setEnabled(tempDir.path(), QString("abc"), true));
    // "abc" should now be enabled
    QVERIFY(isEnabled(tempDir.path(), QString("abc")));
    // "ab" should still be enabled (independent prefix)
    QVERIFY(isEnabled(tempDir.path(), QString("ab")));
}

void HorizonModFilesTest::test_setEnabled_invalidId()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    QString error;
    // "A" is invalid (uppercase letter, not in [a-z0-9_])
    QVERIFY(!setEnabled(tempDir.path(), QString("A"), true, &error));
    QVERIFY(!error.isEmpty());

    // Also verify isValidId rejects it
    QVERIFY(!isValidId(QString("A")));
}

void HorizonModFilesTest::test_fileWithoutTrailingNewline()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString path = tempDir.filePath("horizon-mods.txt");
    QVERIFY(writeFile(path, "mod.existing:true"));

    QVERIFY(setEnabled(tempDir.path(), QString("newmod"), true));
    QCOMPARE(readFile(path), QByteArray("mod.existing:true\nmod.newmod:true\n"));
}

QTEST_GUILESS_MAIN(HorizonModFilesTest)

#include "HorizonModFilesTest.moc"
