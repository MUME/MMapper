// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommunicationsWidget.h"

#include "../configuration/configuration.h"
#include "../global/window_utils.h"
#include "../preferences/AnsiColorDialog.h"
#include "ChannelColors.h"
#include "CommLogFilterModel.h"
#include "CommLogFormat.h"
#include "CommLogModel.h"
#include "CommLogView.h"

#include <algorithm>

#include <QAction>
#include <QEvent>
#include <QMenu>
#include <QSet>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>
#include <QVBoxLayout>

CommunicationsWidget::CommunicationsWidget(CommTracker &tracker, QWidget *const parent)
    : QWidget{parent}
{
    {
        const auto &settings = getConfig().integratedClient;
        m_font.fromString(settings.font); // need fromString() to extract PointSize
        m_colors.defaultBg = settings.backgroundColor;
        m_colors.defaultFg = settings.foregroundColor;
    }

    m_model = new CommLogModel(this);
    connect(&tracker, &CommTracker::sig_receivedMessage, m_model, &CommLogModel::slot_addMessage);

    m_clearContentAction = new QAction(tr("Clear Content"), this);
    connect(m_clearContentAction, &QAction::triggered, m_model, &CommLogModel::clear);
    connect(m_clearContentAction, &QAction::triggered, this, &CommunicationsWidget::clearUnread);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->tabBar()->setExpanding(false);
    // Until a channel has had a message there is only "All": no tab bar for it alone.
    m_tabs->setTabBarAutoHide(true);
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTabBar &tabBar = deref(m_tabs->tabBar());
        const int index = tabBar.tabAt(pos);
        const QString channel = (index > 0) ? m_channelViews.key(qobject_cast<CommLogView *>(
                                                  m_tabs->widget(index)))
                                            : QString{};
        popupMenu(std::make_unique<QMenu>(), channel, tabBar.mapToGlobal(pos));
    });

    m_allView = createView();
    m_tabs->addTab(m_allView, tr("All"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) { markShownAsRead(); });

    auto *const layout = new QVBoxLayout(this);
    layout->setAlignment(Qt::AlignTop);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_tabs);

    connect(&tracker,
            &CommTracker::sig_updatedChannels,
            this,
            &CommunicationsWidget::slot_updatedChannels);
    connect(&tracker,
            &CommTracker::sig_receivedMessage,
            this,
            &CommunicationsWidget::slot_receivedMessage);
    setConfig().communicationsPanel.registerChangeCallback(m_lifetime,
                                                           [this]() { applySettings(); });

    slot_updatedChannels(tracker.getChannels());
    applySettings();
}

// The settings' hidden talker types in the form the views take.
NODISCARD static QHash<QString, QSet<QString>> getHiddenTalkerTypes()
{
    QHash<QString, QSet<QString>> hidden;
    const auto &map = getConfig().communicationsPanel.getHiddenTalkerTypes();
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        hidden.insert(it.key(), QSet<QString>{it.value().begin(), it.value().end()});
    }
    return hidden;
}

CommLogView *CommunicationsWidget::createView()
{
    auto *const view = new CommLogView(*m_model, m_font, m_colors, m_tabs);
    view->setShowOwnMessages(getConfig().communicationsPanel.getShowOwnChannelMessages());
    view->setHiddenTalkerTypes(getHiddenTalkerTypes());

    QTextEdit &textEdit = view->getTextEdit();
    textEdit.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&textEdit,
            &QTextEdit::customContextMenuRequested,
            this,
            [this, view, &textEdit](const QPoint &pos) {
                std::unique_ptr<QMenu> menu{textEdit.createStandardContextMenu()};
                menu->addSeparator();
                menu->addAction(m_clearContentAction);
                popupMenu(std::move(menu), m_channelViews.key(view), textEdit.mapToGlobal(pos));
            });
    connect(view, &CommLogView::sig_newMessages, this, [this, view](const QStringList &channels) {
        if (!getConfig().communicationsPanel.getCountUnreadMessages()) {
            return;
        }
        // A message counts as unread only if the tab being looked at doesn't show it,
        // e.g. a tell seen in "All" doesn't mark the tell tab, and the other way round.
        const auto *const shown = qobject_cast<CommLogView *>(m_tabs->currentWidget());
        const auto unseen
            = std::count_if(channels.begin(), channels.end(), [shown](const QString &channel) {
                  return shown == nullptr || !shown->getFilter().getChannels().contains(channel);
              });
        // "All" only gathers channels; their own tabs keep the count.
        if (view != shown && view != m_allView && unseen > 0) {
            m_unread[view] += static_cast<int>(unseen);
            updateTabText(view);
        }
    });
    return view;
}

