// SPDX-License-Identifier: GPL-3.0-only

#include <algorithm>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QStringList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include <horizon/HorizonModIndex.h>
#include <modplatform/ModIndex.h>
#include <modplatform/horizon/HorizonMirrorAPI.h>
#include <modplatform/horizon/CustomModSourceAPI.h>

namespace {

QStringList idsOf(const QList<ModPlatform::IndexedPack::Ptr>& packs)
{
    QStringList ids;
    for (const auto& pack : packs) {
        ids.append(pack->addonId.toString());
    }
    return ids;
}

const Horizon::HorizonMod* findMod(const Horizon::HorizonModIndex& index, const QString& id)
{
    const auto& mods = index.data().mods;
    const auto it = std::find_if(mods.cbegin(), mods.cend(), [&id](const Horizon::HorizonMod& mod) { return mod.id == id; });
    return it == mods.cend() ? nullptr : &*it;
}

}  // namespace

class HorizonMirrorAPITest : public QObject {
    Q_OBJECT

   private slots:
    void initTestCase();
    void test_typesAndPackData();
    void test_sorting();
    void test_search();
    void test_offset();
    void test_customSourcesKeepDownloadOriginAfterSorting();
    void test_horizonPagination();
    void test_customSourceDownloads_data();
    void test_customSourceDownloads();
    void test_customSourceCancellation();
    void test_officialSchema();
    void test_realOfficialSchemaWhenProvided();
    void test_legacySchemaField();

   private:
    void checkPack(const ModPlatform::IndexedPack::Ptr& pack) const;

    Horizon::HorizonModIndex m_index;
};

