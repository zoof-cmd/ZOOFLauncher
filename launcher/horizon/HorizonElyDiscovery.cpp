// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonElyDiscovery.h"

#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

#include <memory>

namespace Horizon {
namespace {

//! GET requests only; nothing but headers is expected before the blank line.
constexpr auto kHeaderTerminator = "\r\n\r\n";
constexpr qsizetype kMaxHeaderBufferSize = 16 * 1024;

QJsonObject endpoint(const QString& uri)
{
    return QJsonObject{ { QStringLiteral("uri"), uri } };
}

}  // namespace

QByteArray elyDiscoveryDocument()
{
    const QJsonObject sessionEndpoints{
        { QStringLiteral("join"), endpoint(QStringLiteral("https://authserver.ely.by/session/join")) },
        { QStringLiteral("verify"), endpoint(QStringLiteral("https://authserver.ely.by/session/hasJoined")) },
        { QStringLiteral("getProfileById"), endpoint(QStringLiteral("https://authserver.ely.by/session/profile/{profileId}")) },
    };

    const QJsonArray validUris{
        QStringLiteral("http://ely.by/"),
        QStringLiteral("https://ely.by/"),
        QStringLiteral("http://skinsystem.ely.by/"),
        QStringLiteral("https://skinsystem.ely.by/"),
        QStringLiteral("https://textures.minecraft.net/texture/{textureId}"),
        QStringLiteral("http://textures.minecraft.net/texture/{textureId}"),
    };

    QJsonObject getTexture = endpoint(QStringLiteral("http://ely.by/storage/skins/{textureId}"));
    getTexture.insert(QStringLiteral("validUris"), validUris);

    const QJsonObject profileEndpoints{
        { QStringLiteral("getByName"), endpoint(QStringLiteral("https://authserver.ely.by/api/users/profiles/minecraft/{name}")) },
        { QStringLiteral("getTexture"), getTexture },
    };

    const QJsonObject discovery{
        { QStringLiteral("session"), QJsonObject{ { QStringLiteral("endpoints"), sessionEndpoints } } },
        { QStringLiteral("profiles"), QJsonObject{ { QStringLiteral("endpoints"), profileEndpoints } } },
    };

    const QJsonObject root{ { QStringLiteral("discovery"), discovery } };

    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

ElyDiscoveryServer::ElyDiscoveryServer(QObject* parent) : QObject(parent)
{
    m_server = new QTcpServer(this);
}

ElyDiscoveryServer::~ElyDiscoveryServer() = default;

bool ElyDiscoveryServer::start(QString* error)
{
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        if (error != nullptr)
            *error = m_server->errorString();
        return false;
    }

    connect(m_server, &QTcpServer::newConnection, this, &ElyDiscoveryServer::handleConnection);
    return true;
}

QUrl ElyDiscoveryServer::url() const
{
    if (!m_server->isListening())
        return QUrl();

    return QUrl(QStringLiteral("http://127.0.0.1:%1/minecraft/client").arg(m_server->serverPort()));
}

void ElyDiscoveryServer::handleConnection()
{
    while (auto* socket = m_server->nextPendingConnection()) {
        socket->setParent(this);

        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);

        auto buffer = std::make_shared<QByteArray>();
        auto answered = std::make_shared<bool>(false);

        connect(socket, &QTcpSocket::readyRead, socket, [socket, buffer, answered] {
            if (*answered)
                return;

            buffer->append(socket->readAll());

            if (buffer->size() > kMaxHeaderBufferSize) {
                *answered = true;
                socket->close();
                return;
            }

            if (!buffer->contains(kHeaderTerminator))
                return;

            *answered = true;

            const qsizetype firstLineEnd = buffer->indexOf("\r\n");
            const QByteArray requestLine = buffer->left(firstLineEnd);

            QByteArray response;
            if (requestLine.startsWith("GET ")) {
                const QByteArray document = elyDiscoveryDocument();
                response = QByteArrayLiteral("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: ") +
                           QByteArray::number(document.size()) + QByteArrayLiteral("\r\nConnection: close\r\n\r\n") + document;
            } else {
                response = QByteArrayLiteral("HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            }

            socket->write(response);
            socket->disconnectFromHost();
        });
    }
}

}  // namespace Horizon
