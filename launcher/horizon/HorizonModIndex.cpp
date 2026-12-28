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

#include "HorizonModIndex.h"
#include "HorizonComponent.h"

#include <QDebug>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <limits>

#include "Json.h"

namespace Horizon {

namespace {

const QRegularExpression kIdPattern(QStringLiteral("^[a-z0-9_]{1,64}$"));
const QRegularExpression kSha256Pattern(QStringLiteral("^[0-9a-f]{64}$"));

QString requireNonEmptyString(const QJsonObject& object, const QString& key)
{
    const QString value = Json::requireIsType<QString>(object, key);
    if (value.trimmed().isEmpty()) {
        throw Json::JsonException(key + " must not be empty");
    }
    return value;
}

bool isPlainDate(const QString& value)
{
    if (value.size() != 10) {
        return false;
    }
    if (value[4] != QLatin1Char('-') || value[7] != QLatin1Char('-')) {
        return false;
    }
    for (const int digitPosition : { 0, 1, 2, 3, 5, 6, 8, 9 }) {
        if (!value[digitPosition].isDigit()) {
            return false;
        }
    }
    return true;
}

HorizonMod parseModEntry(const QJsonObject& object)
{
    HorizonMod mod;

    mod.id = Json::requireIsType<QString>(object, "id");
    if (mod.id.isEmpty() || !kIdPattern.match(mod.id).hasMatch()) {
        throw Json::JsonException("mod id must be [a-z0-9_]{1,64}: " + mod.id);
    }

    mod.name = Json::requireIsType<QString>(object, "name");
    if (mod.name.trimmed().isEmpty()) {
        throw Json::JsonException("mod name must not be empty");
    }

    const QString kindString = Json::requireIsType<QString>(object, "kind");
    mod.kind = kindFromString(kindString);
    if (mod.kind == HorizonModKind::Unknown) {
        throw Json::JsonException("unknown kind '" + kindString + "'");
    }

    mod.summary = Json::requireIsType<QString>(object, "summary");
    if (mod.summary.trimmed().isEmpty()) {
        throw Json::JsonException("mod summary must not be empty");
    }

    mod.authors = Json::requireIsArrayOf<QString>(object, "authors");
    mod.categories = Json::requireIsArrayOf<QString>(object, "categories");
    mod.tags = Json::requireIsArrayOf<QString>(object, "tags");

    mod.license = Json::requireIsType<QString>(object, "license");

    mod.version = Json::requireIsType<QString>(object, "version");
    if (mod.version.trimmed().isEmpty()) {
        throw Json::JsonException("mod version must not be empty");
    }

    mod.published = Json::requireIsType<QString>(object, "published");
    if (!isPlainDate(mod.published)) {
        throw Json::JsonException("mod published must be a YYYY-MM-DD date: " + mod.published);
    }

    mod.game = Json::requireIsType<QString>(object, "game");
    if (mod.game.trimmed().isEmpty()) {
        throw Json::JsonException("mod game must not be empty");
    }

    mod.file = Json::requireIsType<QString>(object, "file");
    if (mod.file.trimmed().isEmpty() || mod.file.contains(QLatin1Char('/')) || mod.file.contains(QLatin1Char('\\')) || mod.file == "..") {
        throw Json::JsonException("mod file must be a plain file name: " + mod.file);
    }

    mod.sha256 = Json::requireIsType<QString>(object, "sha256");
    if (!kSha256Pattern.match(mod.sha256).hasMatch()) {
        throw Json::JsonException("mod sha256 must be 64 lowercase hex chars: " + mod.sha256);
    }

    const QString runtimeString = Json::requireIsType<QString>(object, "runtime");
    mod.runtime = runtimeFromString(runtimeString);
    if (mod.runtime == HorizonModRuntime::Unknown) {
        throw Json::JsonException("unknown runtime '" + runtimeString + "'");
    }

    mod.usesMixins = Json::requireIsType<bool>(object, "uses_mixins");
    mod.requiresSdk = Json::requireIsType<bool>(object, "requires_sdk");

    mod.size = Json::requireIsType<int>(object, "size");
    if (mod.size < 0) {
        throw Json::JsonException("mod size must not be negative");
    }

    mod.status = Json::requireIsType<QString>(object, "status");
    if (mod.status.trimmed().isEmpty()) {
        throw Json::JsonException("mod status must not be empty");
    }

    return mod;
}

HorizonModIndexData parseOfficialIndex(const QJsonObject& root)
{
    if (!root.value("schema").isDouble() || root.value("schema").toDouble() != 1)
        throw Json::JsonException("unsupported official index schema");

    HorizonModIndexData index;
    index.officialSchema = true;
    index.generatedAt = requireNonEmptyString(root, "generated");
    QSet<QString> revokedProjects;
    QSet<QString> revokedVersions;
    QSet<QString> revokedHashes;
    const auto revoked = Json::requireIsType<QJsonArray>(root, "revoked");
    for (const auto& value : revoked) {
        const auto entry = Json::requireIsType<QJsonObject>(value, "revoked entry");
        const auto id = requireNonEmptyString(entry, "id");
        if (!kIdPattern.match(id).hasMatch())
            throw Json::JsonException("invalid revoked id");
        const bool hasVersion = entry.contains("version");
        const bool hasHash = entry.contains("sha256");
        if (!hasVersion && !hasHash)
            revokedProjects.insert(id);
        if (hasVersion)
            revokedVersions.insert(id + QLatin1Char('\n') + requireNonEmptyString(entry, "version"));
        if (hasHash) {
            const auto hash = requireNonEmptyString(entry, "sha256");
            if (!kSha256Pattern.match(hash).hasMatch())
                throw Json::JsonException("invalid revoked sha256");
            revokedHashes.insert(hash);
        }
    }

    const auto projects = Json::requireIsType<QJsonArray>(root, "projects");
    for (int i = 0; i < projects.size(); ++i) {
        try {
            const auto project = Json::requireIsType<QJsonObject>(projects.at(i), "project");
            const auto id = requireNonEmptyString(project, "id");
            if (revokedProjects.contains(id))
                continue;
            const auto kind = requireNonEmptyString(project, "kind");
            // In particular, native-1 pins exact commits that this index cannot verify.
            if (kind != QLatin1String("mod") && kind != QLatin1String("shader"))
                continue;
            const auto versions = Json::requireIsType<QJsonArray>(project, "versions");
            QSet<QString> acceptedGames;
            for (const auto& item : versions) {
                try {
                    const auto version = Json::requireIsType<QJsonObject>(item, "version");
                    const auto number = requireNonEmptyString(version, "version");
                    const auto file = Json::requireIsType<QJsonObject>(version, "file");
                    const auto hash = requireNonEmptyString(file, "sha256");
                    if (revokedVersions.contains(id + QLatin1Char('\n') + number) || revokedHashes.contains(hash))
                        continue;
                    const auto game = requireNonEmptyString(version, "game");
                    if (!isSupportedMinecraftVersion(game) || acceptedGames.contains(game) ||
                        requireNonEmptyString(version, "api") != QLatin1String("0.2"))
                        continue;
                    const auto fileName = requireNonEmptyString(file, "name");
                    const auto size = file.value("size");
                    if (!size.isDouble() || size.toDouble() < 0 || size.toDouble() > std::numeric_limits<int>::max() ||
                        std::floor(size.toDouble()) != size.toDouble())
                        continue;
                    if (!fileName.endsWith(kind == QLatin1String("mod") ? QLatin1String(".hmod") : QLatin1String(".hshader")))
                        continue;
                    const QUrl url(requireNonEmptyString(file, "url"), QUrl::StrictMode);
                    if (!url.isValid() || url.scheme() != QLatin1String("https") || url.host().isEmpty() ||
                        !url.userInfo().isEmpty())
                        continue;
                    QJsonObject flat = project;
                    flat.insert("version", number);
                    flat.insert("published", version.value("published"));
                    flat.insert("game", version.value("game"));
                    flat.insert("file", fileName);
                    flat.insert("sha256", hash);
                    flat.insert("size", file.value("size"));
                    flat.insert("runtime", kind == QLatin1String("mod") ? QStringLiteral("wasm") : QStringLiteral("shader"));
                    flat.insert("uses_mixins", false);
                    flat.insert("requires_sdk", false);
                    flat.insert("status", QStringLiteral("available"));
                    auto mod = parseModEntry(flat);
                    mod.fileUrl = url.toString(QUrl::FullyEncoded);
                    index.mods.append(mod);
                    // Publisher order is newest first. Keep one valid release per Minecraft version.
                    acceptedGames.insert(game);
                } catch (const Json::JsonException&) {
                    // A broken version must not prevent a later valid version being used.
                }
            }
        } catch (const Json::JsonException& e) {
            HorizonModIndexData::SkippedMod skipped;
            skipped.index = i;
            skipped.reason = QString("projects[%1]: %2").arg(i).arg(e.cause());
            index.skipped.append(skipped);
        }
    }
    return index;
}

bool modMatchesQuery(const HorizonMod& mod, const QString& token)
{
    const QString needle = token.toLower();
    const auto contains = [&needle](const QString& haystack) { return haystack.toLower().contains(needle, Qt::CaseInsensitive); };

    if (contains(mod.id) || contains(mod.name) || contains(mod.summary)) {
        return true;
    }
    for (const QString& author : mod.authors) {
        if (contains(author)) {
            return true;
        }
    }
    for (const QString& category : mod.categories) {
        if (contains(category)) {
            return true;
        }
    }
    for (const QString& tag : mod.tags) {
        if (contains(tag)) {
            return true;
        }
    }
    return false;
}

}  // namespace

HorizonModIndex::HorizonModIndex(QObject* parent)
    : QObject(parent)
{
}

bool HorizonModIndex::load(const QByteArray& data, QString* error)
{
    m_loaded = false;
    m_data = HorizonModIndexData();

    if (data.size() > static_cast<int>(MaxIndexSizeBytes)) {
        if (error != nullptr) {
            *error = QStringLiteral("HorizonModIndex: the index is over the %1 byte limit").arg(MaxIndexSizeBytes);
        }
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error != nullptr) {
            *error = QString("HorizonModIndex: JSON parse error: %1").arg(parseError.errorString());
        }
        return false;
    }
    if (!doc.isObject()) {
        if (error != nullptr) {
            *error = QStringLiteral("HorizonModIndex: the index is not a JSON object");
        }
        return false;
    }

