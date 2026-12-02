// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonModsPage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSplitter>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <utility>

#include "Application.h"
#include "DesktopServices.h"
#include "FileSystem.h"
#include "horizon/HorizonBuilds.h"
#include "minecraft/MinecraftInstance.h"
#include "horizon/HorizonModFiles.h"
#include "horizon/HorizonModManifest.h"
#include "net/ChecksumValidator.h"
#include "settings/SettingsObject.h"

HorizonModsPage::HorizonModsPage(MinecraftInstance* inst, QWidget* parent) : QWidget(parent), m_inst(inst)
{
    auto* mainLayout = new QVBoxLayout(this);
    auto* filterLayout = new QHBoxLayout;
    mainLayout->addLayout(filterLayout);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Search mods..."));
    m_search->setClearButtonEnabled(true);
    filterLayout->addWidget(m_search, 1);

    m_kindFilter = new QComboBox(this);
    m_kindFilter->addItem(tr("All"), -1);
    m_kindFilter->addItem(tr("Native mod"), static_cast<int>(Horizon::HorizonModKind::NativeMod));
    m_kindFilter->addItem(tr("Mod"), static_cast<int>(Horizon::HorizonModKind::Mod));
    m_kindFilter->addItem(tr("Resource pack"), static_cast<int>(Horizon::HorizonModKind::ResourcePack));
    m_kindFilter->addItem(tr("Shader"), static_cast<int>(Horizon::HorizonModKind::Shader));
    m_kindFilter->addItem(tr("Datapack"), static_cast<int>(Horizon::HorizonModKind::DataPack));
    filterLayout->addWidget(m_kindFilter);

    m_installedOnlyFilter = new QCheckBox(tr("Installed only"), this);
    filterLayout->addWidget(m_installedOnlyFilter);

    m_refreshButton = new QPushButton(tr("Refresh"), this);
    filterLayout->addWidget(m_refreshButton);

    auto* splitter = new QSplitter(Qt::Vertical, this);
    mainLayout->addWidget(splitter, 1);

    m_tree = new QTreeWidget(this);
    m_tree->setColumnCount(ColumnCount);
    m_tree->setHeaderLabels({ tr("Name"), tr("Kind"), tr("Version"), tr("Authors"), tr("Installed") });
    m_tree->setRootIsDecorated(false);
    m_tree->setAllColumnsShowFocus(true);
    m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->header()->setSectionResizeMode(NameColumn, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(KindColumn, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(VersionColumn, QHeaderView::ResizeToContents);
    m_tree->header()->setSectionResizeMode(AuthorsColumn, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(InstalledColumn, QHeaderView::ResizeToContents);
    splitter->addWidget(m_tree);

    m_summary = new QTextBrowser(this);
    m_summary->setReadOnly(true);
    m_summary->setAcceptRichText(false);
    m_summary->setPlaceholderText(tr("Select a mod to read its summary."));
    splitter->addWidget(m_summary);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 1);

    auto* buttonLayout = new QHBoxLayout;
    mainLayout->addLayout(buttonLayout);

    m_installButton = new QPushButton(tr("Install"), this);
    buttonLayout->addWidget(m_installButton);
    m_toggleButton = new QPushButton(tr("Enable/Disable"), this);
    buttonLayout->addWidget(m_toggleButton);
    m_uninstallButton = new QPushButton(tr("Uninstall"), this);
    buttonLayout->addWidget(m_uninstallButton);
    m_openFolderButton = new QPushButton(tr("Open folder"), this);
    buttonLayout->addWidget(m_openFolderButton);
    buttonLayout->addStretch(1);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setText(tr("The mod index has not been loaded yet."));
    mainLayout->addWidget(m_status);

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString&) { rebuildTree(); });
    connect(m_kindFilter, &QComboBox::currentIndexChanged, this, [this](int) { rebuildTree(); });
    connect(m_installedOnlyFilter, &QCheckBox::toggled, this, [this](bool) { rebuildTree(); });
    connect(m_refreshButton, &QPushButton::clicked, this, &HorizonModsPage::refresh);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &HorizonModsPage::updateSelection);
    connect(m_installButton, &QPushButton::clicked, this, &HorizonModsPage::installSelected);
    connect(m_toggleButton, &QPushButton::clicked, this, &HorizonModsPage::toggleSelected);
    connect(m_uninstallButton, &QPushButton::clicked, this, &HorizonModsPage::uninstallSelected);
    connect(m_openFolderButton, &QPushButton::clicked, this, &HorizonModsPage::openFolder);

    updateSelection();
}

