// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonVersionList.h"

#include "Application.h"
#include "horizon/HorizonComponent.h"
#include "meta/VersionList.h"
#include "net/Download.h"
#include "net/NetJob.h"
#include "settings/SettingsObject.h"

HorizonVersionList::HorizonVersionList(QObject* parent) : BaseVersionList(parent), m_game(Horizon::minecraftVersion())
{
    setReleases({});
}

Task::Ptr HorizonVersionList::getLoadTask(bool forceReload)
{
    if (m_loadTask && m_loadTask->isRunning() && !forceReload)
        return m_loadTask;

    const auto url = Horizon::releasesUrl();
    auto job = makeShared<NetJob>(tr("Horizon builds"), APPLICATION->network());
    m_loadTask = job;
    if (url.isEmpty()) {
        qWarning() << "Invalid Horizon release list URL (Settings > APIs)";
        setReleases({});
        m_loaded = true;
        return job;
    }
    auto [download, response] = Net::Download::makeByteArray(url);
    job->addNetAction(download);
    // Connected before whoever runs the task, so the list is filled when they hear it succeeded.
    connect(job.get(), &Task::succeeded, this, [this, response] {
        QString error;
        const auto list = Horizon::parseReleasesList(*response, &error);
        if (!list)
            qWarning() << error;
        setReleases(list ? Horizon::playableReleases(*list, Horizon::platformAsset()) : QList<Horizon::Release>{});
        m_loaded = true;
    });
    return job;
}

void HorizonVersionList::setReleases(const QList<Horizon::Release>& releases)
{
    m_releases = releases;
    rebuild();
}

void HorizonVersionList::setMinecraftVersion(const QString& version)
{
    if (m_game == version)
        return;
    m_game = version;
    rebuild();
}

void HorizonVersionList::rebuild()
{
    beginResetModel();
    m_versions.clear();
    m_versions.append(std::make_shared<HorizonVersion>(Horizon::autoBuild(), tr("Automatic (the channel's newest build)"),
                                                       tr("Stable or Nightly, as set in Settings > APIs"), QDateTime()));
    for (const auto& release : std::as_const(m_releases)) {
        if (release.minecraft != m_game)
            continue;
        m_versions.append(
            std::make_shared<HorizonVersion>(release.tag, release.tag, release.verified ? tr("Stable") : tr("Nightly"), release.published));
    }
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
            return m_game;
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
