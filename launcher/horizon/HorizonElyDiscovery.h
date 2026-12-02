// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QObject>
#include <QUrl>

class QTcpServer;

namespace Horizon {

//! The Minecraft services discovery document that points Horizon's session calls at Ely.by.
//! Horizon reads it from HORIZON_API_DISCOVERY (like authlib's minecraft.api.discovery.host):
//! session/join, session/verify (hasJoined), session/getProfileById, profiles/getByName and the
//! texture URL prefixes profiles/getTexture/validUris.
QByteArray elyDiscoveryDocument();

//! Serves elyDiscoveryDocument() over HTTP on 127.0.0.1 for as long as it lives, because Horizon
//! fetches the document with an HTTP GET (no file:// support). Any GET path gets the document.
class ElyDiscoveryServer : public QObject {
    Q_OBJECT

   public:
    explicit ElyDiscoveryServer(QObject* parent = nullptr);
    ~ElyDiscoveryServer() override;

    //! Listens on 127.0.0.1 with a free port. Returns false and sets *error when it can't.
    bool start(QString* error = nullptr);
    //! http://127.0.0.1:<port>/minecraft/client once started, else an empty URL.
    QUrl url() const;

   private:
    void handleConnection();

    QTcpServer* m_server = nullptr;
};

}  // namespace Horizon
