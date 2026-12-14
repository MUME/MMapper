// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommTabModel.h"

#include "../configuration/configuration.h"
#include "ChannelColors.h"
#include "CommLogFilterModel.h"
#include "CommLogFormat.h"
#include "CommLogModel.h"

#include <utility>

#include <QSet>

namespace { // anonymous

// The settings' hidden talker types in the form the filters take.
NODISCARD QHash<QString, QSet<QString>> getHiddenTalkerTypes()
{
    QHash<QString, QSet<QString>> hidden;
    const auto &map = getConfig().communicationsPanel.getHiddenTalkerTypes();
    for (auto it = map.cbegin(); it != map.cend(); ++it) {
        hidden.insert(it.key(), QSet<QString>{it.value().begin(), it.value().end()});
    }
    return hidden;
}

} // namespace

CommTabModel::CommTabModel(CommTracker &tracker, QObject *const parent, SaveFunction save)
    : QAbstractListModel{parent}
    , m_log{new CommLogModel(this)}
    , m_save{std::move(save)}
{
    if (!m_save) {
        // Only the channel history: writing everything would also save preference
        // changes that the player could still cancel.
        m_save = []() { getConfig().writeCommunicationsChannels(); };
    }

    auto *const all = new CommLogFilterModel(this);
    all->setSourceModel(m_log);
    m_tabs.push_back(Tab{QString{}, all, 0});

    connect(&tracker, &CommTracker::sig_updatedChannels, this, &CommTabModel::slot_updatedChannels);
    connect(&tracker, &CommTracker::sig_receivedMessage, this, &CommTabModel::slot_receivedMessage);
    setConfig().communicationsPanel.registerChangeCallback(m_lifetime,
                                                           [this]() { applySettings(); });

    slot_updatedChannels(tracker.getChannels());
    applySettings();
}

CommTabModel::~CommTabModel() = default;

int CommTabModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_tabs.size());
}

QVariant CommTabModel::data(const QModelIndex &index, const int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return QVariant();
    }
    const Tab &tab = m_tabs[static_cast<size_t>(index.row())];
    const bool isAll = tab.channel.isEmpty();
    const auto &settings = getConfig().communicationsPanel;
    switch (role) {
    case ChannelRole:
        return tab.channel;
    case Qt::DisplayRole:
    case LabelRole:
        return isAll ? tr("All") : settings.getChannelLabel(tab.channel);
    case UnreadRole:
        return tab.unread;
    case ColorRole:
        return isAll ? QString{} : ChannelColors::getChannelColor(tab.channel);
    case HiddenTalkersRole: {
        QStringList labels;
        const QStringList types = CommLogFormat::sortTalkerTypes(
            settings.getHiddenTalkerTypes().value(tab.channel));
        for (const QString &type : types) {
            labels.append(CommLogFormat::getTalkerTypeLabel(type));
        }
        return labels;
    }
    case FilterRole:
        return QVariant::fromValue<QObject *>(tab.filter);
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> CommTabModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[Qt::DisplayRole] = "display";
    roles[ChannelRole] = "channel";
    roles[LabelRole] = "label";
    roles[UnreadRole] = "unread";
    roles[ColorRole] = "channelColor";
    roles[HiddenTalkersRole] = "hiddenTalkers";
    roles[FilterRole] = "filter";
    return roles;
}

CommLogFilterModel &CommTabModel::getFilter(const int row)
{
    return deref(m_tabs.at(static_cast<size_t>(row)).filter);
}

QString CommTabModel::getChannel(const int row) const
{
    if (row < 0 || row >= rowCount()) {
        return QString{};
    }
    return m_tabs[static_cast<size_t>(row)].channel;
}

int CommTabModel::findChannel(const QString &channel) const
{
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i].channel == channel) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void CommTabModel::setCurrentRow(const int row)
{
    if (row < 0 || row >= rowCount()) {
        return;
    }
    const bool changed = m_current != row;
    m_current = row;
    markCurrentAsRead();
    if (changed) {
        emit sig_currentRowChanged(row);
    }
}

void CommTabModel::clear()
{
    deref(m_log).clear();
    for (int row = 0; row < rowCount(); ++row) {
        setUnread(row, 0);
    }
}

void CommTabModel::slot_updatedChannels(const std::vector<CommChannel> &channels)
{
    if (channels.empty()) {
        return;
    }
    std::vector<Configuration::CommunicationsPanelSettings::ChannelInfo> infos;
    infos.reserve(channels.size());
    for (const CommChannel &channel : channels) {
        infos.push_back({channel.name, channel.command, channel.caption});
    }
    if (setConfig().communicationsPanel.rememberChannels(infos)) {
        m_save();
    }
}

