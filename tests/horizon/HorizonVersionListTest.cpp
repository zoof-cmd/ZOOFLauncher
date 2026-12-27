// SPDX-License-Identifier: GPL-3.0-only

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include "BaseVersionList.h"
#include <horizon/HorizonBuilds.h>
#include <horizon/HorizonComponent.h>
#include <horizon/HorizonVersionList.h>

class HorizonVersionListTest : public QObject {
    Q_OBJECT

private slots:
    void test_versionList_without_releases_has_automatic();
    void test_versionList_lists_releases_after_automatic();
    void test_staleBuilds_keeps_newest_and_pinned();
    void test_pathSize_counts_files_in_folders();
};

void HorizonVersionListTest::test_versionList_without_releases_has_automatic() {
    HorizonVersionList list(nullptr);
    QCOMPARE(Horizon::minecraftVersion(), QStringLiteral("26.4.1"));

    QCOMPARE(list.count(), 1);
    QCOMPARE(list.at(0)->descriptor(), Horizon::autoBuild());
    QCOMPARE(list.data(list.index(0), BaseVersionList::VersionIdRole).toString(), Horizon::autoBuild());
    QCOMPARE(list.data(list.index(0), BaseVersionList::RecommendedRole).toBool(), true);
    QCOMPARE(list.data(list.index(0), BaseVersionList::ParentVersionRole).toString(), Horizon::minecraftVersion());
}

void HorizonVersionListTest::test_versionList_lists_releases_after_automatic() {
    QList<Horizon::Release> releases;
    Horizon::Release current;
    current.tag = "v0.2.99";
    current.minecraft = "26.4.1";
    current.verified = true;
    releases.append(current);
    current.tag = "nightly-2026-11-27";
    current.verified = false;
    releases.append(current);

    HorizonVersionList list(nullptr);
    list.setReleases(releases);

    QCOMPARE(list.count(), 3);

    // Row 0 is "Automatic", the releases keep the order they were given in.
    QCOMPARE(list.at(0)->descriptor(), Horizon::autoBuild());
    QCOMPARE(list.at(1)->descriptor(), QStringLiteral("v0.2.99"));
    QCOMPARE(list.at(2)->descriptor(), QStringLiteral("nightly-2026-11-27"));

    // "Automatic" is recommended, pinned releases are not.
    QCOMPARE(list.data(list.index(0), BaseVersionList::RecommendedRole).toBool(), true);
    QCOMPARE(list.data(list.index(1), BaseVersionList::RecommendedRole).toBool(), false);
    QCOMPARE(list.data(list.index(2), BaseVersionList::RecommendedRole).toBool(), false);

    // Types: verified release is "Stable", the rest are "Nightly" (untranslated English without a translator).
    QCOMPARE(list.data(list.index(1), BaseVersionList::TypeRole).toString(), QStringLiteral("Stable"));
    QCOMPARE(list.data(list.index(2), BaseVersionList::TypeRole).toString(), QStringLiteral("Nightly"));

    QCOMPARE(list.data(list.index(1), BaseVersionList::ParentVersionRole).toString(), Horizon::minecraftVersion());
    QCOMPARE(list.data(list.index(2), BaseVersionList::ParentVersionRole).toString(), Horizon::minecraftVersion());

    // SortRole puts "Automatic" first when sorting descending.
    QVERIFY(list.data(list.index(0), BaseVersionList::SortRole).toInt() >
            list.data(list.index(1), BaseVersionList::SortRole).toInt());
    list.setMinecraftVersion("26.3");
    QCOMPARE(list.count(), 1);
    QCOMPARE(list.data(list.index(0), BaseVersionList::ParentVersionRole).toString(), QString("26.3"));
    list.setMinecraftVersion("26.4.1");
    QCOMPARE(list.count(), 3);
}

void HorizonVersionListTest::test_staleBuilds_keeps_newest_and_pinned() {
    const QStringList newestFirst{ QStringLiteral("nightly-5"), QStringLiteral("nightly-4"), QStringLiteral("nightly-3"),
                                   QStringLiteral("nightly-2"), QStringLiteral("nightly-1") };
    // The newest three stay; of the rest, the one an instance is set to stays too.
    QCOMPARE(Horizon::staleBuilds(newestFirst, { QStringLiteral("nightly-2") }, 3), QStringList{ QStringLiteral("nightly-1") });
    QCOMPARE(Horizon::staleBuilds(newestFirst, {}, 3), (QStringList{ QStringLiteral("nightly-2"), QStringLiteral("nightly-1") }));
    // Fewer builds than kept: nothing is stale.
    QCOMPARE(Horizon::staleBuilds(newestFirst.mid(0, 2), {}, 3), QStringList{});
}

void HorizonVersionListTest::test_pathSize_counts_files_in_folders() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("a/b")));
    for (const auto& [name, size] : QList<std::pair<QString, int>>{ { QStringLiteral("one"), 10 }, { QStringLiteral("a/two"), 20 }, { QStringLiteral("a/b/three"), 30 } }) {
        QFile file(dir.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(QByteArray(size, 'x'));
    }
    QCOMPARE(Horizon::pathSize(dir.path()), qint64(60));
    QCOMPARE(Horizon::pathSize(dir.filePath("a/two")), qint64(20));
    QCOMPARE(Horizon::pathSize(dir.filePath("missing")), qint64(0));
}

QTEST_GUILESS_MAIN(HorizonVersionListTest)

#include "HorizonVersionListTest.moc"
