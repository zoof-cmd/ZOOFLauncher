// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonGitHubRelease.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

#include "HorizonModManifest.h"

namespace HorizonGitHubRelease {
namespace {

constexpr int maxHmodSizeBytes = 256 * 1024 * 1024;
constexpr qint64 maxReleaseSizeBytes = 512LL * 1024 * 1024;

void setError(QString* error, const QString& message)
{
    if (error)
        *error = message;
}

// Same shape a parsed release tag must have; also keeps the tag URL-safe in a path segment.
const QRegularExpression& tagNamePattern()
{
    static const QRegularExpression pattern(QStringLiteral("^v?[A-Za-z0-9][A-Za-z0-9._+-]{0,127}$"));
    return pattern;
}

struct Source {
    QString owner;
    QString repo;
    QString tag;  //!< empty for "latest stable release"

    bool isValid() const { return !owner.isEmpty(); }
};

/// Accepts https://github.com/owner/repo, .../releases, .../releases/latest and .../releases/tag/<tag>.
Source parseSource(const QString& sourceUrl)
{
    const QUrl url(sourceUrl.trimmed());
    if (url.scheme() != QLatin1String("https") || url.host().compare(QLatin1String("github.com"), Qt::CaseInsensitive) != 0 ||
        !url.userInfo().isEmpty() || url.port(-1) != -1 || !url.query().isEmpty() || !url.fragment().isEmpty())
        return {};

    const auto parts = url.path().split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2)
        return {};
    const QString owner = parts.at(0);
    const QString repo = parts.at(1).endsWith(QLatin1String(".git")) ? parts.at(1).left(parts.at(1).size() - 4) : parts.at(1);
    static const QRegularExpression validName(QStringLiteral("^[A-Za-z0-9_.-]+$"));
    if (!validName.match(owner).hasMatch() || !validName.match(repo).hasMatch())
        return {};
    if (parts.size() > 5 || (parts.size() >= 3 && parts.at(2) != QLatin1String("releases")))
        return {};

    Source source{ owner, repo, {} };
    if (parts.size() == 4) {
        if (parts.at(3) != QLatin1String("latest"))
            return {};
    } else if (parts.size() == 5) {
        if (parts.at(3) != QLatin1String("tag") || !tagNamePattern().match(parts.at(4)).hasMatch())
            return {};
        source.tag = parts.at(4);
    }
    return source;
}

}  // namespace

QString releaseApiUrl(const QString& sourceUrl)
{
    const auto source = parseSource(sourceUrl);
    if (!source.isValid())
        return {};
    if (source.tag.isEmpty())
        return QStringLiteral("https://api.github.com/repos/%1/%2/releases/latest").arg(source.owner, source.repo);
    return QStringLiteral("https://api.github.com/repos/%1/%2/releases/tags/%3").arg(source.owner, source.repo, source.tag);
}

bool isPinnedReleaseUrl(const QString& sourceUrl)
{
    return !parseSource(sourceUrl).tag.isEmpty();
}

QList<ReleaseAsset> parseReleaseAssets(const QByteArray& data, const QString& repository, QString* error, bool allowPrerelease)
{
    if (error)
        error->clear();
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        setError(error, QStringLiteral("GitHub returned invalid release JSON."));
        return {};
    }
    const auto release = document.object();
    const auto draft = release.value(QStringLiteral("draft"));
    const auto prerelease = release.value(QStringLiteral("prerelease"));
    const QString tag = release.value(QStringLiteral("tag_name")).toString();
    if (!draft.isBool() || draft.toBool() || !prerelease.isBool() || (prerelease.toBool() && !allowPrerelease) ||
        !tagNamePattern().match(tag).hasMatch()) {
        setError(error, allowPrerelease ? QStringLiteral("The pinned GitHub release is a draft or has an unsupported tag.")
                                        : QStringLiteral("The latest GitHub release is not a supported stable release."));
        return {};
    }

    QList<ReleaseAsset> result;
    qint64 totalSize = 0;
    for (const auto& value : release.value(QStringLiteral("assets")).toArray()) {
        const auto asset = value.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        const QUrl url(asset.value(QStringLiteral("browser_download_url")).toString(), QUrl::StrictMode);
        const int size = asset.value(QStringLiteral("size")).toInt();
        const QString digest = asset.value(QStringLiteral("digest")).toString();
        static const QRegularExpression digestPattern(QStringLiteral("^sha256:([0-9a-f]{64})$"));
        const auto digestMatch = digestPattern.match(digest);
        const QString expectedPath =
            QStringLiteral("/%1/releases/download/%2/%3").arg(repository, tag, QString::fromLatin1(QUrl::toPercentEncoding(name)));
        const auto actualPathParts = url.path(QUrl::FullyEncoded).split('/');
        const auto expectedPathParts = expectedPath.split('/');
        bool pathMatches = actualPathParts.size() == expectedPathParts.size();
        for (qsizetype part = 1; pathMatches && part < actualPathParts.size(); ++part) {
            const Qt::CaseSensitivity sensitivity = part <= 2 ? Qt::CaseInsensitive : Qt::CaseSensitive;
            pathMatches = actualPathParts.at(part).compare(expectedPathParts.at(part), sensitivity) == 0;
        }
        if (name.isEmpty() || QFileInfo(name).fileName() != name || name == QLatin1String(".") || name == QLatin1String("..") ||
            !name.endsWith(QStringLiteral(".hmod"), Qt::CaseInsensitive) || size <= 0 || size > maxHmodSizeBytes || !url.isValid() ||
            url.scheme() != QLatin1String("https") || url.host() != QLatin1String("github.com") || !url.userInfo().isEmpty() ||
            url.port(-1) != -1 || !url.query().isEmpty() || !url.fragment().isEmpty() || !pathMatches)
            continue;
        if (totalSize + size > maxReleaseSizeBytes)
            continue;
        totalSize += size;
        result.append({ repository, tag, release.value(QStringLiteral("published_at")).toString().left(10), name,
                        url.toString(QUrl::FullyEncoded), digestMatch.capturedStart() == 0 ? digestMatch.captured(1) : QString(), size });
    }
    if (result.isEmpty())
        setError(error, QStringLiteral("The latest GitHub release contains no usable .hmod assets."));
    return result;
}

