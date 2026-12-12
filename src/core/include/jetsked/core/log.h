// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 The JetSked contributors
#pragma once

#include "jetsked/core/result.h"

#include <QString>

namespace jetsked::log {

/// Installs a Qt message handler that writes every message to stderr and, if
/// `directory` is not empty, appends it to `directory/jetsked.log` as well.
///
/// Each module logs through its own category "jetsked.<module>" (generated
/// <jetsked/<module>/logging.h>); filter with QT_LOGGING_RULES. Never log
/// secrets, and never log the user's position more precisely than a
/// 6-character locator (docs/privacy.md rule 6).
[[nodiscard]] Result<void> install(const QString &directory = {});

/// Restores Qt's default handler and closes the log file.
void uninstall();

} // namespace jetsked::log