void HorizonMirrorAPITest::test_legacySchemaField()
{
    QFile file(QFINDTESTDATA("../testdata/HorizonMirrorAPI/index.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(file.readAll()).object();
    root.insert("schema", 1);
    Horizon::HorizonModIndex index;
    QString error;
    QVERIFY2(index.load(QJsonDocument(root).toJson(), &error), qPrintable(error));
    QVERIFY(!index.data().officialSchema);
    QCOMPARE(index.data().mods.size(), 5);
    const auto packs = HorizonMirrorAPI::packsFrom(index, ModPlatform::ResourceType::Mod, {}, "name", 0);
    QCOMPARE(packs.size(), 3);
}

void HorizonMirrorAPITest::test_realOfficialSchemaWhenProvided()
{
    const auto path = qgetenv("HORIZON_TEST_REAL_INDEX");
    if (path.isEmpty())
        return;
    QFile file(QString::fromLocal8Bit(path));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto bytes = file.readAll();
    const auto revoked = QJsonDocument::fromJson(bytes).object().value("revoked").toArray();
    Horizon::HorizonModIndex index;
    QString error;
    QVERIFY2(index.load(bytes, &error), qPrintable(error));
    QVERIFY(index.data().officialSchema);
    QVERIFY(!index.data().mods.isEmpty());
    for (const QString game : { "26.4.1", "26.3" }) {
        QStringList ids;
        for (int offset = 0;; offset += HorizonMirrorAPI::pageSize) {
            const auto page = HorizonMirrorAPI::packsFrom(index, ModPlatform::ResourceType::Mod, {}, "name", offset, nullptr, game);
            if (page.isEmpty())
                break;
            for (const auto& pack : page) {
                QCOMPARE(pack->versions.first().mcVersion, QStringList{ game });
                QVERIFY(!ids.contains(pack->addonId.toString()));
                ids << pack->addonId.toString();
            }
        }
        qInfo() << game << "ordinary mods:" << ids.size();
    }
    for (const auto& mod : index.data().mods) {
        QVERIFY(mod.game == "26.3" || mod.game == "26.4.1");
        QVERIFY(mod.kind != Horizon::HorizonModKind::NativeMod);
        QVERIFY(index.downloadUrl(mod).startsWith("https://"));
        QCOMPARE(mod.sha256.size(), 64);
        for (const auto& value : revoked) {
            const auto entry = value.toObject();
            QVERIFY(entry.value("sha256").toString() != mod.sha256);
            if (entry.value("id").toString() == mod.id) {
                QVERIFY(entry.contains("sha256") || entry.contains("version"));
                QVERIFY(entry.value("version").toString() != mod.version);
            }
        }
    }
}

void HorizonMirrorAPITest::test_officialSchema()
{
    const QString hashA(64, QLatin1Char('a'));
    const QString hashB(64, QLatin1Char('b'));
    const QString hashC(64, QLatin1Char('c'));
    auto version = [](QString number, QString hash, QString game = "26.3", QString api = "0.2",
                      QString url = "https://example.org/release/mod.hmod", QString name = "mod.hmod") {
        return QJsonObject{ { "version", number }, { "published", "2026-11-22" }, { "game", game }, { "api", api },
                            { "file", QJsonObject{ { "name", name }, { "url", url }, { "size", 123 }, { "sha256", hash } } } };
    };
    auto project = [](QString id, QString kind, QJsonArray versions) {
        return QJsonObject{ { "id", id }, { "kind", kind }, { "name", id }, { "summary", "summary" },
                            { "authors", QJsonArray{ "author" } }, { "categories", QJsonArray{} },
                            { "tags", QJsonArray{} }, { "license", "MIT" }, { "versions", versions } };
    };
    QJsonObject root{ { "schema", 1 }, { "generated", "2026-11-22T00:00:00Z" },
        { "revoked", QJsonArray{ QJsonObject{ { "id", "gone" } },
                                  QJsonObject{ { "id", "normal" }, { "version", "3" } },
                                  QJsonObject{ { "id", "normal" }, { "sha256", hashB } } } },
        { "projects", QJsonArray{
            project("gone", "mod", QJsonArray{ version("1", hashC) }),
            project("normal", "mod", QJsonArray{ version("3", hashA), version("2", hashB),
                                                   version("4", hashA, "26.4"), version("5", hashA, "26.3", "unknown"),
                                                   version("1", hashC) }),
            project("native", "native-mod", QJsonArray{ version("1", hashC) }),
            project("shader", "shader", QJsonArray{ version("1", hashC, "26.4.1", "0.2", "https://example.org/a.hshader", "a.hshader") }),
            project("same_hash", "mod", QJsonArray{ version("1", hashB) }),
            project("http", "mod", QJsonArray{ version("1", hashC, "26.3", "0.2", "http://example.org/mod.hmod") }),
            project("traversal", "mod", QJsonArray{ version("1", hashC, "26.3", "0.2", "https://example.org/mod.hmod", "../mod.hmod") }),
            project("bad_hash", "mod", QJsonArray{ version("1", "bad") })
        } } };

    Horizon::HorizonModIndex index;
    QString error;
    QVERIFY2(index.load(QJsonDocument(root).toJson(), &error), qPrintable(error));
    QVERIFY(index.data().officialSchema);
    QCOMPARE(index.data().mods.size(), 2);
    QCOMPARE(index.data().mods.first().id, QStringLiteral("normal"));
    QCOMPARE(index.data().mods.first().version, QStringLiteral("1"));
    QCOMPARE(index.downloadUrl(index.data().mods.first()), QStringLiteral("https://example.org/release/mod.hmod"));
    const auto packs = CustomModSourceAPI::packsFrom({ index.data() }, ModPlatform::ResourceType::Mod, {}, "name", 0);
    QCOMPARE(packs.size(), 1);
    QCOMPARE(packs.first()->versions.first().downloadUrl, index.downloadUrl(index.data().mods.first()));
    QCOMPARE(packs.first()->versions.first().hash, hashC);
    QCOMPARE(packs.first()->versions.first().hash_type, QStringLiteral("sha256"));
    const auto primary = HorizonMirrorAPI::packsFrom(index, ModPlatform::ResourceType::Mod, {}, "name", 0);
    QCOMPARE(primary.size(), 1);
    QCOMPARE(primary.first()->versions.first().downloadUrl, index.downloadUrl(index.data().mods.first()));
    const auto shaders = CustomModSourceAPI::packsFrom({ index.data() }, ModPlatform::ResourceType::ShaderPack, {}, "name", 0);
    QCOMPARE(shaders.size(), 1);
    QCOMPARE(shaders.first()->versions.first().fileId.toString(), QStringLiteral("shader"));
    QCOMPARE(shaders.first()->versions.first().mcVersion, QStringList{ "26.4.1" });

    root["projects"] = QJsonArray{ project("normal", "mod", QJsonArray{ version("1", hashA), version("2", hashC, "26.4.1"),
                                                                       version("0", hashA, "26.4.1") }) };
    QVERIFY2(index.load(QJsonDocument(root).toJson(), &error), qPrintable(error));
    QCOMPARE(index.data().mods.size(), 2);
    QCOMPARE(index.data().mods.last().version, QString("2"));
    const auto current = HorizonMirrorAPI::packsFrom(index, ModPlatform::ResourceType::Mod, {}, "name", 0, nullptr, "26.4.1");
    QCOMPARE(current.size(), 1);
    QCOMPARE(current.first()->versions.first().hash, hashC);
    const auto legacy = CustomModSourceAPI::packsFrom({ index.data() }, ModPlatform::ResourceType::Mod, {}, "name", 0, "26.3");
    QCOMPARE(legacy.size(), 1);
    QCOMPARE(legacy.first()->versions.first().hash, hashA);
    QCOMPARE(HorizonMirrorAPI::indexUrl({}, "26.4.1"), QString("https://horizon-rust.github.io/horizon-mods/index.json"));
    QCOMPARE(HorizonMirrorAPI::indexUrl("https://example.org/index.json", "26.4.1"), QString("https://example.org/index.json"));

    root.insert("revoked", QJsonArray{ QJsonObject{ { "id", "normal" }, { "sha256", 42 } } });
    QVERIFY(!index.load(QJsonDocument(root).toJson(), &error));
    QVERIFY(index.data().mods.isEmpty());
    root.remove("revoked");
    QVERIFY(!index.load(QJsonDocument(root).toJson(), &error));
    root.insert("schema", 2);
    QVERIFY(!index.load(QJsonDocument(root).toJson(), &error));
}

void HorizonMirrorAPITest::initTestCase()
{
    const QString fixture = QFINDTESTDATA("../testdata/HorizonMirrorAPI/index.json");
    QVERIFY(!fixture.isEmpty());

    QFile file(fixture);
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.errorString()));

    QString error;
    QVERIFY2(m_index.load(file.readAll(), &error), qPrintable(error));
    QCOMPARE(m_index.data().mods.size(), 5);
}

