// SPDX-License-Identifier: GPL-3.0-only

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <clocale>

#include <archive/ArchiveWriter.h>
#include <horizon/HorizonModFiles.h>
#include <horizon/HorizonOfficialBuild.h>
#include <horizon/HorizonNativeBuildStep.h>
#include <minecraft/mod/HorizonModFolderModel.h>

class HorizonModFolderModelTest : public QObject {
    Q_OBJECT

    static bool writeMod(const QString& path, const QByteArray& toml)
    {
        MMCZip::ArchiveWriter writer(path);
        return writer.open() && writer.addFile("horizon-mod.toml", toml) && writer.close();
    }

    static bool refresh(HorizonModFolderModel& model)
    {
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&model, &ResourceFolderModel::updateFinished, &loop, &QEventLoop::quit);
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        timeout.start(4000);
        if (!model.update())
            return false;
        loop.exec();
        return timeout.isActive();
    }

    static QString file(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

   private slots:
    void officialBuildConsent()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        auto context = std::make_shared<Horizon::LaunchContext>();
        context->buildTag = "nightly-2026-12-29-fbf1ec3";
        context->minecraftVersion = "26.4.1";
        Horizon::OfficialBuild task(context, root.path(), root.path(), {}, nullptr, Net::Mode::Online, false);
        task.start();
        QVERIFY(task.isFinished() && !task.wasSuccessful());
        QVERIFY(QDir(root.path()).isEmpty());
    }

    void officialBuildIntegration()
    {
        if (qgetenv("ZOOF_TEST_TRUST_NATIVE") != "yes")
            QSKIP("Opt-in only: builds real native code");
        const auto game = qEnvironmentVariable("ZOOF_TEST_GAME");
        const auto root = qEnvironmentVariable("ZOOF_TEST_HORIZON");
        const auto cache = qEnvironmentVariable("ZOOF_TEST_CACHE");
        const auto tag = qEnvironmentVariable("ZOOF_TEST_TAG");
        QVERIFY(!root.isEmpty() && !game.isEmpty() && !cache.isEmpty() && Horizon::isSafeTag(tag));
        QVERIFY(!HorizonNativeBuildStep::enabledNativeMods(game).isEmpty());
        QNetworkAccessManager network;
        QString built;
        for (const auto mode : { Net::Mode::Online, Net::Mode::Offline }) {
            auto context = std::make_shared<Horizon::LaunchContext>();
            context->buildTag = tag;
            context->gameBuild = root + "/builds/" + tag;
            context->resources = root + "/resources/" + tag;
            context->minecraftVersion = Horizon::buildMinecraftVersion(context->gameBuild);
            Horizon::OfficialBuild task(context, game, cache, QUrl("https://dl.playhorizon.dev/dist/releases.json"),
                                        mode == Net::Mode::Online ? &network : nullptr, mode, true);
            connect(&task, &Horizon::OfficialBuild::output, this, [](const QString& text) { qInfo().noquote() << text; });
            task.start();
            QTRY_VERIFY_WITH_TIMEOUT(task.isFinished(), 1200000);
            QVERIFY2(task.wasSuccessful(), qPrintable(task.failReason()));
            QVERIFY(Horizon::isInstalledBuild(context->gameBuild));
            QVERIFY(context->gameBuild.startsWith(cache + "/"));
            if (!built.isEmpty())
                QCOMPARE(context->gameBuild, built);
            built = context->gameBuild;
            qInfo() << built;
        }
    }

    void nativeModInCyrillicPath()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const auto source = root.filePath(QStringLiteral("Загрузки/Мой мод.hmod"));
        const auto game = root.filePath(QStringLiteral("тест/minecraft"));
        const auto mods = game + "/horizon-mods";
        const auto native = game + "/horizon-native-mods";
        QVERIFY(QDir().mkpath(QFileInfo(source).absolutePath()));
        QVERIFY(QDir().mkpath(mods));
        QVERIFY(writeMod(root.filePath("fixture.hmod"), "id = \"native_test\"\n[native]\ngame = \"26.4.1\"\n"));
        QVERIFY(QFile::copy(root.filePath("fixture.hmod"), source));
        {
            HorizonModFolderModel model(mods, nullptr);
            model.setNativeConsent([] { return true; });
            // Simulate a launcher without a working UTF-8 locale.
            const QByteArray previous(std::setlocale(LC_CTYPE, nullptr));
            const auto restore = qScopeGuard([&] { std::setlocale(LC_CTYPE, previous.constData()); });
            QVERIFY(std::setlocale(LC_CTYPE, "C"));
            QVERIFY(model.installResource(source));
        }
        HorizonModFolderModel model(native, nullptr);
        QVERIFY(refresh(model));
        QCOMPARE(model.size(), 1);
        QCOMPARE(model.at(0).mod_id(), QString("native_test"));
        QVERIFY(model.at(0).enabled());
        QVERIFY(model.setResourceEnabled({ model.index(0, 0) }, EnableAction::DISABLE));
        QVERIFY(HorizonNativeBuildStep::enabledNativeMods(game).isEmpty());
        QVERIFY(model.setResourceEnabled({ model.index(0, 0) }, EnableAction::ENABLE));
        QCOMPARE(HorizonNativeBuildStep::enabledNativeMods(game), QStringList{ "native_test" });
        QVERIFY(file(game + "/horizon-mods.txt").contains("mod.native_test:true"));
    }

    void listsModsFromTheirManifests()
    {
        QTemporaryDir game;
        QVERIFY(QDir(game.path()).mkpath("horizon-mods"));
        const QString mods = game.filePath("horizon-mods");
        QVERIFY(writeMod(mods + "/a.hmod", "id = \"alpha\"\nname = \"Alpha Mod\"\nversion = \"1.2.0\"\nauthors = [\"Ann\"]\n"));
        QVERIFY(writeMod(mods + "/b.hmod", "id = \"beta\"\nversion = \"0.1.0\"\n"));
        QVERIFY(HorizonModFiles::setEnabled(game.path(), "alpha", true));

        HorizonModFolderModel model(mods, nullptr);
        QVERIFY(refresh(model));
        QCOMPARE(model.size(), 2);

        const Mod* alpha = nullptr;
        const Mod* beta = nullptr;
        for (int i = 0; i < model.size(); i++) {
            const Mod& mod = model.at(i);
            (mod.mod_id() == "alpha" ? alpha : beta) = &mod;
        }
        QVERIFY(alpha && beta);
        QCOMPARE(alpha->name(), QString("Alpha Mod"));
        QCOMPARE(alpha->version(), QString("1.2.0"));
        QCOMPARE(alpha->authors(), QStringList{ "Ann" });
        QVERIFY(alpha->enabled());
        // Horizon leaves a mod off until horizon-mods.txt turns it on.
        QCOMPARE(beta->name(), QString("beta"));
        QVERIFY(!beta->enabled());
    }

    void togglingRewritesHorizonModsTxtNotTheFile()
    {
        QTemporaryDir game;
        QVERIFY(QDir(game.path()).mkpath("horizon-mods"));
        const QString mods = game.filePath("horizon-mods");
        QVERIFY(writeMod(mods + "/a.hmod", "id = \"alpha\"\n"));

        HorizonModFolderModel model(mods, nullptr);
        QVERIFY(refresh(model));
        QCOMPARE(model.size(), 1);
        QVERIFY(!model.at(0).enabled());

        QVERIFY(model.setResourceEnabled({ model.index(0, 0) }, EnableAction::ENABLE));
        QVERIFY(model.at(0).enabled());
        QVERIFY(file(game.filePath("horizon-mods.txt")).contains("mod.alpha:true"));
        QVERIFY(QFile::exists(mods + "/a.hmod"));

        QVERIFY(model.setResourceEnabled({ model.index(0, 0) }, EnableAction::DISABLE));
        QVERIFY(file(game.filePath("horizon-mods.txt")).contains("mod.alpha:false"));
        QVERIFY(QFile::exists(mods + "/a.hmod"));
        QVERIFY(!QFile::exists(mods + "/a.hmod.disabled"));
    }

    void combinedListShowsContentAndNativeModsTogether()
    {
        QTemporaryDir game;
        QVERIFY(QDir(game.path()).mkpath("horizon-mods"));
        QVERIFY(QDir(game.path()).mkpath("horizon-native-mods"));
        QVERIFY(writeMod(game.filePath("horizon-mods/c.hmod"), "id = \"content_one\"\n"));
        QVERIFY(writeMod(game.filePath("horizon-native-mods/n.hmod"), "id = \"native_one\"\n[native]\ngame = \"26.3\"\n"));
        QFile stray(game.filePath("horizon-mods/readme.txt"));
        QVERIFY(stray.open(QIODevice::WriteOnly));
        stray.close();

        HorizonModFolderModel model(game.filePath("horizon-mods"), nullptr);
        model.setCombinedFolder(QDir(game.filePath("horizon-native-mods")));
        QVERIFY(refresh(model));
        QCOMPARE(model.size(), 2);

        QStringList ids;
        for (int i = 0; i < model.size(); i++)
            ids << model.at(i).mod_id();
        ids.sort();
        QCOMPARE(ids, (QStringList{ "content_one", "native_one" }));
    }

    void installingTurnsTheModOnAndSortsNativeMods()
    {
        QTemporaryDir source;
        QTemporaryDir game;
        QVERIFY(QDir(game.path()).mkpath("horizon-mods"));
        const QString mods = game.filePath("horizon-mods");
        QVERIFY(writeMod(source.filePath("c.hmod"), "id = \"gamma\"\n"));
        QVERIFY(writeMod(source.filePath("n.hmod"), "id = \"native_one\"\n[native]\ngame = \"26.3\"\n"));

        HorizonModFolderModel model(mods, nullptr);
        QVERIFY(model.installResource(source.filePath("c.hmod")));
        QVERIFY(QFile::exists(mods + "/c.hmod"));
        QVERIFY(file(game.filePath("horizon-mods.txt")).contains("mod.gamma:true"));

        // Without the player's consent a native mod isn't installed.
        QVERIFY(!model.installResource(source.filePath("n.hmod")));
        model.setNativeConsent([] { return true; });
        QVERIFY(model.installResource(source.filePath("n.hmod")));
        QVERIFY(QFile::exists(game.filePath("horizon-native-mods/n.hmod")));
        QVERIFY(!QFile::exists(mods + "/n.hmod"));
    }
};

QTEST_GUILESS_MAIN(HorizonModFolderModelTest)

#include "HorizonModFolderModelTest.moc"