void HorizonModsPage::openedImpl()
{
    if (!m_index.loaded() && !m_job) {
        refresh();
    }
}

void HorizonModsPage::refresh()
{
    if (m_job) {
        return;
    }

    const QUrl indexUrl(APPLICATION->settings()->get("HorizonModIndexUrl").toString());
    if (indexUrl.isEmpty() || !indexUrl.isValid()) {
        m_status->setText(tr("The Horizon mod index URL is invalid."));
        return;
    }

    auto [download, response] = Net::Download::makeByteArray(indexUrl);
    m_job = makeShared<NetJob>(tr("Horizon mod index download"), APPLICATION->network());
    m_job->addNetAction(download);

    connect(m_job.get(), &Task::succeeded, this, [this, response] {
        QByteArray data = std::move(*response);
        m_job.reset();

        QString error;
        if (!m_index.load(data, &error)) {
            rebuildTree();
            m_status->setText(tr("Could not load the Horizon mod index: %1").arg(error));
            return;
        }
        rebuildTree();
    });
    connect(m_job.get(), &Task::failed, this, [this](const QString& reason) {
        m_job.reset();
        updateActions();
        m_status->setText(tr("Could not download the Horizon mod index: %1").arg(reason));
    });
    connect(m_job.get(), &Task::aborted, this, [this] {
        m_job.reset();
        updateActions();
        m_status->setText(tr("Horizon mod index download cancelled."));
    });

    m_status->setText(tr("Downloading the Horizon mod index..."));
    updateActions();
    m_job->start();
}

void HorizonModsPage::rebuildTree()
{
    m_tree->clear();
    m_summary->clear();

    if (!m_index.loaded()) {
        updateSelection();
        return;
    }

    const int selectedKind = m_kindFilter->currentData().toInt();
    const bool installedOnly = m_installedOnlyFilter->isChecked();
    const auto mods = m_index.search(m_search->text());
    int visibleCount = 0;
    for (const auto& mod : mods) {
        if (selectedKind >= 0 && static_cast<int>(mod.kind) != selectedKind) {
            continue;
        }
        if (installedOnly && !isModInstalled(mod)) {
            continue;
        }

        auto* item = new QTreeWidgetItem(m_tree);
        item->setData(NameColumn, Qt::UserRole, mod.id);
        item->setText(NameColumn, mod.name);
        item->setText(KindColumn, kindDisplayName(mod.kind));
        item->setText(VersionColumn, mod.version);
        item->setText(AuthorsColumn, mod.authors.join(", "));
        item->setText(InstalledColumn, installedText(mod));
        ++visibleCount;
    }

    m_status->setText(tr("Showing %1 of %2 mods (%3 skipped).")
                          .arg(visibleCount)
                          .arg(static_cast<int>(m_index.data().mods.size()))
                          .arg(static_cast<int>(m_index.data().skipped.size())));
    updateSelection();
}

const Horizon::HorizonMod* HorizonModsPage::findMod(const QString& id) const
{
    for (const auto& mod : m_index.data().mods) {
        if (mod.id == id) {
            return &mod;
        }
    }
    return nullptr;
}

const Horizon::HorizonMod* HorizonModsPage::selectedMod() const
{
    const auto* item = m_tree->currentItem();
    if (!item) {
        return nullptr;
    }
    return findMod(item->data(NameColumn, Qt::UserRole).toString());
}

QString HorizonModsPage::targetPath(const Horizon::HorizonMod& mod) const
{
    const auto installedTarget = m_installTargets.constFind(mod.id);
    if (installedTarget != m_installTargets.constEnd()) {
        return installedTarget.value();
    }

    const auto route = m_index.installRoute(mod);
    if (!route.installable || route.target.isEmpty()) {
        return {};
    }
    return QDir(m_inst->gameRoot()).filePath(route.target);
}

