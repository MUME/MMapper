#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/AnsiHtml.h"
#include "../global/macros.h"

#include <memory>

#include <QFont>
#include <QHash>
#include <QString>
#include <QWidget>

class CommLogView;
class CommTabModel;
class QAction;
class QMenu;
class QTabWidget;

// The Communications Panel: a CommLogView per tab of a CommTabModel, which decides what
// the tabs are and what they show. Which channels get a tab or show in "All" is set from
// the right-click menu or the preferences.
// Each channel's lines and tab name have the channel's colour (see ChannelColors).
// Read-only: players reply in their MUD client, where MUME's lines still arrive.
class NODISCARD_QOBJECT CommunicationsWidget final : public QWidget
{
    Q_OBJECT

private:
    CommTabModel &m_model;
    QTabWidget *m_tabs = nullptr;
    QHash<QString, CommLogView *> m_views; // by channel name, "" for "All"
    QAction *m_clearContentAction = nullptr;
    QFont m_font;
    mmqt::AnsiHtmlDefaults m_colors;

public:
    // The model must outlive the widget.
    explicit CommunicationsWidget(CommTabModel &model, QWidget *parent);

private:
    NODISCARD CommLogView *createView(int row);
    // Makes the tabs match the model's rows.
    void updateTabs();
    // The tab's name, colour and tooltip.
    void updateTab(int row);
    // Channel options; clickedChannel is the channel of the tab that was right-clicked, if any.
    void addChannelOptions(QMenu &menu, const QString &clickedChannel);
    // "Show Messages From" with the channel's talker types, if it has had more than one.
    void addTalkerTypeOptions(QMenu &menu, const QString &channel);
    void popupMenu(std::unique_ptr<QMenu> menu, const QString &clickedChannel, QPoint globalPos);

protected:
    void changeEvent(QEvent *event) override;

signals:
    void sig_showChannelSettings();
    void sig_createdView();
};
