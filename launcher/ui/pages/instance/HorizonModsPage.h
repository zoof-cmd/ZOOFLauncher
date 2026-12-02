// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QDateTime>
#include <QHash>
#include <QIcon>
#include <QSet>
#include <QWidget>
#include <optional>

#include "horizon/HorizonModIndex.h"
#include "horizon/HorizonModManifest.h"
#include "net/NetJob.h"
#include "ui/pages/BasePage.h"

class MinecraftInstance;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTextBrowser;
class QTreeWidget;

class HorizonModsPage : public QWidget, public BasePage {
    Q_OBJECT

public:
    explicit HorizonModsPage(MinecraftInstance* inst, QWidget* parent = nullptr);

    QString displayName() const override { return tr("Horizon Mods"); }
    QIcon icon() const override { return QIcon::fromTheme("loadermods"); }
    QString id() const override { return "horizon-mods"; }
    QString helpPage() const override { return QString(); }

    void openedImpl() override;

private:
    enum Column { NameColumn = 0, KindColumn, VersionColumn, AuthorsColumn, InstalledColumn, ColumnCount };

    struct ManifestCacheEntry {
        QDateTime mtime;
        qint64 size = 0;
        std::optional<Horizon::HorizonModManifest> manifest;
        QString sha256;
    };

    void refresh();
    void rebuildTree();
    void installSelected();
    void installMod(const Horizon::HorizonMod& mod, const QString& target);
    void processInstallQueue();
    void toggleSelected();
    void uninstallSelected();
    void openFolder();
    void updateSelection();
    void updateActions();
    void updateInstalledStates();

    const Horizon::HorizonMod* findMod(const QString& id) const;
    const Horizon::HorizonMod* selectedMod() const;
    QString targetPath(const Horizon::HorizonMod& mod) const;
    QString installedText(const Horizon::HorizonMod& mod) const;
    //! A note when the installed native mod changes game code and was made for another Horizon build, else empty.
    QString otherBuildNote(const QString& target) const;
    QString kindDisplayName(Horizon::HorizonModKind kind) const;
    bool canToggle(const Horizon::HorizonMod& mod) const;
    bool isModInstalled(const Horizon::HorizonMod& mod) const;
    bool isModEnabled(const Horizon::HorizonMod& mod) const;
    QString computeFileSha256(const QString& filePath) const;
    std::optional<Horizon::HorizonModManifest> readManifestWithCache(const QString& filePath) const;
    QStringList missingRequiredDependencies(const Horizon::HorizonModManifest& manifest) const;
    QStringList dependentModNames(const QString& modId) const;
    void showSummary(const Horizon::HorizonMod* mod);

    MinecraftInstance* m_inst;
    Horizon::HorizonModIndex m_index;
    NetJob::Ptr m_job;
    QHash<QString, QString> m_installTargets;
    QStringList m_installQueue;
    QSet<QString> m_processingChain;
    bool m_nativeWarningShown = false;
    bool m_nativeAllowed = false;  //!< the answer to the native-code warning, for the whole chain
    mutable QHash<QString, ManifestCacheEntry> m_manifestCache;

    QLineEdit* m_search = nullptr;
    QComboBox* m_kindFilter = nullptr;
    QCheckBox* m_installedOnlyFilter = nullptr;
    QPushButton* m_refreshButton = nullptr;
    QTreeWidget* m_tree = nullptr;
    QTextBrowser* m_summary = nullptr;
    QPushButton* m_installButton = nullptr;
    QPushButton* m_toggleButton = nullptr;
    QPushButton* m_uninstallButton = nullptr;
    QPushButton* m_openFolderButton = nullptr;
    QLabel* m_status = nullptr;
};