bool HorizonModsPage::isModInstalled(const Horizon::HorizonMod& mod) const
{
    const QString target = targetPath(mod);
    return !target.isEmpty() && QFileInfo::exists(target);
}

bool HorizonModsPage::isModEnabled(const Horizon::HorizonMod& mod) const
{
    if (mod.kind != Horizon::HorizonModKind::Mod && mod.kind != Horizon::HorizonModKind::NativeMod) {
        return false;
    }
    return HorizonModFiles::isEnabled(m_inst->gameRoot(), mod.id);
}

QString HorizonModsPage::installedText(const Horizon::HorizonMod& mod) const
{
    const QString target = targetPath(mod);
    if (target.isEmpty() || !QFileInfo::exists(target)) {
        return tr("No");
    }

    const bool toggleable = mod.kind == Horizon::HorizonModKind::Mod || mod.kind == Horizon::HorizonModKind::NativeMod;
    if (toggleable && !HorizonModFiles::isEnabled(m_inst->gameRoot(), mod.id)) {
        return tr("Disabled");
    }

    if (mod.kind == Horizon::HorizonModKind::NativeMod) {
        const QString note = otherBuildNote(target);
        if (!note.isEmpty()) {
            return tr("Yes — %1").arg(note);
        }
    }

    // Check for updates
    const QString localSha = computeFileSha256(target);
    if (!localSha.isEmpty() && !mod.sha256.isEmpty()) {
        if (localSha.compare(mod.sha256, Qt::CaseInsensitive) != 0) {
            return tr("Update available");
        }
    }

    if (toggleable) {
        auto manifestOpt = readManifestWithCache(target);
        if (manifestOpt) {
            const QStringList missing = missingRequiredDependencies(*manifestOpt);
            if (!missing.isEmpty()) {
                return tr("Yes — missing: %1").arg(missing.join(", "));
            }
        }
    }
    return tr("Yes");
}

QString HorizonModsPage::otherBuildNote(const QString& target) const
{
    const auto manifest = readManifestWithCache(target);
    const QString installed = Horizon::installedCommit();
    if (!manifest || !manifest->isPinnedToOtherBuild(installed)) {
        return {};
    }
    return tr("made for Horizon build %1, installed is %2; it will not build")
        .arg(manifest->nativeHorizonCommit.left(7), installed.left(7));
}

QString HorizonModsPage::kindDisplayName(Horizon::HorizonModKind kind) const
{
    switch (kind) {
        case Horizon::HorizonModKind::NativeMod:
            return tr("Native mod");
        case Horizon::HorizonModKind::Mod:
            return tr("Mod");
        case Horizon::HorizonModKind::ResourcePack:
            return tr("Resource pack");
        case Horizon::HorizonModKind::Shader:
            return tr("Shader");
        case Horizon::HorizonModKind::ShaderPack:
            return tr("Shader pack");
        case Horizon::HorizonModKind::DataPack:
            return tr("Datapack");
        case Horizon::HorizonModKind::Unknown:
            return tr("Unknown");
    }
    return tr("Unknown");
}

bool HorizonModsPage::canToggle(const Horizon::HorizonMod& mod) const
{
    if (mod.kind != Horizon::HorizonModKind::Mod && mod.kind != Horizon::HorizonModKind::NativeMod) {
        return false;
    }
    const QString target = targetPath(mod);
    return !target.isEmpty() && QFileInfo::exists(target);
}

void HorizonModsPage::updateSelection()
{
    const auto* mod = selectedMod();
    showSummary(mod);
    updateActions();
}

