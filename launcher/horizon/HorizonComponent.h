// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>

class PackProfile;
class MinecraftInstance;

/*!
 * Horizon as a component of an ordinary Minecraft instance, beside Minecraft itself, like a mod loader.
 *
 * Horizon is Minecraft: Java Edition 26.3 rewritten in Rust. An instance plays it when its pack profile holds the
 * local component Horizon::componentUid(): that component requires net.minecraft 26.3 (whose files Horizon prepares
 * its resources from) and adds the trait "horizon", which switches the launch from Java to horizon-client.
 */
namespace Horizon {

//! The uid of the local Horizon component (patches/<uid>.json).
QString componentUid();

//! The Minecraft version Horizon is a rewrite of.
QString minecraftVersion();

//! The trait the Horizon component adds to the launch profile.
QString trait();

//! The component version of an instance that follows its channel's newest build (Settings > APIs).
QString autoBuild();

//! Adds the Horizon component to a profile (writes patches/<uid>.json). `build` is a release tag the instance stays on,
//! or empty or autoBuild() to follow the channel. The caller sets net.minecraft to minecraftVersion(). Returns false
//! when the patch file can't be written.
bool installComponent(PackProfile* profile, const QString& build = {});

//! Switches the profile's Horizon component to `build` (as in installComponent) and reloads the profile.
bool setBuild(PackProfile* profile, const QString& build);

//! The release tag the instance stays on, or empty when it follows its channel.
QString pinnedBuild(const MinecraftInstance* instance);

//! True when the instance plays Horizon.
bool isHorizon(const MinecraftInstance* instance);

}  // namespace Horizon