void HorizonMirrorAPITest::checkPack(const ModPlatform::IndexedPack::Ptr& pack) const
{
    QVERIFY(pack != nullptr);
    const auto* source = findMod(m_index, pack->addonId.toString());
    QVERIFY(source != nullptr);

    QCOMPARE(static_cast<int>(pack->provider), static_cast<int>(ModPlatform::ResourceProvider::HORIZON));
    QCOMPARE(pack->addonId.toString(), source->id);
    QVERIFY(pack->versionsLoaded);
    QCOMPARE(pack->versions.size(), 1);

    const auto& version = pack->versions.constFirst();
    QCOMPARE(version.downloadUrl, m_index.downloadUrl(*source));
    QCOMPARE(version.downloadUrl, QStringLiteral("https://example.org/mods/files/") + source->file);
    QCOMPARE(version.hash_type, QStringLiteral("sha256"));
    QCOMPARE(version.hash, source->sha256);
    QCOMPARE(version.fileName, source->file);

    switch (source->kind) {
        case Horizon::HorizonModKind::NativeMod:
            QCOMPARE(version.fileId.toString(), QStringLiteral("native-mod"));
            break;
        case Horizon::HorizonModKind::Mod:
            QCOMPARE(version.fileId.toString(), QStringLiteral("mod"));
            break;
        default:
            QCOMPARE(version.fileId.toString(), Horizon::toString(source->kind));
            break;
    }

    if (source->kind == Horizon::HorizonModKind::Mod || source->kind == Horizon::HorizonModKind::NativeMod) {
        QCOMPARE(static_cast<int>(version.loaders.toInt()), static_cast<int>(ModPlatform::Horizon));
    } else {
        QCOMPARE(version.loaders.toInt(), 0);
    }
}

void HorizonMirrorAPITest::test_typesAndPackData()
{
    const auto mods = HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QString(), QStringLiteral("name"), 0);
    QCOMPARE(mods.size(), 3);
    for (const auto& pack : mods) {
        checkPack(pack);
    }

    const auto resourcePacks =
        HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::ResourcePack, QString(), QStringLiteral("name"), 0);
    QCOMPARE(resourcePacks.size(), 1);
    checkPack(resourcePacks.constFirst());

    const auto shaderPacks =
        HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::ShaderPack, QString(), QStringLiteral("name"), 0);
    QCOMPARE(shaderPacks.size(), 1);
    checkPack(shaderPacks.constFirst());

    QVERIFY(HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::DataPack, QString(), QStringLiteral("name"), 0).isEmpty());
}

void HorizonMirrorAPITest::test_sorting()
{
    const auto byName =
        HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QString(), QStringLiteral("name"), 0);
    QCOMPARE(idsOf(byName),
             QStringList({ QStringLiteral("native_mod"), QStringLiteral("zeta_mod"), QStringLiteral("alpha_mod") }));

    const auto newest =
        HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QString(), QStringLiteral("newest"), 0);
    QCOMPARE(idsOf(newest),
             QStringList({ QStringLiteral("native_mod"), QStringLiteral("alpha_mod"), QStringLiteral("zeta_mod") }));
}

