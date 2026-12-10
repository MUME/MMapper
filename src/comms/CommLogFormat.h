#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"
#include "CommTracker.h"

#include <QHash>
#include <QString>
#include <QStringList>

namespace CommLogFormat {

// ANSI SGR code that colours a talker of this type, or empty for the default colour.
NODISCARD QString getTalkerColor(CommTalkerTypeEnum type);

// Talker types as the settings store them, e.g. "npc"; messages without a known type
// are "other". MUME's help names npc, ally, neutral and enemy, and it also sends "player".
NODISCARD QString getTalkerTypeKey(CommTalkerTypeEnum type);
// The name players see, e.g. "NPCs".
NODISCARD QString getTalkerTypeLabel(const QString &key);
// The keys in a fixed order (players first, "other" last); unknown keys are dropped.
NODISCARD QStringList sortTalkerTypes(const QStringList &keys);

// One line for the Communications Panel, as ANSI text ending in a reset, without a newline.
// Channel messages are short, like "[Fredegar]: no" or "[You -> Fredegar]: hi";
// channelLabel, if not empty, is put in front, e.g. "[tell] [Fredegar]: no";
// channelColor, an ANSI escape sequence like "\x1b[32m" or empty, colours the whole line.
NODISCARD QString formatMessage(const CommMessage &message,
                                const QString &channelLabel,
                                const QString &channelColor = QString{});

// Short channel tags for the "All" tab, by label: the shortest start of each label that no
// other label starts with, in capitals, e.g. "tell" -> "T", and "say" / "sing" -> "SA" / "SI".
// MUME sends the channel list, so the tags can't be picked by hand.
NODISCARD QHash<QString, QString> makeShortTags(const QStringList &labels);

} // namespace CommLogFormat
