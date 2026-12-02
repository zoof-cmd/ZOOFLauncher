// SPDX-License-Identifier: GPL-3.0-only

#include <QAbstractSocket>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QTest>
#include <QUrl>

#include <horizon/HorizonElyDiscovery.h>

class HorizonElyDiscoveryTest : public QObject {
    Q_OBJECT

   private slots:
    void test_document();
    void test_serverGetReturnsDocument();
    void test_serverPostReturns405();
};

namespace {

QJsonValue valueAt(const QJsonObject& root, const QString& path)
{
    QJsonValue current = root;
    const QStringList keys = path.split(QLatin1Char('.'));
    for (const QString& key : keys)
        current = current.toObject().value(key);
    return current;
}

}  // namespace

void HorizonElyDiscoveryTest::test_document()
{
    const QByteArray raw = Horizon::elyDiscoveryDocument();

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &parseError);
    QVERIFY2(parseError.error == QJsonParseError::NoError, qPrintable(parseError.errorString()));
    QVERIFY(doc.isObject());

    const QJsonObject root = doc.object();

    QCOMPARE(valueAt(root, QStringLiteral("discovery.session.endpoints.join.uri")).toString(),
             QStringLiteral("https://authserver.ely.by/session/join"));
    QCOMPARE(valueAt(root, QStringLiteral("discovery.session.endpoints.verify.uri")).toString(),
             QStringLiteral("https://authserver.ely.by/session/hasJoined"));
    QVERIFY(
        valueAt(root, QStringLiteral("discovery.session.endpoints.getProfileById.uri")).toString().contains(QStringLiteral("{profileId}")));
    QVERIFY(valueAt(root, QStringLiteral("discovery.profiles.endpoints.getByName.uri")).toString().contains(QStringLiteral("{name}")));

    const QJsonArray validUris = valueAt(root, QStringLiteral("discovery.profiles.endpoints.getTexture.validUris")).toArray();
    QVERIFY(!validUris.isEmpty());
    QVERIFY(validUris.contains(QJsonValue(QStringLiteral("http://ely.by/"))));
}

void HorizonElyDiscoveryTest::test_serverGetReturnsDocument()
{
    Horizon::ElyDiscoveryServer server;
    QString error;
    QVERIFY2(server.start(&error), qPrintable(error));

    const QUrl url = server.url();
    QVERIFY(url.isValid());
    QCOMPARE(url.host(), QStringLiteral("127.0.0.1"));

    QTcpSocket socket;
    socket.connectToHost(QHostAddress(url.host()), static_cast<quint16>(url.port()));
    QTRY_VERIFY_WITH_TIMEOUT(socket.state() == QAbstractSocket::ConnectedState, 5000);

    socket.write(QByteArrayLiteral("GET /minecraft/client HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n"));

    // The server and the client share one thread; QTRY processes events so the server can answer.
    QTRY_VERIFY_WITH_TIMEOUT(socket.state() == QAbstractSocket::UnconnectedState, 5000);

    const QByteArray response = socket.readAll();
    QVERIFY(response.startsWith("HTTP/1.1 200 OK"));

    const qsizetype headerEnd = response.indexOf("\r\n\r\n");
    QVERIFY(headerEnd >= 0);
    QCOMPARE(response.mid(headerEnd + 4), Horizon::elyDiscoveryDocument());
}

void HorizonElyDiscoveryTest::test_serverPostReturns405()
{
    Horizon::ElyDiscoveryServer server;
    QString error;
    QVERIFY2(server.start(&error), qPrintable(error));

    const QUrl url = server.url();
    QVERIFY(url.isValid());

    QTcpSocket socket;
    socket.connectToHost(QHostAddress(url.host()), static_cast<quint16>(url.port()));
    QTRY_VERIFY_WITH_TIMEOUT(socket.state() == QAbstractSocket::ConnectedState, 5000);

    socket.write(QByteArrayLiteral("POST /minecraft/client HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Length: 0\r\n\r\n"));

    QTRY_VERIFY_WITH_TIMEOUT(socket.state() == QAbstractSocket::UnconnectedState, 5000);

    const QByteArray response = socket.readAll();
    QVERIFY(response.startsWith("HTTP/1.1 405 Method Not Allowed"));
}

QTEST_GUILESS_MAIN(HorizonElyDiscoveryTest)

#include "HorizonElyDiscoveryTest.moc"
