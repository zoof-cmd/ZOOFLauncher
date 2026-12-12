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

QJsonObject sdkRelease(const QString& tag, const QString& platform, const QString& sdk,
                       const QString& published = QStringLiteral("2026-12-01T10:00:00Z"))
{
    auto release = makeRelease(tag, published, false, false, { platform, sdk, "horizon-source.tar.gz", "SHA256SUMS" });
    auto assets = release.value("assets").toArray();
    for (int i = 0; i < assets.size(); ++i) {
        auto asset = assets[i].toObject();
        asset["browser_download_url"] = QStringLiteral("https://github.com/owner/repo/releases/download/") + tag
                                        + QLatin1Char('/') + asset.value("name").toString();
        assets[i] = asset;
    }
    release["assets"] = assets;
    return release;
}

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
    void test_sdk_assets();
    void test_sdk_invalid_assets();
    void test_sdk_nightly();
    void test_duplicate_checksums();
    void test_sdk_checksum_rejects_changed_download();
};

void HorizonReleasePickTest::test_sdk_checksum_rejects_changed_download()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QByteArray sha256OfAbc("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    for (const auto* name : { "horizon-source.tar.gz", "horizon-sdk-linux-x86_64.tar.gz", "horizon-sdk-windows-x64.tar.gz" }) {
        QFile archive(dir.filePath(name));
        const auto sums = sha256OfAbc + "  " + name + "\n";
        QVERIFY(!Horizon::matchesReleaseChecksum(sums, archive.fileName()));
        QVERIFY(archive.open(QIODevice::WriteOnly));
        QCOMPARE(archive.write("abc"), qint64(3));
        archive.close();
        QVERIFY(Horizon::matchesReleaseChecksum(sums, archive.fileName()));
        QVERIFY(!Horizon::matchesReleaseChecksum(sha256OfAbc + "  other.tar.gz\n", archive.fileName()));
        QVERIFY(archive.open(QIODevice::Append));
        QCOMPARE(archive.write("!"), qint64(1));
        archive.close();
        QVERIFY(!Horizon::matchesReleaseChecksum(sums, archive.fileName()));
    }
}

void HorizonReleasePickTest::test_sdk_assets()
{
    for (const auto& names : { qMakePair(QStringLiteral("horizon-linux-x86_64.tar.gz"), QStringLiteral("horizon-sdk-linux-x86_64.tar.gz")),
                               qMakePair(QStringLiteral("horizon-windows-x64.zip"), QStringLiteral("horizon-sdk-windows-x64.tar.gz")) }) {
        const QString tag = QStringLiteral("nightly-2026-12-01-abc123");
        const auto release = sdkRelease(tag, names.first, names.second);
        const auto assets = Horizon::sdkAssetsForRelease(release, tag, QStringLiteral("owner/repo"), names.second);
        QVERIFY(assets.has_value());
        const QString prefix = QStringLiteral("https://github.com/owner/repo/releases/download/") + tag + QLatin1Char('/');
        QCOMPARE(assets->sdkUrl, prefix + names.second);
        QCOMPARE(assets->sourceUrl, prefix + QStringLiteral("horizon-source.tar.gz"));
        QCOMPARE(assets->sumsUrl, prefix + QStringLiteral("SHA256SUMS"));
    }
}

