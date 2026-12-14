#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/AnsiHtml.h"
#include "../global/macros.h"

#include <memory>

#include <QFont>
#include <QWidget>

class CommLogFilterModel;
class QTextEdit;

// One tab of the Communications Panel: a read-only, ANSI-coloured text view of the lines
// of a CommLogFilterModel, one document block per row.
class NODISCARD_QOBJECT CommLogView final : public QWidget
{
    Q_OBJECT

private:
    CommLogFilterModel &m_filter;
    QTextEdit *m_textEdit = nullptr;
    std::unique_ptr<mmqt::AnsiTextToDocument> m_ansi;
    mmqt::AnsiHtmlDefaults m_colors;

public:
    // The filter must outlive the view.
    explicit CommLogView(CommLogFilterModel &filter,
                         const QFont &font,
                         const mmqt::AnsiHtmlDefaults &colors,
                         QWidget *parent);
    ~CommLogView() final;

public:
    NODISCARD QTextEdit &getTextEdit() { return *m_textEdit; }
    NODISCARD const CommLogFilterModel &getFilter() const { return m_filter; }

private:
    void rebuild();
    void appendRows(int first, int last);
    void removeRows(int first, int last);
};