void CommTabModel::slot_receivedMessage(const CommMessage &message)
{
    // Record first: a channel's first message creates its tab, which then counts it.
    auto &settings = setConfig().communicationsPanel;
    bool learned = settings.rememberHeardChannel(message.channel);
    // The talker types a channel can be filtered by are those it has had.
    if (!message.isFromYou()) {
        const QString type = CommLogFormat::getTalkerTypeKey(message.talkerType);
        if (!settings.getHeardTalkerTypes(message.channel).contains(type)) {
            settings.setTalkerTypeHeard(message.channel, type);
            // not kept for a channel that isn't remembered
            learned |= settings.getHeardTalkerTypes(message.channel).contains(type);
        }
    }
    if (learned) {
        m_save();
    }

    deref(m_log).slot_addMessage(message);
    countUnread(message);
}

void CommTabModel::applySettings()
{
    const auto &settings = getConfig().communicationsPanel;
    const QString current = getChannel(m_current);
    const QHash<QString, QSet<QString>> hidden = getHiddenTalkerTypes();

    QSet<QString> inAll;
    QHash<QString, QString> labels;
    QHash<QString, QString> colors;
    std::vector<QString> shown; // the channels that get a tab, in MUME's order
    for (const QString &channel : settings.getKnownChannels()) {
        labels.insert(channel, settings.getChannelLabel(channel));
        if (const QString color = ChannelColors::toEscape(ChannelColors::getChannelColor(channel));
            !color.isEmpty()) {
            colors.insert(channel, color);
        }
        if (settings.isChannelShownInAll(channel)) {
            inAll.insert(channel);
        }
        if (settings.isChannelHeard(channel) && settings.isChannelTabShown(channel)) {
            shown.push_back(channel);
        }
    }

    const auto configure = [&settings, &hidden, &colors](CommLogFilterModel &filter) {
        filter.setShowOwnMessages(settings.getShowOwnChannelMessages());
        filter.setHiddenTalkerTypes(hidden);
        filter.setChannelColors(colors);
    };

    beginResetModel();
    std::vector<Tab> old = std::exchange(m_tabs, {});
    m_tabs.push_back(old.front()); // "All"
    for (const QString &channel : shown) {
        Tab tab{channel, nullptr, 0};
        for (Tab &existing : old) {
            if (existing.channel == channel) {
                tab = std::exchange(existing, Tab{});
                break;
            }
        }
        if (tab.filter == nullptr) {
            tab.filter = new CommLogFilterModel(this);
            tab.filter->showChannel(channel);
            tab.filter->setSourceModel(m_log);
        }
        configure(*tab.filter);
        m_tabs.push_back(tab);
    }

    // Tags of channel lines in "All"; an empty tag shows none.
    const QHash<QString, QString> shortTags = (settings.getChannelTag() == ChannelTagEnum::SHORT)
                                                  ? CommLogFormat::makeShortTags(
                                                        QStringList{labels.begin(), labels.end()})
                                                  : QHash<QString, QString>{};
    QHash<QString, QString> tags;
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
    CommLogFilterModel &all = deref(m_tabs.front().filter);
    configure(all);
    all.showAll(inAll, tags);

    if (!settings.getCountUnreadMessages()) {
        for (Tab &tab : m_tabs) {
            tab.unread = 0;
        }
    }
    const int previous = m_current;
    const int row = findChannel(current);
    m_current = row < 0 ? 0 : row; // the current tab was hidden: "All" is shown
    endResetModel();

    // Hidden tabs lose their filter (after the views of the reset let go of it); their
    // messages stay in the log, so the tab comes back with its history.
    for (const Tab &gone : old) {
        if (gone.filter != nullptr && gone.filter != m_tabs.front().filter) {
            gone.filter->deleteLater();
        }
    }

    markCurrentAsRead();
    if (m_current != previous) {
        emit sig_currentRowChanged(m_current);
    }
}

void CommTabModel::countUnread(const CommMessage &message)
{
    if (message.isFromYou() || !getConfig().communicationsPanel.getCountUnreadMessages()) {
        return;
    }
    // Seen in the tab being looked at, e.g. a tell in "All" doesn't mark the tell tab.
    if (getFilter(m_current).getChannels().contains(message.channel)) {
        return;
    }
    // "All" only gathers channels; their own tabs keep the count.
    for (int row = 1; row < rowCount(); ++row) {
        if (row != m_current && getFilter(row).accepts(message)) {
            setUnread(row, m_tabs[static_cast<size_t>(row)].unread + 1);
        }
    }
}

void CommTabModel::markCurrentAsRead()
{
    // Looking at a tab reads its channels, so "All" clears the tabs of the channels it shows.
    const QSet<QString> &channels = getFilter(m_current).getChannels();
    for (int row = 1; row < rowCount(); ++row) {
        if (channels.contains(getChannel(row))) {
            setUnread(row, 0);
        }
    }
}

void CommTabModel::setUnread(const int row, const int unread)
{
    Tab &tab = m_tabs[static_cast<size_t>(row)];
    if (tab.unread == unread) {
        return;
    }
    tab.unread = unread;
    emit dataChanged(index(row), index(row), {UnreadRole});
}
