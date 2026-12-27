// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QDateTime>
#include <QUrl>
#include <QMap>
#include <QList>
#include <QSet>
#include <QStringList>
#include <QString>

#include <memory>
#include <optional>

/*!
 * Horizon's game builds, shared by every Horizon instance of this launcher.
 *
 * A build is one release archive (horizon-linux-x86_64.tar.gz, horizon-windows-x64.zip) unpacked into
 * <data>/horizon/builds/<tag>: horizon-client, horizon-prepare, research-lock.json, exporters/ and the rest, kept
 * whole (docs/api/launch-guide.md in Horizon). Its prepared resources live in <data>/horizon/resources/<tag>, built
 * from the Minecraft files this launcher already keeps for the instance.
 */
namespace Horizon {

//! <data>/horizon
QString dataRoot();
//! <data>/horizon/builds
QString buildsRoot();
//! <data>/horizon/builds/<tag>
QString buildDir(const QString& tag);
//! <data>/horizon/resources/<tag>
QString resourcesDir(const QString& tag);
//! <data>/horizon/server/<minecraft version>/server.jar: Mojang's server jar, which preparing needs once.
QString serverJarPath(const QString& minecraftVersion);

//! The release asset with this computer's game, or empty when Horizon has no build for it.
QString platformAsset();

//! <data>/horizon/sdk/<tag>: the unpacked prebuilt game of build <tag> (horizon-prebuilt.json inside).
QString sdkDir(const QString& tag);
//! <data>/horizon/source/<tag>.tar.gz: build <tag>'s source archive (horizon-source.tar.gz).
QString sourceArchive(const QString& tag);
//! <data>/horizon/native: horizon-native-build's home (Rust toolchain, caches, the builds with native mods).
QString nativeWorkDir();

//! The program file name of a build's tool on this platform: "horizon-client" -> "horizon-client.exe" on Windows.
QString executableName(const QString& tool);

//! The SHA-256 a SHA256SUMS listing gives for `fileName`, lowercase, or empty.
QString expectedSha256(const QByteArray& sums, const QString& fileName);
//! The SHA-256 of the file at `path`, lowercase hex, or empty when it can't be read.
QString sha256Of(const QString& path);
//! Only accept a readable file with exactly one matching SHA256SUMS entry.
bool matchesReleaseChecksum(const QByteArray& sums, const QString& path);

//! True when <dir> is a completely installed build (it holds .installed and horizon-client).
bool isInstalledBuild(const QString& dir);

//! A release used for preparation also needs its own horizon-prepare (a native mod build does not).
bool isInstalledBaseBuild(const QString& dir);

//! The tags of the completely installed builds, newest first. Tags of Nightly and Stable builds
//! (nightly-YYYY-MM-DD-<sha>, stable-...) sort by date, then install time; other tags only by install time.
QString buildMinecraftVersion(const QString& dir);
QStringList installedBuilds(const QString& game = {});

//! The newest completely installed build's tag (installedBuilds().first()), or empty.
QString newestInstalledBuild(const QString& game = {});
QStringList staleBuildsPerVersion(const QSet<QString>& keep, int keepNewest);

//! Of `newestFirst`, the tags beyond the first `keepNewest` that aren't in `keep`.
QStringList staleBuilds(const QStringList& newestFirst, const QSet<QString>& keep, int keepNewest);

//! Deletes the stale builds (staleBuilds of installedBuilds()) with their resources, mod SDK and source archive.
//! Returns their tags.
QStringList pruneBuilds(const QSet<QString>& keep, int keepNewest);

//! Everything a build keeps on disk: the build, its prepared resources, mod SDK and source archive.
QStringList buildPaths(const QString& tag);
//! Deletes everything of build `tag` (the build first, so it stops counting even if the rest can't be removed).
void removeBuild(const QString& tag);
//! The bytes of the files in `path` (a file or a folder); symbolic links aren't followed.
qint64 pathSize(const QString& path);
//! The prepared resources, mod SDKs and source archives whose build is gone, and the builds that never finished installing.
QStringList orphanedPaths();

//! True when `tag` is safe as one folder name: a letter or digit, then up to 127 letters, digits, dots, underscores or hyphens.
bool isSafeTag(const QString& tag);

struct ReleaseFile {
    QString name, sha256;
    qint64 size = 0;
};

struct Release {
    QString tag, title, minecraft, sums;
    QMap<QString, ReleaseFile> files;
    QString sourceTag;
    QDateTime published;
    bool verified = false;  // stable channel, not signature status
};

struct Releases {
    qint64 epoch, seq;
    QString issuedAt;
    QStringList bases;
    QList<Release> tags;
};

QUrl releasesUrl();
std::optional<Releases> parseReleasesPayload(const QByteArray& bytes, QString* error = nullptr);
QString fillUrl(QString base, const QString& tag, const QString& file);
std::optional<Releases> parseReleasesList(const QByteArray& bytes, QString* error = nullptr);
QList<Release> playableReleases(const Releases& list, const QString& asset, const QString& game = {});
std::optional<Release> pickRelease(const Releases& list, bool stable, const QString& asset, const QString& game, const QString& pin = {});
bool validSums(const QByteArray& bytes, const Release& release, const QString& asset);

//! What one launch of a Horizon instance works out step by step: the build it plays and the resources it uses.
struct LaunchContext {
    QString minecraftVersion;
    QString buildTag;   //!< set by the build step
    QString gameBuild;  //!< folder whose horizon-client runs: the build itself, or its native-mods build
    QString resources;  //!< prepared resources folder
    QString javaHome;   //!< the Java preparing runs with (the launcher's own, of Minecraft's version), or empty
};
using LaunchContextPtr = std::shared_ptr<LaunchContext>;

}  // namespace Horizon
