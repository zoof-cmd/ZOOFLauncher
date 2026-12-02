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
#include <QTemporaryDir>
#include <QTest>

#include <horizon/HorizonModManifest.h>
#include <archive/ArchiveWriter.h>

using namespace Horizon;

class HorizonModManifestTest : public QObject {
    Q_OBJECT

private slots:
    void test_parse_oceansDelight();
    void test_parse_stringFormDependency();
    void test_parse_optionalTrueSideServer_notInRequiredClient();
    void test_parse_sideClient_inRequiredClient();
    void test_parse_incompatible_stringForm();
    void test_parse_incompatible_tableForm();
    void test_parse_noDependencies_emptyList();
    void test_parse_brokenToml_returnsNullopt();
    void test_parse_missingId_returnsNullopt();
    void test_readHorizonModManifest_fromZip();
    void test_readHorizonModManifest_noManifest_returnsNullopt();
};

void HorizonModManifestTest::test_parse_oceansDelight()
{
    const QByteArray toml = R"(
id = "oceansdelight"
name = "Ocean's Delight"
version = "1.0.2-horizon.3"
api = "0.2"
side = "both"
capabilities = ["registries"]

[dependencies]
farmersdelight = { version = "^0.5", reason = "Ocean's Delight's recipes, feast and loot run on Farmer's Delight." }
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->id, QString("oceansdelight"));
    QCOMPARE(manifest->name, QString("Ocean's Delight"));
    QCOMPARE(manifest->version, QString("1.0.2-horizon.3"));
    QCOMPARE(manifest->dependencies.size(), 1);

    const auto& dep = manifest->dependencies.first();
    QCOMPARE(dep.id, QString("farmersdelight"));
    QCOMPARE(dep.version, QString("^0.5"));
    QVERIFY(!dep.optional);
    QCOMPARE(dep.side, QString("both"));
    QCOMPARE(dep.reason, QString("Ocean's Delight's recipes, feast and loot run on Farmer's Delight."));

    auto required = manifest->requiredClientDependencyIds();
    QCOMPARE(required.size(), 1);
    QCOMPARE(required.first(), QString("farmersdelight"));
}

void HorizonModManifestTest::test_parse_stringFormDependency()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"

[dependencies]
base = "^1"
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->dependencies.size(), 1);

    const auto& dep = manifest->dependencies.first();
    QCOMPARE(dep.id, QString("base"));
    QCOMPARE(dep.version, QString("^1"));
    QVERIFY(!dep.optional);
    QCOMPARE(dep.side, QString("both"));
    QVERIFY(dep.reason.isEmpty());
    QVERIFY(dep.url.isEmpty());

    auto required = manifest->requiredClientDependencyIds();
    QCOMPARE(required.size(), 1);
    QCOMPARE(required.first(), QString("base"));
}

void HorizonModManifestTest::test_parse_optionalTrueSideServer_notInRequiredClient()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"

[dependencies]
serveronly = { version = "^2", optional = true, side = "server" }
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->dependencies.size(), 1);

    const auto& dep = manifest->dependencies.first();
    QCOMPARE(dep.id, QString("serveronly"));
    QVERIFY(dep.optional);
    QCOMPARE(dep.side, QString("server"));

    auto required = manifest->requiredClientDependencyIds();
    QVERIFY(required.isEmpty());
}

void HorizonModManifestTest::test_parse_sideClient_inRequiredClient()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"

[dependencies]
clientonly = { version = "^3", optional = false, side = "client" }
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->dependencies.size(), 1);

    const auto& dep = manifest->dependencies.first();
    QCOMPARE(dep.id, QString("clientonly"));
    QVERIFY(!dep.optional);
    QCOMPARE(dep.side, QString("client"));

    auto required = manifest->requiredClientDependencyIds();
    QCOMPARE(required.size(), 1);
    QCOMPARE(required.first(), QString("clientonly"));
}

void HorizonModManifestTest::test_parse_incompatible_stringForm()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"

[incompatible]
old_lib = "<2"
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->incompatible.size(), 1);

    const auto& conflict = manifest->incompatible.first();
    QCOMPARE(conflict.id, QString("old_lib"));
    QCOMPARE(conflict.version, QString("<2"));
    QVERIFY(conflict.reason.isEmpty());
}

void HorizonModManifestTest::test_parse_incompatible_tableForm()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"

[incompatible]
shaders = { version = "*", reason = "Flickers with the water shader", url = "https://example.org/w", side = "client" }
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->incompatible.size(), 1);

    const auto& conflict = manifest->incompatible.first();
    QCOMPARE(conflict.id, QString("shaders"));
    QCOMPARE(conflict.version, QString("*"));
    QCOMPARE(conflict.reason, QString("Flickers with the water shader"));
}

void HorizonModManifestTest::test_parse_noDependencies_emptyList()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(manifest.has_value());
    QVERIFY(manifest->dependencies.isEmpty());
    QVERIFY(manifest->incompatible.isEmpty());
    QVERIFY(manifest->requiredClientDependencyIds().isEmpty());
}

void HorizonModManifestTest::test_parse_brokenToml_returnsNullopt()
{
    const QByteArray toml = R"(
id = "testmod"
name = "Test Mod"
version = "1.0.0"

[dependencies
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(!manifest.has_value());
    QVERIFY(!error.isEmpty());
}

void HorizonModManifestTest::test_parse_missingId_returnsNullopt()
{
    const QByteArray toml = R"(
name = "Test Mod"
version = "1.0.0"
)";

    QString error;
    auto manifest = parseHorizonModManifest(toml, &error);

    QVERIFY(!manifest.has_value());
    QVERIFY(!error.isEmpty());
    QVERIFY(error.contains("id"));
}

void HorizonModManifestTest::test_readHorizonModManifest_fromZip()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString hmodPath = tempDir.filePath("test.hmod");
    const QByteArray tomlContent = R"(
id = "zipmod"
name = "Zip Mod"
version = "2.0.0"

[dependencies]
dep1 = "^1"
)";

    MMCZip::ArchiveWriter writer(hmodPath);
    QVERIFY(writer.open());
    QVERIFY(writer.addFile("horizon-mod.toml", tomlContent));
    QVERIFY(writer.close());

    QString error;
    auto manifest = readHorizonModManifest(hmodPath, &error);

    QVERIFY(manifest.has_value());
    QCOMPARE(manifest->id, QString("zipmod"));
    QCOMPARE(manifest->name, QString("Zip Mod"));
    QCOMPARE(manifest->version, QString("2.0.0"));
    QCOMPARE(manifest->dependencies.size(), 1);
    QCOMPARE(manifest->dependencies.first().id, QString("dep1"));
}

void HorizonModManifestTest::test_readHorizonModManifest_noManifest_returnsNullopt()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString hmodPath = tempDir.filePath("test.hmod");

    MMCZip::ArchiveWriter writer(hmodPath);
    QVERIFY(writer.open());
    QVERIFY(writer.addFile(QStringLiteral("other.txt"), QByteArrayLiteral("not the manifest")));
    QVERIFY(writer.close());

    QString error;
    auto manifest = readHorizonModManifest(hmodPath, &error);

    QVERIFY(!manifest.has_value());
    QVERIFY(!error.isEmpty());
    QVERIFY(error.contains("horizon-mod.toml"));
}

QTEST_GUILESS_MAIN(HorizonModManifestTest)

#include "HorizonModManifestTest.moc"