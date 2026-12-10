// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "CommLogView.h"

#include "CommLogFilterModel.h"

#include <QScrollBar>
#include <QTextDocument>
#include <QTextEdit>
#include <QVBoxLayout>

CommLogView::CommLogView(CommLogFilterModel &filter,
                         const QFont &font,
                         const mmqt::AnsiHtmlDefaults &colors,
                         QWidget *const parent)
    : QWidget{parent}
    , m_filter{filter}
    , m_colors{colors}
{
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

    connect(&m_filter,
            &QAbstractItemModel::rowsInserted,
            this,
            [this](const QModelIndex &changed, const int first, const int last) {
                if (!changed.isValid()) {
                    appendRows(first, last);
                }
            });
    connect(&m_filter,
            &QAbstractItemModel::rowsRemoved,
            this,
            [this](const QModelIndex &changed, const int first, const int last) {
                if (!changed.isValid()) {
                    removeRows(first, last);
                }
            });
    connect(&m_filter, &QAbstractItemModel::layoutChanged, this, &CommLogView::rebuild);
    connect(&m_filter, &QAbstractItemModel::modelReset, this, &CommLogView::rebuild);

    rebuild();
}

CommLogView::~CommLogView() = default;

void CommLogView::rebuild()
{
    m_textEdit->clear();
    m_ansi = std::make_unique<mmqt::AnsiTextToDocument>(*m_textEdit->document(), m_colors);
    m_ansi->init();

    if (const int rows = m_filter.rowCount(); rows > 0) {
        appendRows(0, rows - 1);
    }
}

void CommLogView::appendRows(const int first, const int last)
{
    // Rows only arrive at the end (see CommLogModel::slot_addMessage()),
    // so the new blocks go at the end of the document.
    assert(first == m_textEdit->document()->blockCount() - 1);

    for (int row = first; row <= last; ++row) {
        const QModelIndex index = m_filter.index(row, 0);
        m_ansi->displayText(index.data(CommLogFilterModel::LineRole).toString() + QChar('\n'));
    }

    auto *const scrollBar = m_textEdit->verticalScrollBar();
    scrollBar->setValue(scrollBar->maximum());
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
