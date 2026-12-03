// SPDX-License-Identifier: GPL-3.0-only

#include <algorithm>

#include <QFile>
#include <QStringList>
#include <QTest>

#include <horizon/HorizonModIndex.h>
#include <modplatform/ModIndex.h>
#include <modplatform/horizon/HorizonMirrorAPI.h>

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

   private:
    void checkPack(const ModPlatform::IndexedPack::Ptr& pack) const;

    Horizon::HorizonModIndex m_index;
};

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

QTEST_GUILESS_MAIN(HorizonMirrorAPITest)

#include "HorizonMirrorAPITest.moc"
