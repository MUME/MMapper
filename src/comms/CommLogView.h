#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/AnsiHtml.h"
#include "../global/macros.h"

#include <memory>

#include <QFont>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>

class CommLogFilterModel;
class CommLogModel;
class QTextEdit;

// One tab of the Communications Panel: a read-only, ANSI-coloured text view of the rows
// that its CommLogFilterModel accepts, one document block per row.
class NODISCARD_QOBJECT CommLogView final : public QWidget
{
    Q_OBJECT

private:
    CommLogModel &m_model;
    CommLogFilterModel *m_filter = nullptr;
    QTextEdit *m_textEdit = nullptr;
    std::unique_ptr<mmqt::AnsiTextToDocument> m_ansi;
    mmqt::AnsiHtmlDefaults m_colors;
    QHash<QString, QString> m_labels;        // channel name -> label; only the "All" tab uses them
    QHash<QString, QString> m_channelColors; // channel name -> ANSI escape sequence

public:
    explicit CommLogView(CommLogModel &model,
                         const QFont &font,
                         const mmqt::AnsiHtmlDefaults &colors,
                         QWidget *parent);
    ~CommLogView() final;

public:
    NODISCARD QTextEdit &getTextEdit() { return *m_textEdit; }
    NODISCARD const CommLogFilterModel &getFilter() const { return *m_filter; }

    // "All" tab: these channels, each line marked with its label (an empty label: none).
    void showAll(const QSet<QString> &channels, const QHash<QString, QString> &labels);
    // One channel tab.
    void showChannel(const QString &channel);
    // Messages you sent (talker "you").
    void setShowOwnMessages(bool show);
    // Talker types hidden per channel, e.g. {"tales": {"npc"}}.
    void setHiddenTalkerTypes(const QHash<QString, QSet<QString>> &hidden);
    // The colour of each channel's lines, as ANSI escape sequences, e.g. {"tells": "\x1b[32m"}.
    void setChannelColors(const QHash<QString, QString> &colors);

private:
    void rebuild();
    // Returns the channel of each row that is a message from others.
    NODISCARD QStringList appendRows(int first, int last);
    void removeRows(int first, int last);

signals:
    // New messages from others arrived (not your own), e.g. to mark the tab as unread:
    // the channel of each message.
    void sig_newMessages(const QStringList &channels);
};
