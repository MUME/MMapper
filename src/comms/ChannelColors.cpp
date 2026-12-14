// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "ChannelColors.h"

#include "../configuration/configuration.h"
#include "../global/AnsiTextUtils.h"
#include "../preferences/AnsiColorTables.h"

#include <algorithm>
#include <cmath>

namespace ChannelColors {

namespace { // anonymous

NODISCARD QString toCode(const AnsiColorVariant &color)
{
    return AnsiColorTables::generateAnsiString(color, AnsiColorVariant{}, false, false, false);
}

// MUME's default colours ("change colour" in the game). Whispers and questions have no
// colour field of their own; they are said aloud, so they take "say".
NODISCARD QString getMumeColor(const QString &channel)
{
    const auto ansi = [](const AnsiColor16Enum color) { return toCode(AnsiColorVariant{color}); };
    if (channel == QStringLiteral("tales") || channel == QStringLiteral("songs")) {
        return ansi(AnsiColor16Enum::yellow); // narrate, song
    }
    if (channel == QStringLiteral("tells")) {
        return ansi(AnsiColor16Enum::green);
    }
    if (channel == QStringLiteral("yells")) {
        return ansi(AnsiColor16Enum::magenta);
    }
    if (channel == QStringLiteral("says") || channel == QStringLiteral("whispers")
        || channel == QStringLiteral("questions") || channel == QStringLiteral("prayers")
        || channel == QStringLiteral("socials") || channel == QStringLiteral("emotes")) {
        return ansi(AnsiColor16Enum::cyan); // say, pray, social, emote
    }
    return QString{};
}

// World of Warcraft's default chat colours, by the closest kind of WoW message.
NODISCARD QString getWowColor(const QString &channel)
{
    const auto rgb = [](const uint8_t r, const uint8_t g, const uint8_t b) {
        return toCode(AnsiColorVariant{AnsiColorRGB{r, g, b}});
    };
    if (channel == QStringLiteral("tells") || channel == QStringLiteral("whispers")) {
        return rgb(255, 128, 255); // whisper
    }
    if (channel == QStringLiteral("tales")) {
        return rgb(255, 192, 192); // general channel
    }
    if (channel == QStringLiteral("says") || channel == QStringLiteral("questions")) {
        return rgb(255, 255, 255); // say
    }
    if (channel == QStringLiteral("yells")) {
        return rgb(255, 64, 64); // yell
    }
    if (channel == QStringLiteral("socials") || channel == QStringLiteral("emotes")) {
        return rgb(255, 128, 64); // emote
    }
    if (channel == QStringLiteral("songs")) {
        return rgb(255, 127, 0); // raid
    }
    if (channel == QStringLiteral("prayers")) {
        return rgb(255, 255, 0); // system
    }
    return QString{};
}

// Relative luminance and contrast ratio as WCAG defines them.
NODISCARD double getLuminance(const QColor &color)
{
    const auto linear = [](const double c) {
        return (c <= 0.03928) ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    // Qt gives float components; say so, as clang warns about silent promotion.
    return 0.2126 * linear(static_cast<double>(color.redF()))
           + 0.7152 * linear(static_cast<double>(color.greenF()))
           + 0.0722 * linear(static_cast<double>(color.blueF()));
}

NODISCARD double getContrast(const QColor &a, const QColor &b)
{
    const double la = getLuminance(a);
    const double lb = getLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace

QString getPresetColor(const ChannelColorsEnum preset, const QString &channel)
{
    switch (preset) {
    case ChannelColorsEnum::MUME:
        return getMumeColor(channel);
    case ChannelColorsEnum::WOW:
        return getWowColor(channel);
    case ChannelColorsEnum::NONE:
        break;
    }
    return QString{};
}

QString getChannelColor(const QString &channel)
{
    const auto &settings = getConfig().communicationsPanel;
    return settings.getCustomChannelColor(channel).value_or(
        getPresetColor(settings.getChannelColors(), channel));
}

QString toEscape(const QString &code)
{
    if (code.isEmpty()) {
        return QString{};
    }
    return QChar(char_consts::C_ESC) + code;
}

std::optional<QColor> getTextColor(const QString &code)
{
    const std::optional<RawAnsi> ansi = mmqt::parseAnsiColor(RawAnsi{}, toEscape(code));
    if (!ansi.has_value() || ansi->fg.hasDefaultColor()) {
        return std::nullopt;
    }
    return mmqt::decodeColor(ansi->fg, QColor{}, ansi->hasBold());
}

std::optional<QColor> getReadableColor(const QString &code, const QColor &background)
{
    std::optional<QColor> textColor = getTextColor(code);
    if (!textColor.has_value()) {
        return std::nullopt;
    }

    QColor color = textColor.value();
    // Normal text needs a contrast of 4.5 (WCAG AA); keep the hue, change the lightness.
    static constexpr double MIN_CONTRAST = 4.5;
    // Towards white or black, whichever can get further from the background.
    const bool lighten = getContrast(Qt::white, background) > getContrast(Qt::black, background);
    float hue = 0;
    float saturation = 0;
    float lightness = 0;
    color.getHslF(&hue, &saturation, &lightness);
    for (int step = 0; step < 20 && getContrast(color, background) < MIN_CONTRAST; ++step) {
        lightness = std::clamp(lightness + (lighten ? 0.05f : -0.05f), 0.0f, 1.0f);
        color.setHslF(hue, saturation, lightness);
    }
    return color;
}

} // namespace ChannelColors