void HorizonModsPage::updateActions()
{
    const bool busy = static_cast<bool>(m_job);
    const auto* mod = selectedMod();
    const bool toggleable = mod && canToggle(*mod);
    const bool installed = mod && isModInstalled(*mod);

    m_refreshButton->setEnabled(!busy);
    m_installButton->setEnabled(mod && !busy);
    m_toggleButton->setEnabled(toggleable && !busy);
    m_uninstallButton->setEnabled(installed && !busy);
    m_openFolderButton->setEnabled(mod && !targetPath(*mod).isEmpty() && !busy);

    if (toggleable) {
        const bool enabled = HorizonModFiles::isEnabled(m_inst->gameRoot(), mod->id);
        m_toggleButton->setText(enabled ? tr("Disable") : tr("Enable"));
    } else {
        m_toggleButton->setText(tr("Enable/Disable"));
    }

    if (mod && installed) {
        const QString target = targetPath(*mod);
        if (!target.isEmpty() && QFileInfo::exists(target)) {
            const QString localSha = computeFileSha256(target);
            if (!localSha.isEmpty() && !mod->sha256.isEmpty()) {
                if (localSha.compare(mod->sha256, Qt::CaseInsensitive) != 0) {
                    m_installButton->setText(tr("Update"));
                } else {
                    m_installButton->setText(tr("Install"));
                }
            } else {
                m_installButton->setText(tr("Install"));
            }
        } else {
            m_installButton->setText(tr("Install"));
        }
    } else {
        m_installButton->setText(tr("Install"));
    }
}

void HorizonModsPage::updateInstalledStates()
{
    for (int row = 0; row < m_tree->topLevelItemCount(); ++row) {
        auto* item = m_tree->topLevelItem(row);
        const auto* mod = findMod(item->data(NameColumn, Qt::UserRole).toString());
        if (mod) {
            item->setText(InstalledColumn, installedText(*mod));
        }
    }
}

QString HorizonModsPage::computeFileSha256(const QString& filePath) const
{
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        return QString();
    }

    auto it = m_manifestCache.find(filePath);
    if (it != m_manifestCache.end() && it->mtime == info.lastModified() && it->size == info.size() && !it->sha256.isEmpty()) {
        return it->sha256;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        return QString();
    }
    const QString result = hash.result().toHex();

    ManifestCacheEntry entry;
    entry.mtime = info.lastModified();
    entry.size = info.size();
    entry.sha256 = result;
    // Preserve existing manifest if any
    if (it != m_manifestCache.end()) {
        entry.manifest = it->manifest;
    }
    m_manifestCache.insert(filePath, std::move(entry));

    return result;
}

std::optional<Horizon::HorizonModManifest> HorizonModsPage::readManifestWithCache(const QString& filePath) const
{
    QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        return std::nullopt;
    }

    auto it = m_manifestCache.find(filePath);
    if (it != m_manifestCache.end()) {
        if (it->mtime == info.lastModified() && it->size == info.size()) {
            return it->manifest;
        }
    }

    QString error;
    std::optional<Horizon::HorizonModManifest> manifest = Horizon::readHorizonModManifest(filePath, &error);
    ManifestCacheEntry entry;
    entry.mtime = info.lastModified();
    entry.size = info.size();
    entry.manifest = manifest;
    // Preserve existing sha256 if any
    if (it != m_manifestCache.end()) {
        entry.sha256 = it->sha256;
    }
    m_manifestCache.insert(filePath, std::move(entry));
    return manifest;
}

QStringList HorizonModsPage::missingRequiredDependencies(const Horizon::HorizonModManifest& manifest) const
{
    QStringList missing;
    const QStringList requiredIds = manifest.requiredClientDependencyIds();
    for (const QString& depId : requiredIds) {
        const auto* depMod = findMod(depId);
        if (!depMod) {
            missing.append(depId + " " + tr("(not in the Horizon mod index)"));
            continue;
        }
        const QString depTarget = targetPath(*depMod);
        if (depTarget.isEmpty() || !QFileInfo::exists(depTarget)) {
            missing.append(depId);
            continue;
        }
        if (!HorizonModFiles::isEnabled(m_inst->gameRoot(), depId)) {
            missing.append(depId + " " + tr("(disabled)"));
        }
    }
    return missing;
}

