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

#include "HorizonInstanceCreationTask.h"

#include <QDebug>
#include <QFileInfo>

#include "FileSystem.h"
#include "settings/INISettingsObject.h"

void HorizonInstanceCreationTask::executeTask()
{
    setStatus(tr("Preparing the Horizon instance..."));

    if (m_stagingPath.isEmpty()) {
        emitFailed(tr("No staging path was provided for the new instance."));
        return;
    }

    if (!createHorizonFolders()) {
        emitFailed(tr("Failed to create the Horizon instance folders."));
        return;
    }

    if (!createInstanceConfig()) {
        emitFailed(tr("Failed to write the Horizon instance configuration."));
        return;
    }

    emitSucceeded();
}

bool HorizonInstanceCreationTask::createHorizonFolders()
{
    // 'horizon' is the game root of a Horizon instance, 'horizon-backend' is
    // where the Rust half of the game lives. All pack folders belong into the
    // game root.
    const QString gameRoot = FS::PathCombine(m_stagingPath, "horizon");
    const QString backendRoot = FS::PathCombine(m_stagingPath, "horizon-backend");

    const QStringList folders = {
        gameRoot,
        backendRoot,
        FS::PathCombine(gameRoot, "horizon-mods"),
        FS::PathCombine(gameRoot, "horizon-native-mods"),
        FS::PathCombine(gameRoot, "resourcepacks"),
        FS::PathCombine(gameRoot, "shaderpacks"),
    };

    for (const QString& folder : folders) {
        if (!FS::ensureFolderPathExists(folder)) {
            qCritical() << "Could not create the Horizon folder" << folder;
            return false;
        }
    }

    return true;
}

bool HorizonInstanceCreationTask::createInstanceConfig()
{
    const QString configPath = FS::PathCombine(m_stagingPath, "instance.cfg");

    auto settings = std::make_unique<INISettingsObject>(configPath);

    settings->registerSetting("InstanceType", "");
    if (!settings->set("InstanceType", "Horizon")) {
        qCritical() << "Could not set the InstanceType of the Horizon instance";
        return false;
    }

    settings->registerSetting("name", "");
    if (!settings->set("name", name())) {
        qCritical() << "Could not set the name of the Horizon instance";
        return false;
    }

    settings->registerSetting("iconKey", "");
    if (!settings->set("iconKey", m_instIcon.isEmpty() ? QString("default") : m_instIcon)) {
        qCritical() << "Could not set the icon of the Horizon instance";
        return false;
    }

    settings->registerSetting("HorizonVersion", "");
    if (!settings->set("HorizonVersion", m_channel.isEmpty() ? QString("latest") : m_channel)) {
        qCritical() << "Could not set the HorizonVersion of the Horizon instance";
        return false;
    }

    if (!QFileInfo::exists(configPath)) {
        qCritical() << "The Horizon instance configuration was not written to" << configPath;
        return false;
    }

    return true;
}