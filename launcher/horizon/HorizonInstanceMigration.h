// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDir>
#include <QFileInfo>

namespace Horizon {

// A missing source is only a retry if the destination is already a real directory.
// Never merge directories or follow links: either could hide unrelated data.
inline bool moveLegacyGameFolder(const QString& instanceRoot)
{
    const QDir root(instanceRoot);
    const QString oldGame = root.filePath("horizon");
    const QString newGame = root.filePath("minecraft");
    const QFileInfo source(oldGame);
    const QFileInfo destination(newGame);

    if (source.isSymLink() || destination.isSymLink())
        return false;
    if (!source.exists())
        return destination.isDir();
    if (!source.isDir() || destination.exists())
        return false;
    return QDir().rename(oldGame, newGame);
}

}  // namespace Horizon