    QJsonObject root = doc.object();

    try {
        if (root.contains("projects") || (root.contains("schema") && !root.contains("mods"))) {
            m_data = parseOfficialIndex(root);
            m_loaded = true;
            return true;
        }
        HorizonModIndexData index;
        index.generatedAt = requireNonEmptyString(root, "generated_at");
        index.sourceCommit = requireNonEmptyString(root, "source_commit");
        const QUrl mirrorBase = Json::requireIsType<QUrl>(root, "mirror_base");
        if (mirrorBase.isEmpty() || mirrorBase.host().isEmpty() ||
            (mirrorBase.scheme() != QLatin1String("https") && mirrorBase.scheme() != QLatin1String("http"))) {
            throw Json::JsonException("mirror_base must be an http(s) URL");
        }
        index.mirrorBase = mirrorBase.toString();

        if (root.contains("count")) {
            index.count = Json::requireIsType<int>(root, "count");
            if (index.count < 0) {
                throw Json::JsonException("count must not be negative");
            }
        }

        if (root.contains("skipped_revoked")) {
            index.skippedRevoked = Json::requireIsArrayOf<QString>(root, "skipped_revoked");
        }

        const QJsonArray modsArray = Json::requireIsType<QJsonArray>(root, "mods");
        for (int i = 0; i < modsArray.size(); ++i) {
            const QJsonValue entryValue = modsArray.at(i);
            try {
                const QJsonObject entry = Json::requireIsType<QJsonObject>(entryValue, "mods entry");
                index.mods.append(parseModEntry(entry));
            } catch (const Json::JsonException& e) {
                HorizonModIndexData::SkippedMod skipped;
                skipped.index = i;
                skipped.reason = QString("mods[%1]: %2").arg(i).arg(e.cause());
                index.skipped.append(skipped);
            }
        }

        // count may describe the whole mods array or only valid entries; an entry this launcher can't parse is
        // skipped, it doesn't make the whole index unusable.
        if (index.hasCount() && index.count != modsArray.size() && index.count != index.mods.size()) {
            throw Json::JsonException(QString("count is %1 but the index holds %2 mods").arg(index.count).arg(modsArray.size()));
        }

        m_data = index;
        m_loaded = true;
        return true;
    } catch (const Json::JsonException& e) {
        m_data = HorizonModIndexData();
        m_loaded = false;
        if (error != nullptr) {
            *error = QStringLiteral("HorizonModIndex: %1").arg(e.cause());
        }
        return false;
    }
}

