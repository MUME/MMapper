// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogFormat.h"

#include "CommTracker.h"

#include <algorithm>

#include <QCoreApplication>

namespace CommLogFormat {

namespace { // anonymous

const auto RESET = QStringLiteral("\x1b[0m");

// One line per entry: the view keeps one document block per row.
NODISCARD QString oneLine(QString text)
{
    text.replace(QChar('\r'), QChar(' '));
    text.replace(QChar('\n'), QChar(' '));
    return text;
}

// Colours the whole line: after every reset inside it (e.g. after a coloured talker
// name) the line's colour starts again.
NODISCARD QString colored(const QString &line, const QString &color)
{
    if (color.isEmpty()) {
        return line;
    }
    QString result = line;
    result.replace(RESET, RESET + color);
    result.replace(QStringLiteral("\x1b[m"), RESET + color);
    return color + result;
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
        return QStringLiteral("\x1b[32m"); // green
    case CommTalkerTypeEnum::ENEMY:
        return QStringLiteral("\x1b[33m"); // yellow, like enemies in the room panel
    case CommTalkerTypeEnum::NEUTRAL:
        return QStringLiteral("\x1b[36m"); // cyan
    case CommTalkerTypeEnum::PLAYER:
        return QStringLiteral("\x1b[1m"); // bold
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
        line += QStringLiteral("[%1]: ").arg(color.isEmpty() ? talker : color + talker + RESET);
        line += message.words;
    }
    return colored(oneLine(line), channelColor) + RESET;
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
