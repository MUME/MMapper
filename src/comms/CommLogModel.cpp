// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogModel.h"

CommLogModel::CommLogModel(QObject *const parent)
    : QAbstractListModel(parent)
{}

int CommLogModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return static_cast<int>(m_entries.size());
}

QVariant CommLogModel::data(const QModelIndex &index, const int role) const
{
    if (!index.isValid() || index.row() < 0
        || static_cast<size_t>(index.row()) >= m_entries.size()) {
        return QVariant();
    }

    const CommLogEntry &entry = getEntry(index.row());
    const CommMessage &message = entry.message;
    switch (role) {
    case Qt::DisplayRole:
        return message.text;
    case ChannelRole:
        return message.channel;
    case TalkerRole:
        return message.talker;
    case TalkerTypeRole:
        return static_cast<int>(message.talkerType);
    case DestinationRole:
        return message.destination ? QVariant{message.destination.value()} : QVariant{};
    case FromYouRole:
        return message.isFromYou();
    case WordsRole:
        return message.words;
    case TimeRole:
        return entry.time;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> CommLogModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[Qt::DisplayRole] = "display";
    roles[ChannelRole] = "channel";
    roles[TalkerRole] = "talker";
    roles[TalkerTypeRole] = "talkerType";
    roles[DestinationRole] = "destination";
    roles[FromYouRole] = "fromYou";
    roles[WordsRole] = "words";
    roles[TimeRole] = "time";
    return roles;
}

const CommLogEntry &CommLogModel::getEntry(const int row) const
{
    return m_entries.at(static_cast<size_t>(row));
}

void CommLogModel::clear()
{
    if (m_entries.empty()) {
        return;
    }
    beginRemoveRows(QModelIndex(), 0, static_cast<int>(m_entries.size()) - 1);
    m_entries.clear();
    endRemoveRows();
}

void CommLogModel::slot_addMessage(const CommMessage &message)
{
    const int row = static_cast<int>(m_entries.size());
    beginInsertRows(QModelIndex(), row, row);
    m_entries.push_back(CommLogEntry{QDateTime::currentDateTime(), message});
    endInsertRows();

    // Beyond MAX_LINES, the oldest lines go.
    if (const int over = static_cast<int>(m_entries.size()) - MAX_LINES; over > 0) {
        beginRemoveRows(QModelIndex(), 0, over - 1);
        m_entries.erase(m_entries.begin(), m_entries.begin() + over);
        endRemoveRows();
    }
}
