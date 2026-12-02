// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonPage.h"

#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QVBoxLayout>

#include "horizon/HorizonInstanceCreationTask.h"
#include "ui/dialogs/NewInstanceDialog.h"

HorizonPage::HorizonPage(NewInstanceDialog* dialog, QWidget* parent) : QWidget(parent), m_dialog(dialog)
{
    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;

    m_description = new QLabel(this);
    m_description->setWordWrap(true);
    layout->addWidget(m_description);

    m_channel = new QComboBox(this);
    m_channel->addItem(tr("Nightly (latest)"), "latest");
    form->addRow(tr("Release channel"), m_channel);
    layout->addLayout(form);

    m_requirements = new QLabel(this);
    m_requirements->setWordWrap(true);
    layout->addWidget(m_requirements);
    layout->addStretch(1);

    connect(m_channel, &QComboBox::currentIndexChanged, this, &HorizonPage::suggestInstance);
    retranslate();
}

void HorizonPage::openedImpl()
{
    suggestInstance();
}

void HorizonPage::suggestInstance()
{
    auto* task = new HorizonInstanceCreationTask();
    task->setChannel(m_channel->currentData().toString());
    m_dialog->setSuggestedPack("Horizon 26.3", task);
}

void HorizonPage::retranslate()
{
    m_description->setText(tr("Minecraft Java Edition 26.3 rewritten in Rust. This instance uses the official Horizon backend; "
                              "Java Edition instances keep using Fabric, Quilt, Forge and NeoForge as before."));
    m_requirements->setText(tr("A Microsoft account that owns Minecraft: Java Edition and a legally obtained copy of the game are required. "
                               "The backend will prepare the game resources on first launch."));
    const int index = m_channel->currentIndex();
    m_channel->setItemText(index, tr("Nightly (latest)"));
}