// Settings are saved right away, like other panel options, so they also stick in the
// browser version, which has no "quit".
template<typename Apply>
static void changeSettings(Apply &&apply)
{
    apply(setConfig().communicationsPanel);
    getConfig().write();
}

void CommunicationsWidget::slot_updatedChannels(const std::vector<CommChannel> &channels)
{
    if (channels.empty()) {
        return;
    }
    std::vector<Configuration::CommunicationsPanelSettings::ChannelInfo> infos;
    infos.reserve(channels.size());
    for (const CommChannel &channel : channels) {
        infos.push_back({channel.name, channel.command, channel.caption});
    }
    changeSettings([&infos](auto &s) { s.rememberChannels(infos); });
}

void CommunicationsWidget::slot_receivedMessage(const CommMessage &message)
{
    const auto &settings = getConfig().communicationsPanel;
    // A channel's tab pops up with its first message, and stays from then on.
    if (!settings.isChannelHeard(message.channel)) {
        changeSettings([&message](auto &s) {
            s.rememberChannels({{message.channel, {}, {}}});
            s.setChannelHeard(message.channel);
        });
    }
    // The talker types a channel can be filtered by are those it has had.
    if (!message.isFromYou()) {
        const QString type = CommLogFormat::getTalkerTypeKey(message.talkerType);
        if (!settings.getHeardTalkerTypes(message.channel).contains(type)) {
            changeSettings(
                [&message, &type](auto &s) { s.setTalkerTypeHeard(message.channel, type); });
        }
    }
}

void CommunicationsWidget::applySettings()
{
    const auto &settings = getConfig().communicationsPanel;
    QWidget *const current = m_tabs->currentWidget();
    // Tabs are taken out and put back: that is not the player opening a tab.
    const QSignalBlocker blocker{m_tabs};

    // Take the channel tabs out; the shown ones are put back in MUME's order below.
    while (m_tabs->count() > 1) {
        m_tabs->removeTab(1);
    }

    const QHash<QString, QSet<QString>> hidden = getHiddenTalkerTypes();
    QSet<QString> inAll;
    QHash<QString, QString> labels;
    QHash<QString, QString> colors;
    QHash<QString, CommLogView *> views;
    for (const QString &channel : settings.getKnownChannels()) {
        const QString label = settings.getChannelLabel(channel);
        labels.insert(channel, label);
        if (const QString color = ChannelColors::toEscape(ChannelColors::getChannelColor(channel));
            !color.isEmpty()) {
            colors.insert(channel, color);
        }
        if (settings.isChannelShownInAll(channel)) {
            inAll.insert(channel);
        }
        if (!settings.isChannelHeard(channel) || !settings.isChannelTabShown(channel)) {
            continue;
        }

        CommLogView *view = m_channelViews.take(channel);
        if (view == nullptr) {
            view = createView();
            view->showChannel(channel);
        }
        view->setShowOwnMessages(settings.getShowOwnChannelMessages());
        view->setHiddenTalkerTypes(hidden);
        views.insert(channel, view);
        view->setChannelColors(colors.contains(channel)
                                   ? QHash<QString, QString>{{channel, colors.value(channel)}}
                                   : QHash<QString, QString>{});
        m_tabs->addTab(view, label);
    }

    // Hidden tabs lose their view; their messages stay in the log,
    // so the tab comes back with its history.
    for (CommLogView *const gone : std::as_const(m_channelViews)) {
        m_unread.remove(gone);
        gone->deleteLater();
    }
    m_channelViews = std::move(views);
    for (CommLogView *const view : std::as_const(m_channelViews)) {
        updateTabText(view);
    }

    // Tags of channel lines in "All"; an empty tag shows none.
    QHash<QString, QString> tags;
    const QHash<QString, QString> shortTags = (settings.getChannelTag() == ChannelTagEnum::SHORT)
                                                  ? CommLogFormat::makeShortTags(
                                                        QStringList{labels.begin(), labels.end()})
                                                  : QHash<QString, QString>{};
    for (auto it = labels.cbegin(); it != labels.cend(); ++it) {
        switch (settings.getChannelTag()) {
        case ChannelTagEnum::FULL:
            tags.insert(it.key(), it.value());
            break;
        case ChannelTagEnum::SHORT:
            tags.insert(it.key(), shortTags.value(it.value()));
            break;
        case ChannelTagEnum::NONE:
            tags.insert(it.key(), QString{});
            break;
        }
    }

    m_allView->setShowOwnMessages(settings.getShowOwnChannelMessages());
    m_allView->setHiddenTalkerTypes(hidden);
    m_allView->setChannelColors(colors);
    m_allView->showAll(inAll, tags);

    if (const int index = m_tabs->indexOf(current); index >= 0) {
        m_tabs->setCurrentIndex(index);
    }
    // e.g. the shown tab was hidden: the one shown now is read
    markShownAsRead();
    if (!settings.getCountUnreadMessages()) {
        clearUnread();
    }
}

