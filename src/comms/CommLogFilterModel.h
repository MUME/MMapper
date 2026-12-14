#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"
#include "CommLogModel.h"

#include <QHash>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QString>

// The rows of a CommLogModel that one tab shows, and the line each is shown as:
// - the "All" tab: the channels chosen for it, each line marked with its channel;
// - a channel tab: only the messages of that channel.
// Views (widgets or otherwise) only need to draw LineRole of each row.
class NODISCARD_QOBJECT CommLogFilterModel final : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    // In addition to the roles of CommLogModel.
    enum Role : int {
        LineRole = CommLogModel::TimeRole + 1, // QString with ANSI codes
    };

private:
    QSet<QString> m_channels;
    bool m_allTab = true;
    bool m_showOwnMessages = true;
    QHash<QString, QSet<QString>> m_hiddenTalkerTypes; // by channel; keys of CommLogFormat
    QHash<QString, QString> m_labels;        // channel name -> label; only the "All" tab uses them
    QHash<QString, QString> m_channelColors; // channel name -> ANSI escape sequence

public:
    explicit CommLogFilterModel(QObject *parent = nullptr);
    ~CommLogFilterModel() final;

public:
    // "All" tab: these channels, each line marked with its label (an empty label: none).
    void showAll(const QSet<QString> &channels, const QHash<QString, QString> &labels = {});
    // One channel tab.
    void showChannel(const QString &channel);
    // Messages you sent (talker "you").
    void setShowOwnMessages(bool show);
    // Messages from others whose talker type is hidden on their channel are not shown.
    void setHiddenTalkerTypes(const QHash<QString, QSet<QString>> &hidden);
    // The colour of each channel's lines, as ANSI escape sequences, e.g. {"tells": "\x1b[32m"}.
    void setChannelColors(const QHash<QString, QString> &colors);

public:
    NODISCARD bool isAllTab() const { return m_allTab; }
    NODISCARD const QSet<QString> &getChannels() const { return m_channels; }
    NODISCARD bool accepts(const CommMessage &message) const;

public:
    NODISCARD QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    NODISCARD QHash<int, QByteArray> roleNames() const override;

protected:
    NODISCARD bool filterAcceptsRow(int source_row, const QModelIndex &source_parent) const override;

private:
    NODISCARD const CommMessage &getSourceMessage(int sourceRow) const;
};
