// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <QByteArray>

namespace Horizon {
bool verifyReleaseSignature(const QByteArray& payload, const QByteArray& signature);
}
