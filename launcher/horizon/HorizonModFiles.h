// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <QString>

namespace HorizonModFiles {

bool isValidId(const QString& id);
bool isEnabled(const QString& gameRoot, const QString& id);
bool setEnabled(const QString& gameRoot, const QString& id, bool enabled, QString* error = nullptr);

}  // namespace HorizonModFiles