const HorizonModIndexData& HorizonModIndex::data() const
{
    return m_data;
}

bool HorizonModIndex::loaded() const
{
    return m_loaded;
}

QString HorizonModIndex::downloadUrl(const HorizonMod& mod) const
{
    return mod.fileUrl.isEmpty() ? m_data.mirrorBase + "/files/" + QUrl::toPercentEncoding(mod.file) : mod.fileUrl;
}

HorizonModInstallRoute HorizonModIndex::installRoute(const HorizonMod& mod) const
{
    HorizonModInstallRoute route;

    switch (mod.kind) {
        case HorizonModKind::NativeMod:
            route.installable = true;
            route.target = QStringLiteral("horizon-native-mods/") + mod.id + ".hmod";
            break;
        case HorizonModKind::Mod:
            if (mod.runtime == HorizonModRuntime::Wasm) {
                route.installable = true;
                route.target = QStringLiteral("horizon-mods/") + mod.id + ".hmod";
            } else {
                route.installable = true;
                route.target = QStringLiteral("horizon-mods/") + mod.file;
            }
            break;
        case HorizonModKind::ResourcePack:
            route.installable = true;
            route.target = QStringLiteral("resourcepacks/") + mod.file;
            break;
        case HorizonModKind::Shader:
        case HorizonModKind::ShaderPack:
            route.installable = true;
            route.target = QStringLiteral("shaderpacks/") + mod.file;
            break;
        case HorizonModKind::DataPack:
            route.installable = false;
            route.status = QStringLiteral("RequiresWorld");
            break;
        case HorizonModKind::Unknown:
            break;
    }

    return route;
}