void HorizonReleasePickTest::test_sdk_invalid_assets()
{
    const QString tag = QStringLiteral("nightly-2026-12-01");
    const QString sdk = QStringLiteral("horizon-sdk-linux-x86_64.tar.gz");
    const auto valid = sdkRelease(tag, platformAsset, sdk);
    auto accepts = [&](const QJsonObject& r, const QString& t = QStringLiteral("nightly-2026-12-01")) {
        return Horizon::sdkAssetsForRelease(r, t, QStringLiteral("owner/repo"), sdk).has_value();
    };
    QVERIFY(!accepts(valid, QStringLiteral("../bad")));
    QVERIFY(!accepts(valid, QStringLiteral("nightly-other")));
    auto bad = valid;
    bad.remove("tag_name");
    QVERIFY(!accepts(bad));
    bad = valid;
    bad["draft"] = true;
    QVERIFY(!accepts(bad));
    const auto original = valid.value("assets").toArray();
    for (int index = 1; index < 4; ++index) {
        auto missing = original;
        missing.removeAt(index);
        bad = valid;
        bad["assets"] = missing;
        QVERIFY(!accepts(bad));
        auto duplicate = original;
        duplicate.append(original[index]);
        bad["assets"] = duplicate;
        QVERIFY(!accepts(bad));
        for (const QString& suffix : { QStringLiteral("?x=1"), QStringLiteral("#fragment"), QStringLiteral("/other") }) {
            auto altered = original;
            auto asset = altered[index].toObject();
            asset["browser_download_url"] = asset.value("browser_download_url").toString() + suffix;
            altered[index] = asset;
            bad["assets"] = altered;
            QVERIFY(!accepts(bad));
        }
    }
    auto altered = original;
    auto asset = altered[1].toObject();
    asset["browser_download_url"] = QStringLiteral("https://user@github.com/owner/repo/releases/download/") + tag + QLatin1Char('/') + sdk;
    altered[1] = asset;
    bad = valid;
    bad["assets"] = altered;
    QVERIFY(!accepts(bad));
}

void HorizonReleasePickTest::test_sdk_nightly()
{
    const QString sdk = QStringLiteral("horizon-sdk-linux-x86_64.tar.gz");
    const QString repo = QStringLiteral("owner/repo");
    auto pick = [&](const QJsonArray& releases, const QString& excluded = QString()) {
        return Horizon::newestSdkNightly(releases, repo, platformAsset, sdk, excluded);
    };
    const auto old = sdkRelease("nightly-old", platformAsset, sdk, "2026-12-01T11:00:00+02:00");
    const auto latest = sdkRelease("nightly-new", platformAsset, sdk, "2026-12-01T10:00:00Z");
    QCOMPARE(pick({ latest, old }), QStringLiteral("nightly-new"));
    QCOMPARE(pick({ latest, old }, "nightly-new"), QStringLiteral("nightly-old"));
    QVERIFY(pick({ sdkRelease("stable-new", platformAsset, sdk), sdkRelease("not-nightly-new", platformAsset, sdk) }).isEmpty());
    auto bad = latest;
    bad["published_at"] = "invalid";
    QVERIFY(pick({ bad }).isEmpty());
    bad = latest;
    auto assets = bad.value("assets").toArray();
    assets.removeAt(0);
    bad["assets"] = assets;
    QVERIFY(pick({ bad }).isEmpty());
    assets = latest.value("assets").toArray();
    auto game = assets[0].toObject();
    game["browser_download_url"] = "https://github.com/owner/repo/releases/download/other/horizon-linux-x86_64.tar.gz";
    assets[0] = game;
    bad["assets"] = assets;
    QVERIFY(pick({ bad }).isEmpty());
    assets = latest.value("assets").toArray();
    assets.append(assets[0]);
    bad["assets"] = assets;
    QVERIFY(pick({ bad }).isEmpty());
}

void HorizonReleasePickTest::test_duplicate_checksums()
{
    const QByteArray hash(64, 'A');
    const QByteArray other(64, 'b');
    QCOMPARE(Horizon::expectedSha256(hash + "  horizon-source.tar.gz\n" + other + " *other\n", "horizon-source.tar.gz"),
             QString(64, QLatin1Char('a')));
    QVERIFY(Horizon::expectedSha256(hash + "  horizon-source.tar.gz\n" + other + " *horizon-source.tar.gz\n",
                                   "horizon-source.tar.gz").isEmpty());
    QVERIFY(Horizon::expectedSha256("bad hash\n", "horizon-source.tar.gz").isEmpty());
}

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
