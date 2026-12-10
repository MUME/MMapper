// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "communicationspanelpage.h"

#include "../comms/ChannelColors.h"
#include "../comms/CommLogFormat.h"
#include "../configuration/configuration.h"
#include "AnsiColorDialog.h"
#include "ansicombo.h"

#include <algorithm>

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

CommunicationsPanelPage::CommunicationsPanelPage(QWidget *const parent)
    : QWidget{parent}
{
    auto *const intro = new QLabel(tr("Each MUME channel can have its own tab and can be shown "
                                      "in the \"All\" tab. A channel's tab appears once it has "
                                      "had a message. Double-click a channel to rename it. "
                                      "\"From\" picks whose messages a channel shows, "
                                      "e.g. players but not NPCs. \"Color\" changes a "
                                      "channel's color."),
                                   this);
    intro->setWordWrap(true);

    m_channels = new QTableWidget(0, ColumnEnum::Count, this);
    m_channels->setHorizontalHeaderLabels(
        {tr("Channel"), tr("Show tab"), tr("Show in All"), tr("From"), tr("Color")});
    m_channels->verticalHeader()->hide();
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::Channel, QHeaderView::Stretch);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::ShowTab,
                                                         QHeaderView::ResizeToContents);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::ShowInAll,
                                                         QHeaderView::ResizeToContents);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::From,
                                                         QHeaderView::ResizeToContents);
    m_channels->horizontalHeader()->setSectionResizeMode(ColumnEnum::Color,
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
    m_channelColors = new QComboBox(this);
    m_channelColors->addItem(tr("MUME's colors"), static_cast<int>(ChannelColorsEnum::MUME));
    m_channelColors->addItem(tr("World of Warcraft's chat colors"),
                             static_cast<int>(ChannelColorsEnum::WOW));
    m_channelColors->addItem(tr("None"), static_cast<int>(ChannelColorsEnum::NONE));

    auto *const tagLayout = new QFormLayout;
    tagLayout->setContentsMargins(0, 0, 0, 0);
    tagLayout->addRow(tr("Tab names:"), m_channelNames);
    tagLayout->addRow(tr("Channel tags in \"All\":"), m_channelTag);
    tagLayout->addRow(tr("Channel colors:"), m_channelColors);

    auto *const layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(intro);
    layout->addWidget(m_channels);
    layout->addWidget(m_noChannels);
    layout->addWidget(m_showOwnMessages);
    layout->addWidget(m_countUnread);
    layout->addLayout(tagLayout);

    m_retryRefresh = new QTimer(this);
    m_retryRefresh->setSingleShot(true);
    m_retryRefresh->setInterval(250);
    connect(m_retryRefresh, &QTimer::timeout, this, &CommunicationsPanelPage::refreshHeard);

    setConfig().communicationsPanel.registerChangeCallback(m_lifetime, [this]() {
        // Queued: the change may come from one of the table's own widgets.
        QMetaObject::invokeMethod(this, [this]() { refreshHeard(); }, Qt::QueuedConnection);
    });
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
    connect(m_channelColors, &QComboBox::currentIndexChanged, this, [this](const int index) {
        setConfig().communicationsPanel.setChannelColors(
            static_cast<ChannelColorsEnum>(m_channelColors->itemData(index).toInt()));
        slot_loadConfig(); // the table shows the new colours
    });
}

bool CommunicationsPanelPage::isBusy() const
{
    if (m_channels->viewport()->findChild<QLineEdit *>() != nullptr) {
        return true; // a name is being edited
    }
    const auto menus = m_channels->findChildren<QMenu *>();
    return std::any_of(menus.begin(), menus.end(), [](const QMenu *const menu) {
        return menu->isVisible();
    });
}

void CommunicationsPanelPage::refreshHeard()
{
    // Rebuilding would close the menu or drop what is being typed.
    if (isBusy()) {
        m_retryRefresh->start();
        return;
    }
    const auto &settings = getConfig().communicationsPanel;
    const QStringList &channels = settings.getKnownChannels();
    if (m_channels->rowCount() != channels.size()) {
        slot_loadConfig();
        return;
    }
    for (int row = 0; row < m_channels->rowCount(); ++row) {
        const QString &channel = channels[row];
        const QToolButton *const button = getFromButton(row);
        if (button == nullptr
            || button->property("types").toStringList() == settings.getHeardTalkerTypes(channel)) {
            continue;
        }
        m_channels->setCellWidget(row, ColumnEnum::From, makeFromButton(channel));
    }
}

void CommunicationsPanelPage::slot_loadConfig()
{
    const auto &settings = getConfig().communicationsPanel;
    const QSignalBlocker tableBlocker{m_channels};
    const QSignalBlocker ownBlocker{m_showOwnMessages};
    const QSignalBlocker unreadBlocker{m_countUnread};
    const QSignalBlocker tagBlocker{m_channelTag};
    const QSignalBlocker namesBlocker{m_channelNames};
    const QSignalBlocker colorsBlocker{m_channelColors};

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
        m_channels->setCellWidget(row, ColumnEnum::Color, makeColorCell(channel));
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
    m_channelColors->setCurrentIndex(
        m_channelColors->findData(static_cast<int>(settings.getChannelColors())));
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
    button->setProperty("types", types);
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

QToolButton *CommunicationsPanelPage::getColorButton(const int row)
{
    const QWidget *const cell = m_channels->cellWidget(row, ColumnEnum::Color);
    return cell != nullptr ? cell->findChild<QToolButton *>() : nullptr;
}

QWidget *CommunicationsPanelPage::makeColorCell(const QString &channel)
{
    auto *const cell = new QWidget(m_channels);
    auto *const sample = new QLabel(QStringLiteral(" Aa "), cell);
    auto *const button = new QToolButton(cell);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setAutoRaise(true);
    auto *const layout = new QHBoxLayout(cell);
    layout->setContentsMargins(2, 0, 2, 0);
    layout->addWidget(sample);
    layout->addWidget(button);

    const auto &settings = getConfig().communicationsPanel;
    const QString code = ChannelColors::getChannelColor(channel);
    AnsiCombo::makeWidgetColoured(sample, code, false);
    const bool custom = settings.getCustomChannelColor(channel).has_value();
    button->setText(custom ? tr("Changed") : tr("Preset"));

    auto *const menu = new QMenu(button);
    QAction *const change = menu->addAction(tr("Change Color..."));
    connect(change, &QAction::triggered, this, [this, channel, code]() {
        AnsiColorDialog::getColor(code, this, [this, channel](const QString &picked) {
            setConfig().communicationsPanel.setCustomChannelColor(channel, picked);
            slot_loadConfig();
        });
    });
    QAction *const reset = menu->addAction(tr("Use Preset Color"));
    reset->setEnabled(custom);
    connect(reset, &QAction::triggered, this, [this, channel]() {
        setConfig().communicationsPanel.resetChannelColor(channel);
        // Not now: the table is rebuilt, and this action's menu is in it.
        QMetaObject::invokeMethod(this,
                                  &CommunicationsPanelPage::slot_loadConfig,
                                  Qt::QueuedConnection);
    });
    // See makeFromButton(): no QMenu::exec() on wasm.
    connect(button, &QToolButton::clicked, menu, [button, menu]() {
        menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    });
    return cell;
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
