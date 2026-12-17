// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "HorizonModIndex.h"

#include <optional>

namespace HorizonGitHubRelease {

struct ReleaseAsset {
    QString repository;
    QString tag;
    QString published;
    QString name;
    QString url;
    QString sha256;
    int size = 0;
};

/// Converts a repository, release-page, releases/latest or releases/tag/<tag>
/// URL to the corresponding public GitHub API endpoint.
QString releaseApiUrl(const QString& sourceUrl);

/// True when the URL pins one release tag (github.com/owner/repo/releases/tag/<tag>).
/// Such a source may install a prerelease, because the user picked it explicitly.
bool isPinnedReleaseUrl(const QString& sourceUrl);

/// Extracts all .hmod assets from a stable GitHub Release response.
/// With allowPrerelease the release may carry the prerelease flag, for pinned tags.
QList<ReleaseAsset> parseReleaseAssets(const QByteArray& data, const QString& repository, QString* error = nullptr,
                                      bool allowPrerelease = false);

/// Builds catalog metadata from a downloaded .hmod manifest.
std::optional<Horizon::HorizonMod> modFromAsset(const ReleaseAsset& asset, const QString& localPath, QString* error = nullptr);

/// Backward-compatible World Atlas helper.
std::optional<Horizon::HorizonMod> parseWorldAtlas(const QByteArray& data, QString* error = nullptr);

QString worldAtlasLatestReleaseUrl();

}  // namespace HorizonGitHubRelease
