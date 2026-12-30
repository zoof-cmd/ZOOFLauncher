// SPDX-License-Identifier: GPL-3.0-only
#include "HorizonOfficialBuild.h"
#include "HorizonComponent.h"
#include "HorizonModFiles.h"
#include "HorizonModManifest.h"
#include "archive/ArchiveReader.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QVersionNumber>
#include <archive.h>
#include <filesystem>

namespace Horizon {
namespace {
namespace fs = std::filesystem;
QByteArray readFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool save(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QJsonObject object(const QString& path)
{
    return QJsonDocument::fromJson(readFile(path)).object();
}

QString hash(const QByteArray& data)
{
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

// The CLI expects versions/<tag>/.local/horizon-client/<game>. Keep launcher state,
// instance selection and garbage collection separate from the user's installed builds.
bool stage(const LaunchContext& context, const QString& version, QString& reason)
{
    const auto base = QDir(context.gameBuild);
    const auto resources = version + "/.local/horizon-client/" + context.minecraftVersion;
    if (isInstalledBaseBuild(version) && QFileInfo(resources + "/horizon-resources.json").isFile() &&
        sha256Of(version + "/research-lock.json") == sha256Of(base.filePath("research-lock.json")))
        return true;
    if (QFileInfo(version).isSymLink() || !QDir(version).removeRecursively() || !QDir().mkpath(QFileInfo(resources).absolutePath()))
        return false;
    std::error_code ec;
    const auto copy = [&](const QString& from, const QString& to) {
        fs::copy(QFileInfo(from).filesystemFilePath(), QFileInfo(to).filesystemFilePath(),
                 fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
        if (ec)
            reason = from + ": " + QString::fromStdString(ec.message());
        return !ec;
    };
    for (const auto& name : base.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        if (name != ".local" && name != ".installed" && !copy(base.filePath(name), version + "/" + name))
            return false;
    }
    fs::create_directory_symlink(QDir(context.resources).filesystemAbsolutePath(), QDir(resources).filesystemAbsolutePath(), ec);
#ifdef Q_OS_WIN
    // Windows without Developer Mode may refuse symlinks; a junction needs no privilege.
    if (ec) {
        ec.clear();
        QProcess mklink;
        mklink.start("cmd.exe", { "/d", "/c", "mklink", "/J", QDir::toNativeSeparators(resources), QDir::toNativeSeparators(context.resources) });
        if (!mklink.waitForFinished(15000) || mklink.exitCode() != 0 ||
            !QFileInfo(resources + "/horizon-resources.json").isFile()) {
            QDir(resources).removeRecursively();
            ec = std::make_error_code(std::errc::io_error);
        }
    }
#endif
    if (ec && !copy(context.resources, resources))
        return false;
    return QFile::copy(base.filePath(".installed"), version + "/.installed");
}

QString resultDigest(const QString& path)
{
    QByteArray inputs;
    const QDir dir(path);
    for (const auto& entry : dir.entryInfoList(QDir::Files, QDir::Name)) {
        const auto name = entry.fileName();
        if (name != "native-mods.json" && name != executableName("horizon-client") && !name.endsWith(".dll", Qt::CaseInsensitive) &&
            !name.contains(".so"))
            continue;
        const auto sha = sha256Of(entry.absoluteFilePath());
        if (sha.isEmpty() || entry.isSymLink())
            return {};
        inputs += name.toUtf8() + '\0' + sha.toLatin1();
    }
    return hash(inputs);
}
}  // namespace

OfficialBuild::OfficialBuild(LaunchContextPtr context, QString game, QString cache, QUrl list, QNetworkAccessManager* network,
                             Net::Mode mode, bool consent)
    : m_context(std::move(context)), m_game(std::move(game)),
      m_root(QDir(cache).absoluteFilePath("official-" + platformAsset().section('.', 0, 0))),
      m_url(std::move(list)), m_network(network), m_mode(mode), m_consent(consent), m_lock(m_root + "/zoof.lock")
{
    m_lock.setStaleLockTime(0);
    connect(this, &Task::finished, this, [this] { m_lock.unlock(); });
}

void OfficialBuild::report(const QString& line)
{
    emit output(line);
    QFile file(m_root + "/build.log");
    if (file.open(QIODevice::WriteOnly | QIODevice::Append))
        file.write(line.toUtf8() + '\n');
}

void OfficialBuild::fail(QString reason)
{
    if (!isRunning())
        return;
    report(reason);
    emitFailed(reason + "\n" + m_root + "/build.log");
}

bool OfficialBuild::abort()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
    }
    m_process.disconnect(this);
    m_process.kill();
    emitAborted();
    return true;
}

void OfficialBuild::fetch(const QUrl& url, qint64 limit, std::function<void(QByteArray)> next, std::function<void(QString)> onError)
{
    if (!url.isValid() || url.scheme() != "https" || !m_network || m_mode == Net::Mode::Offline)
        return fail(tr("Нет проверенного кэша Horizon для автономной сборки или неверный URL."));
    QNetworkRequest request(url);
    request.setTransferTimeout(90000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    auto* reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::downloadProgress, this, &Task::setProgress);
    connect(reply, &QNetworkReply::readyRead, this, [reply, limit] {
        if (reply->bytesAvailable() > limit)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, limit, next, onError] {
        reply->deleteLater();
        m_reply.clear();
        if (reply->error() || reply->bytesAvailable() > limit) {
            const auto error = reply->url().fileName() + ": " + reply->errorString();
            return onError ? onError(error) : fail(error);
        }
        next(reply->readAll());
    });
}

void OfficialBuild::executeTask()
{
    if (!m_consent || !isSafeTag(m_context->buildTag) || !isSupportedMinecraftVersion(m_context->minecraftVersion) ||
        platformAsset().isEmpty())
        return emitFailed(tr("Нет разрешения на нативные моды или неподдерживаемая сборка."));
    if (!QDir().mkpath(m_root) || !m_lock.tryLock())
        return emitFailed(tr("Каталог сборки занят или недоступен: %1").arg(m_root));
    save(m_root + "/build.log", {});
    setStatus(tr("Проверка инструментов Horizon…"));
    const auto cached = readFile(m_root + "/releases.json");
    if (m_mode == Net::Mode::Offline) {
        if (!parseReleasesList(cached))
            return fail(tr("Нет сохранённого подписанного списка сборок для автономной сборки."));
        return bootstrap(cached);
    }
    // The signed index is small and may rotate keys; use the cached copy only if the network fails.
    fetch(
        m_url, 4 << 20, [this](const QByteArray& bytes) { bootstrap(bytes); },
        [this](const QString& error) {
            const auto cached = readFile(m_root + "/releases.json");
            if (parseReleasesList(cached))
                bootstrap(cached);
            else
                fail(tr("Не удалось получить список сборок Horizon: %1").arg(error));
        });
}

void OfficialBuild::bootstrap(QByteArray envelope)
{
    QString reason;
    const auto list = parseReleasesList(envelope, &reason);
    if (!list)
        return fail(reason);
    if (!save(m_root + "/releases.json", envelope))
        return fail(tr("Не удалось записать список сборок."));
    const auto asset = QString(platformAsset()).replace("horizon-", "horizon-launcher-");
    Release tool;
    QVersionNumber latest;
    QString sdkHash;
    for (const auto& release : list->tags) {
        if (release.tag == m_context->buildTag && release.minecraft == m_context->minecraftVersion)
            sdkHash = release.files.value("sdk.json").sha256;
        if (!release.tag.startsWith("launcher@") || !release.files.contains(asset))
            continue;
        const auto version = QVersionNumber::fromString(release.tag.mid(9));
        if (version > latest) {
            latest = version;
            tool = release;
        }
    }
    if (sdkHash.isEmpty() || tool.tag.isEmpty())
        return fail(tr("Нет подписанного SDK или сборщика для %1.").arg(m_context->buildTag));
    const auto file = tool.files.value(asset);
    const auto path = m_root + "/" + asset;
    const auto sums = readFile(path + ".sums");
    m_key = file.sha256 + sdkHash;
    if (validSums(sums, tool, asset) && QFileInfo(path).size() == file.size && sha256Of(path) == file.sha256) {
        if (!save(m_root + "/releases.json", envelope))
            return fail(tr("Не удалось записать список сборок."));
        return prepare();
    }
    setStatus(tr("Загрузка сборщика Horizon %1…").arg(tool.tag));
    const auto base = list->bases.first();
    fetch(QUrl(fillUrl(base, tool.tag, "SHA256SUMS")), 1 << 20, [=, this](const QByteArray& checksums) {
        if (!validSums(checksums, tool, asset))
            return fail(tr("Неверная контрольная сумма SHA256SUMS для %1.").arg(tool.tag));
        fetch(QUrl(fillUrl(base, tool.tag, asset)), file.size, [=, this](const QByteArray& bytes) {
            if (bytes.size() != file.size || hash(bytes) != file.sha256)
                return fail(tr("Ошибка проверки SHA-256: %1").arg(asset));
            if (!save(path, bytes) || !save(path + ".sums", checksums) || !save(m_root + "/releases.json", envelope))
                return fail(tr("Не удалось сохранить %1").arg(path));
            prepare();
        });
    });
}

void OfficialBuild::prepare()
{
    const auto tag = m_context->buildTag;
    const auto baseLockHash = sha256Of(m_context->gameBuild + "/research-lock.json");
    if (baseLockHash.isEmpty())
        return fail(tr("Не читается research-lock.json базовой сборки %1.").arg(m_context->gameBuild));
    const auto folder = QDir(m_game + "/horizon-native-mods");
    QByteArray inputs = m_key.toLatin1() + tag.toUtf8() + '\0' + baseLockHash.toLatin1();
    for (const auto& info : folder.entryInfoList({ "*.hmod" }, QDir::Files, QDir::Name)) {
        QString error;
        const auto mod = readHorizonModManifest(info.absoluteFilePath(), &error);
        // A damaged disabled package is not part of the build; an enabled one fails in the builder.
        if (!mod || !HorizonModFiles::isEnabled(m_game, mod->id))
            continue;
        const auto digest = sha256Of(info.absoluteFilePath());
        if (digest.isEmpty() || m_ids.contains(mod->id))
            return fail(tr("Не читается пакет или повторяется ID: %1").arg(info.fileName()));
        m_ids << mod->id;
        inputs += digest.toLatin1();
    }
    if (m_ids.isEmpty()) {
        setStatus(tr("Нативные моды выключены"));
        return emitSucceeded();
    }
    m_ids.sort();
    m_key = hash(inputs);
    const auto saved = object(m_root + "/" + m_key + ".json");
    const auto version = saved.value("version").toString();
    if (!version.isEmpty() && checkResult(version).isEmpty()) {
        const auto path = m_root + "/versions/" + version;
        const auto digest = resultDigest(path);
        if (!digest.isEmpty() && digest == saved.value("digest").toString()) {
            const auto status = tr("Проверенный кэш нативной сборки: %1").arg(version);
            report(status);
            setStatus(status);
            m_context->gameBuild = path;
            return emitSucceeded();
        }
    }
    if (m_mode == Net::Mode::Offline)
        return fail(tr("Нет проверенной сборки для этого набора модов. Сначала запустите с подключением к сети."));
    const auto name = executableName("horizon-launcher");
    m_tool = m_root + "/" + name;
    MMCZip::ArchiveReader reader(m_root + "/" + QString(platformAsset()).replace("horizon-", "horizon-launcher-"));
    auto entry = reader.goToFile(name);
    int status = ARCHIVE_FATAL;
    const auto bytes = entry ? entry->readAll(&status) : QByteArray();
    if (bytes.isEmpty() || status != ARCHIVE_EOF || !save(m_tool, bytes))
        return fail(tr("Ошибка извлечения %1").arg(m_tool));
#ifndef Q_OS_WIN
    if (!QFile::setPermissions(m_tool, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
        return fail(tr("Нет прав на запуск %1").arg(m_tool));
#endif
    QString reason;
    const QString base = m_root + "/versions/" + tag;
    if (!stage(*m_context, base, reason))
        return fail(tr("Не удалось подготовить %1: %2").arg(base, reason));
    compile();
}

void OfficialBuild::compile()
{
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("HORIZON_LAUNCHER_HOME", m_root);
    env.insert("HORIZON_HOME", m_game);
    env.insert("HORIZON_LAUNCHER_NO_SELF_UPDATE", "1");
    env.remove("HORIZON_ACCOUNT_SESSIONS");
    QString program = m_tool;
    QStringList args{ "native-build", "--version", m_context->buildTag, "--trust-native-code", "--verbose" };
#ifdef Q_OS_LINUX
    env.remove("LD_LIBRARY_PATH");
    QFile osRelease("/etc/os-release");
    static const QRegularExpression nixos("^ID=\"?nixos\"?$", QRegularExpression::MultilineOption);
    if (osRelease.open(QIODevice::ReadOnly | QIODevice::Text) && nixos.match(QString::fromUtf8(osRelease.readAll())).hasMatch()) {
        QString shell = QStandardPaths::findExecutable("nix-shell");
        if (shell.isEmpty() && QFileInfo("/run/current-system/sw/bin/nix-shell").isExecutable())
            shell = "/run/current-system/sw/bin/nix-shell";
        if (shell.isEmpty())
            return fail(tr("На NixOS не найден nix-shell: нужны pkg-config, ALSA и libudev для сборки нативных модов."));
        program = shell;
        env.insert("ZOOF_NATIVE_CLI", m_tool);
        env.insert("ZOOF_NATIVE_TAG", m_context->buildTag);
        args = { "--extra-experimental-features", "nix-command flakes", "-I", "nixpkgs=flake:nixpkgs", "-p", "pkg-config",
                 "alsa-lib", "systemd", "--run",
                 "exec \"$ZOOF_NATIVE_CLI\" native-build --version \"$ZOOF_NATIVE_TAG\" --trust-native-code --verbose" };
    }
#endif
    m_process.setProcessEnvironment(env);
    m_process.setWorkingDirectory(m_root);
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, &OfficialBuild::drain);
    connect(&m_process, &QProcess::finished, this, &OfficialBuild::finish);
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(m_process.errorString());
    });
    setStatus(tr("Подготовка SDK Horizon и Rust…"));
    m_process.start(program, args);
}

void OfficialBuild::drain()
{
    m_buffer += m_process.readAllStandardOutput();
    while (m_buffer.contains('\n')) {
        const auto end = m_buffer.indexOf('\n');
        const auto line = QString::fromUtf8(m_buffer.left(end)).trimmed();
        m_buffer.remove(0, end + 1);
        if (line.isEmpty())
            continue;
        report(line);
        if (line.startsWith("error") || !m_error.startsWith("error"))
            m_error = line;
        QString stage = line;
        if (line.startsWith("Getting the mod tools"))
            stage = tr("Загрузка SDK Horizon: %1").arg(line.section(':', 1).trimmed());
        else if (line.startsWith("Downloading Rust"))
            stage = tr("Подготовка Rust: %1").arg(line.section(':', 1).trimmed());
        else if (line.startsWith("Building horizon-mixins"))
            stage = tr("Сборка horizon-mixins");
        else if (line.startsWith("Applying the mixins"))
            stage = tr("Применение миксинов");
        else if (line.startsWith("Compiling the mods"))
            stage = tr("Компиляция нативных модов");
        else if (line.startsWith("Installing the build"))
            stage = tr("Установка нативной сборки");
        setStatus(stage);
        static const QRegularExpression progress("(\\d+) of (\\d+) MB");
        const auto match = progress.match(line);
        if (match.hasMatch())
            setProgress(match.captured(1).toLongLong(), match.captured(2).toLongLong());
    }
}

QString OfficialBuild::checkResult(const QString& version) const
{
    const auto path = m_root + "/versions/" + version;
    if (!isSafeTag(version) || !version.startsWith("native-") || !isInstalledBuild(path))
        return tr("Нет установленного клиента %1").arg(version);
    const auto record = object(path + "/native-mods.json");
    const auto sdk = m_root + "/native/sdk/versions/" + m_context->buildTag + ".proof/sdk.json";
    const auto meta = object(sdk);
    const auto build = meta.value("build").toObject();
    const auto list = parseReleasesList(readFile(m_root + "/releases.json"));
    const auto digest = sha256Of(sdk);
    if (!list || digest.isEmpty() || std::none_of(list->tags.begin(), list->tags.end(), [&](const Release& r) {
            return r.tag == m_context->buildTag && r.files.value("sdk.json").sha256 == digest;
        }))
        return tr("Ошибка проверки подписи SDK: %1").arg(sdk);
    if (record.value("base") != m_context->buildTag || record.value("target") != "client" ||
        build.value("game") != m_context->minecraftVersion || record.value("horizon") != build.value("commit") ||
        build.value("commit").toString().size() != 40 || record.value("rust") != meta.value("toolchain").toObject().value("rust") ||
        record.value("horizon_mixins") != meta.value("mixins").toObject().value("rev"))
        return tr("Результат не соответствует сборке игры, Rust или mixins: %1").arg(version);
    QStringList ids;
    for (const auto& mod : record.value("mods").toArray())
        ids << mod.toObject().value("id").toString();
    ids.sort();
    if (ids != m_ids || !record.value("left_out").toArray().isEmpty())
        return tr("Собраны не все моды: %1").arg(QString::fromUtf8(QJsonDocument(record.value("left_out").toArray()).toJson()));
    for (const auto& entry : record.value("libraries").toArray()) {
        const auto lib = entry.toObject();
        const auto file = lib.value("file").toString();
        if (!isSafeTag(file) || lib.value("sha256").toString().isEmpty() || sha256Of(path + "/" + file) != lib.value("sha256"))
            return tr("Ошибка проверки библиотеки %1").arg(file);
    }
    return {};
}

void OfficialBuild::finish(int code, QProcess::ExitStatus status)
{
    drain();
    m_buffer += '\n';
    drain();
    if (status != QProcess::NormalExit || code)
        return fail(tr("Ошибка native-build (%1): %2").arg(code).arg(m_error));
    const auto version = object(m_root + "/instances.json").value("instances").toObject().value("horizon").toObject().value("version").toString();
    const auto error = checkResult(version);
    if (!error.isEmpty())
        return fail(error);
    const auto path = m_root + "/versions/" + version;
    const auto digest = resultDigest(path);
    const QJsonObject receipt{ { "version", version }, { "digest", digest } };
    if (digest.isEmpty() || !save(m_root + "/" + m_key + ".json", QJsonDocument(receipt).toJson()))
        return fail(tr("Не удалось сохранить кэш %1").arg(version));
    m_context->gameBuild = path;
    setStatus(tr("Запуск Horizon: %1").arg(version));
    emitSucceeded();
}
}  // namespace Horizon
