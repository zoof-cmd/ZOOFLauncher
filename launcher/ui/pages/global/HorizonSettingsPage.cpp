// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonSettingsPage.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "Application.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

namespace {
const QString kLauncherPathKey = QStringLiteral("HorizonLauncherPath");
const QString kModIndexUrlKey = QStringLiteral("HorizonModIndexUrl");
const QString kSdkMirrorKey = QStringLiteral("HorizonSdkMirror");
const QString kUsePrismAccountsKey = QStringLiteral("HorizonUsePrismAccounts");

bool isHttpUrl(const QString& text)
{
    const QUrl url(text, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty())
        return false;
    return url.scheme() == QLatin1String("http") || url.scheme() == QLatin1String("https");
}

}  // namespace

HorizonSettingsPage::HorizonSettingsPage(QWidget* parent) : QWidget(parent)
{
    auto* mainLayout = new QVBoxLayout(this);
    auto* grid = new QGridLayout;
    grid->setColumnStretch(1, 1);
    mainLayout->addLayout(grid);

    m_launcherPathLabel = new QLabel(this);
    m_launcherPathEdit = new QLineEdit(this);
    m_browseButton = new QPushButton(this);
    grid->addWidget(m_launcherPathLabel, 0, 0);
    grid->addWidget(m_launcherPathEdit, 0, 1);
    grid->addWidget(m_browseButton, 0, 2);
    connect(m_browseButton, &QPushButton::clicked, this, [this] {
        const QString selected = QFileDialog::getOpenFileName(this, tr("Select horizon-launcher"), m_launcherPathEdit->text());
        if (!selected.isEmpty())
            m_launcherPathEdit->setText(selected);
    });

    m_modIndexUrlLabel = new QLabel(this);
    m_modIndexUrlEdit = new QLineEdit(this);
    m_modIndexUrlResetButton = new QPushButton(this);
    grid->addWidget(m_modIndexUrlLabel, 1, 0);
    grid->addWidget(m_modIndexUrlEdit, 1, 1);
    grid->addWidget(m_modIndexUrlResetButton, 1, 2);
    connect(m_modIndexUrlResetButton, &QPushButton::clicked, this, [this] { m_modIndexUrlEdit->setText(defaultValue(kModIndexUrlKey)); });

    m_sdkMirrorLabel = new QLabel(this);
    m_sdkMirrorEdit = new QLineEdit(this);
    m_sdkMirrorResetButton = new QPushButton(this);
    m_sdkMirrorNote = new QLabel(this);
    m_sdkMirrorNote->setWordWrap(true);
    grid->addWidget(m_sdkMirrorLabel, 2, 0);
    grid->addWidget(m_sdkMirrorEdit, 2, 1);
    grid->addWidget(m_sdkMirrorResetButton, 2, 2);
    grid->addWidget(m_sdkMirrorNote, 3, 1, 1, 2);
    connect(m_sdkMirrorResetButton, &QPushButton::clicked, this, [this] { m_sdkMirrorEdit->setText(defaultValue(kSdkMirrorKey)); });

    m_usePrismAccounts = new QCheckBox(this);
    m_usePrismAccountsNote = new QLabel(this);
    m_usePrismAccountsNote->setWordWrap(true);
    grid->addWidget(m_usePrismAccounts, 4, 0, 1, 3);
    grid->addWidget(m_usePrismAccountsNote, 5, 0, 1, 3);

    mainLayout->addStretch(1);

    retranslateUi();
    loadSettings();
}

bool HorizonSettingsPage::apply()
{
    return applySettings();
}


void HorizonSettingsPage::retranslate()
{
    retranslateUi();
}

void HorizonSettingsPage::retranslateUi()
{
    m_launcherPathLabel->setText(tr("horizon-launcher path:"));
    m_launcherPathEdit->setPlaceholderText(tr("Empty = auto-detect"));
    m_launcherPathEdit->setToolTip(tr("Leave empty to use the instance's own backend, then $HORIZON_LAUNCHER, then PATH."));
    m_browseButton->setText(tr("Browse…"));

    m_modIndexUrlLabel->setText(tr("Mod index URL:"));
    m_modIndexUrlResetButton->setText(tr("Reset to default"));

    m_sdkMirrorLabel->setText(tr("SDK mirror:"));
    m_sdkMirrorNote->setText(tr("The SDK mirror is used only by native-build."));
    m_sdkMirrorResetButton->setText(tr("Reset to default"));

    m_usePrismAccounts->setText(tr("Play Horizon with this launcher's account (Microsoft, Ely.by or offline)"));
    m_usePrismAccountsNote->setText(
        tr("On: the game starts directly with the account selected in Accounts; Ely.by accounts join Ely.by servers and show "
           "Ely.by skins, offline accounts play single player, LAN and offline-mode servers. Off: Play goes through "
           "horizon-launcher, which needs its own Microsoft sign-in on the Horizon Backend page."));
}

QString HorizonSettingsPage::defaultValue(const QString& key) const
{
    if (auto setting = APPLICATION->settings()->getSetting(key))
        return setting->defValue().toString();
    return QString();
}

void HorizonSettingsPage::loadSettings()
{
    auto* s = APPLICATION->settings();
    m_launcherPathEdit->setText(s->get(kLauncherPathKey).toString());
    m_modIndexUrlEdit->setText(s->get(kModIndexUrlKey).toString());
    m_sdkMirrorEdit->setText(s->get(kSdkMirrorKey).toString());
    m_usePrismAccounts->setChecked(s->get(kUsePrismAccountsKey).toBool());
}

bool HorizonSettingsPage::applySettings()
{
    const QString modIndexUrl = m_modIndexUrlEdit->text().trimmed();
    const QString sdkMirror = m_sdkMirrorEdit->text().trimmed();

    // Validate everything first so that an invalid value saves nothing and keeps the dialog open.
    if (!isHttpUrl(modIndexUrl)) {
        QMessageBox::warning(this, tr("Invalid URL"), tr("The mod index URL must be an http:// or https:// URL."));
        m_modIndexUrlEdit->setFocus();
        return false;
    }
    if (!isHttpUrl(sdkMirror)) {
        QMessageBox::warning(this, tr("Invalid URL"), tr("The SDK mirror must be an http:// or https:// URL."));
        m_sdkMirrorEdit->setFocus();
        return false;
    }

    auto* s = APPLICATION->settings();
    s->set(kLauncherPathKey, m_launcherPathEdit->text().trimmed());
    s->set(kModIndexUrlKey, modIndexUrl);
    s->set(kSdkMirrorKey, sdkMirror);
    s->set(kUsePrismAccountsKey, m_usePrismAccounts->isChecked());
    return true;
}
