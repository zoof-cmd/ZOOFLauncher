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

namespace {

QJsonObject makeRelease(const QString& tag,
                        const QString& published,
                        bool draft = false,
                        bool prerelease = false,
                        const QStringList& assets = {"horizon-linux-x86_64.tar.gz", "SHA256SUMS"}) {
    QJsonObject release;
    release["tag_name"] = tag;
    release["draft"] = draft;
    release["prerelease"] = prerelease;
    release["published_at"] = published;
    QJsonArray assetsArray;
    for (const QString& asset : assets) {
        QJsonObject assetObj;
        assetObj["name"] = asset;
        assetsArray.append(assetObj);
    }
    release["assets"] = assetsArray;
    return release;
}

QDateTime utc(const QString& iso) {
    return QDateTime::fromString(iso, Qt::ISODate).toUTC();
}

const QString platformAsset = QStringLiteral("horizon-linux-x86_64.tar.gz");

}  // namespace

class HorizonVersionListTest : public QObject {
    Q_OBJECT

private slots:
    void test_playableReleases_sorts_newest_first();
    void test_playableReleases_verified_only_stable_non_prerelease();
    void test_playableReleases_skips_invalid();
    void test_versionList_without_releases_has_automatic();
    void test_versionList_lists_releases_after_automatic();
    void test_staleBuilds_keeps_newest_and_pinned();
    void test_pathSize_counts_files_in_folders();
    void test_repoSlug_accepts_owner_repo_and_links();
};

void HorizonVersionListTest::test_playableReleases_sorts_newest_first() {
    // Input is deliberately out of order; the result must be newest first by published_at
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-25"), QStringLiteral("2026-11-25T10:00:00Z")));
    releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z")));  // newest
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));

    const auto playable = Horizon::playableReleases(releases, platformAsset);
    QCOMPARE(playable.size(), 3);
    QCOMPARE(playable.at(0).tag, QStringLiteral("nightly-2026-12-01"));
    QCOMPARE(playable.at(1).tag, QStringLiteral("nightly-2026-11-27"));
    QCOMPARE(playable.at(2).tag, QStringLiteral("nightly-2026-11-25"));
    QCOMPARE(playable.at(0).published, utc(QStringLiteral("2026-12-01T10:00:00Z")));
    QCOMPARE(playable.at(1).published, utc(QStringLiteral("2026-11-27T10:00:00Z")));
    QCOMPARE(playable.at(2).published, utc(QStringLiteral("2026-11-25T10:00:00Z")));
}

void HorizonVersionListTest::test_playableReleases_verified_only_stable_non_prerelease() {
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("stable-2026-11-28"), QStringLiteral("2026-11-28T10:00:00Z")));              // verified
    releases.append(makeRelease(QStringLiteral("stable-2026-11-29"), QStringLiteral("2026-11-29T10:00:00Z"), false, true));  // prerelease
    releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z")));              // not stable

    const auto playable = Horizon::playableReleases(releases, platformAsset);
    QCOMPARE(playable.size(), 3);
    // Newest first: nightly-2026-12-01, stable-2026-11-29, stable-2026-11-28
    QCOMPARE(playable.at(0).tag, QStringLiteral("nightly-2026-12-01"));
    QCOMPARE(playable.at(0).verified, false);
    QCOMPARE(playable.at(1).tag, QStringLiteral("stable-2026-11-29"));
    QCOMPARE(playable.at(1).verified, false);  // stable-* but prerelease
    QCOMPARE(playable.at(2).tag, QStringLiteral("stable-2026-11-28"));
    QCOMPARE(playable.at(2).verified, true);
}

