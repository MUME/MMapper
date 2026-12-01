#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "../global/AnsiHtml.h"
#include "../global/AnsiTextUtils.h"
#include "../global/macros.h"
#include "../global/utils.h"

#include <optional>

#include <QColor>
#include <QFont>
#include <QSize>
#include <QString>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextEdit>
#include <QTextFormat>
#include <QTimer>
#include <QtCore>
#include <QtGui>

class QObject;
class QResizeEvent;
class QTextDocument;
class QWidget;

// Line height as actually laid out, which rounds each line up to whole pixels and may differ
// from QFontMetricsF::lineSpacing() (e.g. 17 vs 16.28 for Menlo 14).
NODISCARD qreal getLaidOutLineHeight(const QFont &font);

struct NODISCARD FontDefaults final
{
    QFont serverOutputFont;
    QColor defaultBg = Qt::black;
    QColor defaultFg = Qt::lightGray;
    std::optional<QColor> defaultUl;

    explicit FontDefaults();
    NODISCARD QColor getDefaultUl() const { return defaultUl.value_or(defaultFg); }
    NODISCARD mmqt::AnsiHtmlDefaults toAnsiHtmlDefaults() const
    {
        return mmqt::AnsiHtmlDefaults{defaultBg, defaultFg, defaultUl};
    }
};

// AnsiTextHelper is a thin QTextEdit-flavored wrapper around mmqt::AnsiTextToDocument
// (see global/AnsiHtml.h), which does the widget-free rendering work.
struct NODISCARD AnsiTextHelper final
{
    QTextEdit &textEdit;
    const FontDefaults defaults;
    mmqt::AnsiTextToDocument core;

    explicit AnsiTextHelper(QTextEdit &input_textEdit, FontDefaults def)
        : textEdit{input_textEdit}
        , defaults{std::move(def)}
        , core{deref(textEdit.document()), defaults.toAnsiHtmlDefaults()}
    {}

    explicit AnsiTextHelper(QTextEdit &input_textEdit)
        : AnsiTextHelper{input_textEdit, FontDefaults{}}
    {}

    void init();
    void displayText(const QStringView str) { core.displayText(str); }
    void limitScrollback(const int lineLimit) { core.limitScrollback(lineLimit); }
};

extern void setAnsiText(QTextEdit *pEdit, std::string_view text);

struct DisplayWidgetOutputs
{
public:
    explicit DisplayWidgetOutputs() = default;
    virtual ~DisplayWidgetOutputs();
    DELETE_CTORS_AND_ASSIGN_OPS(DisplayWidgetOutputs);

public:
    void showMessage(const QString &msg, const int timeout) { virt_showMessage(msg, timeout); }
    void windowSizeChanged(const int width, const int height)
    {
        virt_windowSizeChanged(width, height);
    }
    void returnFocusToInput() { virt_returnFocusToInput(); }
    void showPreview(bool visible) { virt_showPreview(visible); }

private:
    virtual void virt_showMessage(const QString &msg, int timeout) = 0;
    virtual void virt_windowSizeChanged(int width, int height) = 0;
    virtual void virt_returnFocusToInput() = 0;
    virtual void virt_showPreview(bool visible) = 0;
};

class NODISCARD_QOBJECT DisplayWidget final : public QTextBrowser
{
    Q_OBJECT

private:
    using base = QTextBrowser;

private:
    DisplayWidgetOutputs *m_output = nullptr;
    AnsiTextHelper m_ansiTextHelper;
    QTimer *m_timer = nullptr;
    // an escape sequence the last chunk of text ended in the middle of
    QString m_pendingEscape;
    bool m_canCopy = false;
    // Touch long-press -> the standard context menu (copy, select all, ...),
    // which touch cannot otherwise reach; see mousePressEvent().
    QTimer m_longPressTimer;
    std::optional<QPoint> m_longPressPos;
    // A finger on the output scrolls it (fed to the viewport's QScroller by
    // hand, see mousePressEvent()); it never selects text, and a held
    // finger opens the context menu.
    std::optional<QPoint> m_touchPressPos;
    bool m_touchScrolling = false;

public:
    explicit DisplayWidget(QWidget *parent);
    ~DisplayWidget() final;

public:
    void init(DisplayWidgetOutputs &output)
    {
        if (m_output != nullptr) {
            std::abort();
        }
        m_output = &output;
    }

private:
    // if this fails, it means you forgot to call init
    NODISCARD DisplayWidgetOutputs &getOutput() { return deref(m_output); }

private:
    NODISCARD const QFont &getDefaultFont() const
    {
        return m_ansiTextHelper.defaults.serverOutputFont;
    }
    void updatePreview();

public:
    NODISCARD bool canCopy() const { return m_canCopy; }
    NODISCARD QSize sizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

public slots:
    void slot_displayText(const QStringView str);
};
