#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/Flags.h"
#include "../global/Signal2.h"
#include "../global/macros.h"

#include <cstdint>
#include <optional>
#include <vector>

#include <QObject>
#include <QString>

class GameObserver;
class GmcpMessage;

// https://mume.org/help/gmcp_comm.channel
// X(UPPER_CASE, "gmcp value")
#define XFOREACH_COMM_TALKER_TYPE(X) \
    X(NONE, "") \
    X(NPC, "npc") \
    X(ALLY, "ally") \
    X(NEUTRAL, "neutral") \
    X(ENEMY, "enemy") \
    X(PLAYER, "player") \
    X(OTHER, "") \
    /* define comm talker types above */

enum class NODISCARD CommTalkerTypeEnum : uint8_t {
#define X_DECL_COMM_TALKER_TYPE(UPPER_CASE, value) UPPER_CASE,
    XFOREACH_COMM_TALKER_TYPE(X_DECL_COMM_TALKER_TYPE)
#undef X_DECL_COMM_TALKER_TYPE
};

#define X_COUNT(...) +1
static constexpr const size_t NUM_COMM_TALKER_TYPES = XFOREACH_COMM_TALKER_TYPE(X_COUNT);
#undef X_COUNT
static_assert(NUM_COMM_TALKER_TYPES == 7);
DEFINE_ENUM_COUNT(CommTalkerTypeEnum, NUM_COMM_TALKER_TYPES)

// One entry of Comm.Channel.List
struct NODISCARD CommChannel final
{
    QString name;    // e.g. "tells"
    QString caption; // e.g. "Tells"
    QString command; // e.g. "tell"

    // What players see for this channel: the command they type ("narrate", not "Tales"),
    // or the caption if MUME sends no command.
    NODISCARD const QString &getLabel() const { return command.isEmpty() ? caption : command; }

    NODISCARD bool operator==(const CommChannel &) const = default;
};

// One Comm.Channel.Text message
struct NODISCARD CommMessage final
{
    QString channel;
    QString talker; // "you" for messages the player sent
    CommTalkerTypeEnum talkerType = CommTalkerTypeEnum::NONE;
    std::optional<QString> destination; // only on sent messages
    QString text;                       // as sent by MUME; may contain ANSI codes
    QString words; // just what was said if it can be told apart, otherwise the same as text

    NODISCARD bool isFromYou() const;
};

Q_DECLARE_METATYPE(CommChannel)
Q_DECLARE_METATYPE(CommMessage)

// Turns Comm.Channel GMCP into channels and messages; no widgets.
class NODISCARD_QOBJECT CommTracker final : public QObject
{
    Q_OBJECT

private:
    std::vector<CommChannel> m_channels;
    Signal2Lifetime m_lifetime;

public:
    explicit CommTracker(GameObserver &observer, QObject *parent);

public:
    NODISCARD const std::vector<CommChannel> &getChannels() const { return m_channels; }

public:
    NODISCARD static std::optional<std::vector<CommChannel>> parseChannelList(const GmcpMessage &);
    NODISCARD static std::optional<CommMessage> parseText(const GmcpMessage &);
    NODISCARD static CommTalkerTypeEnum toTalkerType(const QString &);
    NODISCARD static std::optional<QString> extractQuotedWords(const QString &text,
                                                               const QString &talker);

private:
    void onUserGmcp(const GmcpMessage &msg);

signals:
    void sig_updatedChannels(const std::vector<CommChannel> &channels);
    void sig_receivedMessage(const CommMessage &message);
};
