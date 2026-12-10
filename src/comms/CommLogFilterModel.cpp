// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogFilterModel.h"

#include "CommLogFormat.h"
#include "CommLogModel.h"

CommLogFilterModel::CommLogFilterModel(QObject *const parent)
    : QSortFilterProxyModel(parent)
{}

CommLogFilterModel::~CommLogFilterModel() = default;

void CommLogFilterModel::showAll(const QSet<QString> &channels)
{
    m_allTab = true;
    m_channels = channels;
    invalidate();
}

void CommLogFilterModel::showChannel(const QString &channel)
{
    m_allTab = false;
    m_channels = QSet<QString>{channel};
    invalidate();
}

void CommLogFilterModel::setShowOwnMessages(const bool show)
{
    m_showOwnMessages = show;
    invalidate();
}

void CommLogFilterModel::setHiddenTalkerTypes(const QHash<QString, QSet<QString>> &hidden)
{
    m_hiddenTalkerTypes = hidden;
    invalidate();
}

bool CommLogFilterModel::filterAcceptsRow(const int source_row,
                                          const QModelIndex &source_parent) const
{
    const QModelIndex index = sourceModel()->index(source_row, 0, source_parent);
    const QString channel = index.data(CommLogModel::ChannelRole).toString();
    if (!m_channels.contains(channel)) {
        return false;
    }
    if (index.data(CommLogModel::FromYouRole).toBool()) {
        return m_showOwnMessages;
    }
    const auto it = m_hiddenTalkerTypes.constFind(channel);
    if (it == m_hiddenTalkerTypes.cend()) {
        return true;
    }
    const auto type = static_cast<CommTalkerTypeEnum>(
        index.data(CommLogModel::TalkerTypeRole).toInt());
    return !it->contains(CommLogFormat::getTalkerTypeKey(type));
}
