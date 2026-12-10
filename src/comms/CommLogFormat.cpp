// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogFormat.h"

#include "../global/AnsiHtml.h"
#include "../global/AnsiTextUtils.h"
#include "../global/TextUtils.h"
#include "CommTracker.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>

namespace CommLogFormat {

namespace { // anonymous

// The escape sequence that turns this style on, e.g. "\x1b[32m".
NODISCARD QString toEscape(const RawAnsi &ansi)
{
    return mmqt::toQStringUtf8(ansi_string(ANSI_COLOR_SUPPORT_HI, ansi).getStdStringView());
}

NODISCARD const QString &getReset()
{
    static const QString reset = mmqt::toQStringUtf8(
        AnsiString::get_reset_string().getStdStringView());
    return reset;
}

// One line per entry: the view keeps one document block per row, so nothing in a message
// may start a block or edit what is before it (e.g. erase line). Only colours are kept.
NODISCARD QString oneLine(const QString &text)
{
    const QString colorsOnly = mmqt::keepAnsiColors(text);

    QString result;
    result.reserve(colorsOnly.size());
    for (const QChar c : std::as_const(colorsOnly)) {
        const char16_t u = c.unicode();
        // separators that QTextDocument turns into blocks or frames
        const bool separator = u == u'\r' || u == u'\n' || u == 0x2028 || u == 0x2029 || u == 0xFDD0
                               || u == 0xFDD1;
        if (separator) {
            result += QChar(' ');
        } else if (c == QChar(char_consts::C_ESC) || c == QChar('\t')
                   || c.category() != QChar::Other_Control) {
            result += c;
        }
    }
    return result;
}

// Colours the whole line: after every reset inside it (e.g. after a coloured talker
// name) the line's colour starts again.
NODISCARD QString colored(const QString &line, const QString &color)
{
    if (color.isEmpty()) {
        return line;
    }
    QString result = color;
    qsizetype done = 0;
    mmqt::foreachAnsi(line, [&](const qsizetype start, const QStringView sv) {
        // A reset is whatever takes a coloured style back to none, e.g. "[0m" or "[m".
        if (!mmqt::isAnsiColor(sv)
            || mmqt::parseAnsiColor(getRawAnsi(AnsiColor16Enum::red), sv) != RawAnsi{}) {
            return;
        }
        const qsizetype end = start + sv.size();
        result += line.mid(done, end - done) + color;
        done = end;
    });
    return result + line.mid(done);
}

NODISCARD QString capitalized(QString name)
{
    if (!name.isEmpty()) {
        name[0] = name[0].toUpper();
    }
    return name;
}

} // namespace

QString getTalkerTypeKey(const CommTalkerTypeEnum type)
{
    switch (type) {
    case CommTalkerTypeEnum::NPC:
        return QStringLiteral("npc");
    case CommTalkerTypeEnum::ALLY:
        return QStringLiteral("ally");
    case CommTalkerTypeEnum::NEUTRAL:
        return QStringLiteral("neutral");
    case CommTalkerTypeEnum::ENEMY:
        return QStringLiteral("enemy");
    case CommTalkerTypeEnum::PLAYER:
        return QStringLiteral("player");
    case CommTalkerTypeEnum::NONE:
    case CommTalkerTypeEnum::OTHER:
        break;
    }
    return QStringLiteral("other");
}

QString getTalkerTypeLabel(const QString &key)
{
    const auto tr = [](const char *const text) {
        return QCoreApplication::translate("CommLogFormat", text);
    };
    if (key == QStringLiteral("player")) {
        return tr("Players");
    }
    if (key == QStringLiteral("npc")) {
        return tr("NPCs");
    }
    if (key == QStringLiteral("ally")) {
        return tr("Allies");
    }
    if (key == QStringLiteral("neutral")) {
        return tr("Neutrals");
    }
    if (key == QStringLiteral("enemy")) {
        return tr("Enemies");
    }
    return tr("Others");
}

QStringList sortTalkerTypes(const QStringList &keys)
{
    static const QStringList order{QStringLiteral("player"),
                                   QStringLiteral("npc"),
                                   QStringLiteral("ally"),
                                   QStringLiteral("neutral"),
                                   QStringLiteral("enemy"),
                                   QStringLiteral("other")};
    QStringList sorted;
    for (const QString &key : order) {
        if (keys.contains(key)) {
            sorted.append(key);
        }
    }
    return sorted;
}

QString getTalkerColor(const CommTalkerTypeEnum type)
{
    switch (type) {
    case CommTalkerTypeEnum::ALLY:
        return toEscape(getRawAnsi(AnsiColor16Enum::green));
    case CommTalkerTypeEnum::ENEMY:
        return toEscape(getRawAnsi(AnsiColor16Enum::yellow)); // like enemies in the room panel
    case CommTalkerTypeEnum::NEUTRAL:
        return toEscape(getRawAnsi(AnsiColor16Enum::cyan));
    case CommTalkerTypeEnum::PLAYER:
        return toEscape(RawAnsi{}.withBold());
    case CommTalkerTypeEnum::NPC:
    case CommTalkerTypeEnum::NONE:
    case CommTalkerTypeEnum::OTHER:
        break;
    }
    return QString{};
}

QString formatMessage(const CommMessage &message,
                      const QString &channelLabel,
                      const QString &channelColor)
{
    QString line;
    if (!channelLabel.isEmpty()) {
        line += QStringLiteral("[%1] ").arg(channelLabel);
    }

    if (message.isFromYou()) {
        // Your own messages: MUME sends only the words, and who they went to.
        line += message.destination
                    ? QStringLiteral("[You -> %1]: ").arg(message.destination.value())
                    : QStringLiteral("[You]: ");
        line += message.words;
    } else if (message.talker.isEmpty() || message.words == message.text) {
        // Emotes, socials, or a line whose words couldn't be told apart: as MUME wrote it.
        line += message.text;
    } else {
        const QString color = getTalkerColor(message.talkerType);
        const QString talker = capitalized(message.talker);
        line += QStringLiteral("[%1]: ").arg(color.isEmpty() ? talker : color + talker + getReset());
        line += message.words;
    }
    return colored(oneLine(line), channelColor) + getReset();
}

QHash<QString, QString> makeShortTags(const QStringList &labels)
{
    QHash<QString, QString> tags;
    for (const QString &label : labels) {
        QString tag = label;
        for (qsizetype length = 1; length < label.size(); ++length) {
            const QString start = label.left(length);
            const bool shared
                = std::any_of(labels.begin(), labels.end(), [&label, &start](const QString &other) {
                      return other.compare(label, Qt::CaseInsensitive) != 0
                             && other.startsWith(start, Qt::CaseInsensitive);
                  });
            if (!shared) {
                tag = start;
                break;
            }
        }
        tags.insert(label, tag.toUpper());
    }
    return tags;
}

} // namespace CommLogFormat
