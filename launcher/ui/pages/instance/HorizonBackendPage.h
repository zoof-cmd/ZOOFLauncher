// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>

#include "tasks/Task.h"
#include "ui/pages/BasePage.h"

class HorizonInstance;
class QLabel;
class QPlainTextEdit;
class QPushButton;

class HorizonBackendPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit HorizonBackendPage(HorizonInstance* inst, QWidget* parent = nullptr);

    QString displayName() const override { return tr("Horizon Backend"); }
    QIcon icon() const override { return QIcon::fromTheme("java"); }
    QString id() const override { return "horizon-backend"; }
    QString helpPage() const override { return QString(); }

    void openedImpl() override;

   private:
    void refresh();
    void installOfflineArchive();
    void installOnlineVersion();
    void prepare();
    void signIn();
    void buildNativeMods();
    void openInstanceFolder();

    bool ensureBackend();
    void runCli(const QStringList& arguments, const QString& description, bool nativeBuild = false);
    void runTask(Task::Ptr task);
    void appendLog(const QString& line);
    void updateActions();

    HorizonInstance* m_inst;
    Task::Ptr m_task;

    QLabel* m_backendValue = nullptr;
    QLabel* m_homeValue = nullptr;
    QLabel* m_launcherHomeValue = nullptr;
    QPlainTextEdit* m_log = nullptr;
    QList<QPushButton*> m_buttons;
};
