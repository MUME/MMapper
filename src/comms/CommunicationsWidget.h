#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/AnsiHtml.h"
#include "../global/Signal2.h"
#include "../global/macros.h"
#include "CommTracker.h"

#include <memory>
#include <vector>

#include <QFont>
#include <QHash>
#include <QString>
#include <QWidget>

class CommLogModel;
class CommLogView;
class QAction;
class QMenu;
class QTabWidget;

// The Communications Panel: tabs of CommLogViews over one CommLogModel.
// "All" shows the channels chosen for it, and each MUME channel from Comm.Channel.List
// gets a tab once it has had a message. Channels are remembered in
// Configuration::CommunicationsPanelSettings, so their tabs are back at the next start;
// which channels get a tab or show in "All" is set there too, from the right-click menu
// or the preferences. A tab that is not shown counts the messages from others that
// arrive, e.g. "tell (2)", until it is opened, or until "All" is opened while it shows
// that channel; messages the shown tab also has (e.g. tells in "All") are seen, so they
// don't count. "All" itself never counts.
// Each channel's lines and tab name have the channel's colour (see ChannelColors).
// Read-only: players reply in their MUD client, where MUME's lines still arrive.
class NODISCARD_QOBJECT CommunicationsWidget final : public QWidget
{
    Q_OBJECT

private:
    CommLogModel *m_model = nullptr;
    QTabWidget *m_tabs = nullptr;
    CommLogView *m_allView = nullptr;
    QHash<QString, CommLogView *> m_channelViews; // by channel name; only shown tabs
    QHash<CommLogView *, int> m_unread;           // new messages from others while not shown
    QAction *m_clearContentAction = nullptr;
    QFont m_font;
    mmqt::AnsiHtmlDefaults m_colors;
    Signal2Lifetime m_lifetime;

public:
    explicit CommunicationsWidget(CommTracker &tracker, QWidget *parent);

private:
    NODISCARD CommLogView *createView();
    void applySettings();
    // The tab's name, with the number of unread messages if there are any.
    void updateTabText(CommLogView *view);
    void clearUnread();
    // Clears the counts of the channels the shown tab shows.
    void markShownAsRead();
    // Channel options; clickedChannel is the channel of the tab that was right-clicked, if any.
    void addChannelOptions(QMenu &menu, const QString &clickedChannel);
    // "Show Messages From" with the channel's talker types, if it has had more than one.
    void addTalkerTypeOptions(QMenu &menu, const QString &channel);
    void popupMenu(std::unique_ptr<QMenu> menu, const QString &clickedChannel, QPoint globalPos);

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void slot_updatedChannels(const std::vector<CommChannel> &channels);
    void slot_receivedMessage(const CommMessage &message);

signals:
    void sig_showChannelSettings();
};
