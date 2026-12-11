// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonResourcePages.h"

#include <QDesktopServices>
#include <QUrl>

#include "minecraft/MinecraftInstance.h"
#include "modplatform/horizon/CustomModSourceAPI.h"
#include "modplatform/horizon/HorizonMirrorAPI.h"
#include "ui/dialogs/ResourceDownloadDialog.h"
#include "ui/pages/modplatform/ModModel.h"
#include "ui/pages/modplatform/ResourcePackModel.h"
#include "ui/pages/modplatform/ShaderPackModel.h"
#include "ui_ResourcePage.h"

namespace ResourceDownload {

HorizonModPage::HorizonModPage(ModDownloadDialog* dialog, BaseInstance& instance) : ModPage(dialog, instance)
{
    m_model = new ModModel(instance, new HorizonMirrorAPI(), HorizonMirror::debugName(), HorizonMirror::metaEntryBase());
    m_ui->packView->setModel(m_model);

    addSortings();

    // Show the refresh button for Horizon's index; it clears the cache and re-searches.
    m_ui->refreshIndexButton->setVisible(true);
    connect(m_ui->refreshIndexButton, &QPushButton::clicked, this, [this] {
        HorizonMirrorAPI::clearCache();
        triggerSearch();
    });

    auto* catalogButton = new QPushButton(tr("Horizon Mods website"), this);
    catalogButton->setToolTip(tr("Open playhorizon.dev/mods in your browser"));
    m_ui->horizontalLayout->addWidget(catalogButton);
    connect(catalogButton, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://playhorizon.dev/mods")));
    });

    connect(m_ui->sortByBox, &QComboBox::currentIndexChanged, this, &HorizonModPage::triggerSearch);
    connect(m_ui->packView->selectionModel(), &QItemSelectionModel::currentChanged, this, &HorizonModPage::onSelectionChanged);
    connect(m_ui->versionSelectionBox, &QComboBox::currentIndexChanged, this, &HorizonModPage::onVersionSelectionChanged);
    connect(m_ui->resourceSelectionButton, &QPushButton::clicked, this, &HorizonModPage::onResourceSelected);

    m_ui->packDescription->setMetaEntry(metaEntryBase());
}

std::unique_ptr<ModFilterWidget> HorizonModPage::createFilterWidget()
{
    return ModFilterWidget::create(&static_cast<MinecraftInstance&>(m_baseInstance), false);
}

CustomModSourcePage::CustomModSourcePage(ModDownloadDialog* dialog, BaseInstance& instance) : ModPage(dialog, instance)
{
    m_model = new ModModel(instance, new CustomModSourceAPI(), CustomModSource::debugName(), CustomModSource::metaEntryBase());
    m_ui->packView->setModel(m_model);

    addSortings();

    m_ui->refreshIndexButton->setVisible(true);
    connect(m_ui->refreshIndexButton, &QPushButton::clicked, this, [this] {
        // The indexes are normally reused for ten minutes; a manual refresh downloads them again.
        CustomModSourceAPI::clearCache();
        triggerSearch();
    });

    connect(m_ui->sortByBox, &QComboBox::currentIndexChanged, this, &CustomModSourcePage::triggerSearch);
    connect(m_ui->packView->selectionModel(), &QItemSelectionModel::currentChanged, this, &CustomModSourcePage::onSelectionChanged);
    connect(m_ui->versionSelectionBox, &QComboBox::currentIndexChanged, this, &CustomModSourcePage::onVersionSelectionChanged);
    connect(m_ui->resourceSelectionButton, &QPushButton::clicked, this, &CustomModSourcePage::onResourceSelected);

    m_ui->packDescription->setMetaEntry(metaEntryBase());
}

std::unique_ptr<ModFilterWidget> CustomModSourcePage::createFilterWidget()
{
    return ModFilterWidget::create(&static_cast<MinecraftInstance&>(m_baseInstance), false);
}

HorizonResourcePackPage::HorizonResourcePackPage(ResourcePackDownloadDialog* dialog, BaseInstance& instance)
    : ResourcePackResourcePage(dialog, instance)
{
    m_model = new ResourcePackResourceModel(instance, new HorizonMirrorAPI(), HorizonMirror::debugName(), HorizonMirror::metaEntryBase());
    m_ui->packView->setModel(m_model);

    addSortings();

    m_ui->refreshIndexButton->setVisible(true);
    connect(m_ui->refreshIndexButton, &QPushButton::clicked, this, [this] {
        HorizonMirrorAPI::clearCache();
        triggerSearch();
    });

    connect(m_ui->sortByBox, &QComboBox::currentIndexChanged, this, &HorizonResourcePackPage::triggerSearch);
    connect(m_ui->packView->selectionModel(), &QItemSelectionModel::currentChanged, this, &HorizonResourcePackPage::onSelectionChanged);
    connect(m_ui->versionSelectionBox, &QComboBox::currentIndexChanged, this, &HorizonResourcePackPage::onVersionSelectionChanged);
    connect(m_ui->resourceSelectionButton, &QPushButton::clicked, this, &HorizonResourcePackPage::onResourceSelected);

    m_ui->packDescription->setMetaEntry(metaEntryBase());
}

HorizonShaderPackPage::HorizonShaderPackPage(ShaderPackDownloadDialog* dialog, BaseInstance& instance)
    : ShaderPackResourcePage(dialog, instance)
{
    m_model = new ShaderPackResourceModel(instance, new HorizonMirrorAPI(), HorizonMirror::debugName(), HorizonMirror::metaEntryBase());
    m_ui->packView->setModel(m_model);

    addSortings();

    m_ui->refreshIndexButton->setVisible(true);
    connect(m_ui->refreshIndexButton, &QPushButton::clicked, this, [this] {
        HorizonMirrorAPI::clearCache();
        triggerSearch();
    });

    connect(m_ui->sortByBox, &QComboBox::currentIndexChanged, this, &HorizonShaderPackPage::triggerSearch);
    connect(m_ui->packView->selectionModel(), &QItemSelectionModel::currentChanged, this, &HorizonShaderPackPage::onSelectionChanged);
    connect(m_ui->versionSelectionBox, &QComboBox::currentIndexChanged, this, &HorizonShaderPackPage::onVersionSelectionChanged);
    connect(m_ui->resourceSelectionButton, &QPushButton::clicked, this, &HorizonShaderPackPage::onResourceSelected);

    m_ui->packDescription->setMetaEntry(metaEntryBase());
}

}  // namespace ResourceDownload
