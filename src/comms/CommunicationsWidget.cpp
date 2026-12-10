// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommunicationsWidget.h"

#include "../configuration/configuration.h"
#include "../global/window_utils.h"
#include "../preferences/AnsiColorDialog.h"
#include "ChannelColors.h"
#include "CommLogFormat.h"
#include "CommLogView.h"
#include "CommTabModel.h"

#include <QAction>
#include <QEvent>
#include <QMenu>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>
#include <QVBoxLayout>

CommunicationsWidget::CommunicationsWidget(CommTabModel &model, QWidget *const parent)
    : QWidget{parent}
    , m_model{model}
{
    {
        const auto &settings = getConfig().integratedClient;
        m_font.fromString(settings.font); // need fromString() to extract PointSize
        m_colors.defaultBg = settings.backgroundColor;
        m_colors.defaultFg = settings.foregroundColor;
    }

    m_clearContentAction = new QAction(tr("Clear Content"), this);
    connect(m_clearContentAction, &QAction::triggered, &m_model, &CommTabModel::clear);

    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->tabBar()->setExpanding(false);
    // Until a channel has had a message there is only "All": no tab bar for it alone.
    m_tabs->setTabBarAutoHide(true);
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QTabBar &tabBar = deref(m_tabs->tabBar());
        const QString channel = m_model.getChannel(tabBar.tabAt(pos));
        popupMenu(std::make_unique<QMenu>(), channel, tabBar.mapToGlobal(pos));
    });
    connect(m_tabs, &QTabWidget::currentChanged, &m_model, &CommTabModel::setCurrentRow);

    auto *const layout = new QVBoxLayout(this);
    layout->setAlignment(Qt::AlignTop);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_tabs);

    connect(&m_model, &QAbstractItemModel::modelReset, this, &CommunicationsWidget::updateTabs);
    connect(&m_model,
            &QAbstractItemModel::dataChanged,
            this,
            [this](const QModelIndex &first, const QModelIndex &last) {
                for (int row = first.row(); row <= last.row(); ++row) {
                    updateTab(row);
                }
            });

    updateTabs();
}

CommLogView *CommunicationsWidget::createView(const int row)
{
    auto *const view = new CommLogView(m_model.getFilter(row), m_font, m_colors, m_tabs);
    const QString channel = m_model.getChannel(row);

    QTextEdit &textEdit = view->getTextEdit();
    textEdit.setContextMenuPolicy(Qt::CustomContextMenu);
    connect(&textEdit,
            &QTextEdit::customContextMenuRequested,
            this,
            [this, channel, &textEdit](const QPoint &pos) {
                std::unique_ptr<QMenu> menu{textEdit.createStandardContextMenu()};
                menu->addSeparator();
                menu->addAction(m_clearContentAction);
                popupMenu(std::move(menu), channel, textEdit.mapToGlobal(pos));
            });
    emit sig_createdView();
    return view;
}

// Settings are saved right away, so they also stick in the browser version, which has
// no "quit". Only this change: Preferences may be open with changes not yet accepted.
template<typename Apply>
static void changeSettings(Apply &&apply)
{
    apply(setConfig().communicationsPanel);
    getConfig().saveCommunicationsPanelChange(apply);
}

void CommunicationsWidget::updateTabs()
{
    // Tabs are taken out and put back: that is not the player opening a tab.
    const QSignalBlocker blocker{m_tabs};
    m_tabs->clear(); // removes the tabs without deleting the views

    QHash<QString, CommLogView *> views;
    for (int row = 0; row < m_model.rowCount(); ++row) {
        const QString channel = m_model.getChannel(row);
        CommLogView *view = m_views.take(channel);
        if (view == nullptr) {
            view = createView(row);
        }
        views.insert(channel, view);
        m_tabs->addTab(view, QString{});
        updateTab(row);
    }

    for (CommLogView *const gone : std::as_const(m_views)) {
        gone->hide();
        gone->deleteLater();
    }
    m_views = std::move(views);
    m_tabs->setCurrentIndex(m_model.getCurrentRow());
}

void CommunicationsWidget::updateTab(const int row)
{
    if (row < 0 || row >= m_tabs->count()) {
        return;
    }
    const QModelIndex index = m_model.index(row);
    const QString label = index.data(CommTabModel::LabelRole).toString();
    const int unread = index.data(CommTabModel::UnreadRole).toInt();
    m_tabs->setTabText(row, unread > 0 ? QStringLiteral("%1 (%2)").arg(label).arg(unread) : label);

    // The channel's colour, made readable on the tab bar in light and dark mode;
    // an invalid colour gives the tab bar's normal text colour.
    QTabBar &tabBar = deref(m_tabs->tabBar());
    const std::optional<QColor> color
        = ChannelColors::getReadableColor(index.data(CommTabModel::ColorRole).toString(),
                                          tabBar.palette().color(QPalette::Window));
    tabBar.setTabTextColor(row, color.value_or(QColor{}));

    // A filtered tab says so, so that a quiet tab doesn't look broken.
    const QStringList hidden = index.data(CommTabModel::HiddenTalkersRole).toStringList();
    m_tabs->setTabToolTip(row,
                          hidden.isEmpty() ? QString{}
                                           : tr("Hiding messages from: %1").arg(hidden.join(", ")));
}

void CommunicationsWidget::changeEvent(QEvent *const event)
{
    QWidget::changeEvent(event);
    // e.g. the system switched between light and dark mode: tab colours follow
    if (event->type() == QEvent::PaletteChange && m_tabs != nullptr) {
        for (int row = 0; row < m_tabs->count(); ++row) {
            updateTab(row);
        }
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