QStringList HorizonModsPage::dependentModNames(const QString& modId) const
{
    QStringList dependents;
    for (const auto& mod : m_index.data().mods) {
        if (mod.kind != Horizon::HorizonModKind::Mod && mod.kind != Horizon::HorizonModKind::NativeMod) {
            continue;
        }
        const QString target = targetPath(mod);
        if (target.isEmpty() || !QFileInfo::exists(target)) {
            continue;
        }
        if (!HorizonModFiles::isEnabled(m_inst->gameRoot(), mod.id)) {
            continue;
        }
        auto manifestOpt = readManifestWithCache(target);
        if (!manifestOpt) {
            continue;
        }
        const QStringList requiredIds = manifestOpt->requiredClientDependencyIds();
        if (requiredIds.contains(modId)) {
            dependents.append(mod.name);
        }
    }
    return dependents;
}

void HorizonModsPage::showSummary(const Horizon::HorizonMod* mod)
{
    if (!mod) {
        m_summary->clear();
        return;
    }

    QString text;
    if (!mod->summary.isEmpty()) {
        text += mod->summary;
        text += "\n\n";
    }

    text += tr("Version: %1").arg(mod->version);
    text += "\n";

    if (!mod->license.isEmpty()) {
        text += tr("License: %1").arg(mod->license);
        text += "\n";
    }

    const QString target = targetPath(*mod);
    const bool installed = !target.isEmpty() && QFileInfo::exists(target);

    if (installed && (mod->kind == Horizon::HorizonModKind::Mod || mod->kind == Horizon::HorizonModKind::NativeMod)) {
        auto manifestOpt = readManifestWithCache(target);
        if (manifestOpt) {
            const auto& manifest = *manifestOpt;
            const QStringList requiredIds = manifest.requiredClientDependencyIds();
            if (requiredIds.isEmpty()) {
                text += tr("Requires: nothing");
            } else {
                QStringList reqParts;
                for (const auto& dep : manifest.dependencies) {
                    if (dep.side != "both" && dep.side != "client") {
                        continue;
                    }
                    if (dep.optional) {
                        continue;
                    }
                    QString part = dep.id;
                    if (!dep.version.isEmpty() && dep.version != "*") {
                        part += " " + dep.version;
                    }
                    if (!dep.reason.isEmpty()) {
                        part += " (" + dep.reason + ")";
                    }
                    reqParts.append(part);
                }
                for (const auto& dep : manifest.dependencies) {
                    if (dep.side != "both" && dep.side != "client") {
                        continue;
                    }
                    if (!dep.optional) {
                        continue;
                    }
                    QString part = dep.id;
                    if (!dep.version.isEmpty() && dep.version != "*") {
                        part += " " + dep.version;
                    }
                    if (!dep.reason.isEmpty()) {
                        part += " (" + dep.reason + ")";
                    }
                    part += " " + tr("(optional)");
                    reqParts.append(part);
                }
                text += tr("Requires: %1").arg(reqParts.join(", "));
            }
        } else {
            text += tr("Requires: shown after installation");
        }
    } else {
        text += tr("Requires: shown after installation");
    }

    if (mod->kind == Horizon::HorizonModKind::NativeMod) {
        text += "\n";
        text += tr("Native mods must be built before playing: Horizon Backend → Build native mods.");
        if (installed) {
            const QString note = otherBuildNote(target);
            if (!note.isEmpty()) {
                text += "\n";
                text += tr("Warning: this mod changes the game's own code and was %1. Uninstall or disable it, "
                           "or the native build fails.")
                            .arg(note);
            }
        }
    }

    m_summary->setPlainText(text);
}

