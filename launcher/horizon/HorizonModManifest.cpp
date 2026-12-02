// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonModManifest.h"

#include <archive.h>
#include <toml++/toml.h>

#include "archive/ArchiveReader.h"

#include <utility>

namespace Horizon {

namespace {

QString tomlValueToString(toml::node_view<const toml::node> node, const QString& defaultValue = "*")
{
    if (auto str = node.as_string(); str) {
        return QString::fromStdString(str->get());
    }
    return defaultValue;
}

bool tomlValueToBool(toml::node_view<const toml::node> node, bool defaultValue = false)
{
    if (auto b = node.as_boolean(); b) {
        return b->get();
    }
    return defaultValue;
}

std::optional<HorizonModDependency> parseDependency(const QString& id, const toml::node& node)
{
    HorizonModDependency dep;
    dep.id = id;
    dep.version = "*";
    dep.optional = false;
    dep.side = "both";

    if (auto str = node.as_string(); str) {
        dep.version = QString::fromStdString(str->get());
        return dep;
    }

    if (auto table = node.as_table(); table) {
        dep.version = tomlValueToString(std::as_const(*table)["version"]);
        dep.optional = tomlValueToBool(std::as_const(*table)["optional"]);
        dep.side = tomlValueToString(std::as_const(*table)["side"], "both");
        dep.reason = tomlValueToString(std::as_const(*table)["reason"], "");
        dep.url = tomlValueToString(std::as_const(*table)["url"], "");
        return dep;
    }

    // Neither a requirement string nor a table: ignore this entry.
    return std::nullopt;
}

std::optional<HorizonModConflict> parseConflict(const QString& id, const toml::node& node)
{
    HorizonModConflict conflict;
    conflict.id = id;
    conflict.version = "*";

    if (auto str = node.as_string(); str) {
        conflict.version = QString::fromStdString(str->get());
        return conflict;
    }

    if (auto table = node.as_table(); table) {
        conflict.version = tomlValueToString(std::as_const(*table)["version"]);
        conflict.reason = tomlValueToString(std::as_const(*table)["reason"], "");
        return conflict;
    }

    return std::nullopt;
}

}  // namespace

std::optional<HorizonModManifest> parseHorizonModManifest(const QByteArray& toml, QString* error)
{
    HorizonModManifest manifest;
    toml::table tomlData;

#if TOML_EXCEPTIONS
    try {
        tomlData = toml::parse(toml.toStdString());
    } catch (const toml::parse_error& err) {
        if (error) {
            *error = QString("TOML parse error: %1").arg(err.what());
        }
        return std::nullopt;
    }
#else
    toml::parse_result result = toml::parse(toml.toStdString());
    if (!result) {
        if (error) {
            *error = QString("TOML parse error: %1").arg(QString::fromUtf8(result.error().description().data(), result.error().description().size()));
        }
        return std::nullopt;
    }
    tomlData = result.table();
#endif

    // Required field: id
    if (auto idDatum = tomlData["id"].as_string(); idDatum) {
        manifest.id = QString::fromStdString(idDatum->get()).trimmed();
    }
    if (manifest.id.isEmpty()) {
        if (error) {
            *error = "Missing or empty 'id' field in horizon-mod.toml";
        }
        return std::nullopt;
    }

    // Optional fields
    if (auto nameDatum = tomlData["name"].as_string(); nameDatum) {
        manifest.name = QString::fromStdString(nameDatum->get());
    }
    if (auto versionDatum = tomlData["version"].as_string(); versionDatum) {
        manifest.version = QString::fromStdString(versionDatum->get());
    }

    if (auto description = tomlData["description"].as_string(); description) {
        manifest.description = QString::fromStdString(description->get());
    }
    if (auto authors = tomlData["authors"].as_array(); authors) {
        for (const auto& author : *authors) {
            if (auto text = author.as_string(); text)
                manifest.authors.append(QString::fromStdString(text->get()));
        }
    }
    if (auto icon = tomlData["icon"].as_string(); icon) {
        manifest.icon = QString::fromStdString(icon->get()).trimmed();
    }
    if (auto source = tomlData["source"].as_string(); source) {
        manifest.homepage = QString::fromStdString(source->get()).trimmed();
    }

    // [native]
    if (auto native = tomlData["native"].as_table(); native) {
        manifest.isNative = true;
        manifest.nativeHorizonCommit = tomlValueToString(std::as_const(*native)["horizon"], "").trimmed().toLower();
        manifest.nativeMixins = tomlValueToString(std::as_const(*native)["mixins"], "").trimmed();
    }

    // [dependencies]
    if (auto depsTable = tomlData["dependencies"].as_table(); depsTable) {
        for (const auto& [key, value] : *depsTable) {
            const QString depId = QString::fromUtf8(key.str().data(), static_cast<qsizetype>(key.str().size()));
            if (depId.isEmpty()) {
                continue;
            }
            if (auto dep = parseDependency(depId, value)) {
                manifest.dependencies.append(*dep);
            }
        }
    }

    // [incompatible]
    if (auto incTable = tomlData["incompatible"].as_table(); incTable) {
        for (const auto& [key, value] : *incTable) {
            const QString incId = QString::fromUtf8(key.str().data(), static_cast<qsizetype>(key.str().size()));
            if (incId.isEmpty()) {
                continue;
            }
            if (auto conflict = parseConflict(incId, value)) {
                manifest.incompatible.append(*conflict);
            }
        }
    }

    return manifest;
}

bool HorizonModManifest::isPinnedToOtherBuild(const QString& installedCommit) const
{
    const QString installed = installedCommit.trimmed().toLower();
    if (nativeMixins.isEmpty() || nativeHorizonCommit.isEmpty() || installed.isEmpty())
        return false;
    // Either side may be abbreviated (nightly folder names carry 7 hex digits).
    return !nativeHorizonCommit.startsWith(installed) && !installed.startsWith(nativeHorizonCommit);
}

QStringList HorizonModManifest::requiredClientDependencyIds() const
{
    QStringList result;
    for (const auto& dep : dependencies) {
        if (!dep.optional && (dep.side == "both" || dep.side == "client")) {
            result.append(dep.id);
        }
    }
    return result;
}

std::optional<HorizonModManifest> readHorizonModManifest(const QString& hmodPath, QString* error)
{
    MMCZip::ArchiveReader reader(hmodPath);
    auto file = reader.goToFile("horizon-mod.toml");
    if (!file) {
        if (error) {
            *error = QString("%1 has no horizon-mod.toml").arg(hmodPath);
        }
        return std::nullopt;
    }

    int status = 0;
    QByteArray data = file->readAll(&status);
    if (status != ARCHIVE_OK && status != ARCHIVE_EOF) {
        if (error) {
            *error = QString("Failed to read horizon-mod.toml from %1: %2").arg(hmodPath, QString::fromUtf8(file->error()));
        }
        return std::nullopt;
    }

    return parseHorizonModManifest(data, error);
}

}  // namespace Horizon