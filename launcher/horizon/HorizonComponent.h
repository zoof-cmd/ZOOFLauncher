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

//! Adds the Horizon component to a profile (writes patches/<uid>.json). The caller sets net.minecraft to
//! minecraftVersion(). Returns false when the patch file can't be written.
bool installComponent(PackProfile* profile);

//! True when the instance plays Horizon.
bool isHorizon(const MinecraftInstance* instance);

}  // namespace Horizon
