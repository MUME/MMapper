// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "communicationspanelpage.h"

#include "../comms/CommLogFormat.h"
#include "../configuration/configuration.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

CommunicationsPanelPage::CommunicationsPanelPage(QWidget *const parent)
    : QWidget{parent}
{
    auto *const intro = new QLabel(tr("Each MUME channel can have its own tab and can be shown "
                                      "in the \"All\" tab. A channel's tab appears once it has "
                                      "had a message. Double-click a channel to rename it. "
                                      "\"From\" picks whose messages a channel shows, "
                                      "e.g. players but not NPCs."),
                                   this);
    intro->setWordWrap(true);

    m_channels = new QTableWidget(0, ColumnEnum::Count, this);
    m_channels->setHorizontalHeaderLabels(
        {tr("Channel"), tr("Show tab"), tr("Show in All"), tr("From")});
    m_channels->verticalHeader()->hide();
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::Channel, QHeaderView::Stretch);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::ShowTab,
                                                         QHeaderView::ResizeToContents);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::ShowInAll,
                                                         QHeaderView::ResizeToContents);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::From,
                                                         QHeaderView::ResizeToContents);
    m_channels->setSelectionMode(QAbstractItemView::NoSelection);
    m_channels->setEditTriggers(QAbstractItemView::DoubleClicked
                                | QAbstractItemView::EditKeyPressed);
    m_channels->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_noChannels = new QLabel(tr("Channels are listed here once MUME has sent them: "
                                 "connect to MUME through MMapper."),
                              this);
    m_noChannels->setWordWrap(true);

    m_showOwnMessages = new QCheckBox(tr("Show my own messages"), this);
    m_countUnread = new QCheckBox(tr("Count new messages on tabs, e.g. \"tell (2)\""), this);

    m_channelTag = new QComboBox(this);
    m_channelTag->addItem(tr("Full name, e.g. [tell]"), static_cast<int>(ChannelTagEnum::FULL));
    m_channelTag->addItem(tr("Short, e.g. [T]"), static_cast<int>(ChannelTagEnum::SHORT));
    m_channelTag->addItem(tr("None"), static_cast<int>(ChannelTagEnum::NONE));
    m_channelNames = new QComboBox(this);
    m_channelNames->addItem(tr("Command, e.g. narrate"), static_cast<int>(ChannelNameEnum::COMMAND));
    m_channelNames->addItem(tr("Caption, e.g. Tales"), static_cast<int>(ChannelNameEnum::CAPTION));
    auto *const tagLayout = new QFormLayout;
    tagLayout->setContentsMargins(0, 0, 0, 0);
    tagLayout->addRow(tr("Tab names:"), m_channelNames);
    tagLayout->addRow(tr("Channel tags in \"All\":"), m_channelTag);

    auto *const layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(intro);
    layout->addWidget(m_channels);
    layout->addWidget(m_noChannels);
    layout->addWidget(m_showOwnMessages);
    layout->addWidget(m_countUnread);
    layout->addLayout(tagLayout);

    connect(m_channels,
            &QTableWidget::itemChanged,
            this,
            &CommunicationsPanelPage::slot_itemChanged);
    connect(m_showOwnMessages, &QCheckBox::toggled, this, [](const bool checked) {
        setConfig().communicationsPanel.setShowOwnChannelMessages(checked);
    });
    connect(m_countUnread, &QCheckBox::toggled, this, [](const bool checked) {
        setConfig().communicationsPanel.setCountUnreadMessages(checked);
    });
    connect(m_channelNames, &QComboBox::currentIndexChanged, this, [this](const int index) {
        setConfig().communicationsPanel.setChannelNames(
            static_cast<ChannelNameEnum>(m_channelNames->itemData(index).toInt()));
        slot_loadConfig(); // the table shows the new names
    });
    connect(m_channelTag, &QComboBox::currentIndexChanged, this, [this](const int index) {
        setConfig().communicationsPanel.setChannelTag(
            static_cast<ChannelTagEnum>(m_channelTag->itemData(index).toInt()));
    });
}

