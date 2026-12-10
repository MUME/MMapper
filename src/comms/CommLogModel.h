#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"
#include "CommTracker.h"

#include <vector>

#include <QAbstractListModel>
#include <QDateTime>

// One line of the Communications Panel: a Comm.Channel.Text message and when it arrived.
struct NODISCARD CommLogEntry final
{
    QDateTime time;
    CommMessage message;
};

// Every channel message of the session, oldest first; the panel's tabs filter it.
class NODISCARD_QOBJECT CommLogModel final : public QAbstractListModel
{
    Q_OBJECT

private:
    std::vector<CommLogEntry> m_entries;

public:
    // Data roles besides Qt::DisplayRole (MUME's full text, which may contain ANSI codes).
    enum Role : int {
        ChannelRole = Qt::UserRole + 1, // QString
        TalkerRole,                     // QString
        TalkerTypeRole,                 // int, a CommTalkerTypeEnum
        DestinationRole,                // QString, only on messages you sent
        FromYouRole,                    // bool
        WordsRole,                      // QString, see CommMessage::words
        TimeRole,                       // QDateTime
    };

public:
    // Oldest lines are dropped beyond this; not a setting, since everyone would just pick
    // the largest value.
    static constexpr const int MAX_LINES = 5000;

    explicit CommLogModel(QObject *parent = nullptr);

    NODISCARD int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    NODISCARD QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    NODISCARD QHash<int, QByteArray> roleNames() const override;

    NODISCARD const CommLogEntry &getEntry(int row) const;

public slots:
    void clear();
    void slot_addMessage(const CommMessage &message);
};
