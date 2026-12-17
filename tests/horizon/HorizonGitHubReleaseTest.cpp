// SPDX-License-Identifier: GPL-3.0-only

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <horizon/HorizonGitHubRelease.h>
#include <modplatform/horizon/HorizonMirrorAPI.h>

class HorizonGitHubReleaseTest : public QObject {
    Q_OBJECT

   private slots:
    void parsesLatestWorldAtlasRelease();
    void rejectsUntrustedOrIncompatibleRelease();
    void includesReleaseInInstallableHorizonSearch();
    void resolvesGitHubRepositoryAndParsesAnyHmodReleaseAsset();
    void acceptsPinnedTagRelease();
};

void HorizonGitHubReleaseTest::parsesLatestWorldAtlasRelease()
{
    const QJsonObject asset{
        { "name", "world_atlas-0.4.1.hmod" },
        { "browser_download_url",
          "https://github.com/zoof-cmd/world-atlas-horizon/releases/download/v0.4.1-horizon.1/world_atlas-0.4.1.hmod" },
        { "size", 181945 },
        { "digest", "sha256:0429bf5ebad44b0b28670ea2c117b3b1b158a7e8598a16ab9720ea0f0b3d7f8f" }
    };
    const QJsonObject release{ { "tag_name", "v0.4.1-horizon.1" },
                               { "published_at", "2026-12-15T06:02:13Z" },
                               { "draft", false },
                               { "prerelease", false },
                               { "body", "Requires Horizon nightly and Horizon Core API." },
                               { "assets", QJsonArray{ asset } } };

    QString error;
    const auto mod = HorizonGitHubRelease::parseWorldAtlas(QJsonDocument(release).toJson(), &error);
    QVERIFY2(mod.has_value(), qPrintable(error));
    QCOMPARE(mod->id, QStringLiteral("world_atlas"));
    QCOMPARE(static_cast<int>(mod->kind), static_cast<int>(Horizon::HorizonModKind::NativeMod));
    QCOMPARE(mod->version, QStringLiteral("0.4.1-horizon.1"));
    QCOMPARE(mod->game, QStringLiteral("26.3"));
    QCOMPARE(mod->file, QStringLiteral("world_atlas-0.4.1.hmod"));
    QCOMPARE(mod->fileUrl, asset.value("browser_download_url").toString());
    QCOMPARE(mod->sha256, QStringLiteral("0429bf5ebad44b0b28670ea2c117b3b1b158a7e8598a16ab9720ea0f0b3d7f8f"));
}

void HorizonGitHubReleaseTest::rejectsUntrustedOrIncompatibleRelease()
{
    const QJsonObject release{
        { "tag_name", "v0.4.1-horizon.1" },
        { "published_at", "2026-12-15T06:02:13Z" },
        { "draft", false },
        { "prerelease", false },
        { "body", "" },
        { "assets",
          QJsonArray{ QJsonObject{ { "name", "world_atlas-0.4.1.hmod" },
                                   { "browser_download_url", "http://attacker.example/world_atlas.hmod" },
                                   { "size", 100 },
                                   { "digest", "sha256:0429bf5ebad44b0b28670ea2c117b3b1b158a7e8598a16ab9720ea0f0b3d7f8f" } } } }
    };
    QString error;
    QVERIFY(!HorizonGitHubRelease::parseWorldAtlas(QJsonDocument(release).toJson(), &error).has_value());
    QVERIFY(!error.isEmpty());
}

