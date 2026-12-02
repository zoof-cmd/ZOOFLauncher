// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonModFolderPage.h"

#include <QMessageBox>
#include <QPushButton>

#include "Application.h"
#include "minecraft/MinecraftInstance.h"
#include "minecraft/mod/HorizonModFolderModel.h"
#include "settings/SettingsObject.h"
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

    // Horizon mods come from Horizon's mod index, not from Modrinth or CurseForge: their update, version and
    // metadata actions don't apply, and Java mod configs don't exist.
    for (auto* action : { ui->actionUpdateItem, ui->actionChangeVersion, ui->actionExportMetadata, ui->actionResetItemMetadata,
                          ui->actionVerifyItemDependencies, ui->actionViewConfigs }) {
        action->setVisible(false);
    }
    if (native) {
        ui->actionDownloadItem->setVisible(false);
    } else {
        ui->actionDownloadItem->setToolTip(tr("Download mods from Horizon's mod index"));
    }
}