void CommunicationsWidget::markShownAsRead()
{
    // Opening a tab reads its channels, so "All" clears the tabs of the channels it shows.
    const auto *const shown = qobject_cast<CommLogView *>(m_tabs->currentWidget());
    if (shown == nullptr) {
        return;
    }
    const QSet<QString> &channels = shown->getFilter().getChannels();
    for (auto it = m_channelViews.cbegin(); it != m_channelViews.cend(); ++it) {
        if (channels.contains(it.key()) && m_unread.remove(it.value())) {
            updateTabText(it.value());
        }
    }
}

void CommunicationsWidget::updateTabText(CommLogView *const view)
{
    const int index = m_tabs->indexOf(view);
    if (index < 0) {
        return;
    }
    const QString label = (view == m_allView) ? tr("All")
                                              : getConfig().communicationsPanel.getChannelLabel(
                                                    m_channelViews.key(view));
    const int unread = m_unread.value(view);
    m_tabs->setTabText(index, unread > 0 ? QStringLiteral("%1 (%2)").arg(label).arg(unread) : label);

    // The channel's colour, made readable on the tab bar in light and dark mode;
    // an invalid colour gives the tab bar's normal text colour.
    QTabBar &tabBar = deref(m_tabs->tabBar());
    const std::optional<QColor> color
        = (view == m_allView)
              ? std::nullopt
              : ChannelColors::getReadableColor(ChannelColors::getChannelColor(
                                                    m_channelViews.key(view)),
                                                tabBar.palette().color(QPalette::Window));
    tabBar.setTabTextColor(index, color.value_or(QColor{}));

    // A filtered tab says so, so that a quiet tab doesn't look broken.
    const QString channel = m_channelViews.key(view);
    QStringList hiddenLabels;
    const auto &settings = getConfig().communicationsPanel;
    const QStringList hiddenTypes = CommLogFormat::sortTalkerTypes(
        settings.getHiddenTalkerTypes().value(channel));
    for (const QString &type : hiddenTypes) {
        hiddenLabels.append(CommLogFormat::getTalkerTypeLabel(type));
    }
    m_tabs->setTabToolTip(index,
                          hiddenLabels.isEmpty()
                              ? QString{}
                              : tr("Hiding messages from: %1").arg(hiddenLabels.join(", ")));
}

