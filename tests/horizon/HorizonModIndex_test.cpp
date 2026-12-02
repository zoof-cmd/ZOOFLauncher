#include <algorithm>

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QTest>

#include <horizon/HorizonModIndex.h>

namespace {

const QString kValidSha256 = QStringLiteral("a0248c381a0e5f803aa5f4e85152ed8813a7e049699b066506a569e93db1b695");
const QString kMirrorBase = QStringLiteral("https://mirror.example/mods");

QJsonObject makeModEntry(const QString& id, const QString& kind, const QString& runtime, const QString& file,
                         const QString& sha256 = kValidSha256)
{
    QJsonObject mod;
    mod["id"] = id;
    mod["name"] = QStringLiteral("Name of ") + id;
    mod["kind"] = kind;
    mod["summary"] = QStringLiteral("Summary of ") + id;
    mod["authors"] = QJsonArray{ QStringLiteral("tester") };
    mod["categories"] = QJsonArray{ QStringLiteral("utility") };
    mod["tags"] = QJsonArray{ QStringLiteral("testing") };
    mod["license"] = QStringLiteral("MIT");
    mod["version"] = QStringLiteral("1.0.0");
    mod["published"] = QStringLiteral("2026-11-20");
    mod["game"] = QStringLiteral("26.3");
    mod["file"] = file;
    mod["sha256"] = sha256;
    mod["runtime"] = runtime;
    mod["uses_mixins"] = false;
    mod["requires_sdk"] = false;
    mod["size"] = 123;
    mod["status"] = QStringLiteral("cached");
    return mod;
}

QByteArray makeIndexJson(const QJsonArray& mods, int count = -1)
{
    QJsonObject root;
    root["generated_at"] = QStringLiteral("2026-12-01 09:00 UTC");
    root["source_commit"] = QStringLiteral("ce9a4076");
    root["mirror_base"] = kMirrorBase;
    if (count >= 0) {
        root["count"] = count;
    }
    root["mods"] = mods;
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QByteArray loadFixtureIndex()
{
    const QString path = QFINDTESTDATA("testdata/horizon_mod_index.json");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return file.readAll();
}

QStringList idsOf(const QList<Horizon::HorizonMod>& mods)
{
    QStringList ids;
    for (const auto& mod : mods) {
        ids.append(mod.id);
    }
    return ids;
}

}  // namespace

class HorizonModIndexTest : public QObject {
    Q_OBJECT

private slots:
    void test_loadValidIndex()
    {
        Horizon::HorizonModIndex index;
        QString error;
        QVERIFY2(index.load(loadFixtureIndex(), &error), qPrintable(error));
        QVERIFY(index.loaded());

        const auto& data = index.data();
        QCOMPARE(data.generatedAt, QStringLiteral("2026-12-01 09:00 UTC"));
        QCOMPARE(data.sourceCommit, QStringLiteral("ce9a4076"));
        QCOMPARE(data.mirrorBase, QStringLiteral("https://horizon-mirror.nikitagrimm.de/mods"));
        QVERIFY(data.hasCount());
        QCOMPARE(data.count, 5);
        QCOMPARE(data.mods.size(), 5);
        QVERIFY(data.skipped.isEmpty());
        QVERIFY(data.skippedRevoked.isEmpty());

        const auto& skins = data.mods.first();
        QCOMPARE(skins.id, QStringLiteral("skins_3d"));
        QCOMPARE(skins.name, QStringLiteral("3D Skins"));
        QCOMPARE(static_cast<int>(skins.kind), static_cast<int>(Horizon::HorizonModKind::NativeMod));
        QCOMPARE(static_cast<int>(skins.runtime), static_cast<int>(Horizon::HorizonModRuntime::Native));
        QCOMPARE(skins.summary, QStringLiteral("The outer layer of every player's skin drawn as real 3D pixels."));
        QCOMPARE(skins.authors, QStringList({ QStringLiteral("_idom_") }));
        QCOMPARE(skins.tags, QStringList({ QStringLiteral("skins"), QStringLiteral("3d-skins"), QStringLiteral("players"),
                                           QStringLiteral("cosmetic") }));
        QCOMPARE(skins.license, QStringLiteral("MIT"));
        QCOMPARE(skins.version, QStringLiteral("2.0.1"));
        QCOMPARE(skins.published, QStringLiteral("2026-11-20"));
        QCOMPARE(skins.game, QStringLiteral("26.3"));
        QCOMPARE(skins.file, QStringLiteral("skins_3d-2.0.1.hmod"));
        QCOMPARE(skins.sha256, kValidSha256);
        QVERIFY(skins.usesMixins);
        QVERIFY(skins.requiresSdk);
        QCOMPARE(skins.size, 16512);
        QCOMPARE(skins.status, QStringLiteral("cached"));
    }

