// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QSet>
#include <QString>
#include <QStringList>

class PackProfile;
class MinecraftInstance;

/*!
 * Horizon as a component of an ordinary Minecraft instance, beside Minecraft itself, like a mod loader.
 *
 * Horizon is Minecraft: Java Edition rewritten in Rust. An instance plays it when its pack profile holds the
 * local component Horizon::componentUid(): that component requires net.minecraft at the selected version (whose files Horizon prepares
 * its resources from) and adds the trait "horizon", which switches the launch from Java to horizon-client.
 */
namespace Horizon {

//! The uid of the local Horizon component (patches/<uid>.json).
QString componentUid();

//! The Minecraft version Horizon is a rewrite of.
QString minecraftVersion();
QString legacyMinecraftVersion();
QStringList supportedMinecraftVersions();
bool isSupportedMinecraftVersion(const QString& version);

//! The trait the Horizon component adds to the launch profile.
QString trait();

//! The component version of an instance that follows its channel's newest build (Settings > APIs).
QString autoBuild();

//! Adds the Horizon component to a profile (writes patches/<uid>.json). `build` is a release tag the instance stays on,
//! or empty or autoBuild() to follow the channel. The caller sets net.minecraft first. Returns false
//! when the patch file can't be written.
bool installComponent(PackProfile* profile, const QString& build = {}, const QString& version = {});

//! Switches the profile's Horizon component to `build` (as in installComponent) and reloads the profile.
bool setBuild(PackProfile* profile, const QString& build);

//! The release tag the instance stays on, or empty when it follows its channel.
QString pinnedBuild(const MinecraftInstance* instance);

//! Deletes old Horizon builds: all but the newest few, keeping every build an instance is set to. Does nothing
//! while an instance other than `launching` (by id) runs, as it may be playing an old one; `launching` is the instance
//! whose launch installed the newest build, and `launchingBuild` the build it starts, never deleted. Returns the
//! deleted tags.
QStringList pruneUnusedBuilds(const QString& launching = {}, const QString& launchingBuild = {});

//! The builds that must stay: `launchingBuild` and those instances are set to, read from their patch files. Returns
//! false, with nothing in `builds`, while an instance other than `launching` runs.
bool buildsInUse(const QString& launching, const QString& launchingBuild, QSet<QString>* builds);

//! True when the instance plays Horizon.
bool isHorizon(const MinecraftInstance* instance);

}  // namespace Horizon
