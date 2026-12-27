// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QDateTime>
#include <QList>

#include "BaseVersion.h"
#include "BaseVersionList.h"
#include "horizon/HorizonBuilds.h"

/*!
 * One choice of Horizon build for an instance: a release of the builds repository, or "Automatic" (the channel's
 * newest build). descriptor() is what the Horizon component's version holds: the release tag, or Horizon::autoBuild().
 */
class HorizonVersion : public BaseVersion {
   public:
    HorizonVersion(QString tag, QString name, QString type, QDateTime published)
        : m_tag(std::move(tag)), m_name(std::move(name)), m_type(std::move(type)), m_published(std::move(published))
    {}

    QString descriptor() const override { return m_tag; }
    QString name() const override { return m_name; }
    QString typeString() const override { return m_type; }
    QDateTime published() const { return m_published; }

   private:
    QString m_tag;
    QString m_name;
    QString m_type;
    QDateTime m_published;
};

/*!
 * The Horizon builds an instance can be set to: "Automatic" first, then the releases of the builds repository
 * (setting HorizonReleasesUrl) this computer can play, newest first. "Automatic" is there even when the repository
 * can't be reached, and is the recommended choice.
 */
class HorizonVersionList : public BaseVersionList {
    Q_OBJECT
   public:
    explicit HorizonVersionList(QObject* parent = nullptr);

    Task::Ptr getLoadTask(bool forceReload = false) override;
    bool isLoaded() override { return m_loaded; }
    const BaseVersion::Ptr at(int i) const override { return m_versions.at(i); }
    int count() const override { return static_cast<int>(m_versions.size()); }
    void sortVersions() override {}

    QVariant data(const QModelIndex& index, int role) const override;
    RoleList providesRoles() const override;

    //! Replaces the releases with `releases` (newest first), keeping "Automatic" first.
    void setReleases(const QList<Horizon::Release>& releases);
    void setMinecraftVersion(const QString& version);

   protected slots:
    void updateListData(QList<BaseVersion::Ptr>) override {}

   private:
    void rebuild();
    QString m_game;
    QList<Horizon::Release> m_releases;
    QList<BaseVersion::Ptr> m_versions;
    bool m_loaded = false;
    Task::Ptr m_loadTask;
};
