#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/Signal2.h"
#include "../global/macros.h"
#include "CommTracker.h"

#include <functional>
#include <vector>

#include <QAbstractListModel>
#include <QString>

class CommLogFilterModel;
class CommLogModel;

// The Communications Panel's tabs, without widgets: "All" in row 0, then each channel that
// has had a message and is set to have a tab, in MUME's order. It owns the log of the
// session and one filter of it per tab, applies the panel's settings, records what has
// been heard from MUME, and counts unread messages.
//
// A tab that is not current counts the messages from others that arrive, until it is made
// current, or until "All" is while "All" shows that channel; messages the current tab also
// shows are seen, so they don't count. "All" itself never counts.
class NODISCARD_QOBJECT CommTabModel final : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int currentRow READ getCurrentRow WRITE setCurrentRow NOTIFY sig_currentRowChanged)

public:
    enum Role : int {
        ChannelRole = Qt::UserRole + 1, // QString, empty for "All"
        LabelRole,                      // QString
        UnreadRole,                     // int
        ColorRole,                      // QString, an ANSI code like "[32m"; empty for none
        HiddenTalkersRole,              // QStringList, e.g. {"NPCs"}
        FilterRole,                     // QObject*, the tab's CommLogFilterModel
    };

    // Saves what has been heard from MUME, so tabs are back at the next start.
    using SaveFunction = std::function<void()>;

private:
    struct NODISCARD Tab final
    {
        QString channel;
        CommLogFilterModel *filter = nullptr;
        int unread = 0;
    };

private:
    CommLogModel *m_log = nullptr;
    std::vector<Tab> m_tabs;
    int m_current = 0;
    SaveFunction m_save;
    Signal2Lifetime m_lifetime;

public:
    explicit CommTabModel(CommTracker &tracker, QObject *parent, SaveFunction save = {});
    ~CommTabModel() final;

public:
    NODISCARD int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    NODISCARD QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    NODISCARD QHash<int, QByteArray> roleNames() const override;

public:
    NODISCARD CommLogModel &getLog() { return deref(m_log); }
    NODISCARD CommLogFilterModel &getFilter(int row);
    NODISCARD QString getChannel(int row) const;
    // The row of the channel's tab ("" is "All"), or -1 if it has none.
    NODISCARD int findChannel(const QString &channel) const;
    NODISCARD int getCurrentRow() const { return m_current; }

public slots:
    // The tab being looked at.
    void setCurrentRow(int row);
    // Forgets the messages and the unread counts.
    void clear();

private slots:
    void slot_updatedChannels(const std::vector<CommChannel> &channels);
    void slot_receivedMessage(const CommMessage &message);

signals:
    void sig_currentRowChanged(int row);

private:
    void applySettings();
    void countUnread(const CommMessage &message);
    void markCurrentAsRead();
    void setUnread(int row, int unread);
};
