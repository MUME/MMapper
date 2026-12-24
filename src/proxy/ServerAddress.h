#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <cstdint>

#include <QString>
#include <QUrl>

/// True for the address of the live game, whose certificate should always be valid.
NODISCARD extern bool isLiveMume(const QString &host, uint16_t port);

/// The WebSocket address to fall back to, or an empty string if there's none.
/// Only the live game has a default, because another server's players would otherwise
/// end up in the live game without noticing.
NODISCARD extern QString getDefaultWebSocketUrl(const QString &host, uint16_t port);

/// The address that the web client of a server is expected to use.
NODISCARD extern QUrl makeWebSocketUrl(const QString &host);

/// Returns an empty URL unless it's a valid and encrypted (wss) WebSocket address.
NODISCARD extern QUrl parseWebSocketUrl(const QString &s);
