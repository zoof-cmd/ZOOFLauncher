// SPDX-License-Identifier: GPL-3.0-only

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QDateTime>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QTest>

#include <horizon/HorizonBuilds.h>

class HorizonReleasePickTest : public QObject {
    Q_OBJECT

private slots:
    void signedList()
    {
        QFile file(QFINDTESTDATA("testdata/releases.json"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        QString error;
        const auto list = Horizon::parseReleasesList(bytes, &error);
        QVERIFY2(list, qPrintable(error));
        for (const QString asset : { "horizon-linux-x86_64.tar.gz", "horizon-windows-x64.zip" }) {
            const auto builds = Horizon::playableReleases(*list, asset, "26.4.1");
            QCOMPARE(builds.size(), 2);
            QCOMPARE(builds.first().tag, QString("nightly-2026-12-25-0342a42"));
            QVERIFY(!Horizon::pickRelease(*list, true, asset, "26.3", builds.first().tag));
            QVERIFY(!Horizon::pickRelease(*list, false, asset, "26.3"));
            auto mixed = *list;
            auto real = builds.first();
            real.tag = "v0.2.98";
            mixed.tags.prepend(real);
            const auto stable = Horizon::pickRelease(mixed, true, asset, "26.4.1");
            const auto nightly = Horizon::pickRelease(mixed, false, asset, "26.4.1");
            QVERIFY(stable && nightly);
            QCOMPARE(stable->tag, real.tag);
            QCOMPARE(nightly->tag, builds.first().tag);
        }
        auto envelope = QJsonDocument::fromJson(bytes).object();
        const auto payload = QByteArray::fromBase64(envelope.value("payload").toString().toLatin1());
        envelope["payload"] = QString::fromLatin1((payload + " ").toBase64());
        QVERIFY(!Horizon::parseReleasesList(QJsonDocument(envelope).toJson()));
        envelope["payload"] = QString::fromLatin1(payload.toBase64());
        envelope["signatures"] = QJsonArray{ QString::fromLatin1(QByteArray(64, 'x').toBase64()) };
        QVERIFY(!Horizon::parseReleasesList(QJsonDocument(envelope).toJson()));
        QVERIFY(!Horizon::parseReleasesPayload(QByteArray(payload).replace("https://", "http://")));
        QVERIFY(!Horizon::parseReleasesPayload(QByteArray(payload).replace("\"sums\": \"", "\"sums\": \"X")));
        QCOMPARE(Horizon::fillUrl("https://x/{tag}/{file}", "a/b@+", "a b"), QString("https://x/a%2Fb@+/a%20b"));
    }

    void signedChecksums()
    {
        Horizon::Release r;
        const QByteArray hash(64, 'a');
        const auto sums = hash + "  game.zip\n";
        r.sums = QString::fromLatin1(QCryptographicHash::hash(sums, QCryptographicHash::Sha256).toHex());
        r.files["game.zip"].sha256 = QString::fromLatin1(hash);
        QVERIFY(Horizon::validSums(sums, r, "game.zip"));
        QVERIFY(!Horizon::validSums(sums + "\n", r, "game.zip"));
        r.files["game.zip"].sha256.fill('b');
        QVERIFY(!Horizon::validSums(sums, r, "game.zip"));
    }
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

QTEST_GUILESS_MAIN(HorizonReleasePickTest)

#include "HorizonReleasePickTest.moc"
