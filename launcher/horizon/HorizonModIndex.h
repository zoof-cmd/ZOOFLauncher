// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2026 ElyHorizon contributors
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
 *  along with this program; if not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace Horizon {

enum class HorizonModKind : int {
    Unknown = 0,
    NativeMod = 1,
    Mod = 2,
    ResourcePack = 3,
    Shader = 4,
    ShaderPack = 5,
    DataPack = 6,
};

enum class HorizonModRuntime : int {
    Unknown = 0,
    Native = 1,
    Content = 2,
    Wasm = 3,
    Shader = 4,
    ShaderPack = 5,
    ResourcePack = 6,
    DataPack = 7,
};

QString toString(HorizonModKind kind);
HorizonModKind kindFromString(const QString& kind);

QString toString(HorizonModRuntime runtime);
HorizonModRuntime runtimeFromString(const QString& runtime);

/// One validated, installable entry from a mirror or supported schema 1 index.
struct HorizonMod {
    QString id;
    QString name;
    HorizonModKind kind = HorizonModKind::Unknown;
    QString summary;
    QStringList authors;
    QStringList categories;
    QStringList tags;
    QString license;
    QString version;
    QString published;
    QString game;
    QString file;
    /// Explicit HTTPS URL in schema 1; empty for the legacy mirror.
    QString fileUrl;
    QString sha256;
    HorizonModRuntime runtime = HorizonModRuntime::Unknown;
    bool usesMixins = false;
    bool requiresSdk = false;
    int size = 0;
    QString status;
};

/// The mirror index: what validated, what was skipped and why.
struct HorizonModIndexData {
    QString generatedAt;
    QString sourceCommit;
    QString mirrorBase;
    bool officialSchema = false;
    int count = -1;
    QStringList skippedRevoked;
    QList<HorizonMod> mods;
    struct SkippedMod {
        int index = -1;
        QString id;
        QString reason;
    };
    QList<SkippedMod> skipped;

    bool hasCount() const { return count >= 0; }
};

/// A downloadable file of the mirror.
struct HorizonModDownload {
    QString url;
    QString file;
    QString sha256;
    int size = 0;
};

/// Where a validated mod installs into the game, and whether it can be installed at all.
struct HorizonModInstallRoute {
    bool installable = false;
    /// "RequiresWorld" for a datapack, which installs into a world instead of a folder.
    QString status;
    /// "horizon-native-mods/<id>.hmod" and friends; empty when not installable.
    QString target;
};

/// A flat mirror index or supported official schema 1 index.
class HorizonModIndex : public QObject {
    Q_OBJECT
public:
    explicit HorizonModIndex(QObject* parent = nullptr);

    /// Parses and validates the index. Returns false and sets `error` when it is not usable.
    bool load(const QByteArray& data, QString* error = nullptr);

    /// The parsed index; empty fields and no mods until `load` succeeded.
    const HorizonModIndexData& data() const;
    bool loaded() const;

    /// The validated explicit URL, or the legacy mirror_base/files address.
    QString downloadUrl(const HorizonMod& mod) const;

    /// The install folder of a validated mod; datapacks are not installable.
    HorizonModInstallRoute installRoute(const HorizonMod& mod) const;

    /// Mods whose name, id, summary, authors, categories or tags match the query.
    QList<HorizonMod> search(const QString& query) const;

    /// Mods of one kind.
    QList<HorizonMod> filter(HorizonModKind kind) const;

    /// The biggest index the mirror may serve.
    static constexpr int MaxIndexSizeBytes = 16 * 1024 * 1024;

private:
    HorizonModIndexData m_data;
    bool m_loaded = false;
};

}  // namespace Horizon
