#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/AnsiTextUtils.h"
#include "../global/macros.h"

#include <vector>

#include <QColor>
#include <QString>

// Widget-free home for the ANSI 16-color swatch table and string <-> color
// conversions used by preferences/ansicombo.{h,cpp}'s AnsiCombo widget (see
// AnsiCombo::initColours()/colorFromString()), which delegates to this file
// instead of duplicating the logic.
namespace AnsiColorTables {

// One entry in the 17-row fg/bg swatch list: index 0 is always the
// "default" (no color) entry, followed by one row per XFOREACH_ANSI_COLOR_0_7
// color in low-then-high order (black, BLACK, red, RED, ...), matching
// AnsiCombo::initColours()'s UI ordering.
struct NODISCARD Entry final
{
    AnsiColor16 color;
    QString description; // e.g. "default", "red", "bright red"
};

NODISCARD const std::vector<Entry> &colorTable();

// e.g. "default", "bright red", "color 208 (#ff8700)" (256-color) or "#40e0d0" (24-bit)
NODISCARD QString getColorName(const AnsiColorVariant &color);

// Mirrors AnsiCombo::AnsiColor (see ansicombo.h): the decoded fg/bg/style
// state of a single ANSI escape-sequence string.
struct NODISCARD ParsedColor final
{
    // 16-color, 256-color or 24-bit, exactly as the string says.
    AnsiColorVariant bg;
    AnsiColorVariant fg;
    bool bold = false;
    bool italic = false;
    bool underline = false;

    // The default (unset) colors are drawn as ANSI black on ANSI white.
    NODISCARD QColor getBgColor() const
    {
        return mmqt::decodeColor(bg, mmqt::toQColor(AnsiColor16Enum::white), false);
    }
    NODISCARD QColor getFgColor() const
    {
        return mmqt::decodeColor(fg, mmqt::toQColor(AnsiColor16Enum::black), false);
    }
    NODISCARD QString getBgName() const { return getColorName(bg); }
    NODISCARD QString getFgName() const { return getColorName(fg); }
};

// \return the decoded fg/bg/style state of an ANSI escape-sequence string
// like "[1;32m", or a default-constructed ParsedColor if it isn't valid.
NODISCARD ParsedColor colorFromString(const QString &ansiString);

// Builds the ANSI escape-sequence string with the leading ESC stripped (e.g.
// "[1;32m", the same representation Configuration::ParserSettings::
// roomNameColor/roomDescColor store) for the given fg/bg/style combination,
// or an empty string for the default (no style at all) combination. 256-color and
// 24-bit colors use semicolons, as MUME does (https://mume.org/help/ansi_codes).
NODISCARD QString generateAnsiString(
    AnsiColorVariant fg, AnsiColorVariant bg, bool bold, bool italic, bool underline);

} // namespace AnsiColorTables