    void test_loadRejectsBadInput()
    {
        Horizon::HorizonModIndex index;
        QString error;

        QVERIFY(!index.load(QByteArrayLiteral("{ not json"), &error));
        QVERIFY(!index.loaded());
        QVERIFY(!error.isEmpty());
        QVERIFY(index.data().mods.isEmpty());

        // count must match the number of valid mods
        error.clear();
        QVERIFY(!index.load(makeIndexJson(QJsonArray{ makeModEntry("solo", "mod", "wasm", "solo.hmod") }, 2), &error));
        QVERIFY(!index.loaded());
        QVERIFY(error.contains(QStringLiteral("count")));
    }

    void test_search()
    {
        Horizon::HorizonModIndex index;
        QString error;
        QVERIFY2(index.load(loadFixtureIndex(), &error), qPrintable(error));

        // by name (case-insensitive)
        QCOMPARE(idsOf(index.search(QStringLiteral("CLUMPS"))), QStringList({ QStringLiteral("clumps") }));
        // by id
        QCOMPARE(idsOf(index.search(QStringLiteral("abelha_skull"))), QStringList({ QStringLiteral("abelha_skull") }));
        // by tag
        QCOMPARE(idsOf(index.search(QStringLiteral("quests"))), QStringList({ QStringLiteral("founders_journal") }));
        QCOMPARE(idsOf(index.search(QStringLiteral("moonskull"))), QStringList({ QStringLiteral("abelha_skull") }));
        // by author
        QCOMPARE(idsOf(index.search(QStringLiteral("Jaredlll08"))), QStringList({ QStringLiteral("clumps") }));
        // several tokens must all match
        QCOMPARE(idsOf(index.search(QStringLiteral("clumps xp"))), QStringList({ QStringLiteral("clumps") }));
        QVERIFY(index.search(QStringLiteral("clumps quests")).isEmpty());
        // no match
        QVERIFY(index.search(QStringLiteral("no-such-thing")).isEmpty());
        // empty query matches everything
        QCOMPARE(index.search(QStringLiteral("")).size(), 5);
    }

    void test_filterByKind()
    {
        Horizon::HorizonModIndex index;
        QString error;
        QVERIFY2(index.load(loadFixtureIndex(), &error), qPrintable(error));

        QCOMPARE(idsOf(index.filter(Horizon::HorizonModKind::NativeMod)), QStringList({ QStringLiteral("skins_3d") }));
        QCOMPARE(idsOf(index.filter(Horizon::HorizonModKind::Mod)), QStringList({ QStringLiteral("clumps") }));
        QCOMPARE(idsOf(index.filter(Horizon::HorizonModKind::ResourcePack)),
                 QStringList({ QStringLiteral("abelha_skull") }));
        QCOMPARE(idsOf(index.filter(Horizon::HorizonModKind::Shader)), QStringList({ QStringLiteral("daybreak") }));
        QCOMPARE(idsOf(index.filter(Horizon::HorizonModKind::DataPack)),
                 QStringList({ QStringLiteral("founders_journal") }));
        QVERIFY(index.filter(Horizon::HorizonModKind::ShaderPack).isEmpty());
        QVERIFY(index.filter(Horizon::HorizonModKind::Unknown).isEmpty());
    }

