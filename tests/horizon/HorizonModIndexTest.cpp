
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
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QTest>

#include <horizon/HorizonModIndex.h>

using namespace Horizon;

class HorizonModIndexTest : public QObject {
    Q_OBJECT

   private slots:
    void test_loadValidIndex();
    void test_loadIndexOverLimit();
    void test_search();
    void test_filter();
    void test_installRoutes();
    void test_downloadUrl();
    void test_skipsInvalidMods();

   private:
    bool loadFixture(HorizonModIndex* index, QString* error = nullptr);
    QJsonObject makeMod(const QString& id, const QString& kind, const QString& file, const QString& sha256);
};

bool HorizonModIndexTest::loadFixture(HorizonModIndex* index, QString* error)
{
    const QString source = QFINDTESTDATA("testdata/horizon_mod_index.json");
    QFile file(source);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr) {
            *error = QString("HorizonModIndexTest: cannot open fixture %1").arg(file.fileName());
        }
        return false;
    }
    QByteArray data = file.readAll();
    file.close();
    return index->load(data, error);
}

QJsonObject HorizonModIndexTest::makeMod(const QString& id, const QString& kind, const QString& file, const QString& sha256)
{
    QJsonObject entry;
    entry.insert("id", id);
    entry.insert("name", QString("Mod %1").arg(id));
    entry.insert("kind", kind);
    entry.insert("summary", QString("A mod named %1.").arg(id));
    QJsonArray authors;
    authors.append(QJsonValue(QString("Someone")));
    entry.insert("authors", QJsonValue(authors));
    QJsonArray categories;
    categories.append(QJsonValue(QString("utility")));
    entry.insert("categories", QJsonValue(categories));
    QJsonArray tags;
    tags.append(QJsonValue(QString("port")));
    entry.insert("tags", QJsonValue(tags));
    entry.insert("license", QString("MIT"));
    entry.insert("version", QString("1.0.0"));
    entry.insert("published", QString("2026-12-01"));
    entry.insert("game", QString("26.3"));
    entry.insert("file", file);
    entry.insert("sha256", sha256);
    entry.insert("runtime", QString("wasm"));
    entry.insert("uses_mixins", false);
    entry.insert("requires_sdk", false);
    entry.insert("size", 123);
    entry.insert("status", QString("cached"));
    return entry;
}

void HorizonModIndexTest::test_loadValidIndex()
{
    HorizonModIndex index;
    QString error;
    QVERIFY(loadFixture(&index, &error));
    QVERIFY(error.isEmpty());

    const HorizonModIndexData& indexData = index.data();
    QCOMPARE(indexData.generatedAt, QString("2026-12-01 09:00 UTC"));
    QCOMPARE(indexData.sourceCommit, QString("ce9a4076"));
    QCOMPARE(indexData.mirrorBase, QString("https://horizon-mirror.nikitagrimm.de/mods"));
    QVERIFY(indexData.hasCount());
    QCOMPARE(indexData.count, 5);
    QCOMPARE(indexData.mods.size(), 5);
    QVERIFY(indexData.skipped.isEmpty());

    const HorizonMod& skins = indexData.mods.at(0);
    QCOMPARE(skins.id, QString("skins_3d"));
    QCOMPARE(static_cast<int>(skins.kind), static_cast<int>(HorizonModKind::NativeMod));
    QCOMPARE(static_cast<int>(skins.runtime), static_cast<int>(HorizonModRuntime::Native));
    QCOMPARE(skins.size, 16512);
    QCOMPARE(skins.usesMixins, true);
    QCOMPARE(skins.requiresSdk, true);
    QCOMPARE(skins.authors.size(), 1);
    QCOMPARE(skins.authors.first(), QString("_idom_"));
    QCOMPARE(skins.status, QString("cached"));

    const HorizonMod& clumps = indexData.mods.at(1);
    QCOMPARE(static_cast<int>(clumps.kind), static_cast<int>(HorizonModKind::Mod));
    QCOMPARE(static_cast<int>(clumps.runtime), static_cast<int>(HorizonModRuntime::Wasm));
    QCOMPARE(clumps.game, QString("26.3"));
}

void HorizonModIndexTest::test_loadIndexOverLimit()
{
    QByteArray data;
    data.resize(16 * 1024 * 1024 + 1024);

    HorizonModIndex index;
    QString error;
    QVERIFY(!index.load(data, &error));
    QVERIFY(!error.isEmpty());
}

void HorizonModIndexTest::test_search()
{
    HorizonModIndex index;
    QString error;
    QVERIFY(loadFixture(&index, &error));
    QVERIFY(error.isEmpty());

    QList<HorizonMod> byName = index.search(QString("3D Skins"));
    QCOMPARE(byName.size(), 1);
    QCOMPARE(byName.first().id, QString("skins_3d"));

    QList<HorizonMod> byAuthor = index.search(QString("idom"));
    QCOMPARE(byAuthor.size(), 1);
    QCOMPARE(byAuthor.first().id, QString("skins_3d"));

    QList<HorizonMod> byTag = index.search(QString("quests"));
    QCOMPARE(byTag.size(), 1);
    QCOMPARE(byTag.first().id, QString("founders_journal"));

    QList<HorizonMod> byCategory = index.search(QString("shadows"));
    QCOMPARE(byCategory.size(), 1);
    QCOMPARE(byCategory.first().id, QString("daybreak"));

    QList<HorizonMod> bySummary = index.search(QString("bee"));
    QCOMPARE(bySummary.size(), 1);
    QCOMPARE(bySummary.first().id, QString("abelha_skull"));

    QList<HorizonMod> byId = index.search(QString("daybreak"));
    QCOMPARE(byId.size(), 1);

    QList<HorizonMod> nothing = index.search(QString("no-such-mod"));
    QVERIFY(nothing.isEmpty());
}