void HorizonModsPage::installSelected()
{
    if (m_job) {
        return;
    }
    const auto* selected = selectedMod();
    if (!selected) {
        return;
    }
    const Horizon::HorizonMod mod = *selected;
    const auto route = m_index.installRoute(mod);

    QString target;
    if (!route.installable) {
        if (mod.kind != Horizon::HorizonModKind::DataPack || route.status != "RequiresWorld") {
            QMessageBox::warning(this, tr("Cannot install mod"),
                                 tr("This entry cannot be installed automatically (%1).").arg(route.status));
            return;
        }

        QMessageBox::information(this, tr("Datapacks require a world"),
                                 tr("A datapack is installed into a world, not into the instance's mod folders. "
                                    "Select a world in the next dialog; the file will be placed in its datapacks folder."));
        const QString world = QFileDialog::getExistingDirectory(this, tr("Select a world"), QDir(m_inst->gameRoot()).filePath("saves"));
        if (world.isEmpty()) {
            return;
        }
        target = QDir(world).filePath(QStringLiteral("datapacks/") + mod.file);
    } else {
        target = QDir(m_inst->gameRoot()).filePath(route.target);
    }

    m_installQueue.clear();
    m_processingChain.clear();
    m_nativeWarningShown = false;
    m_nativeAllowed = false;
    if (mod.kind == Horizon::HorizonModKind::NativeMod) {
        const auto answer = QMessageBox::warning(
            this, tr("Install a native mod?"),
            tr("%1 is a native mod: it contains code that runs on this computer without a sandbox. "
               "Install native mods only from sources you trust.\n\nInstall it?")
                .arg(mod.name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            return;
        }
        m_nativeWarningShown = true;
        m_nativeAllowed = true;
    }
    m_installQueue.append(mod.id);
    m_installTargets.insert(mod.id, target);
    processInstallQueue();
}

void HorizonModsPage::installMod(const Horizon::HorizonMod& mod, const QString& target)
{
    const QString folder = QFileInfo(target).absolutePath();
    if (!FS::ensureFolderPathExists(folder)) {
        m_status->setText(tr("Could not create the installation folder: %1").arg(folder));
        processInstallQueue(); // Continue with next in queue
        return;
    }

    auto download = Net::Download::makeFile(QUrl(m_index.downloadUrl(mod)), target);
    download->addValidator(
        new Net::ChecksumValidator(QCryptographicHash::Sha256, QByteArray::fromHex(mod.sha256.toLatin1())));

    m_job = makeShared<NetJob>(tr("Horizon mod download"), APPLICATION->network());
    m_job->addNetAction(download);

    const QString modId = mod.id;
    const QString modName = mod.name;
    const bool toggleable = mod.kind == Horizon::HorizonModKind::Mod || mod.kind == Horizon::HorizonModKind::NativeMod;
    const bool isNative = mod.kind == Horizon::HorizonModKind::NativeMod;

    connect(m_job.get(), &Task::succeeded, this, [this, modId, modName, target, toggleable, isNative] {
        m_job.reset();

        QString enableError;
        if (toggleable && !HorizonModFiles::setEnabled(m_inst->gameRoot(), modId, true, &enableError)) {
            updateInstalledStates();
            updateActions();
            m_status->setText(tr("Installed %1, but could not enable it: %2").arg(modName, enableError));
            processInstallQueue();
            return;
        }

        // Read manifest for dependency resolution (only for mod/native-mod with .hmod files)
        QStringList missingDeps;
        QStringList enabledDeps;
        QStringList nativeDepIds;
        QStringList regularDepIds;
        QStringList nativeDepNames;
        QStringList regularDepNames;
        bool hasNativeDep = false;

        if (toggleable) {
            auto manifestOpt = readManifestWithCache(target);
            if (manifestOpt) {
                const QStringList requiredIds = manifestOpt->requiredClientDependencyIds();
                for (const QString& depId : requiredIds) {
                    const auto* depMod = findMod(depId);
                    if (!depMod) {
                        missingDeps.append(depId + " " + tr("(not in the Horizon mod index)"));
                        continue;
                    }
                    const QString depTarget = targetPath(*depMod);
                    const bool depInstalled = !depTarget.isEmpty() && QFileInfo::exists(depTarget);
                    if (depInstalled) {
                        if (!HorizonModFiles::isEnabled(m_inst->gameRoot(), depId)) {
                            QString depError;
                            if (HorizonModFiles::setEnabled(m_inst->gameRoot(), depId, true, &depError)) {
                                enabledDeps.append(depMod->name);
                            } else {
                                missingDeps.append(tr("%1 (could not enable: %2)").arg(depMod->name, depError));
                            }
                        }
                        continue;
                    }
                    {
                        if (depMod->kind == Horizon::HorizonModKind::NativeMod) {
                            nativeDepIds.append(depId);
                            nativeDepNames.append(depMod->name);
                            hasNativeDep = true;
                        } else {
                            regularDepIds.append(depId);
                            regularDepNames.append(depMod->name);
                        }
                    }
                }
            }
        }

        // Ask about regular dependencies first
        if (!regularDepNames.isEmpty()) {
            const QString list = regularDepNames.join(", ");
            const auto answer = QMessageBox::question(
                this,
                tr("Install dependencies?"),
                tr("%1 requires: %2. Install them too?").arg(modName, list),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::Yes);
            if (answer != QMessageBox::Yes) {
                missingDeps.append(regularDepNames);
            } else {
                for (int i = 0; i < regularDepIds.size(); ++i) {
                    const QString& depId = regularDepIds[i];
                    if (!m_processingChain.contains(depId)) {
                        const auto* depMod = findMod(depId);
                        if (depMod) {
                            const auto route = m_index.installRoute(*depMod);
                            if (route.installable && !route.target.isEmpty()) {
                                const QString depTarget = QDir(m_inst->gameRoot()).filePath(route.target);
                                m_installQueue.prepend(depId);
                                m_installTargets.insert(depId, depTarget);
                            }
                        }
                    }
                }
            }
        }

        // Ask about native dependencies (once per chain)
        if (hasNativeDep && m_nativeWarningShown) {
            // The chain already answered the native-code warning.
            if (m_nativeAllowed) {
                for (const QString& depId : nativeDepIds) {
                    const auto* depMod = findMod(depId);
                    if (!depMod || m_processingChain.contains(depId)) {
                        continue;
                    }
                    const auto route = m_index.installRoute(*depMod);
                    if (route.installable && !route.target.isEmpty()) {
                        m_installQueue.prepend(depId);
                        m_installTargets.insert(depId, QDir(m_inst->gameRoot()).filePath(route.target));
                    }
                }
            } else {
                missingDeps.append(nativeDepNames);
            }
        } else if (hasNativeDep) {
            const QString list = nativeDepNames.join(", ");
            const auto answer = QMessageBox::warning(
                this,
                tr("Install native dependencies?"),
                tr("%1 requires native mods: %2.\n\n"
                   "Native mods contain machine code and run without a sandbox. Install native mods only from sources you trust.\n\n"
                   "Install them?").arg(modName, list),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            m_nativeWarningShown = true;
            m_nativeAllowed = answer == QMessageBox::Yes;
            if (!m_nativeAllowed) {
                missingDeps.append(nativeDepNames);
            }
            if (m_nativeAllowed) {
                for (int i = 0; i < nativeDepIds.size(); ++i) {
                    const QString& depId = nativeDepIds[i];
                    if (!m_processingChain.contains(depId)) {
                        const auto* depMod = findMod(depId);
                        if (depMod) {
                            const auto route = m_index.installRoute(*depMod);
                            if (route.installable && !route.target.isEmpty()) {
                                const QString depTarget = QDir(m_inst->gameRoot()).filePath(route.target);
                                m_installQueue.prepend(depId);
                                m_installTargets.insert(depId, depTarget);
                            }
                        }
                    }
                }
            }
        }

        updateInstalledStates();
        updateActions();

        QString status = isNative
                             ? tr("Installed %1. Native mods must be built before playing: Horizon Backend → Build native mods.").arg(modName)
                             : tr("Installed %1.").arg(modName);
        if (!enabledDeps.isEmpty()) {
            status += " " + tr("Enabled its dependencies: %1.").arg(enabledDeps.join(", "));
        }
        if (!missingDeps.isEmpty()) {
            status += " " + tr("Still missing: %1.").arg(missingDeps.join(", "));
        }
        m_status->setText(status);

        processInstallQueue();
    });
    connect(m_job.get(), &Task::failed, this, [this, modName](const QString& reason) {
        m_job.reset();
        m_installQueue.clear();
        m_processingChain.clear();
        m_nativeWarningShown = false;
        m_nativeAllowed = false;
        updateActions();
        m_status->setText(tr("Could not install %1: %2").arg(modName, reason));
    });
    connect(m_job.get(), &Task::aborted, this, [this, modName] {
        m_job.reset();
        m_installQueue.clear();
        m_processingChain.clear();
        m_nativeWarningShown = false;
        m_nativeAllowed = false;
        updateActions();
        m_status->setText(tr("Installation of %1 cancelled.").arg(modName));
    });

    m_status->setText(tr("Downloading %1...").arg(modName));
    updateActions();
    m_job->start();
}

void HorizonModsPage::processInstallQueue()
{
    if (m_installQueue.isEmpty()) {
        return;
    }

    const QString nextId = m_installQueue.takeFirst();
    if (m_processingChain.contains(nextId)) {
        // Cycle detected, skip
        processInstallQueue();
        return;
    }
    m_processingChain.insert(nextId);

    const auto* mod = findMod(nextId);
    if (!mod) {
        processInstallQueue();
        return;
    }

    const auto targetIt = m_installTargets.constFind(nextId);
    if (targetIt == m_installTargets.constEnd()) {
        processInstallQueue();
        return;
    }

    installMod(*mod, targetIt.value());
}

void HorizonModsPage::toggleSelected()
{
    const auto* mod = selectedMod();
    if (!mod || m_job || !canToggle(*mod)) {
        return;
    }

    const QString modName = mod->name;
    const bool enable = !HorizonModFiles::isEnabled(m_inst->gameRoot(), mod->id);

    if (!enable) {
        // Disabling - check for dependents
        const QStringList dependents = dependentModNames(mod->id);
        if (!dependents.isEmpty()) {
            const auto answer = QMessageBox::question(
                this,
                tr("Disable mod?"),
                tr("The following enabled mods require %1:\n%2\n\n"
                   "Disabling %1 may cause them to not work correctly. Disable anyway?")
                    .arg(modName, dependents.join("\n")),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                return;
            }
        }
    }

    QString error;
    if (!HorizonModFiles::setEnabled(m_inst->gameRoot(), mod->id, enable, &error)) {
        m_status->setText(tr("Could not change the state of %1: %2").arg(modName, error));
        return;
    }

    updateInstalledStates();
    updateActions();
    m_status->setText(enable ? tr("Enabled %1.").arg(modName) : tr("Disabled %1.").arg(modName));
}

void HorizonModsPage::uninstallSelected()
{
    const auto* mod = selectedMod();
    if (!mod || m_job || !isModInstalled(*mod)) {
        return;
    }

    const QString modName = mod->name;
    const QString target = targetPath(*mod);

    QString message = tr("Uninstall %1?").arg(modName);

    // Check for dependents
    const QStringList dependents = dependentModNames(mod->id);
    if (!dependents.isEmpty()) {
        message += "\n\n";
        message += tr("The following enabled mods require %1:\n%2").arg(modName, dependents.join("\n"));
    }

    const auto answer = QMessageBox::question(
        this,
        tr("Uninstall mod?"),
        message,
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }

    // Remove file
    QFileInfo targetInfo(target);
    bool removed = false;
    if (targetInfo.isDir()) {
        QDir dir(target);
        removed = dir.removeRecursively();
    } else {
        removed = QFile::remove(target);
    }

    if (!removed) {
        m_status->setText(tr("Could not remove %1.").arg(target));
        return;
    }

    // Disable in horizon-mods.txt if it's a mod/native-mod
    if (mod->kind == Horizon::HorizonModKind::Mod || mod->kind == Horizon::HorizonModKind::NativeMod) {
        QString error;
        HorizonModFiles::setEnabled(m_inst->gameRoot(), mod->id, false, &error);
        // Ignore error, file is already gone
    }

    // Remove from install targets
    m_installTargets.remove(mod->id);

    // Clear cache for this path
    m_manifestCache.remove(target);

    updateInstalledStates();
    updateActions();
    m_status->setText(tr("Uninstalled %1.").arg(modName));
}

void HorizonModsPage::openFolder()
{
    const auto* mod = selectedMod();
    if (!mod) {
        return;
    }

    const QString target = targetPath(*mod);
    if (target.isEmpty()) {
        m_status->setText(tr("There is no installation folder for this entry yet."));
        return;
    }

    const QString folder = QFileInfo(target).absolutePath();
    if (!DesktopServices::openPath(folder, true)) {
        m_status->setText(tr("Could not open the folder: %1").arg(folder));
    }
}
