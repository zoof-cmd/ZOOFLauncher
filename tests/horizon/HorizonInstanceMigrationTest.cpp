// SPDX-License-Identifier: GPL-3.0-only

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include "InstanceList.h"
#include "settings/INISettingsObject.h"

namespace {

bool writeFile(const QString& path, const QByteArray& content)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size();
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

void registerGlobalSettings(INISettingsObject& settings)
{
    for (const auto& key : { "ShowGameTime", "RecordGameTime", "PreLaunchCommand", "WrapperCommand", "PostExitCommand",
                             "ShowConsole", "AutoCloseConsole", "ShowConsoleOnError", "LogPrePostOutput",
                             "ConsoleMaxLines", "ConsoleOverflowStop" })
        settings.registerSetting(key, false);
}

bool createLegacyInstance(const QString& root)
{
    QDir dir(root);
    return dir.mkpath("legacy/horizon/saves/world") &&
           writeFile(dir.filePath("legacy/horizon/saves/world/data"), "world contents") &&
           writeFile(dir.filePath("legacy/instance.cfg"), "InstanceType=Horizon\nname=Legacy\nuuid=test-uuid\n");
}

QString instanceType(const QString& instance)
{
    QSettings settings(QDir(instance).filePath("instance.cfg"), QSettings::IniFormat);
    return settings.value("InstanceType").toString();
}

}  // namespace

class HorizonInstanceMigrationTest : public QObject {
    Q_OBJECT

   private slots:
    void migratesAndPersistsProfile()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(createLegacyInstance(root.path()));
        INISettingsObject global(QDir(root.path()).filePath("global.ini"));
        registerGlobalSettings(global);
        InstanceList list(&global, root.path());
        auto instance = list.loadInstance("legacy");
        QVERIFY(instance);
        QCOMPARE(instance->typeName(), QString("Minecraft"));

        const QDir dir(QDir(root.path()).filePath("legacy"));
        QCOMPARE(instanceType(dir.path()), QString("OneSix"));
        QVERIFY(!QFileInfo::exists(dir.filePath("horizon")));
        QCOMPARE(readFile(dir.filePath("minecraft/saves/world/data")), QByteArray("world contents"));
        const auto patch = QJsonDocument::fromJson(readFile(dir.filePath("patches/rs.horizon.json"))).object();
        QCOMPARE(patch.value("uid").toString(), QString("rs.horizon"));
        QCOMPARE(patch.value("version").toString(), QString("latest"));
        QVERIFY(patch.value("+traits").toArray().contains(QString("horizon")));
        const auto requirements = patch.value("requires").toArray();
        QCOMPARE(requirements.size(), 1);
        QCOMPARE(requirements.at(0).toObject().value("uid").toString(), QString("net.minecraft"));
        QCOMPARE(requirements.at(0).toObject().value("equals").toString(), QString("26.3"));
        const auto pack = QJsonDocument::fromJson(readFile(dir.filePath("mmc-pack.json"))).object();
        QCOMPARE(pack.value("formatVersion").toInt(), 1);
        const auto components = pack.value("components").toArray();
        QCOMPARE(components.size(), 2);
        QCOMPARE(components.at(0).toObject().value("uid").toString(), QString("net.minecraft"));
        QCOMPARE(components.at(0).toObject().value("version").toString(), QString("26.3"));
        QCOMPARE(components.at(1).toObject().value("uid").toString(), QString("rs.horizon"));
    }

    void conflictingProfilePreservesTypeAndFiles()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(createLegacyInstance(root.path()));
        const QDir dir(QDir(root.path()).filePath("legacy"));
        const QByteArray existing("{\"formatVersion\":1,\"components\":[],\"userData\":\"keep\"}\n");
        QVERIFY(writeFile(dir.filePath("mmc-pack.json"), existing));
        INISettingsObject global(QDir(root.path()).filePath("global.ini"));
        registerGlobalSettings(global);
        InstanceList list(&global, root.path());
        auto instance = list.loadInstance("legacy");
        QVERIFY(instance);
        QCOMPARE(instance->typeName(), QString("Null"));
        QCOMPARE(instanceType(dir.path()), QString("Horizon"));
        QCOMPARE(readFile(dir.filePath("mmc-pack.json")), existing);
        QCOMPARE(readFile(dir.filePath("horizon/saves/world/data")), QByteArray("world contents"));
        QVERIFY(!QFileInfo::exists(dir.filePath("minecraft")));
        QVERIFY(!QFileInfo::exists(dir.filePath("patches/rs.horizon.json")));
    }

    void resumesAfterFolderAndPatchWereSaved()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        QVERIFY(createLegacyInstance(root.path()));
        INISettingsObject global(QDir(root.path()).filePath("global.ini"));
        registerGlobalSettings(global);
        InstanceList list(&global, root.path());
        const QDir dir(QDir(root.path()).filePath("legacy"));
        {
            auto instance = list.loadInstance("legacy");
            QVERIFY(instance);
            QCOMPARE(instance->typeName(), QString("Minecraft"));
        }
        const QString patchPath = dir.filePath("patches/rs.horizon.json");
        const auto patch = readFile(patchPath);
        QVERIFY(!patch.isEmpty());
        QVERIFY(QFile::remove(dir.filePath("mmc-pack.json")));
        {
            QSettings config(dir.filePath("instance.cfg"), QSettings::IniFormat);
            config.setValue("InstanceType", "Horizon");
            config.sync();
            QCOMPARE(config.status(), QSettings::NoError);
        }
        auto instance = list.loadInstance("legacy");
        QVERIFY(instance);
        QCOMPARE(instance->typeName(), QString("Minecraft"));
        QCOMPARE(instanceType(dir.path()), QString("OneSix"));
        QCOMPARE(readFile(patchPath), patch);
        QCOMPARE(readFile(dir.filePath("minecraft/saves/world/data")), QByteArray("world contents"));
        QVERIFY(!readFile(dir.filePath("mmc-pack.json")).isEmpty());
    }
};

QTEST_GUILESS_MAIN(HorizonInstanceMigrationTest)
#include "HorizonInstanceMigrationTest.moc"
