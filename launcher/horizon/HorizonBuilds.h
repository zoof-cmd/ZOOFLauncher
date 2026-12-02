// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>

#include <memory>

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

//! The program file name of a build's tool on this platform: "horizon-client" -> "horizon-client.exe" on Windows.
QString executableName(const QString& tool);

//! True when <dir> is a completely installed build (it holds .installed and horizon-client).
bool isInstalledBuild(const QString& dir);

//! The newest completely installed build's tag, or empty. Tags of nightlies (nightly-YYYY-MM-DD-<sha>) sort by date;
//! other tags fall back to the install time.
QString newestInstalledBuild();

//! The Horizon source revision (abbreviated hex) of the newest installed build, from its tag
//! (nightly-YYYY-MM-DD-<sha>), or empty.
QString installedCommit();

//! What one launch of a Horizon instance works out step by step: the build it plays and the resources it uses.
struct LaunchContext {
    QString buildTag;   //!< set by the build step
    QString gameBuild;  //!< folder whose horizon-client runs: the build itself, or its native-mods build
    QString resources;  //!< prepared resources folder
};
using LaunchContextPtr = std::shared_ptr<LaunchContext>;

}  // namespace Horizon
