#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/ConfigEnums.h"
#include "../global/macros.h"

#include <optional>

#include <QColor>
#include <QString>

// Colours of the Communications Panel's channels. A colour is an ANSI SGR code as the settings
// store them (like the parser's room name colour), e.g. "[33m" for yellow, without the
// escape character; an empty code means no colour.
namespace ChannelColors {

// The preset's colour of a MUME channel (by Comm.Channel name, e.g. "tells"); empty for
// channels the preset doesn't know.
NODISCARD QString getPresetColor(ChannelColorsEnum preset, const QString &channel);

// The channel's colour from the settings: the player's pick, else the preset's.
NODISCARD QString getChannelColor(const QString &channel);

// The code as an escape sequence to put in ANSI text, e.g. "\x1b[33m"; empty if none.
NODISCARD QString toEscape(const QString &code);

// The code's text colour, as the panel's lines show it; nullopt if it sets none.
NODISCARD std::optional<QColor> getTextColor(const QString &code);

// The code's text colour, made darker or lighter until it reads well on background,
// e.g. MUME's yellow on a light tab bar; nullopt if the code sets no text colour.
NODISCARD std::optional<QColor> getReadableColor(const QString &code, const QColor &background);

} // namespace ChannelColors