void HorizonGitHubReleaseTest::includesReleaseInInstallableHorizonSearch()
{
    QFile file(QFINDTESTDATA("../testdata/HorizonMirrorAPI/index.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    Horizon::HorizonModIndex index;
    QString error;
    QVERIFY2(index.load(file.readAll(), &error), qPrintable(error));

    const QJsonObject release{
        { "tag_name", "v0.4.1-horizon.1" },
        { "published_at", "2026-12-15T06:02:13Z" },
        { "draft", false },
        { "prerelease", false },
        { "body", "" },
        { "assets", QJsonArray{ QJsonObject{
                        { "name", "world_atlas-0.4.1.hmod" },
                        { "browser_download_url",
                          "https://github.com/zoof-cmd/world-atlas-horizon/releases/download/v0.4.1-horizon.1/world_atlas-0.4.1.hmod" },
                        { "size", 181945 },
                        { "digest", "sha256:0429bf5ebad44b0b28670ea2c117b3b1b158a7e8598a16ab9720ea0f0b3d7f8f" } } } }
    };
    const auto mod = HorizonGitHubRelease::parseWorldAtlas(QJsonDocument(release).toJson(), &error);
    QVERIFY2(mod.has_value(), qPrintable(error));

    const auto packs =
        HorizonMirrorAPI::packsFrom(index, ModPlatform::ResourceType::Mod, QStringLiteral("World Atlas"), QStringLiteral("name"), 0, &*mod);
    QCOMPARE(packs.size(), 1);
    QCOMPARE(packs.first()->addonId.toString(), QStringLiteral("world_atlas"));
    QCOMPARE(packs.first()->versions.first().fileId.toString(), QStringLiteral("native-mod"));
    QCOMPARE(packs.first()->versions.first().downloadUrl, mod->fileUrl);
    QCOMPARE(packs.first()->versions.first().hash, mod->sha256);
}

void HorizonGitHubReleaseTest::resolvesGitHubRepositoryAndParsesAnyHmodReleaseAsset()
{
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/awesome-mod")),
             QStringLiteral("https://api.github.com/repos/example/awesome-mod/releases/latest"));
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/awesome-mod.git")),
             QStringLiteral("https://api.github.com/repos/example/awesome-mod/releases/latest"));
    QVERIFY(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com.evil.example/example/mod")).isEmpty());
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/zoof-cmd/horizon-core-api/releases/")),
             QStringLiteral("https://api.github.com/repos/zoof-cmd/horizon-core-api/releases/latest"));
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/zoof-cmd/jei-horizon/releases")),
             QStringLiteral("https://api.github.com/repos/zoof-cmd/jei-horizon/releases/latest"));
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/zoof-cmd/world-atlas-horizon/releases")),
             QStringLiteral("https://api.github.com/repos/zoof-cmd/world-atlas-horizon/releases/latest"));
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/mod/releases/tag/v1")),
             QStringLiteral("https://api.github.com/repos/example/mod/releases/tags/v1"));
    QVERIFY(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example")).isEmpty());

    const QJsonObject release{
        { "tag_name", "v2.4.0" },
        { "published_at", "2026-12-14T12:00:00Z" },
        { "draft", false },
        { "prerelease", false },
        { "assets", QJsonArray{ QJsonObject{ { "name", "awesome_mod-2.4.0.hmod" },
                                             { "browser_download_url",
                                               "https://github.com/example/awesome-mod/releases/download/v2.4.0/awesome_mod-2.4.0.hmod" },
                                             { "size", 1234 },
                                             { "digest", "sha256:0429bf5ebad44b0b28670ea2c117b3b1b158a7e8598a16ab9720ea0f0b3d7f8f" } },
                                QJsonObject{ { "name", "source.zip" },
                                             { "browser_download_url", "https://github.com/example/awesome-mod/source.zip" },
                                             { "size", 100 } } } }
    };
    QString error;
    const auto assets =
        HorizonGitHubRelease::parseReleaseAssets(QJsonDocument(release).toJson(), QStringLiteral("example/awesome-mod"), &error);
    QCOMPARE(assets.size(), 1);
    QCOMPARE(assets.first().name, QStringLiteral("awesome_mod-2.4.0.hmod"));
    QCOMPARE(assets.first().sha256, QStringLiteral("0429bf5ebad44b0b28670ea2c117b3b1b158a7e8598a16ab9720ea0f0b3d7f8f"));
}

void HorizonGitHubReleaseTest::acceptsPinnedTagRelease()
{
    const QString tagUrl = QStringLiteral("https://github.com/zoof-cmd/jei-horizon/releases/tag/v0.1.0");
    QCOMPARE(HorizonGitHubRelease::releaseApiUrl(tagUrl),
             QStringLiteral("https://api.github.com/repos/zoof-cmd/jei-horizon/releases/tags/v0.1.0"));
    QVERIFY(HorizonGitHubRelease::isPinnedReleaseUrl(tagUrl));
    QVERIFY(!HorizonGitHubRelease::isPinnedReleaseUrl(QStringLiteral("https://github.com/zoof-cmd/jei-horizon")));
    QVERIFY(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/mod/releases/tags/v1")).isEmpty());
    QVERIFY(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/mod/releases/tag/")).isEmpty());
    QVERIFY(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/mod/releases/tag/v1/extra")).isEmpty());
    QVERIFY(HorizonGitHubRelease::releaseApiUrl(QStringLiteral("https://github.com/example/mod/releases/tag/<v1>")).isEmpty());

    const QJsonObject release{
        { "tag_name", "v0.1.0" },
        { "published_at", "2026-12-15T09:30:00Z" },
        { "draft", false },
        { "prerelease", true },
        { "assets", QJsonArray{ QJsonObject{ { "name", "jei-0.1.0.hmod" },
                                             { "browser_download_url",
                                               "https://github.com/zoof-cmd/jei-horizon/releases/download/v0.1.0/jei-0.1.0.hmod" },
                                             { "size", 4096 } } } }
    };
    const auto json = QJsonDocument(release).toJson();
    QString error;

    // A pinned tag is an explicit choice, so its prerelease flag does not disqualify it.
    const auto pinned = HorizonGitHubRelease::parseReleaseAssets(json, QStringLiteral("zoof-cmd/jei-horizon"), &error, true);
    QCOMPARE(pinned.size(), 1);
    QCOMPARE(pinned.first().tag, QStringLiteral("v0.1.0"));
    QCOMPARE(pinned.first().name, QStringLiteral("jei-0.1.0.hmod"));

    // The default "latest stable release" mode still rejects prereleases.
    QVERIFY(HorizonGitHubRelease::parseReleaseAssets(json, QStringLiteral("zoof-cmd/jei-horizon"), &error).isEmpty());
    QVERIFY(!error.isEmpty());

    // Drafts are never installable, even when pinned.
    auto draft = release;
    draft["draft"] = true;
    QVERIFY(HorizonGitHubRelease::parseReleaseAssets(QJsonDocument(draft).toJson(), QStringLiteral("zoof-cmd/jei-horizon"),
                                                     &error, true)
                  .isEmpty());
}

QTEST_GUILESS_MAIN(HorizonGitHubReleaseTest)

#include "HorizonGitHubReleaseTest.moc"
