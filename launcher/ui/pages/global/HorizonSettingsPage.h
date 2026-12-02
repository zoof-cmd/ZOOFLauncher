// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;

#include "ui/pages/BasePage.h"

class QLabel;
class QLineEdit;
class QPushButton;

class HorizonSettingsPage : public QWidget, public BasePage {
    Q_OBJECT

   public:
    explicit HorizonSettingsPage(QWidget* parent = nullptr);
    ~HorizonSettingsPage() override = default;

    QString displayName() const override { return tr("Horizon"); }
    QIcon icon() const override { return QIcon::fromTheme("settings"); }
    QString id() const override { return "horizon-settings"; }
    QString helpPage() const override { return QString(); }

    bool apply() override;
    void retranslate() override;

   private:
    void loadSettings();
    bool applySettings();
    void retranslateUi();
    QString defaultValue(const QString& key) const;

    QLabel* m_launcherPathLabel = nullptr;
    QLineEdit* m_launcherPathEdit = nullptr;
    QPushButton* m_browseButton = nullptr;

    QLabel* m_modIndexUrlLabel = nullptr;
    QLineEdit* m_modIndexUrlEdit = nullptr;
    QPushButton* m_modIndexUrlResetButton = nullptr;

    QLabel* m_sdkMirrorLabel = nullptr;
    QLineEdit* m_sdkMirrorEdit = nullptr;
    QPushButton* m_sdkMirrorResetButton = nullptr;
    QLabel* m_sdkMirrorNote = nullptr;
    QCheckBox* m_usePrismAccounts = nullptr;
    QLabel* m_usePrismAccountsNote = nullptr;
};