void HorizonMirrorAPITest::test_search()
{
    const auto bySummary = HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QStringLiteral("lUmInOuS"),
                                                       QStringLiteral("name"), 0);
    QCOMPARE(idsOf(bySummary), QStringList({ QStringLiteral("zeta_mod") }));

    const auto byTag = HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QStringLiteral("mIxInSrEaDy"),
                                                   QStringLiteral("name"), 0);
    QCOMPARE(idsOf(byTag), QStringList({ QStringLiteral("native_mod") }));

    QVERIFY(HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QStringLiteral("no_such_project"),
                                        QStringLiteral("name"), 0)
                .isEmpty());
}

void HorizonMirrorAPITest::test_offset()
{
    QCOMPARE(HorizonMirrorAPI::pageSize, 25);

    const auto secondPage =
        HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QString(), QStringLiteral("name"), 1);
    QCOMPARE(idsOf(secondPage), QStringList({ QStringLiteral("zeta_mod"), QStringLiteral("alpha_mod") }));

    QVERIFY(HorizonMirrorAPI::packsFrom(m_index, ModPlatform::ResourceType::Mod, QString(), QStringLiteral("name"), 3).isEmpty());
}

void HorizonMirrorAPITest::test_customSourcesKeepDownloadOriginAfterSorting()
{
    auto first = m_index.data();
    auto second = m_index.data();
    first.mirrorBase = QStringLiteral("https://first.example");
    second.mirrorBase = QStringLiteral("https://second.example");
    first.mods = { first.mods.constLast() };
    second.mods = { second.mods.constFirst() };
    first.mods[0].name = QStringLiteral("Z");
    second.mods[0].name = QStringLiteral("A");
    first.mods[0].kind = Horizon::HorizonModKind::Mod;
    second.mods[0].kind = Horizon::HorizonModKind::Mod;

    const auto packs = CustomModSourceAPI::packsFrom({ first, second }, ModPlatform::ResourceType::Mod, {}, QStringLiteral("name"), 0);
    QCOMPARE(packs.size(), 2);
    QVERIFY(packs[0]->versions[0].downloadUrl.startsWith(second.mirrorBase + "/files/"));
    QVERIFY(packs[1]->versions[0].downloadUrl.startsWith(first.mirrorBase + "/files/"));
}

void HorizonMirrorAPITest::test_horizonPagination()
{
    QFile fixture(QFINDTESTDATA("../testdata/HorizonMirrorAPI/index.json"));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    auto root = QJsonDocument::fromJson(fixture.readAll()).object();
    const auto templateMod = root.value("mods").toArray().first().toObject();
    QJsonArray mods;
    QStringList expected;
    for (int i = 0; i < 60; ++i) {
        auto mod = templateMod;
        const QString id = QStringLiteral("mod_%1").arg(i, 2, 10, QLatin1Char('0'));
        mod["id"] = id;
        mod["name"] = id;
        mod["file"] = id + ".hmod";
        mods.append(mod);
        expected.append(id);
    }
    root["mods"] = mods;
    root["count"] = mods.size();
    Horizon::HorizonModIndex index;
    QString error;
    QVERIFY2(index.load(QJsonDocument(root).toJson(), &error), qPrintable(error));
    QCOMPARE(index.data().mods.size(), 60);

    for (bool custom : { false, true }) {
        QStringList actual;
        for (int offset : { 0, 25, 50, 75 }) {
            const auto packs = custom
                ? CustomModSourceAPI::packsFrom({ index.data() }, ModPlatform::ResourceType::Mod, {}, QStringLiteral("name"), offset)
                : HorizonMirrorAPI::packsFrom(index, ModPlatform::ResourceType::Mod, {}, QStringLiteral("name"), offset);
            QCOMPARE(packs.size(), offset < 50 ? 25 : offset == 50 ? 10 : 0);
            actual.append(idsOf(packs));
        }
        QCOMPARE(actual, expected);
    }
}

void HorizonMirrorAPITest::test_customSourceDownloads_data()
{
    QTest::addColumn<QStringList>("paths");
    QTest::addColumn<int>("expectedPacks");
    QTest::addColumn<bool>("partial");
    QTest::newRow("all succeed") << QStringList{ "/good", "/good" } << 6 << false;
    QTest::newRow("unavailable") << QStringList{ "/good", "/missing" } << 3 << true;
    QTest::newRow("invalid JSON") << QStringList{ "/good", "/bad" } << 3 << true;
    QTest::newRow("all fail") << QStringList{ "/missing", "/bad" } << 0 << false;
    QTest::newRow("all unavailable") << QStringList{ "/missing", "/missing" } << 0 << false;
    QTest::newRow("all invalid") << QStringList{ "/bad", "/bad" } << 0 << false;
}

