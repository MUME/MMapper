#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <QString>

// Key used to store a per-character portrait choice in GroupConfig.
//
// QSettings keys are case-insensitive on some platforms, and a '/' would turn
// into a subgroup (which GroupConfig::read() silently drops), so normalize both.
NODISCARD inline QString portraitOverrideKey(const QString &displayName)
{
    QString key = displayName.trimmed().toLower();
    key.replace(QLatin1Char('/'), QLatin1Char('_'));
    key.replace(QLatin1Char('\\'), QLatin1Char('_'));
    return key;
}