void CommunicationsPanelPage::slot_loadConfig()
{
    const auto &settings = getConfig().communicationsPanel;
    const QSignalBlocker tableBlocker{m_channels};
    const QSignalBlocker ownBlocker{m_showOwnMessages};
    const QSignalBlocker unreadBlocker{m_countUnread};
    const QSignalBlocker tagBlocker{m_channelTag};
    const QSignalBlocker namesBlocker{m_channelNames};

    const QStringList &channels = settings.getKnownChannels();
    m_channels->setRowCount(static_cast<int>(channels.size()));
    const auto makeCheck = [](const QString &channel, const bool checked) {
        auto *const item = new QTableWidgetItem;
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        item->setData(Qt::UserRole, channel);
        return item;
    };
    int row = 0;
    for (const QString &channel : channels) {
        auto *const name = new QTableWidgetItem(settings.getChannelLabel(channel));
        name->setFlags(Qt::ItemIsEnabled | Qt::ItemIsEditable);
        name->setData(Qt::UserRole, channel);
        name->setToolTip(tr("MUME's channel \"%1\"; default name \"%2\". "
                            "Double-click to rename; leave empty for the default.")
                             .arg(channel, settings.getDefaultChannelLabel(channel)));
        m_channels->setItem(row, ColumnEnum::Channel, name);
        m_channels->setItem(row,
                            ColumnEnum::ShowTab,
                            makeCheck(channel, settings.isChannelTabShown(channel)));
        m_channels->setItem(row,
                            ColumnEnum::ShowInAll,
                            makeCheck(channel, settings.isChannelShownInAll(channel)));
        m_channels->setCellWidget(row, ColumnEnum::From, makeFromButton(channel));
        ++row;
    }
    m_channels->setVisible(!channels.isEmpty());
    m_noChannels->setVisible(channels.isEmpty());
    fitTableHeight();

    m_showOwnMessages->setChecked(settings.getShowOwnChannelMessages());
    m_countUnread->setChecked(settings.getCountUnreadMessages());
    m_channelTag->setCurrentIndex(
        m_channelTag->findData(static_cast<int>(settings.getChannelTag())));
    m_channelNames->setCurrentIndex(
        m_channelNames->findData(static_cast<int>(settings.getChannelNames())));
}

QToolButton *CommunicationsPanelPage::getFromButton(const int row)
{
    return qobject_cast<QToolButton *>(m_channels->cellWidget(row, ColumnEnum::From));
}

QToolButton *CommunicationsPanelPage::makeFromButton(const QString &channel)
{
    auto *const button = new QToolButton(m_channels);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setAutoRaise(true);

    // Only the talker types the channel has had; a hidden one stays so it can be shown again.
    const auto &settings = getConfig().communicationsPanel;
    QStringList types = settings.getHeardTalkerTypes(channel);
    types.append(settings.getHiddenTalkerTypes().value(channel));
    types = CommLogFormat::sortTalkerTypes(types);

    const auto updateText = [button, channel, types]() {
        const auto &s = getConfig().communicationsPanel;
        QStringList shown;
        for (const QString &type : types) {
            if (s.isTalkerTypeShown(channel, type)) {
                shown.append(CommLogFormat::getTalkerTypeLabel(type));
            }
        }
        button->setText(shown.size() == types.size() ? tr("Everyone")
                        : shown.isEmpty()            ? tr("No one")
                                                     : shown.join(", "));
    };
    updateText();
    if (types.size() < 2) {
        button->setEnabled(false);
        button->setToolTip(tr("Only one kind of talker has spoken on this channel so far."));
        return button;
    }

    auto *const menu = new QMenu(button);
    for (const QString &type : std::as_const(types)) {
        QAction *const action = menu->addAction(CommLogFormat::getTalkerTypeLabel(type));
        action->setCheckable(true);
        action->setChecked(settings.isTalkerTypeShown(channel, type));
        connect(action, &QAction::toggled, button, [channel, type, updateText](const bool checked) {
            setConfig().communicationsPanel.setTalkerTypeShown(channel, type, checked);
            updateText();
        });
    }
    // Not setMenu()/InstantPopup: QToolButton shows its menu with
    // QMenu::exec(), a nested event loop, which is unavailable on wasm.
    connect(button, &QToolButton::clicked, menu, [button, menu]() {
        menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    });
    return button;
}

void CommunicationsPanelPage::fitTableHeight()
{
    // The preferences scroll as a whole, so the table shows all its rows.
    int height = m_channels->horizontalHeader()->height() + 2 * m_channels->frameWidth();
    for (int row = 0; row < m_channels->rowCount(); ++row) {
        height += m_channels->rowHeight(row);
    }
    m_channels->setFixedHeight(height);
}

void CommunicationsPanelPage::slot_itemChanged(QTableWidgetItem *const item)
{
    if (item == nullptr) {
        return;
    }
    const QString channel = item->data(Qt::UserRole).toString();
    const bool checked = item->checkState() == Qt::Checked;
    auto &settings = setConfig().communicationsPanel;
    switch (item->column()) {
    case ColumnEnum::Channel: {
        settings.setChannelLabel(channel, item->text());
        // e.g. an empty name goes back to the default
        const QSignalBlocker blocker{m_channels};
        item->setText(settings.getChannelLabel(channel));
        break;
    }
    case ColumnEnum::ShowTab:
        settings.setChannelTabShown(channel, checked);
        break;
    case ColumnEnum::ShowInAll:
        settings.setChannelShownInAll(channel, checked);
        break;
    default:
        break;
    }
}