    void test_installRoutes()
    {
        // installRoute only reads the mod, a loaded index is not needed
        Horizon::HorizonModIndex index;

        Horizon::HorizonMod native;
        native.id = QStringLiteral("skins_3d");
        native.kind = Horizon::HorizonModKind::NativeMod;
        native.file = QStringLiteral("skins_3d-2.0.1.hmod");
        auto route = index.installRoute(native);
        QVERIFY(route.installable);
        QCOMPARE(route.target, QStringLiteral("horizon-native-mods/skins_3d.hmod"));
        QVERIFY(route.status.isEmpty());

        Horizon::HorizonMod wasmMod;
        wasmMod.id = QStringLiteral("clumps");
        wasmMod.kind = Horizon::HorizonModKind::Mod;
        wasmMod.runtime = Horizon::HorizonModRuntime::Wasm;
        wasmMod.file = QStringLiteral("clumps.hmod");
        route = index.installRoute(wasmMod);
        QVERIFY(route.installable);
        QCOMPARE(route.target, QStringLiteral("horizon-mods/clumps.hmod"));

        Horizon::HorizonMod contentMod;
        contentMod.id = QStringLiteral("foomod");
        contentMod.kind = Horizon::HorizonModKind::Mod;
        contentMod.runtime = Horizon::HorizonModRuntime::Content;
        contentMod.file = QStringLiteral("foomod.jar");
        route = index.installRoute(contentMod);
        QVERIFY(route.installable);
        QCOMPARE(route.target, QStringLiteral("horizon-mods/foomod.jar"));

        Horizon::HorizonMod pack;
        pack.id = QStringLiteral("abelha_skull");
        pack.kind = Horizon::HorizonModKind::ResourcePack;
        pack.file = QStringLiteral("abelha_skull-1.0.0-fix.zip");
        route = index.installRoute(pack);
        QVERIFY(route.installable);
        QCOMPARE(route.target, QStringLiteral("resourcepacks/abelha_skull-1.0.0-fix.zip"));

        Horizon::HorizonMod shader;
        shader.id = QStringLiteral("daybreak");
        shader.kind = Horizon::HorizonModKind::Shader;
        shader.file = QStringLiteral("daybreak-0.4.1.hshader");
        route = index.installRoute(shader);
        QVERIFY(route.installable);
        QCOMPARE(route.target, QStringLiteral("shaderpacks/daybreak-0.4.1.hshader"));

        Horizon::HorizonMod shaderPack;
        shaderPack.id = QStringLiteral("some_shaderpack");
        shaderPack.kind = Horizon::HorizonModKind::ShaderPack;
        shaderPack.file = QStringLiteral("some_shaderpack.zip");
        route = index.installRoute(shaderPack);
        QVERIFY(route.installable);
        QCOMPARE(route.target, QStringLiteral("shaderpacks/some_shaderpack.zip"));

        Horizon::HorizonMod dataPack;
        dataPack.id = QStringLiteral("founders_journal");
        dataPack.kind = Horizon::HorizonModKind::DataPack;
        dataPack.file = QStringLiteral("founders_journal-1.1.2-beta.1.zip");
        route = index.installRoute(dataPack);
        QVERIFY(!route.installable);
        QCOMPARE(route.status, QStringLiteral("RequiresWorld"));
        QVERIFY(route.target.isEmpty());
    }

