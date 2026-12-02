// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "InstanceTask.h"

/*!
 * \brief Creates the folder layout and the instance configuration of a
 * Horizon (Minecraft 26.3 on Rust) instance.
 *
 * The task only lays out the local files - it never downloads anything and
 * never launches the game. The layout is:
 *
 *     <staging>/instance.cfg
 *     <staging>/horizon/                 (game root)
 *     <staging>/horizon/horizon-mods/
 *     <staging>/horizon/horizon-native-mods/
 *     <staging>/horizon/resourcepacks/
 *     <staging>/horizon/shaderpacks/
 *     <staging>/horizon-backend/
 */
class HorizonInstanceCreationTask : public InstanceTask {
    Q_OBJECT
   public:
    HorizonInstanceCreationTask() = default;
    ~HorizonInstanceCreationTask() override = default;

    /*! Channel of the Horizon build the instance should use. */
    QString channel() const { return m_channel; }
    void setChannel(const QString& channel) { m_channel = channel; }

   protected:
    void executeTask() override;

   private:
    bool createHorizonFolders();
    bool createInstanceConfig();

   private:
    QString m_channel = "latest";
};