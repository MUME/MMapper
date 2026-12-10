#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <QHash>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QString>

// The rows of a CommLogModel that one tab shows:
// - the "All" tab: the channels chosen for it;
// - a channel tab: only the messages of that channel.
class NODISCARD_QOBJECT CommLogFilterModel final : public QSortFilterProxyModel
{
    Q_OBJECT

private:
    QSet<QString> m_channels;
    bool m_allTab = true;
    bool m_showOwnMessages = true;
    QHash<QString, QSet<QString>> m_hiddenTalkerTypes; // by channel; keys of CommLogFormat

public:
    explicit CommLogFilterModel(QObject *parent = nullptr);
    ~CommLogFilterModel() final;

public:
    // "All" tab: these channels.
    void showAll(const QSet<QString> &channels);
    // One channel tab.
    void showChannel(const QString &channel);
    // Messages you sent (talker "you").
    void setShowOwnMessages(bool show);

    // Messages from others whose talker type is hidden on their channel are not shown.
    void setHiddenTalkerTypes(const QHash<QString, QSet<QString>> &hidden);

    NODISCARD bool isAllTab() const { return m_allTab; }
    NODISCARD const QSet<QString> &getChannels() const { return m_channels; }
    NODISCARD bool getShowOwnMessages() const { return m_showOwnMessages; }
    NODISCARD const QHash<QString, QSet<QString>> &getHiddenTalkerTypes() const
    {
        return m_hiddenTalkerTypes;
    }

protected:
    NODISCARD bool filterAcceptsRow(int source_row, const QModelIndex &source_parent) const override;
};