void HorizonVersionListTest::test_playableReleases_skips_invalid() {
    const auto isOnly = [](const QList<Horizon::Release>& playable, const QString& tag) {
        return playable.size() == 1 && playable.first().tag == tag;
    };

    // 1. draft
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), true));  // draft
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));        // valid
        QVERIFY(isOnly(Horizon::playableReleases(releases, platformAsset), QStringLiteral("nightly-2026-11-27")));
    }

    // 2. missing platformAsset
    {
        QJsonArray releases;
        releases.append(
            makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), false, false, {"SHA256SUMS"}));
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));
        QVERIFY(isOnly(Horizon::playableReleases(releases, platformAsset), QStringLiteral("nightly-2026-11-27")));
    }

    // 3. missing SHA256SUMS
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), false, false,
                                    {"horizon-linux-x86_64.tar.gz"}));
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));
        QVERIFY(isOnly(Horizon::playableReleases(releases, platformAsset), QStringLiteral("nightly-2026-11-27")));
    }

    // 4. unsafe tag
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("../evil"), QStringLiteral("2026-12-01T10:00:00Z")));
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));
        QVERIFY(isOnly(Horizon::playableReleases(releases, platformAsset), QStringLiteral("nightly-2026-11-27")));
    }

    // 5. invalid published_at
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("not a date")));
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));
        QVERIFY(isOnly(Horizon::playableReleases(releases, platformAsset), QStringLiteral("nightly-2026-11-27")));
    }
}

void HorizonVersionListTest::test_versionList_without_releases_has_automatic() {
    HorizonVersionList list(nullptr);

    QCOMPARE(list.count(), 1);
    QCOMPARE(list.at(0)->descriptor(), Horizon::autoBuild());
    QCOMPARE(list.data(list.index(0), BaseVersionList::VersionIdRole).toString(), Horizon::autoBuild());
    QCOMPARE(list.data(list.index(0), BaseVersionList::RecommendedRole).toBool(), true);
    QCOMPARE(list.data(list.index(0), BaseVersionList::ParentVersionRole).toString(), Horizon::minecraftVersion());
}

void HorizonVersionListTest::test_versionList_lists_releases_after_automatic() {
    QList<Horizon::Release> releases;
    releases.append({QStringLiteral("stable-2026-11-28"), utc(QStringLiteral("2026-11-28T10:00:00Z")), true});
    releases.append({QStringLiteral("nightly-2026-11-27"), utc(QStringLiteral("2026-11-27T10:00:00Z")), false});

    HorizonVersionList list(nullptr);
    list.setReleases(releases);

    QCOMPARE(list.count(), 3);

    // Row 0 is "Automatic", the releases keep the order they were given in.
    QCOMPARE(list.at(0)->descriptor(), Horizon::autoBuild());
    QCOMPARE(list.at(1)->descriptor(), QStringLiteral("stable-2026-11-28"));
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

void HorizonVersionListTest::test_repoSlug_accepts_owner_repo_and_links() {
    QCOMPARE(Horizon::repoSlug("horizon-rust/horizon"), QStringLiteral("horizon-rust/horizon"));
    QCOMPARE(Horizon::repoSlug("  zoof-cmd/horizon  "), QStringLiteral("zoof-cmd/horizon"));
    QCOMPARE(Horizon::repoSlug("https://github.com/horizon-rust/horizon/releases"),
             QStringLiteral("horizon-rust/horizon"));
    QCOMPARE(Horizon::repoSlug("https://github.com/horizon-rust/horizon"), QStringLiteral("horizon-rust/horizon"));
    QCOMPARE(Horizon::repoSlug("https://github.com/horizon-rust/horizon.git/"), QStringLiteral("horizon-rust/horizon"));
    QVERIFY(Horizon::repoSlug("https://example.com/horizon-rust/horizon/releases").isEmpty());
    QVERIFY(Horizon::repoSlug("https://github.com/horizon-rust").isEmpty());
    QVERIFY(Horizon::repoSlug("").isEmpty());
    QVERIFY(Horizon::repoSlug("a/b/c").isEmpty());
}

QTEST_GUILESS_MAIN(HorizonVersionListTest)

#include "HorizonVersionListTest.moc"