void HorizonMirrorAPITest::test_customSourceDownloads()
{
    QFETCH(QStringList, paths);
    QFETCH(int, expectedPacks);
    QFETCH(bool, partial);

    QFile fixture(QFINDTESTDATA("../testdata/HorizonMirrorAPI/index.json"));
    QVERIFY(fixture.open(QIODevice::ReadOnly));
    const QByteArray json = fixture.readAll();
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    connect(&server, &QTcpServer::newConnection, &server, [&server, json] {
        while (auto* socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, json] {
                if (socket->property("answered").toBool() || !socket->canReadLine())
                    return;
                socket->setProperty("answered", true);
                const QByteArray request = socket->readLine();
                const bool missing = request.contains("/missing");
                const QByteArray body = missing ? QByteArray("missing") : request.contains("/bad") ? QByteArray("{") : json;
                const QByteArray status = missing ? "404 Not Found" : "200 OK";
                socket->write("HTTP/1.1 " + status + "\r\nContent-Length: " + QByteArray::number(body.size()) +
                              "\r\nConnection: close\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        }
    });
    QStringList urls;
    for (const auto& path : paths)
        urls << QStringLiteral("http://127.0.0.1:%1%2?token=secret").arg(server.serverPort()).arg(path);

    QNetworkAccessManager network;
    ResourceAPI::SearchArgs args;
    args.type = ModPlatform::ResourceType::Mod;
    int succeeded = 0, failed = 0, aborted = 0, packCount = -1;
    QString error;
    ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks;
    callbacks.on_succeed = [&](auto& packs) { ++succeeded; packCount = packs.size(); };
    callbacks.on_fail = [&](const QString& reason, int code) {
        ++failed;
        error = reason;
        QCOMPARE(code, CustomModSourceAPI::SourceFailureCode);
    };
    callbacks.on_abort = [&] { ++aborted; };
    auto task = CustomModSourceAPI::searchSources(args, callbacks, urls, &network);
    QSignalSpy finished(task.get(), &Task::finished);
    QSignalSpy warnings(task.get(), &Task::warningLogged);
    task->start();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 10000);
    QCOMPARE(succeeded, expectedPacks ? 1 : 0);
    QCOMPARE(failed, expectedPacks ? 0 : 1);
    QCOMPARE(aborted, 0);
    if (expectedPacks)
        QCOMPARE(packCount, expectedPacks);
    QCOMPARE(warnings.count(), partial ? 1 : 0);
    QVERIFY(!error.contains("secret"));
    if (partial)
        QVERIFY(!warnings.first().first().toString().contains("secret"));

    // Tasks and their downloads use deleteLater; destroy them while their network manager is still alive.
    task.reset();
    for (int i = 0; i < 4; ++i)
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void HorizonMirrorAPITest::test_customSourceCancellation()
{
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QNetworkAccessManager network;
    ResourceAPI::SearchArgs args;
    int succeeded = 0, failed = 0, aborted = 0;
    ResourceAPI::Callback<QList<ModPlatform::IndexedPack::Ptr>> callbacks;
    callbacks.on_succeed = [&](auto&) { ++succeeded; };
    callbacks.on_fail = [&](const QString&, int) { ++failed; };
    callbacks.on_abort = [&] { ++aborted; };
    const QString url = QStringLiteral("http://127.0.0.1:%1/wait").arg(server.serverPort());
    auto task = CustomModSourceAPI::searchSources(args, callbacks, { url }, &network);
    QSignalSpy finished(task.get(), &Task::finished);
    QSignalSpy warnings(task.get(), &Task::warningLogged);
    task->start();
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 10000);
    QVERIFY(task->abort());
    QCoreApplication::processEvents();
    QCOMPARE(finished.count(), 1);
    QCOMPARE(task->getState(), Task::State::AbortedByUser);
    QCOMPARE(succeeded, 0);
    QCOMPARE(failed, 0);
    QCOMPARE(aborted, 1);
    QCOMPARE(warnings.count(), 0);
    task.reset();
    for (int i = 0; i < 4; ++i)
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

QTEST_GUILESS_MAIN(HorizonMirrorAPITest)

#include "HorizonMirrorAPITest.moc"
