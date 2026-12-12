// SPDX-License-Identifier: GPL-3.0-only

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "minecraft/auth/AccountList.h"

class AccountListSaveTest : public QObject {
    Q_OBJECT

   private slots:
    void autosaveFailureAndRecovery()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString blockerPath = dir.filePath("blocker");
        QFile blocker(blockerPath);
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();

        AccountList list;
        list.setListFilePath(blockerPath + "/accounts.json", true);
        QSignalSpy failures(&list, &AccountList::saveFailed);
        QSignalSpy changes(&list, &AccountList::listChanged);
        QSignalSpy defaults(&list, &AccountList::defaultAccountChanged);
        auto account = MinecraftAccount::createOffline("SyntheticUser");
        QVERIFY(account);

        list.addAccount(account);
        QCOMPARE(changes.count(), 1);
        QCOMPARE(failures.count(), 1);
        QVERIFY(list.takeSaveFailureNotification());
        QVERIFY(!list.takeSaveFailureNotification());

        list.setDefaultAccount(account);
        QCOMPARE(defaults.count(), 1);
        QCOMPARE(failures.count(), 1);
        QVERIFY(!list.takeSaveFailureNotification());

        list.setListFilePath(dir.filePath("accounts.json"), true);
        list.setDefaultAccount(nullptr);
        QCOMPARE(defaults.count(), 2);
        QVERIFY(!list.takeSaveFailureNotification());

        list.setListFilePath(blockerPath + "/accounts.json", true);
        list.setDefaultAccount(account);
        QCOMPARE(defaults.count(), 3);
        QCOMPARE(failures.count(), 2);
        QVERIFY(list.takeSaveFailureNotification());

        list.accountChanged();
        QCOMPARE(changes.count(), 2);
        QCOMPARE(failures.count(), 2);
        QVERIFY(!list.takeSaveFailureNotification());
    }

    void earlyFailureIsDeliveredOnlyWhileActive()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile blocker(dir.filePath("blocker"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        AccountList list;
        list.setListFilePath(dir.filePath("blocker/accounts.json"), true);
        list.accountChanged();  // Before the UI subscribes.
        QSignalSpy failures(&list, &AccountList::saveFailed);
        QVERIFY(list.takeSaveFailureNotification());
        QVERIFY(!list.takeSaveFailureNotification());
        QCOMPARE(failures.count(), 0);

        list.setListFilePath(dir.filePath("accounts.json"), true);
        list.accountChanged();
        list.setListFilePath(dir.filePath("blocker/accounts.json"), true);
        list.accountChanged();  // Another early failure, fixed before UI consumes it.
        list.setListFilePath(dir.filePath("accounts.json"), true);
        list.accountChanged();
        QVERIFY(!list.takeSaveFailureNotification());
    }
};

QTEST_GUILESS_MAIN(AccountListSaveTest)

#include "AccountListSaveTest.moc"