void HorizonModIndexTest::test_filter()
{
    HorizonModIndex index;
    QString error;
    QVERIFY(loadFixture(&index, &error));
    QVERIFY(error.isEmpty());

    QCOMPARE(index.filter(HorizonModKind::NativeMod).size(), 1);
    QCOMPARE(index.filter(HorizonModKind::Mod).size(), 1);
    QCOMPARE(index.filter(HorizonModKind::ResourcePack).size(), 1);
    QCOMPARE(index.filter(HorizonModKind::Shader).size(), 1);
    QCOMPARE(index.filter(HorizonModKind::DataPack).size(), 1);
    QCOMPARE(index.filter(HorizonModKind::ShaderPack).size(), 0);
    QCOMPARE(index.filter(HorizonModKind::Unknown).size(), 0);
}

void HorizonModIndexTest::test_installRoutes()
{
    HorizonModIndex index;
    QString error;
    QVERIFY(loadFixture(&index, &error));
    QVERIFY(error.isEmpty());

    const HorizonModIndexData& indexData = index.data();

    const HorizonMod& skins = indexData.mods.at(0);
    HorizonModInstallRoute skinsRoute = index.installRoute(skins);
    QVERIFY(skinsRoute.installable);
    QCOMPARE(skinsRoute.target, QString("horizon-native-mods/skins_3d.hmod"));

    const HorizonMod& clumps = indexData.mods.at(1);
    HorizonModInstallRoute clumpsRoute = index.installRoute(clumps);
    QVERIFY(clumpsRoute.installable);
    QCOMPARE(clumpsRoute.target, QString("horizon-mods/clumps.hmod"));

    const HorizonMod& abelha = indexData.mods.at(2);
    HorizonModInstallRoute abelhaRoute = index.installRoute(abelha);
    QVERIFY(abelhaRoute.installable);
    QCOMPARE(abelhaRoute.target, QString("resourcepacks/abelha_skull-1.0.0-fix.zip"));

    const HorizonMod& daybreak = indexData.mods.at(3);
    HorizonModInstallRoute daybreakRoute = index.installRoute(daybreak);
    QVERIFY(daybreakRoute.installable);
    QCOMPARE(daybreakRoute.target, QString("shaderpacks/daybreak-0.4.1.hshader"));

    const HorizonMod& quests = indexData.mods.at(4);
    HorizonModInstallRoute questsRoute = index.installRoute(quests);
    QVERIFY(!questsRoute.installable);
    QCOMPARE(questsRoute.status, QString("RequiresWorld"));
}

void HorizonModIndexTest::test_downloadUrl()
{
    HorizonModIndex index;
    QString error;
    QVERIFY(loadFixture(&index, &error));
    QVERIFY(error.isEmpty());

    const HorizonModIndexData& indexData = index.data();
    const HorizonMod& skins = indexData.mods.at(0);
    QCOMPARE(index.downloadUrl(skins), QString("https://horizon-mirror.nikitagrimm.de/mods/files/skins_3d-2.0.1.hmod"));
}

void HorizonModIndexTest::test_skipsInvalidMods()
{
    QJsonArray mods;
    mods.append(QJsonValue(makeMod(QString("bad_kind_mod"), QString("warp-drive"), QString("bad_kind_mod-1.0.0.hmod"), QString("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"))));
    mods.append(QJsonValue(makeMod(QString("bad_hash_mod"), QString("mod"), QString("bad_hash_mod.hmod"), QString("A0248C381A0E5F803AA5F4E85152ED8813A7E049699B066506A569E93DB1B695"))));
    mods.append(QJsonValue(makeMod(QString("evil_mod"), QString("resourcepack"), QString("../evil_mod-1.0.0.zip"), QString("e869b78fc0bfd0dec0b17bad5c228b9034a48c19b0abf15de68b2580702205b5"))));

    QJsonObject root;
    root.insert("generated_at", QString("2026-12-01 09:00 UTC"));
    root.insert("source_commit", QString("ce9a4076"));
    root.insert("mirror_base", QString("https://horizon-mirror.nikitagrimm.de/mods"));
    root.insert("mods", QJsonValue(mods));

    QByteArray data = QJsonDocument(root).toJson();

    HorizonModIndex index;
    QString error;
    QVERIFY(index.load(data, &error));
    QVERIFY(error.isEmpty());
    QCOMPARE(index.data().mods.size(), 0);
    QCOMPARE(index.data().skipped.size(), 3);
    QVERIFY(index.data().skipped.at(0).reason.contains(QString("kind"), Qt::CaseInsensitive));
    QVERIFY(index.data().skipped.at(1).reason.contains(QString("sha256"), Qt::CaseInsensitive));
    QVERIFY(index.data().skipped.at(2).reason.contains(QString("file"), Qt::CaseInsensitive));
}

QTEST_GUILESS_MAIN(HorizonModIndexTest)

#include "HorizonModIndexTest.moc"
