// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogView.h"

#include "CommLogFilterModel.h"
#include "CommLogFormat.h"
#include "CommLogModel.h"

#include <tuple>

#include <QScrollBar>
#include <QTextDocument>
#include <QTextEdit>
#include <QVBoxLayout>

CommLogView::CommLogView(CommLogModel &model,
                         const QFont &font,
                         const mmqt::AnsiHtmlDefaults &colors,
                         QWidget *const parent)
    : QWidget{parent}
    , m_model{model}
    , m_colors{colors}
{
    m_filter = new CommLogFilterModel(this);
    m_filter->setSourceModel(&m_model);

    m_textEdit = new QTextEdit(this);
    m_textEdit->setReadOnly(true);
    m_textEdit->setUndoRedoEnabled(false);
    m_textEdit->setDocumentTitle("Communications Panel Text");
    m_textEdit->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_textEdit->setTabChangesFocus(false);
    m_textEdit->document()->setDefaultFont(font);

    auto *const layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_textEdit);

    connect(m_filter,
            &QAbstractItemModel::rowsInserted,
            this,
            [this](const QModelIndex &changed, const int first, const int last) {
                if (!changed.isValid()) {
                    if (const QStringList channels = appendRows(first, last); !channels.isEmpty()) {
                        emit sig_newMessages(channels);
                    }
                }
            });
    connect(m_filter,
            &QAbstractItemModel::rowsRemoved,
            this,
            [this](const QModelIndex &changed, const int first, const int last) {
                if (!changed.isValid()) {
                    removeRows(first, last);
                }
            });
    connect(m_filter, &QAbstractItemModel::layoutChanged, this, &CommLogView::rebuild);
    connect(m_filter, &QAbstractItemModel::modelReset, this, &CommLogView::rebuild);

    rebuild();
}

CommLogView::~CommLogView() = default;

void CommLogView::showAll(const QSet<QString> &channels, const QHash<QString, QString> &labels)
{
    // Redrawing a long log takes a moment, and the panel asks again on every settings change.
    if (m_filter->isAllTab() && m_filter->getChannels() == channels && m_labels == labels) {
        return;
    }
    m_labels = labels;
    m_filter->showAll(channels);
    rebuild();
}

void CommLogView::showChannel(const QString &channel)
{
    if (!m_filter->isAllTab() && m_filter->getChannels() == QSet<QString>{channel}) {
        return;
    }
    m_labels.clear();
    m_filter->showChannel(channel);
    rebuild();
}

void CommLogView::setShowOwnMessages(const bool show)
{
    if (m_filter->getShowOwnMessages() == show) {
        return;
    }
    m_filter->setShowOwnMessages(show);
    rebuild();
}

void CommLogView::setHiddenTalkerTypes(const QHash<QString, QSet<QString>> &hidden)
{
    if (m_filter->getHiddenTalkerTypes() == hidden) {
        return;
    }
    m_filter->setHiddenTalkerTypes(hidden);
    rebuild();
}

void CommLogView::setChannelColors(const QHash<QString, QString> &colors)
{
    if (m_channelColors == colors) {
        return;
    }
    m_channelColors = colors;
    rebuild();
}

void CommLogView::rebuild()
{
    m_textEdit->clear();
    m_ansi = std::make_unique<mmqt::AnsiTextToDocument>(*m_textEdit->document(), m_colors);
    m_ansi->init();

    if (const int rows = m_filter->rowCount(); rows > 0) {
        std::ignore = appendRows(0, rows - 1);
    }
}

QStringList CommLogView::appendRows(const int first, const int last)
{
    // Rows only arrive at the end (see CommLogModel::slot_addMessage()),
    // so the new blocks go at the end of the document.
    assert(first == m_textEdit->document()->blockCount() - 1);

    const bool allTab = m_filter->isAllTab();
    QStringList fromOthers;
    for (int row = first; row <= last; ++row) {
        const int sourceRow = m_filter->mapToSource(m_filter->index(row, 0)).row();
        const CommMessage &message = m_model.getEntry(sourceRow).message;
        if (!message.isFromYou()) {
            fromOthers.append(message.channel);
        }
        const QString label = allTab ? m_labels.value(message.channel, message.channel) : QString{};
        m_ansi->displayText(
            CommLogFormat::formatMessage(message, label, m_channelColors.value(message.channel))
            + QChar('\n'));
    }

    auto *const scrollBar = m_textEdit->verticalScrollBar();
    scrollBar->setValue(scrollBar->maximum());
    return fromOthers;
}

void CommLogView::removeRows(const int first, const int last)
{
    // One document block per row (plus the trailing empty block after the final newline),
    // so removing rows [first, last] is removing the same range of blocks.
    QTextCursor cursor(m_textEdit->document());
    cursor.movePosition(QTextCursor::Start);
    cursor.movePosition(QTextCursor::NextBlock, QTextCursor::MoveAnchor, first);
    cursor.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor, last - first + 1);
    cursor.removeSelectedText();
}
