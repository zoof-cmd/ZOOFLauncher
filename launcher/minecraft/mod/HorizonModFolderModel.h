// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <atomic>
#include <functional>

#include "minecraft/mod/Mod.h"
#include "minecraft/mod/ModFolderModel.h"
#include "minecraft/mod/tasks/ResourceFolderLoadTask.h"

/*!
 * A Horizon mod: one .hmod file (a zip with horizon-mod.toml) in horizon-mods/ or horizon-native-mods/.
 *
 * Its details come from horizon-mod.toml. Horizon doesn't understand `.disabled` files: a mod is on when
 * horizon-mods.txt beside options.txt says `mod.<id>:true`, so enabling and disabling rewrite that file and never
 * rename the mod.
 */
class HorizonMod : public Mod {
    Q_OBJECT
   public:
    using Ptr = shared_qobject_ptr<HorizonMod>;

    explicit HorizonMod(const QFileInfo& file);

    bool enable(EnableAction action) override;

    //! The game folder: the parent of the folder holding the mod.
    QString gameRoot() const;
    //! True for a native mod (a [native] section: Rust source the launcher compiles on launch).
    bool isNative() const { return m_native; }

   private:
    bool m_native = false;
};

/*!
 * Lists the .hmod files of several folders as one list: horizon-mods/ and horizon-native-mods/.
 *
 * Horizon mods carry no index metadata, so the load is just the .hmod files of each folder.
 */
class HorizonModsLoadTask : public Task {
    Q_OBJECT
   public:
    HorizonModsLoadTask(const QList<QDir>& dirs, std::function<Resource*(const QFileInfo&)> create_function);

    ResourceFolderLoadTask::ResultPtr result() const { return m_result; }

    bool canAbort() const override { return true; }
    bool abort() override
    {
        m_aborted.store(true);
        return true;
    }

    void executeTask() override;

   private:
    QList<QDir> m_dirs;
    std::function<Resource*(const QFileInfo&)> m_create;
    QThread* m_thread;
    ResourceFolderLoadTask::ResultPtr m_result;
    std::atomic<bool> m_aborted = false;
};

/*!
 * The mods of a Horizon instance: horizon-mods/ (WebAssembly and content mods) or horizon-native-mods/.
 *
 * It is the usual mod list, except that mods are .hmod files described by horizon-mod.toml and turned on and off in
 * horizon-mods.txt. A mod installed through the launcher is turned on at once, since Horizon leaves new mods off.
 *
 * The Mods page uses one model for both folders (see setCombinedFolder), so native and content mods live in
 * one list; installing and deleting still puts each file in its own folder.
 */
class HorizonModFolderModel : public ModFolderModel {
    Q_OBJECT
   public:
    HorizonModFolderModel(const QDir& dir, BaseInstance* instance, QObject* parent = nullptr);

    //! Also lists the mods of the other folder (native or content), so one page shows every Horizon mod.
    void setCombinedFolder(const QDir& other);
    //! True when the other folder is listed too.
    bool isCombined() const { return m_combined; }

    QString id() const override { return "horizon-mods"; }

    [[nodiscard]] Resource* createResource(const QFileInfo& file) override { return new HorizonMod(file); }
    //! horizon-mod.toml is read when the mod is listed; there is nothing left to parse.
    [[nodiscard]] Task* createParseTask(Resource&) override { return nullptr; }

    //! Installs an .hmod and turns it on. A native mod always goes into horizon-native-mods/ and needs the player's
    //! consent first (see setNativeConsent); a content mod always goes into horizon-mods/.
    bool installResource(QString path) override;

    bool startWatching() override;
    bool stopWatching() override;

    //! Asks the player once whether native mods may run; returns true when they may. Without it, native mods are
    //! installed only once the setting HorizonNativeModsAllowed is on.
    void setNativeConsent(std::function<bool()> ask) { m_askNativeConsent = std::move(ask); }

    //! The folder this kind of mod belongs in, inside the game folder.
    //! The setting HorizonNativeModsAllowed (false without an application, as in tests).
    static bool nativeModsAllowed();

    static QString folderFor(bool native) { return native ? QStringLiteral("horizon-native-mods") : QStringLiteral("horizon-mods"); }

   protected:
    [[nodiscard]] Task* createUpdateTask() override;
    void onUpdateSucceeded() override;

   private:
    QDir m_other_dir;
    bool m_combined = false;
    std::function<bool()> m_askNativeConsent;
};
