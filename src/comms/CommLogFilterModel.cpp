// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogFilterModel.h"

#include "CommLogFormat.h"

CommLogFilterModel::CommLogFilterModel(QObject *const parent)
    : QSortFilterProxyModel(parent)
{}

CommLogFilterModel::~CommLogFilterModel() = default;

// Each setter does nothing if nothing changes: views redraw their whole log on a change,
// and the settings are applied again after every one of them.

void CommLogFilterModel::showAll(const QSet<QString> &channels,
                                 const QHash<QString, QString> &labels)
{
    if (m_allTab && m_channels == channels && m_labels == labels) {
        return;
    }
    m_allTab = true;
    m_channels = channels;
    m_labels = labels;
    invalidate();
}

void CommLogFilterModel::showChannel(const QString &channel)
{
    if (!m_allTab && m_channels == QSet<QString>{channel}) {
        return;
    }
    m_allTab = false;
    m_channels = QSet<QString>{channel};
    m_labels.clear();
    invalidate();
}

void CommLogFilterModel::setShowOwnMessages(const bool show)
{
    if (m_showOwnMessages == show) {
        return;
    }
    m_showOwnMessages = show;
    invalidate();
}

void CommLogFilterModel::setHiddenTalkerTypes(const QHash<QString, QSet<QString>> &hidden)
{
    if (m_hiddenTalkerTypes == hidden) {
        return;
    }
    m_hiddenTalkerTypes = hidden;
    invalidate();
}

void CommLogFilterModel::setChannelColors(const QHash<QString, QString> &colors)
{
    if (m_channelColors == colors) {
        return;
    }
    m_channelColors = colors;
    invalidate();
}

bool CommLogFilterModel::accepts(const CommMessage &message) const
{
    if (!m_channels.contains(message.channel)) {
        return false;
    }
    if (message.isFromYou()) {
        return m_showOwnMessages;
    }
    const auto it = m_hiddenTalkerTypes.constFind(message.channel);
    return it == m_hiddenTalkerTypes.cend()
           || !it->contains(CommLogFormat::getTalkerTypeKey(message.talkerType));
}

const CommMessage &CommLogFilterModel::getSourceMessage(const int sourceRow) const
{
    const auto *const log = qobject_cast<const CommLogModel *>(sourceModel());
    return deref(log).getEntry(sourceRow).message;
}

bool CommLogFilterModel::filterAcceptsRow(const int source_row,
                                          const QModelIndex & /* source_parent */) const
{
    return accepts(getSourceMessage(source_row));
}

QVariant CommLogFilterModel::data(const QModelIndex &index, const int role) const
{
    if (role != LineRole || !index.isValid()) {
        return QSortFilterProxyModel::data(index, role);
    }
    const CommMessage &message = getSourceMessage(mapToSource(index).row());
    const QString label = m_allTab ? m_labels.value(message.channel, message.channel) : QString{};
    return CommLogFormat::formatMessage(message, label, m_channelColors.value(message.channel));
}

QHash<int, QByteArray> CommLogFilterModel::roleNames() const
{
    QHash<int, QByteArray> roles = QSortFilterProxyModel::roleNames();
    roles[LineRole] = "line";
    return roles;
}
