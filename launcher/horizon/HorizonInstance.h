// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <memory>

#include "BaseInstance.h"

class ResourcePackFolderModel;
class ShaderPackFolderModel;

/*!
 * Horizon (Minecraft Java 26.3 rewritten in Rust) instance.
 * The official horizon-launcher is used as a CLI backend; each instance gets its own
 * HORIZON_HOME (gameRoot) and HORIZON_LAUNCHER_HOME (backendRoot).
 */
class HorizonInstance : public BaseInstance {
    Q_OBJECT
   public:
    HorizonInstance(SettingsObject* globalSettings, std::unique_ptr<SettingsObject> settings, const QString& rootDir);
    ~HorizonInstance() override;

    void saveNow() override;
    void loadSpecificSettings() override;

    QString gameRoot() const override;
    QString backendRoot() const;
    QString modsRoot() const override;
    QString nativeModsRoot() const;
    QString resourcePacksRoot() const;
    QString shaderPacksRoot() const;

    //! Horizon is a rewrite of exactly this Minecraft: Java Edition version.
    static QString minecraftVersion() { return QStringLiteral("26.3"); }

    //! Java resource packs and Iris/OptiFine shader packs; Horizon loads both from the game root.
    ResourcePackFolderModel* resourcePackList();
    ShaderPackFolderModel* shaderPackList();

    //! Revision (abbreviated hex) of the newest installed Horizon nightly in versions/, or empty if none.
    QString installedHorizonCommit() const;

    //! Path to horizon-launcher or empty if none was found.
    QString backendExecutable() const;
    QProcessEnvironment backendEnvironment(bool nativeBuild = false) const;

    QSet<QString> traits() const override { return { "horizon" }; }
    QString instanceConfigFolder() const override { return instanceRoot(); }
    QList<Task::Ptr> createUpdateTask() override { return {}; }
    LaunchTask* createLaunchTask(AuthSessionPtr account, MinecraftTarget::Ptr targetToJoin) override;
    QProcessEnvironment createEnvironment() override;
    QProcessEnvironment createLaunchEnvironment() override;
    QStringList getLogFileSearchPaths() override;
    QString getStatusbarDescription() override;
    QMap<QString, QString> getVariables() override;
    QString typeName() const override { return "Horizon"; }
    bool canEdit() const override { return true; }
    bool canExport() const override { return false; }
    void populateLaunchMenu(QMenu*) override {}
    QStringList verboseDescription(AuthSessionPtr session, MinecraftTarget::Ptr targetToJoin) override;

   private:
    std::unique_ptr<ResourcePackFolderModel> m_resourcePackList;
    std::unique_ptr<ShaderPackFolderModel> m_shaderPackList;
};
