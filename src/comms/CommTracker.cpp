// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommTracker.h"

#include "../global/AnsiTextUtils.h"
#include "../global/JsonObj.h"
#include "../observer/gameobserver.h"
#include "../proxy/GmcpMessage.h"

#include <utility>
#include <vector>

#include <QDebug>
#include <QRegularExpression>
#include <QSet>

bool CommMessage::isFromYou() const
{
    return talker == QStringLiteral("you");
}

CommTracker::CommTracker(GameObserver &observer, QObject *const parent)
    : QObject{parent}
{
    observer.sig2_sentToUserGmcp.connect(m_lifetime,
                                         [this](const GmcpMessage &gmcp) { onUserGmcp(gmcp); });
}

void CommTracker::onUserGmcp(const GmcpMessage &msg)
{
    if (msg.isCommChannelList()) {
        if (auto optChannels = parseChannelList(msg)) {
            m_channels = std::move(optChannels.value());
            emit sig_updatedChannels(m_channels);
        } else {
            qWarning() << "Comm.Channel: ignoring a list that is not an array:" << msg.toRawBytes();
        }
        return;
    }

    if (msg.isCommChannelText()) {
        if (const auto optMessage = parseText(msg)) {
            emit sig_receivedMessage(optMessage.value());
        } else {
            qWarning() << "Comm.Channel: ignoring text without an object with channel and text:"
                       << msg.toRawBytes();
        }
        return;
    }
}

std::optional<std::vector<CommChannel>> CommTracker::parseChannelList(const GmcpMessage &msg)
{
    if (!msg.isCommChannelList() || !msg.getJsonDocument()) {
        return std::nullopt;
    }
    const auto optArray = msg.getJsonDocument()->getArray();
    if (!optArray) {
        return std::nullopt;
    }

    std::vector<CommChannel> channels;
    QSet<QString> seen;
    for (const auto &entry : optArray.value()) {
        const auto optObj = entry.getObject();
        if (!optObj) {
            continue;
        }
        const auto optName = optObj->getString("name");
        if (!optName || optName->isEmpty() || seen.contains(*optName)) {
            continue;
        }
        seen.insert(*optName);
        CommChannel channel;
        channel.name = optName.value();
        channel.caption = optObj->getString("caption").value_or(channel.name);
        channel.command = optObj->getString("command").value_or(QString{});
        channels.emplace_back(std::move(channel));
    }
    return channels;
}

std::optional<CommMessage> CommTracker::parseText(const GmcpMessage &msg)
{
    if (!msg.isCommChannelText() || !msg.getJsonDocument()) {
        return std::nullopt;
    }
    const auto optObj = msg.getJsonDocument()->getObject();
    if (!optObj) {
        return std::nullopt;
    }
    const auto &obj = optObj.value();

    const auto optChannel = obj.getString("channel");
    const auto optText = obj.getString("text");
    if (!optChannel || optChannel->isEmpty() || !optText) {
        return std::nullopt;
    }

    CommMessage message;
    message.channel = optChannel.value();
    message.text = optText.value();
    message.talker = obj.getString("talker").value_or(QString{});
    if (const auto optType = obj.getString("talker-type")) {
        message.talkerType = toTalkerType(optType.value());
    }
    if (const auto optDestination = obj.getString("destination")) {
        message.destination = optDestination.value();
    }

    // Sent messages already contain only the words; received ones are a whole sentence.
    message.words = message.isFromYou()
                        ? message.text
                        : extractQuotedWords(message.text, message.talker).value_or(message.text);
    return message;
}

