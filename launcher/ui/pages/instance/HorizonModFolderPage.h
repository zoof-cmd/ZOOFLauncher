// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "ui/pages/instance/ModFolderPage.h"

class HorizonModFolderModel;
class MinecraftInstance;

namespace Horizon {
//! Asks once whether native mods may be installed (they run without a sandbox) and remembers a yes in the setting
//! HorizonNativeModsAllowed. True when they may.
bool askNativeModConsent(QWidget* parent);
}  // namespace Horizon

//! The usual mods page over a Horizon instance's .hmod mods: horizon-mods/, or horizon-native-mods/ for native ones.
//! Mod platforms' update and metadata actions don't apply to Horizon mods and are hidden.
class HorizonModFolderPage : public ModFolderPage {
    Q_OBJECT
   public:
    HorizonModFolderPage(MinecraftInstance* inst, HorizonModFolderModel* model, bool native, QWidget* parent = nullptr);
    ~HorizonModFolderPage() override = default;

    QString displayName() const override { return m_native ? tr("Native Mods") : tr("Mods"); }
    QIcon icon() const override { return QIcon::fromTheme(m_native ? "coremods" : "loadermods"); }
    QString id() const override { return m_native ? "horizon-native-mods" : "mods"; }
    QString helpPage() const override { return "Loader-mods"; }
    bool shouldDisplay() const override { return true; }


   private slots:
    //! Checks the custom sources (GitHub releases included) and updates the mods that have a newer version.
    void checkForUpdates();

   private:
    bool m_native;
};
