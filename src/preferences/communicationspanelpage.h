#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/Signal2.h"
#include "../global/macros.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLabel;
class QTableWidget;
class QTableWidgetItem;
class QTimer;
class QToolButton;

// Channel options of the Communications Panel: per MUME channel "show tab", "show in All",
// whose messages it shows (talker types, e.g. players but not NPCs) and its colour, the
// tabs' names (each channel can be renamed), and how lines in "All" show their channel.
// Lists the channels remembered in Configuration::CommunicationsPanelSettings; changes apply
// to the panel right away.
class NODISCARD_QOBJECT CommunicationsPanelPage final : public QWidget
{
    Q_OBJECT

public:
    enum ColumnEnum : int { Channel = 0, ShowTab, ShowInAll, From, Color, Count };

private:
    Signal2Lifetime m_lifetime;
    QTimer *m_retryRefresh = nullptr;
    QTableWidget *m_channels = nullptr;
    QLabel *m_noChannels = nullptr;
    QCheckBox *m_showOwnMessages = nullptr;
    QCheckBox *m_countUnread = nullptr;
    QComboBox *m_channelTag = nullptr;
    QComboBox *m_channelNames = nullptr;
    QComboBox *m_channelColors = nullptr;

public:
    explicit CommunicationsPanelPage(QWidget *parent);

    NODISCARD QTableWidget &getChannelTable() { return *m_channels; }
    NODISCARD QCheckBox &getShowOwnMessagesCheckBox() { return *m_showOwnMessages; }
    NODISCARD QCheckBox &getCountUnreadCheckBox() { return *m_countUnread; }
    NODISCARD QComboBox &getChannelTagComboBox() { return *m_channelTag; }
    NODISCARD QComboBox &getChannelNamesComboBox() { return *m_channelNames; }
    NODISCARD QComboBox &getChannelColorsComboBox() { return *m_channelColors; }
    // The "From" button of a row: a click opens a menu (its child) of the channel's talker types.
    NODISCARD QToolButton *getFromButton(int row);
    // The "Color" button of a row: a click opens a menu (its child) to change the colour
    // or to go back to the preset's.
    NODISCARD QToolButton *getColorButton(int row);

private:
    void fitTableHeight();
    // Updates the "From" buttons, or the whole table if channels were added; waits while
    // one of the table's menus or a name editor is open.
    void refreshHeard();
    NODISCARD bool isBusy() const;
    NODISCARD QToolButton *makeFromButton(const QString &channel);
    NODISCARD QWidget *makeColorCell(const QString &channel);

public slots:
    void slot_loadConfig();

private slots:
    void slot_itemChanged(QTableWidgetItem *item);
};
