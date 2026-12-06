// SPDX-License-Identifier: GPL-3.0-only

#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include <horizon/HorizonBuilds.h>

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

const QString platformAsset = QStringLiteral("horizon-linux-x86_64.tar.gz");
const QDateTime now = QDateTime::fromString(QStringLiteral("2026-12-02T12:00:00Z"), Qt::ISODate);

}  // namespace

class HorizonReleasePickTest : public QObject {
    Q_OBJECT

private slots:
    void test_base_and_native_build_requirements() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile marker(dir.filePath(".installed"));
        QFile client(dir.filePath(Horizon::executableName("horizon-client")));
        QFile prepare(dir.filePath(Horizon::executableName("horizon-prepare")));
        QVERIFY(marker.open(QIODevice::WriteOnly));
        QVERIFY(client.open(QIODevice::WriteOnly));
        QVERIFY(Horizon::isInstalledBuild(dir.path()));
        QVERIFY(!Horizon::isInstalledBaseBuild(dir.path()));
        QVERIFY(prepare.open(QIODevice::WriteOnly));
        QVERIFY(Horizon::isInstalledBaseBuild(dir.path()));
    }
    void test_nightly_picks_newest();
    void test_stable_prefers_verified_over_newer_nightly();
    void test_stable_prerelease_not_verified();
    void test_stable_no_verified_picks_before_week();
    void test_stable_all_this_week_picks_newest();
    void test_skips_invalid_candidates();
    void test_empty_array_returns_empty();
};

void HorizonReleasePickTest::test_nightly_picks_newest() {
    // Nightly channel should pick the newest by published_at, even if it's not first in the array
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-25"), QStringLiteral("2026-11-25T10:00:00Z")));
    releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z")));  // newest
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));

    const QString result = Horizon::pickRelease(releases, false, platformAsset, now);
    QCOMPARE(result, QStringLiteral("nightly-2026-12-01"));
}

void HorizonReleasePickTest::test_stable_prefers_verified_over_newer_nightly() {
    // Stable channel should pick stable-* (verified) even if a newer nightly-* exists
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z")));  // newer but not verified
    releases.append(makeRelease(QStringLiteral("stable-2026-11-28"), QStringLiteral("2026-11-28T10:00:00Z")));   // verified stable

    const QString result = Horizon::pickRelease(releases, true, platformAsset, now);
    QCOMPARE(result, QStringLiteral("stable-2026-11-28"));
}

void HorizonReleasePickTest::test_stable_prerelease_not_verified() {
    // stable-* with prerelease=true is NOT verified, so stable falls to rule (b): newest before this week
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("stable-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), false, true));  // prerelease=true -> not verified
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));              // before week (Mon 2026-11-30)
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-25"), QStringLiteral("2026-11-25T10:00:00Z")));              // also before week, but older

    const QString result = Horizon::pickRelease(releases, true, platformAsset, now);
    QCOMPARE(result, QStringLiteral("nightly-2026-11-27"));
}

void HorizonReleasePickTest::test_stable_no_verified_picks_before_week() {
    // No stable-* at all: nightly from 2026-12-01 (this week), 2026-11-27 (before week), 2026-11-25 (before week)
    // Stable should pick the newest before Monday 2026-11-30 -> 2026-11-27
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z")));  // this week
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));  // before week, newest
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-25"), QStringLiteral("2026-11-25T10:00:00Z")));  // before week, older

    const QString result = Horizon::pickRelease(releases, true, platformAsset, now);
    QCOMPARE(result, QStringLiteral("nightly-2026-11-27"));
}

void HorizonReleasePickTest::test_stable_all_this_week_picks_newest() {
    // All builds are from this week (Mon 2026-11-30 and 2026-12-01)
    // Stable should pick the newest overall (2026-12-01)
    QJsonArray releases;
    releases.append(makeRelease(QStringLiteral("nightly-2026-11-30"), QStringLiteral("2026-11-30T10:00:00Z")));  // Monday
    releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z")));  // Tuesday, newest

    const QString result = Horizon::pickRelease(releases, true, platformAsset, now);
    QCOMPARE(result, QStringLiteral("nightly-2026-12-01"));
}

void HorizonReleasePickTest::test_skips_invalid_candidates() {
    // Each invalid candidate is the newest in its array; expect the next valid one

    // 1. draft
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), true));  // draft, newest
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));        // valid
        const QString result = Horizon::pickRelease(releases, false, platformAsset, now);
        QCOMPARE(result, QStringLiteral("nightly-2026-11-27"));
    }

    // 2. missing platformAsset
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), false, false, {"SHA256SUMS"}));  // no platformAsset
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));                                  // valid
        const QString result = Horizon::pickRelease(releases, false, platformAsset, now);
        QCOMPARE(result, QStringLiteral("nightly-2026-11-27"));
    }

    // 3. missing SHA256SUMS
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("nightly-2026-12-01"), QStringLiteral("2026-12-01T10:00:00Z"), false, false, {"horizon-linux-x86_64.tar.gz"}));  // no SHA256SUMS
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));                                  // valid
        const QString result = Horizon::pickRelease(releases, false, platformAsset, now);
        QCOMPARE(result, QStringLiteral("nightly-2026-11-27"));
    }

    // 4. unsafe tag (../evil)
    {
        QJsonArray releases;
        releases.append(makeRelease(QStringLiteral("../evil"), QStringLiteral("2026-12-01T10:00:00Z")));  // unsafe tag
        releases.append(makeRelease(QStringLiteral("nightly-2026-11-27"), QStringLiteral("2026-11-27T10:00:00Z")));  // valid
        const QString result = Horizon::pickRelease(releases, false, platformAsset, now);
        QCOMPARE(result, QStringLiteral("nightly-2026-11-27"));
    }
}

void HorizonReleasePickTest::test_empty_array_returns_empty() {
    QJsonArray releases;
    const QString result = Horizon::pickRelease(releases, false, platformAsset, now);
    QVERIFY(result.isEmpty());
}

QTEST_GUILESS_MAIN(HorizonReleasePickTest)

#include "HorizonReleasePickTest.moc"
