// SPDX-License-Identifier: GPL-3.0-only

#include "HorizonGameLaunch.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace Horizon {

QByteArray sessionJson(const QString& name, const QString& uuid, const QString& accessToken)
{
    QString cleanUuid = uuid;
    cleanUuid.remove('-');
    cleanUuid = cleanUuid.toLower();

    QJsonObject obj;
    obj["name"] = name;
    obj["uuid"] = cleanUuid;
    obj["access_token"] = accessToken;
    obj["user_type"] = QStringLiteral("msa");
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}

}  // namespace Horizon
