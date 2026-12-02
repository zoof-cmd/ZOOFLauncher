// SPDX-License-Identifier: GPL-3.0-only

#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

#include <horizon/HorizonGameLaunch.h>

class HorizonGameLaunchTest : public QObject {
    Q_OBJECT

   private slots:
    void test_sessionJson_format()
    {
        const QString name = QStringLiteral("TestUser");
        const QString uuid = QStringLiteral("123E4567-E89B-12D3-A456-426614174000");  // with dashes and uppercase
        const QString accessToken = QStringLiteral("access_token_123");

        QJsonParseError parseError;
        const QJsonDocument doc = QJsonDocument::fromJson(Horizon::sessionJson(name, uuid, accessToken), &parseError);
        QCOMPARE(parseError.error, QJsonParseError::NoError);
        QVERIFY(doc.isObject());

        const QJsonObject obj = doc.object();
        QCOMPARE(obj["name"].toString(), name);
        QCOMPARE(obj["uuid"].toString(), QStringLiteral("123e4567e89b12d3a456426614174000"));  // no dashes, lowercase
        QCOMPARE(obj["access_token"].toString(), accessToken);
        QCOMPARE(obj["user_type"].toString(), QStringLiteral("msa"));
        QCOMPARE(obj.size(), 4);
    }
};

QTEST_GUILESS_MAIN(HorizonGameLaunchTest)

#include "HorizonGameLaunchTest.moc"
