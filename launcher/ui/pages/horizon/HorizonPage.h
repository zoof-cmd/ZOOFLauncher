// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QWidget>

#include "ui/pages/BasePage.h"

class QComboBox;
class QLabel;
class NewInstanceDialog;

class HorizonPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit HorizonPage(NewInstanceDialog* dialog, QWidget* parent = nullptr);

    QString id() const override { return "horizon"; }
    QString displayName() const override { return tr("Horizon"); }
    QIcon icon() const override { return QIcon::fromTheme("minecraft"); }
    QString helpPage() const override { return "Horizon"; }

    void openedImpl() override;
    void retranslate() override;

   private:
    void suggestInstance();

   private:
    NewInstanceDialog* m_dialog;
    QLabel* m_description = nullptr;
    QLabel* m_requirements = nullptr;
    QComboBox* m_channel = nullptr;
};