    void test_downloadUrl()
    {
        Horizon::HorizonModIndex index;
        QString error;
        QVERIFY2(index.load(loadFixtureIndex(), &error), qPrintable(error));

        // plain file name stays as-is
        const auto clumpsIt = std::find_if(index.data().mods.cbegin(), index.data().mods.cend(),
                                           [](const Horizon::HorizonMod& mod) { return mod.id == QStringLiteral("clumps"); });
        QVERIFY(clumpsIt != index.data().mods.cend());
        QCOMPARE(index.downloadUrl(*clumpsIt),
                 QStringLiteral("https://horizon-mirror.nikitagrimm.de/mods/files/clumps.hmod"));

        // mirror_base + "/files/" + percent-encoded file
        Horizon::HorizonModIndex encoded;
        QVERIFY2(encoded.load(makeIndexJson(QJsonArray{ makeModEntry("spacey", "resourcepack", "resourcepack",
                                                                     "my pack+1.zip") }),
                              &error),
                 qPrintable(error));
        QCOMPARE(encoded.data().mirrorBase, kMirrorBase);
        QCOMPARE(encoded.downloadUrl(encoded.data().mods.first()),
                 kMirrorBase + QStringLiteral("/files/my%20pack%2B1.zip"));
    }

    void test_skippedEntries()
    {
        QJsonArray mods;
        mods.append(makeModEntry(QStringLiteral("good_mod"), QStringLiteral("mod"), QStringLiteral("wasm"),
                                 QStringLiteral("good.hmod")));
        mods.append(makeModEntry(QStringLiteral("evil_traversal"), QStringLiteral("mod"), QStringLiteral("wasm"),
                                 QStringLiteral("../x")));
        mods.append(makeModEntry(QStringLiteral("evil_subdir"), QStringLiteral("mod"), QStringLiteral("wasm"),
                                 QStringLiteral("a/b")));
        mods.append(makeModEntry(QStringLiteral("evil_sha"), QStringLiteral("mod"), QStringLiteral("wasm"),
                                 QStringLiteral("evil_sha.hmod"), QStringLiteral("not-a-sha256")));
        mods.append(makeModEntry(QStringLiteral("evil_kind"), QStringLiteral("plugin"), QStringLiteral("wasm"),
                                 QStringLiteral("evil_kind.hmod")));

        Horizon::HorizonModIndex index;
        QString error;
        // count counts only the valid mods
        QVERIFY2(index.load(makeIndexJson(mods, 1), &error), qPrintable(error));
        QVERIFY(index.loaded());

        // the valid mod survived, the broken entries landed in skipped
        QCOMPARE(index.data().mods.size(), 1);
        QCOMPARE(index.data().mods.first().id, QStringLiteral("good_mod"));
        QCOMPARE(index.data().count, 1);
        QCOMPARE(index.data().skipped.size(), 4);
        for (int i = 0; i < 4; ++i) {
            QCOMPARE(index.data().skipped.at(i).index, i + 1);
            QVERIFY(index.data().skipped.at(i).reason.contains(QStringLiteral("mods[%1]").arg(i + 1)));
        }
        QVERIFY(index.data().skipped.at(0).reason.contains(QStringLiteral("plain file name")));
        QVERIFY(index.data().skipped.at(1).reason.contains(QStringLiteral("plain file name")));
        QVERIFY(index.data().skipped.at(2).reason.contains(QStringLiteral("sha256")));
        QVERIFY(index.data().skipped.at(3).reason.contains(QStringLiteral("unknown kind")));
    }

    void test_indexSizeLimit()
    {
        QCOMPARE(Horizon::HorizonModIndex::MaxIndexSizeBytes, 16 * 1024 * 1024);

        Horizon::HorizonModIndex index;
        QString error;
        QVERIFY(!index.load(QByteArray(Horizon::HorizonModIndex::MaxIndexSizeBytes + 1, 'x'), &error));
        QVERIFY(!index.loaded());
        QVERIFY(error.contains(QStringLiteral("byte limit")));

        // exactly at the limit passes the size check (and fails later as invalid JSON)
        error.clear();
        QVERIFY(!index.load(QByteArray(Horizon::HorizonModIndex::MaxIndexSizeBytes, 'x'), &error));
        QVERIFY(!error.contains(QStringLiteral("byte limit")));
    }
};

QTEST_GUILESS_MAIN(HorizonModIndexTest)

#include "HorizonModIndex_test.moc"
