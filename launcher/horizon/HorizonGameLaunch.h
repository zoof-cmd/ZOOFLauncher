// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QString>

namespace Horizon {

//! Where the game of a Horizon backend lives and what it needs to start without horizon-launcher.
struct GameLaunchPlan {
    QString versionTag;  //!< e.g. "native-f1bb66f-55aedf3b4eed" or "nightly-2026-11-22-f1bb66f"
    QString versionDir;  //!< <backendRoot>/versions/<versionTag>
    QString resources;   //!< prepared resources: <backendRoot>/versions/<base>/.local/horizon-client/<minecraft version>
    QString error;       //!< non-empty when the game can't be started; then the other fields may be empty
};

//! The game program's file name on this platform: "horizon-client.exe" on Windows, else "horizon-client".
QString clientExecutableName();

//! Resolves the version the backend's instance plays and its prepared resources.
//! The version: `instances.<id>.version` in <backendRoot>/instances.json (the entry "horizon" when present,
//! else the only entry), then `selected` in settings.json, then the newest completely installed version folder.
//! Nightly, native and developer builds are supported. The selected folder must contain `.installed` and
//! an executable `horizon-client`.
//! The resources: a native build (its folder has native-mods.json with "base") uses its base version's
//! folder; the Minecraft version is research-lock.json's minecraft.version in that folder ("26.3" if absent).
//! The resources folder must exist, else error says to run Prepare on the Horizon Backend page.
GameLaunchPlan planGameLaunch(const QString& backendRoot);

//! Makes runDir an exact mirror of versionDir made of hard links (a copy when a link fails), skipping the
//! top-level `.local` folder (prepared resources stay where they are) and `.last-used`. The game refuses to
//! start from inside a launcher data folder that it isn't registered in (run-leases), so it runs from here.
//! Reuses runDir when its `.mirror-of` file already names versionDir and the `.installed` mtime matches;
//! otherwise rebuilds it from scratch. Removes sibling folders of runDir (older mirrors) on success.
bool mirrorVersion(const QString& versionDir, const QString& runDir, QString* error = nullptr);

//! The session JSON horizon-client reads with --session-stdin:
//! {"name","uuid" (32 lowercase hex, no dashes),"access_token","user_type":"msa"}.
QByteArray sessionJson(const QString& name, const QString& uuid, const QString& accessToken);

}  // namespace Horizon
