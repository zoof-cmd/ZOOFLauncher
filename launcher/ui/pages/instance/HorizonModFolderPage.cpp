// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonModFolderPage.h"

#include <QFile>
#include <QMessageBox>
#include <QPushButton>

#include "Application.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/PackProfile.h"
#include "minecraft/mod/HorizonModFolderModel.h"
#include "modplatform/horizon/HorizonCheckUpdate.h"
#include "settings/SettingsObject.h"
#include "tasks/ConcurrentTask.h"
#include "ui/dialogs/CustomMessageBox.h"
#include "ui/dialogs/ProgressDialog.h"
#include "ui_ExternalResourcesPage.h"

namespace Horizon {

bool askNativeModConsent(QWidget* parent)
{
    auto settings = APPLICATION->settings();
    if (settings->get("HorizonNativeModsAllowed").toBool())
        return true;

    QMessageBox box(QMessageBox::Warning, QObject::tr("Allow native mods?"),
                    QObject::tr("Native mods are Rust code that is compiled and run without a sandbox, with all the rights of your "
                                "user account. Only install native mods from sources you trust.\n\n"
                                "Allow native mods? You won't be asked again."),
                    QMessageBox::NoButton, parent);
    auto* allow = box.addButton(QObject::tr("Allow"), QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() != allow)
        return false;
    settings->set("HorizonNativeModsAllowed", true);
    return true;
}

}  // namespace Horizon

HorizonModFolderPage::HorizonModFolderPage(MinecraftInstance* inst, HorizonModFolderModel* model, bool native, QWidget* parent)
    : ModFolderPage(inst, model, parent), m_native(native)
{
    m_fileSelectionFilter = "%1 (*.hmod)";
    model->setNativeConsent([this] { return Horizon::askNativeModConsent(this); });

    // Horizon mods come from Horizon's mod index and GitHub releases, not from Modrinth or CurseForge: the
    // platform's version and metadata actions don't apply, and Java mod configs don't exist.
    for (auto* action : { ui->actionChangeVersion, ui->actionExportMetadata, ui->actionResetItemMetadata,
                          ui->actionVerifyItemDependencies, ui->actionViewConfigs }) {
        action->setVisible(false);
    }
    if (native) {
        ui->actionDownloadItem->setVisible(false);
        ui->actionUpdateItem->setVisible(false);
        return;
    }
    ui->actionDownloadItem->setToolTip(tr("Download mods from Horizon's mod index and custom sources"));

    // "Check for Updates" reads the custom sources (GitHub releases included) instead of platform metadata.
    ui->actionUpdateItem->disconnect(this);
    ui->actionUpdateItem->setMenu(nullptr);
    ui->actionUpdateItem->setToolTip(tr("Check the Horizon sources for newer versions of the selected mods (all mods if none are selected)"));
    connect(ui->actionUpdateItem, &QAction::triggered, this, &HorizonModFolderPage::checkForUpdates);
}

void HorizonModFolderPage::checkForUpdates()
{
    if (m_instance != nullptr && m_instance->isRunning()) {
        auto response = CustomMessageBox::selectable(this, tr("Confirm Update"),
                                                     tr("Updating mods while the game is running may cause mod duplication and game "
                                                        "crashes.\nAre you sure you want to do this?"),
                                                     QMessageBox::Warning, QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                            ->exec();
        if (response != QMessageBox::Yes)
            return;
    }

    auto selection = m_filterModel->mapSelectionToSource(ui->treeView->selectionModel()->selection()).indexes();
    QList<Resource*> resources = m_model->selectedResources(selection);
    if (resources.isEmpty())
        resources = m_model->allResources();
    if (resources.isEmpty())
        return;

    // Where each mod lives now, to remove the old file once a differently named new one arrives.
    QHash<QString, QString> oldFiles;
    for (auto* resource : resources)
        oldFiles.insert(resource->name(), resource->fileinfo().absoluteFilePath());

    std::vector<Version> versions;
    if (auto* instance = dynamic_cast<MinecraftInstance*>(m_instance))
        versions.emplace_back(instance->getPackProfile()->getComponentVersion("net.minecraft"));
    // Not makeShared: it takes arguments by value, and the task keeps a reference to the resource list.
    shared_qobject_ptr<HorizonCheckUpdate> check(new HorizonCheckUpdate(resources, versions, QList<ModPlatform::ModLoaderType>{}, m_model));
    QString failure;
    connect(check.get(), &CheckUpdateTask::checkFailed, this,
            [&failure](Resource* mod, const QString& reason, const QUrl&) { failure += tr("%1: %2").arg(mod->name(), reason) + "\n"; });
    connect(check.get(), &Task::failed, this,
            [this](const QString& reason) { CustomMessageBox::selectable(this, tr("Error"), reason, QMessageBox::Critical)->exec(); });

    ProgressDialog progress(this);
    progress.setSkipButton(true, tr("Abort"));
    progress.setWindowTitle(tr("Checking for updates..."));
    if (progress.execWithTask(check.get()) == QDialog::Rejected || !check->wasSuccessful())
        return;

    const auto warnings = check->warnings();
    auto updates = check->getUpdates();
    if (updates.empty()) {
        QString message = resources.size() == 1 ? tr("'%1' is up-to-date! :)").arg(resources.front()->name())
                                                : tr("All mods are up-to-date! :)");
        if (!warnings.isEmpty())
            message += "\n\n" + warnings.join('\n');
        if (!failure.isEmpty())
            message += "\n\n" + failure;
        CustomMessageBox::selectable(this, tr("Update checker"), message)->exec();
        return;
    }

    QString summary = tr("These mods have a newer version:") + "\n\n";
    for (const auto& update : updates)
        summary += QString::fromUtf8("• %1: %2 → %3\n").arg(update.name, update.oldVersion, update.newVersion);
    summary += "\n" + tr("Update them?");
    if (CustomMessageBox::selectable(this, tr("Update checker"), summary, QMessageBox::Question, QMessageBox::Yes | QMessageBox::No,
                                     QMessageBox::Yes)
            ->exec() != QMessageBox::Yes)
        return;

    auto* tasks = new ConcurrentTask(tr("Update mods"), APPLICATION->settings()->get("NumberOfConcurrentDownloads").toInt());
    connect(tasks, &Task::failed, this, [this, tasks](const QString& reason) {
        CustomMessageBox::selectable(this, tr("Error"), reason, QMessageBox::Critical)->show();
        tasks->deleteLater();
    });
    connect(tasks, &Task::succeeded, this, [tasks] { tasks->deleteLater(); });
    connect(tasks, &Task::aborted, this, [tasks] { tasks->deleteLater(); });
    for (const auto& update : updates)
        tasks->addTask(update.download);

    ProgressDialog loadDialog(this);
    loadDialog.setSkipButton(true, tr("Abort"));
    const bool done = loadDialog.execWithTask(tasks) != QDialog::Rejected;

    if (done) {
        // A new version often has a different file name: drop the old file so the mod isn't listed twice.
        for (const auto& update : updates) {
            const QString oldPath = oldFiles.value(update.name);
            if (oldPath.isEmpty() || !QFile::exists(oldPath))
                continue;
            const QString newName = update.download->getFilename();
            if (!newName.isEmpty() && QFileInfo(oldPath).fileName() != newName)
                QFile::remove(oldPath);
        }
    }
    m_model->update();
}
