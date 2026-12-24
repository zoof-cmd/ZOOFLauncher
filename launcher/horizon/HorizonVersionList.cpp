// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonVersionList.h"

#include <QJsonArray>
#include <QJsonDocument>

#include "Application.h"
#include "horizon/HorizonComponent.h"
#include "meta/VersionList.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

HorizonVersionList::HorizonVersionList(QObject* parent) : BaseVersionList(parent)
{
    setReleases({});
}

Task::Ptr HorizonVersionList::getLoadTask(bool forceReload)
{
    if (m_loadTask && m_loadTask->isRunning() && !forceReload)
        return m_loadTask;

    const QString repo = Horizon::repoSlug(APPLICATION->settings()->get("HorizonBuildsRepo").toString());
    auto job = makeShared<NetJob>(tr("Horizon builds"), APPLICATION->network());
    m_loadTask = job;
    if (repo.isEmpty() || repo.count('/') != 1) {
        // No repository to ask: only "Automatic" (an empty job succeeds at once).
        qWarning() << "No Horizon builds repository is set (Settings > APIs)";
        setReleases({});
        m_loaded = true;
        return job;
    }
    auto [download, response] =
        Net::Download::makeByteArray(QUrl(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=50").arg(repo)));
    job->addNetAction(download);
    // Connected before whoever runs the task, so the list is filled when they hear it succeeded.
    connect(job.get(), &Task::succeeded, this, [this, response] {
        const auto releases = QJsonDocument::fromJson(*response).array();
        setReleases(Horizon::playableReleases(releases, Horizon::platformAsset()));
        m_loaded = true;
    });
    return job;
}

void HorizonVersionList::setReleases(const QList<Horizon::Release>& releases)
{
    beginResetModel();
    m_versions.clear();
    m_versions.append(std::make_shared<HorizonVersion>(Horizon::autoBuild(), tr("Automatic (the channel's newest build)"),
                                                       tr("Stable or Nightly, as set in Settings > APIs"), QDateTime()));
    for (const auto& release : releases)
        m_versions.append(
            std::make_shared<HorizonVersion>(release.tag, release.tag, release.verified ? tr("Stable") : tr("Nightly"), release.published));
    endResetModel();
}

QVariant HorizonVersionList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= count())
        return {};
    auto version = std::dynamic_pointer_cast<HorizonVersion>(m_versions.at(index.row()));
    switch (role) {
        case VersionPointerRole:
            return QVariant::fromValue(m_versions.at(index.row()));
        case VersionRole:
            return version->name();
        case VersionIdRole:
            return version->descriptor();
        case ParentVersionRole:
            return Horizon::minecraftVersion();
        case RecommendedRole:
            return version->descriptor() == Horizon::autoBuild();
        case TypeRole:
            return version->typeString();
        case Meta::VersionList::TimeRole:
            return version->published();
        case SortRole:
            // "Automatic" first, then the releases newest first, as they are listed.
            return -index.row();
        default:
            return {};
    }
}

BaseVersionList::RoleList HorizonVersionList::providesRoles() const
{
    return { VersionPointerRole, VersionRole, VersionIdRole, ParentVersionRole, RecommendedRole, TypeRole, Meta::VersionList::TimeRole };
}