void CommunicationsWidget::changeEvent(QEvent *const event)
{
    QWidget::changeEvent(event);
    // e.g. the system switched between light and dark mode: tab colours follow
    if (event->type() == QEvent::PaletteChange) {
        for (CommLogView *const view : std::as_const(m_channelViews)) {
            updateTabText(view);
        }
    }
}

void CommunicationsWidget::clearUnread()
{
    const auto views = m_unread.keys();
    m_unread.clear();
    for (CommLogView *const view : views) {
        updateTabText(view);
    }
}

void CommunicationsWidget::addTalkerTypeOptions(QMenu &menu, const QString &channel)
{
    // Only the types the channel has had, e.g. narrate never has enemies; a type that is
    // hidden stays listed so it can be shown again.
    const auto &settings = getConfig().communicationsPanel;
    QStringList types = settings.getHeardTalkerTypes(channel);
    types.append(settings.getHiddenTalkerTypes().value(channel));
    types = CommLogFormat::sortTalkerTypes(types);
    if (types.size() < 2) {
        return;
    }
    QMenu *const from = menu.addMenu(tr("Show Messages From"));
    for (const QString &type : std::as_const(types)) {
        QAction *const action = from->addAction(CommLogFormat::getTalkerTypeLabel(type));
        action->setCheckable(true);
        action->setChecked(settings.isTalkerTypeShown(channel, type));
        connect(action, &QAction::toggled, this, [channel, type](const bool checked) {
            changeSettings([&channel, &type, checked](auto &s) {
                s.setTalkerTypeShown(channel, type, checked);
            });
        });
    }
}

void CommunicationsWidget::addChannelOptions(QMenu &menu, const QString &clickedChannel)
{
    const auto &settings = getConfig().communicationsPanel;

    if (!clickedChannel.isEmpty()) {
        QAction *const all = menu.addAction(tr("Show in All"));
        all->setCheckable(true);
        all->setChecked(settings.isChannelShownInAll(clickedChannel));
        connect(all, &QAction::toggled, this, [clickedChannel](const bool checked) {
            changeSettings([&clickedChannel, checked](auto &s) {
                s.setChannelShownInAll(clickedChannel, checked);
            });
        });

        addTalkerTypeOptions(menu, clickedChannel);

        QAction *const color = menu.addAction(tr("Change Color..."));
        connect(color, &QAction::triggered, this, [this, clickedChannel]() {
            AnsiColorDialog::getColor(ChannelColors::getChannelColor(clickedChannel),
                                      this,
                                      [clickedChannel](const QString &picked) {
                                          changeSettings([&clickedChannel, &picked](auto &s) {
                                              s.setCustomChannelColor(clickedChannel, picked);
                                          });
                                      });
        });

        QAction *const hide = menu.addAction(tr("Hide This Tab"));
        connect(hide, &QAction::triggered, this, [clickedChannel]() {
            changeSettings(
                [&clickedChannel](auto &s) { s.setChannelTabShown(clickedChannel, false); });
        });
        menu.addSeparator();
    }

    QAction *const own = menu.addAction(tr("Show My Own Messages"));
    own->setCheckable(true);
    own->setChecked(settings.getShowOwnChannelMessages());
    connect(own, &QAction::toggled, this, [](const bool checked) {
        changeSettings([checked](auto &s) { s.setShowOwnChannelMessages(checked); });
    });

    // Hidden tabs and the other options are on the "Communications Panel" preferences page.
    QAction *const more = menu.addAction(tr("Channel Settings..."));
    connect(more, &QAction::triggered, this, &CommunicationsWidget::sig_showChannelSettings);
}

void CommunicationsWidget::popupMenu(std::unique_ptr<QMenu> menu,
                                     const QString &clickedChannel,
                                     const QPoint globalPos)
{
    if (!menu->isEmpty()) {
        menu->addSeparator();
    }
    addChannelOptions(*menu, clickedChannel);
    mmqt::popupMenu(std::move(menu), globalPos);
}