QList<HorizonMod> HorizonModIndex::search(const QString& query) const
{
    QList<HorizonMod> results;
    const QStringList tokens = query.split(QChar(' '), Qt::KeepEmptyParts, Qt::CaseInsensitive);
    for (const HorizonMod& mod : m_data.mods) {
        bool matchesAllTokens = true;
        for (const QString& token : tokens) {
            if (token.isEmpty()) {
                continue;
            }
            if (!modMatchesQuery(mod, token)) {
                matchesAllTokens = false;
                break;
            }
        }
        if (matchesAllTokens) {
            results.append(mod);
        }
    }
    return results;
}

QList<HorizonMod> HorizonModIndex::filter(HorizonModKind kind) const
{
    QList<HorizonMod> result;
    for (const HorizonMod& mod : m_data.mods) {
        if (mod.kind == kind) {
            result.append(mod);
        }
    }
    return result;
}

QString toString(HorizonModKind kind)
{
    switch (kind) {
        case HorizonModKind::NativeMod:
            return "native-mod";
        case HorizonModKind::Mod:
            return "mod";
        case HorizonModKind::ResourcePack:
            return "resourcepack";
        case HorizonModKind::Shader:
            return "shader";
        case HorizonModKind::ShaderPack:
            return "shaderpack";
        case HorizonModKind::DataPack:
            return "datapack";
        case HorizonModKind::Unknown:
            break;
    }
    return "";
}

HorizonModKind kindFromString(const QString& kind)
{
    if (kind == "native-mod") {
        return HorizonModKind::NativeMod;
    }
    if (kind == "mod") {
        return HorizonModKind::Mod;
    }
    if (kind == "resourcepack") {
        return HorizonModKind::ResourcePack;
    }
    if (kind == "shader") {
        return HorizonModKind::Shader;
    }
    if (kind == "shaderpack") {
        return HorizonModKind::ShaderPack;
    }
    if (kind == "datapack") {
        return HorizonModKind::DataPack;
    }
    return HorizonModKind::Unknown;
}

QString toString(HorizonModRuntime runtime)
{
    switch (runtime) {
        case HorizonModRuntime::Native:
            return "native";
        case HorizonModRuntime::Content:
            return "content";
        case HorizonModRuntime::Wasm:
            return "wasm";
        case HorizonModRuntime::Shader:
            return "shader";
        case HorizonModRuntime::ShaderPack:
            return "shaderpack";
        case HorizonModRuntime::ResourcePack:
            return "resourcepack";
        case HorizonModRuntime::DataPack:
            return "datapack";
        case HorizonModRuntime::Unknown:
            break;
    }
    return "";
}

HorizonModRuntime runtimeFromString(const QString& runtime)
{
    if (runtime == "native") {
        return HorizonModRuntime::Native;
    }
    if (runtime == "content") {
        return HorizonModRuntime::Content;
    }
    if (runtime == "wasm") {
        return HorizonModRuntime::Wasm;
    }
    if (runtime == "shader") {
        return HorizonModRuntime::Shader;
    }
    if (runtime == "shaderpack") {
        return HorizonModRuntime::ShaderPack;
    }
    if (runtime == "resourcepack") {
        return HorizonModRuntime::ResourcePack;
    }
    if (runtime == "datapack") {
        return HorizonModRuntime::DataPack;
    }
    return HorizonModRuntime::Unknown;
}

}  // namespace Horizon
