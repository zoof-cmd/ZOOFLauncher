// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QByteArray>
#include <QString>

namespace Horizon {

//! The session horizon-client reads with --session-stdin (Horizon's docs/api/launch.md, "The session JSON"): the
//! player's name, the UUID without dashes in lowercase, the access token and user_type "msa".
QByteArray sessionJson(const QString& name, const QString& uuid, const QString& accessToken);

}  // namespace Horizon
