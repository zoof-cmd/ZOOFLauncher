// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace Horizon {

//! One entry of `[dependencies]` in a mod's horizon-mod.toml.
struct HorizonModDependency {
    QString id;
    QString version;  //!< semver requirement as written, e.g. "^0.5"; "*" when absent
    bool optional = false;
    QString side;  //!< "both" (default), "client" or "server"
    QString reason;
    QString url;
};

//! One entry of `[incompatible]` in a mod's horizon-mod.toml.
struct HorizonModConflict {
    QString id;
    QString version;  //!< "*" when absent
    QString reason;
};

//! The parts of horizon-mod.toml the launcher needs (see Horizon's modding/src/reference/manifest.md).
struct HorizonModManifest {
    QString id;
    QString name;
    QString version;
    QList<HorizonModDependency> dependencies;
    QList<HorizonModConflict> incompatible;
    //! `[native] horizon`: the Horizon source revision a native mod was made for (empty for other mods).
    QString nativeHorizonCommit;
    //! `[native] mixins`: set when the native mod patches the game's own code, so it runs only on that exact build.
    QString nativeMixins;
    QString description;
    QStringList authors;
    QString icon;  //!< path of a PNG inside the .hmod, or empty
    QString homepage;  //!< `source`: where the mod comes from, or empty
    bool isNative = false;  //!< has a [native] section: Rust source compiled on launch

    //! A native mod with mixins works only on the Horizon build it was made for. True when that build is known
    //! and does not match \p installedCommit (a full or abbreviated hex revision).
    bool isPinnedToOtherBuild(const QString& installedCommit) const;

    //! Ids of dependencies that are required (not optional) and apply to the client installation
    //! (side "both" or "client").
    QStringList requiredClientDependencyIds() const;
};

//! Parses the text of a horizon-mod.toml. Returns nullopt and sets *error on malformed TOML or a missing/invalid `id`.
std::optional<HorizonModManifest> parseHorizonModManifest(const QByteArray& toml, QString* error = nullptr);

//! Reads horizon-mod.toml from the root of a .hmod (zip) package and parses it.
std::optional<HorizonModManifest> readHorizonModManifest(const QString& hmodPath, QString* error = nullptr);

}  // namespace Horizon