std::optional<Horizon::HorizonMod> modFromAsset(const ReleaseAsset& asset, const QString& localPath, QString* error)
{
    if (error)
        error->clear();
    const auto manifest = Horizon::readHorizonModManifest(localPath, error);
    if (!manifest)
        return std::nullopt;

    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly)) {
        setError(error, QStringLiteral("Could not read downloaded .hmod."));
        return std::nullopt;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) {
        setError(error, QStringLiteral("Could not calculate .hmod checksum."));
        return std::nullopt;
    }
    const QString actualHash = QString::fromLatin1(hash.result().toHex());
    if (!asset.sha256.isEmpty() && asset.sha256 != actualHash) {
        setError(error, QStringLiteral("Downloaded .hmod does not match GitHub's SHA-256 digest."));
        return std::nullopt;
    }
    if (QFileInfo(localPath).size() != asset.size) {
        setError(error, QStringLiteral("Downloaded .hmod size does not match GitHub release metadata."));
        return std::nullopt;
    }
    Horizon::HorizonMod mod;
    mod.id = manifest->id;
    mod.name = manifest->name.isEmpty() ? manifest->id : manifest->name;
    mod.kind = manifest->isNative ? Horizon::HorizonModKind::NativeMod : Horizon::HorizonModKind::Mod;
    mod.summary = manifest->description;
    mod.authors = manifest->authors;
    mod.version = manifest->version.isEmpty() ? asset.tag : manifest->version;
    mod.published = asset.published;
    mod.game = QStringLiteral("26.3");
    mod.file = asset.name;
    mod.fileUrl = asset.url;
    mod.sha256 = actualHash;
    mod.runtime = manifest->isNative ? Horizon::HorizonModRuntime::Native : Horizon::HorizonModRuntime::Content;
    mod.usesMixins = !manifest->nativeMixins.isEmpty();
    mod.requiresSdk = manifest->isNative;
    mod.size = static_cast<int>(QFileInfo(localPath).size());
    mod.status = QStringLiteral("available");
    return mod;
}

QString worldAtlasLatestReleaseUrl()
{
    return QStringLiteral("https://api.github.com/repos/zoof-cmd/world-atlas-horizon/releases/latest");
}

std::optional<Horizon::HorizonMod> parseWorldAtlas(const QByteArray& data, QString* error)
{
    const auto assets = parseReleaseAssets(data, QStringLiteral("zoof-cmd/world-atlas-horizon"), error);
    if (assets.isEmpty())
        return std::nullopt;
    // Catalog metadata is read from the package when the asset is downloaded.
    Horizon::HorizonMod mod;
    mod.id = QStringLiteral("world_atlas");
    mod.name = QStringLiteral("World Atlas (Horizon native port)");
    mod.kind = Horizon::HorizonModKind::NativeMod;
    mod.summary = QStringLiteral(
        "Minimap, world map, radar and waypoints. Requires Horizon nightly-2026-12-13-83fb8bb "
        "and Horizon Core API 0.1.x.");
    mod.authors = { QStringLiteral("publicusr"), QStringLiteral("Horizon Core API contributors") };
    mod.version = assets.first().tag.startsWith(QLatin1Char('v')) ? assets.first().tag.mid(1) : assets.first().tag;
    mod.published = assets.first().published;
    mod.game = QStringLiteral("26.3");
    mod.file = assets.first().name;
    mod.fileUrl = assets.first().url;
    mod.sha256 = assets.first().sha256;
    mod.runtime = Horizon::HorizonModRuntime::Native;
    mod.usesMixins = true;
    mod.requiresSdk = true;
    mod.size = assets.first().size;
    mod.status = QStringLiteral("available");
    return mod;
}

}  // namespace HorizonGitHubRelease