// Why: the channel panel shows short lines like "[Fredegar]: no", because the tab already
// names the channel. MUME's Comm.Channel.Text has no field with only the words for messages
// you receive: "text" is the full sentence, e.g. "Fredegar tells you 'no'". So the words are
// taken from between the quotes of the GMCP text (never from the game output).
//
// This is deliberately strict, so a change in MUME's wording can't produce a wrong line:
// the visible text must end with a quote, and the opening quote must follow a space.
// The one ending allowed after the closing quote is the language of the words, e.g.
// "Bilbo says 'hi' in Westron.", a capitalised name of up to three words: it is shown
// after the words, "hi (Westron)", since it explains why the words may be garbled.
// If the talker's name has a quote (e.g. an NPC called "the 'Prancing' pony"), the search
// starts after the name, which begins the sentence; if the sentence doesn't begin with it,
// the opening quote can't be told apart safely.
// Anything else (emotes, socials, a future format without quotes) returns nullopt, and the
// caller shows MUME's full text instead.
//
// ANSI codes are kept: codes before the opening quote are carried over (so a colour set for
// the whole sentence still applies), the words keep their own codes, and trailing codes
// (usually a reset) are kept too.
std::optional<QString> CommTracker::extractQuotedWords(const QString &text, const QString &talker)
{
    std::vector<std::pair<qsizetype, qsizetype>> ansiSpans; // start, length
    mmqt::foreachAnsi(text, [&ansiSpans](const qsizetype start, const QStringView sv) {
        ansiSpans.emplace_back(start, sv.size());
    });

    std::vector<qsizetype> visible; // positions of characters that are not ANSI codes
    {
        auto span = ansiSpans.begin();
        for (qsizetype i = 0; i < text.size(); ++i) {
            if (span != ansiSpans.end() && i == span->first) {
                i += span->second - 1;
                ++span;
                continue;
            }
            visible.push_back(i);
        }
    }
    while (!visible.empty() && text[visible.back()].isSpace()) {
        visible.pop_back();
    }

    QString shown; // the visible text
    for (const qsizetype i : visible) {
        shown += text[i];
    }

    // Words in a language other than the common one end with it, e.g. "'...' in Beorning."
    static const QRegularExpression languageSuffix{
        QStringLiteral(R"(' in (\p{Lu}[\p{L}-]*(?: \p{Lu}[\p{L}-]*){0,2})\.$)")};
    QString language;
    if (const auto match = languageSuffix.match(shown); match.hasMatch()) {
        language = match.captured(1);
        visible.resize(static_cast<size_t>(match.capturedStart(0)) + 1);
        shown.truncate(match.capturedStart(0) + 1);
    }

    const QChar quote{'\''};
    if (visible.size() < 3 || text[visible.back()] != quote) {
        return std::nullopt;
    }
    const qsizetype close = visible.back();

    size_t first = 1;
    if (talker.contains(quote)) {
        if (!shown.startsWith(talker, Qt::CaseInsensitive)) {
            return std::nullopt;
        }
        first = static_cast<size_t>(talker.size());
    }

    std::optional<qsizetype> open;
    for (size_t k = first; k + 1 < visible.size(); ++k) {
        if (text[visible[k]] == quote && text[visible[k - 1]].isSpace()) {
            open = visible[k];
            break;
        }
    }
    if (!open || text.mid(*open + 1, close - *open - 1).trimmed().isEmpty()) {
        return std::nullopt;
    }

    QString result;
    for (const auto &[start, length] : ansiSpans) {
        if (start < *open) {
            result += text.mid(start, length);
        }
    }
    result += text.mid(*open + 1, close - *open - 1);
    for (const auto &[start, length] : ansiSpans) {
        if (start > close) {
            result += text.mid(start, length);
        }
    }
    if (!language.isEmpty()) {
        result += QStringLiteral(" (%1)").arg(language);
    }
    return result;
}

CommTalkerTypeEnum CommTracker::toTalkerType(const QString &type)
{
    if (type.isEmpty()) {
        return CommTalkerTypeEnum::NONE;
    }
    // NONE and OTHER have no gmcp value, so they never match a non-empty type
#define X_CASE(UPPER_CASE, value) \
    if (QStringLiteral(value) == type) { \
        return CommTalkerTypeEnum::UPPER_CASE; \
    }
    XFOREACH_COMM_TALKER_TYPE(X_CASE)
#undef X_CASE
    return CommTalkerTypeEnum::OTHER;
}
