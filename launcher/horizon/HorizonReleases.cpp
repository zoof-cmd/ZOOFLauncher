// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonBuilds.h"
#include "HorizonComponent.h"
#include "HorizonEd25519.h"
#include "Application.h"
#include "settings/SettingsObject.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTimeZone>
#include <QVersionNumber>
#include <algorithm>

namespace Horizon {
namespace {
bool https(const QUrl& url)
{
    return url.isValid() && url.scheme() == "https" && !url.host().isEmpty() && url.userInfo().isEmpty();
}

QByteArray decode(const QJsonValue& value)
{
    const auto encoded = value.toString().toLatin1();
    const auto bytes = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
    return bytes.toBase64() == encoded ? bytes : QByteArray();
}

bool digest(const QString& hex)
{
    static const QRegularExpression valid("\\A[0-9a-f]{64}\\z");
    return valid.match(hex).hasMatch();
}
}  // namespace

QUrl releasesUrl()
{
    const QUrl url(APPLICATION->settings()->get("HorizonReleasesUrl").toString().trimmed(), QUrl::StrictMode);
    return https(url) ? url : QUrl();
}

QString fillUrl(QString base, const QString& tag, const QString& file)
{
    auto encode = [](const QString& text) { return QString::fromLatin1(QUrl::toPercentEncoding(text, "@+", "~")); };
    return base.replace("{tag}", encode(tag)).replace("{file}", encode(file));
}

std::optional<Releases> parseReleasesList(const QByteArray& bytes, QString* error)
{
    if (error)
        *error = "Invalid Horizon releases envelope or Ed25519 signature.";
    if (bytes.size() > (4 << 20))
        return {};
    const auto envelope = QJsonDocument::fromJson(bytes).object();
    const auto signatures = envelope.value("signatures").toArray();
    if (signatures.isEmpty() || signatures.size() > 16)
        return {};
    const auto payload = decode(envelope.value("payload"));
    if (payload.isEmpty())
        return {};
    for (const auto& signature : signatures)
        if (verifyReleaseSignature(payload, decode(signature)))
            return parseReleasesPayload(payload, error);
    return {};
}

std::optional<Releases> parseReleasesPayload(const QByteArray& bytes, QString* error)
{
    if (error)
        *error = "Malformed or unsupported Horizon release list.";
    const auto root = QJsonDocument::fromJson(bytes).object();
    Releases list{};
    list.epoch = root.value("epoch").toInteger(-1);
    list.seq = root.value("seq").toInteger(-1);
    list.issuedAt = root.value("issued_at").toString();
    if (root.value("format").toInt() != 2 || root.value("role").toString() != "releases" || list.epoch != 1 || list.seq < 0 ||
        !root.value("tags").isArray() || (root.contains("objects") && !root.value("objects").isObject()))
        return {};
    for (const auto& value : root.value("bases").toArray()) {
        const auto base = value.toString();
        if (!base.startsWith("https://") || !base.contains("{tag}") || !base.contains("{file}") ||
            !https(QUrl(fillUrl(base, "tag", "file"), QUrl::StrictMode)))
            return {};
        list.bases << base;
    }
    if (list.bases.isEmpty())
        return {};
    QSet<QString> seen;
    for (const auto& item : root.value("tags").toArray()) {
        const auto obj = item.toObject();
        Release r;
        r.sourceTag = r.tag = obj.value("tag").toString();
        r.title = obj.value("title").toString();
        r.sums = obj.value("sums").toString();
        r.minecraft = obj.value("minecraft").toString(obj.value("minecraft_version").toString());
        if (r.tag.isEmpty() || seen.contains(r.tag) || !obj.value("title").isString() || !digest(r.sums) ||
            !obj.value("files").isArray() || (obj.contains("minecraft") && obj.contains("minecraft_version")))
            return {};
        seen.insert(r.tag);
        for (const auto& entry : obj.value("files").toArray()) {
            const auto f = entry.toObject();
            ReleaseFile file{ f.value("name").toString(), f.value("sha256").toString(), f.value("size").toInteger(-1) };
            if (file.name.isEmpty() || r.files.contains(file.name) || !digest(file.sha256) || file.size < 0)
                return {};
            r.files.insert(file.name, file);
        }
        list.tags.append(r);
    }
    const auto objects = root.value("objects").toObject();
    for (const auto& value : objects) {
        const auto obj = value.toObject();
        if (!digest(obj.value("sha256").toString()) || obj.value("size").toInteger(-1) < 0)
            return {};
    }
    if (error)
        error->clear();
    return list;
}

QList<Release> playableReleases(const Releases& list, const QString& asset, const QString& game)
{
    QList<Release> result;
    static const QRegularExpression version("^v[0-9]");
    static const QRegularExpression title("^Nightly (\\d{4}-\\d{2}-\\d{2}) · ([a-fA-F0-9]+)(?: · |$)");
    for (auto r : list.tags) {
        if (!isSafeTag(r.tag) || !r.files.contains(asset) || !isSupportedMinecraftVersion(r.minecraft) ||
            (!game.isEmpty() && game != r.minecraft))
            continue;
        if (r.tag == "nightly" || r.tag.startsWith("nightly-")) {
            const auto match = title.match(r.title);
            if (match.hasMatch())
                r.tag = "nightly-" + match.captured(1) + "-" + match.captured(2);
            const auto day = QDate::fromString(r.tag.mid(8, 10), Qt::ISODate);
            if (!day.isValid() || !isSafeTag(r.tag))
                continue;
            r.published = day.startOfDay(QTimeZone::utc());
        } else if (version.match(r.tag).hasMatch()) {
            r.verified = true;
        } else {
            continue;
        }
        result.append(r);
    }
    std::stable_sort(result.begin(), result.end(), [](const Release& a, const Release& b) {
        if (a.verified != b.verified)
            return !a.verified;
        if (!a.verified)
            return a.published > b.published;
        return QVersionNumber::fromString(a.tag.mid(1)) > QVersionNumber::fromString(b.tag.mid(1));
    });
    return result;
}

std::optional<Release> pickRelease(const Releases& list, bool stable, const QString& asset, const QString& game, const QString& pin)
{
    const auto builds = playableReleases(list, asset, game);
    if (!pin.isEmpty()) {
        for (const auto& r : builds)
            if (r.tag == pin)
                return r;
        return {};
    }
    if (stable) {
        for (const auto& r : builds)
            if (r.verified && !r.tag.contains('-') && QVersionNumber::fromString(r.tag.mid(1)) > QVersionNumber(0, 2, 97))
                return r;
    }
    // The newest weekly winner is simply the first nightly, including the current week.
    for (const auto& r : builds)
        if (!r.verified)
            return r;
    return {};
}

bool validSums(const QByteArray& bytes, const Release& release, const QString& asset)
{
    return release.files.contains(asset) && QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() == release.sums.toLatin1() &&
           expectedSha256(bytes, asset) == release.files.value(asset).sha256;
}
}  // namespace Horizon
