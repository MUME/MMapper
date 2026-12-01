// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "displaywidget.h"

#include "../configuration/configuration.h"
#include "../global/AnsiTextUtils.h"
#include "../global/window_utils.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <memory>
#include <utility>

#include <QApplication>
#include <QMessageLogContext>
#include <QRegularExpression>
#include <QScrollBar>
#include <QScroller>
#include <QString>
#include <QStyle>
#include <QTextCursor>
#include <QTimer>
#include <QToolTip>
#include <QtGui>
#include <QtWidgets>

namespace { // anonymous

const constexpr int TAB_WIDTH_SPACES = 8;

// 'M' is among the widest glyphs, so proportional fonts err toward fewer columns.
NODISCARD qreal getCharAdvance(const QFontMetricsF &fm)
{
    const qreal advance = fm.horizontalAdvance(QLatin1Char('M'));
    assert(advance > 0.0);
    return advance > 0.0 ? advance : 1.0;
}

void foreach_char(const QChar qchar,
                  const QStringView text,
                  const std::function<void()> &callback_qchar,
                  const std::function<void(const QStringView nonQchar)> &callback_between)
{
    qsizetype pos = 0;
    const qsizetype end = text.length();
    while (pos != end) {
        const qsizetype qcharIndex = text.indexOf(qchar, pos);
        if (qcharIndex < 0) {
            callback_between(text.mid(pos));
            break;
        }

        callback_between(text.mid(pos, qcharIndex - pos));
        callback_qchar();
        pos = qcharIndex + 1;
    }
}

// BEL can also terminate an OSC sequence (e.g. an OSC 8 hyperlink); replace those with ST
// (ESC \) so they neither ring the bell nor split the sequence.
NODISCARD QString replaceOscBelWithSt(const QStringView text)
{
    QString result = text.toString();
    for (qsizetype pos = result.indexOf(u"\x1B]"); pos >= 0; pos = result.indexOf(u"\x1B]", pos)) {
        qsizetype end = pos + 2;
        while (end < result.size() && result[end] != mmqt::QC_ALERT
               && result[end] != char_consts::C_ESC) {
            ++end;
        }
        if (end >= result.size()) {
            break;
        }
        if (result[end] == mmqt::QC_ALERT) {
            result.replace(end, 1, QStringLiteral("\x1B\\"));
        }
        pos = end + 1;
    }
    return result;
}

} // namespace

qreal getLaidOutLineHeight(const QFont &font)
{
    static constexpr int LINES = 10;
    QTextDocument doc;
    doc.setDocumentMargin(0);
    QTextCharFormat format;
    format.setFont(font);
    QTextCursor cursor{&doc};
    cursor.insertText("M", format);
    const qreal one = doc.size().height();
    for (int i = 1; i < LINES; ++i) {
        cursor.insertBlock();
        cursor.insertText("M", format);
    }
    const qreal height = (doc.size().height() - one) / (LINES - 1);
    assert(height > 0.0);
    return height > 0.0 ? height : QFontMetricsF{font}.lineSpacing();
}

FontDefaults::FontDefaults()
{
    const auto &settings = getConfig().integratedClient;

    // Default Colors
    defaultBg = settings.backgroundColor;
    defaultFg = settings.foregroundColor;

    // Default Font
    serverOutputFont.fromString(settings.font);
}

void AnsiTextHelper::init()
{
    // core.init() sets the frame and character format's background/foreground colors from
    // defaults; the font family is a widget-only concern, so it's applied here afterward.
    core.init();
    core.format.setFont(defaults.serverOutputFont);
    core.cursor.setCharFormat(core.format);
}

DisplayWidgetOutputs::~DisplayWidgetOutputs() = default;
// Touch long-press duration; see mousePressEvent().
static constexpr int LONG_PRESS_MS = 600;

DisplayWidget::DisplayWidget(QWidget *const parent)
    : QTextBrowser(parent)
    , m_ansiTextHelper{static_cast<QTextEdit &>(*this)}
    , m_timer{new QTimer(this)}
{
    setReadOnly(true);
    setOverwriteMode(true);
    setUndoRedoEnabled(false);

    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        QTextFrameFormat frameFormat = document()->rootFrame()->frameFormat();
        frameFormat.setBackground(getConfig().integratedClient.backgroundColor);
        document()->rootFrame()->setFrameFormat(frameFormat);
    });
    m_longPressTimer.setSingleShot(true);
    m_longPressTimer.setInterval(LONG_PRESS_MS);
    connect(&m_longPressTimer, &QTimer::timeout, this, [this]() {
        if (!m_longPressPos) {
            return;
        }
        const QPoint pos = *m_longPressPos;
        m_longPressPos.reset();
        mmqt::popupMenu(std::unique_ptr<QMenu>{createStandardContextMenu(pos)},
                        viewport()->mapToGlobal(pos));
    });

    setDocumentTitle("MMapper Mud Client");
    setTextInteractionFlags(Qt::TextBrowserInteraction);
    setOpenExternalLinks(true);
    setTabChangesFocus(false);

    // REVISIT: Is this necessary to do in both places?
    document()->setUndoRedoEnabled(false);
    m_ansiTextHelper.init();

    // Set word wrap mode and other settings
    QFontMetrics fm{getDefaultFont()};
    // FixedColumnWidth counts some combining marks as columns, wrapping lines that fit
    setLineWrapMode(QTextEdit::FixedPixelWidth);
    setWordWrapMode(QTextOption::WordWrap);
    setSizeIncrement(fm.averageCharWidth(), fm.lineSpacing());
    setTabStopDistance(fm.horizontalAdvance(" ") * TAB_WIDTH_SPACES);

    // Scrollbar settings
    QScrollBar *const scrollbar = verticalScrollBar();
    scrollbar->setSingleStep(fm.lineSpacing());
    scrollbar->setPageStep(sizeHint().height());
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    connect(this, &DisplayWidget::copyAvailable, this, [this](const bool available) {
        m_canCopy = available;
        if (available) {
            this->setFocus();
        }
    });

    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() { updatePreview(); });
    connect(verticalScrollBar(), &QScrollBar::sliderReleased, this, [this]() { updatePreview(); });
}

DisplayWidget::~DisplayWidget() = default;

void DisplayWidget::updatePreview()
{
    const QScrollBar &scrollbar = deref(verticalScrollBar());
    const bool atBottom = scrollbar.sliderPosition() == scrollbar.maximum();
    // Showing the preview shrinks this widget and its scrollbar under the dragging mouse, which
    // can land it at the bottom and hide the preview again; only hide once the drag ends.
    if (atBottom && scrollbar.isSliderDown()) {
        return;
    }
    getOutput().showPreview(!atBottom);
}

QSize DisplayWidget::sizeHint() const
{
    const auto &settings = getConfig().integratedClient;
    const QFontMetricsF fm{getDefaultFont()};
    const qreal lineHeight = getLaidOutLineHeight(getDefaultFont());
    const qreal docMargins = 2.0 * document()->documentMargin();

    // frame, margins and scrollbar
    const QSize chrome = size() - maximumViewportSize();

    const int x = static_cast<int>(std::ceil(settings.columns * getCharAdvance(fm) + docMargins))
                  + chrome.width();
    const int y = static_cast<int>(std::ceil(settings.rows * lineHeight + docMargins))
                  + chrome.height();

    return QSize(x, y);
}

void DisplayWidget::mousePressEvent(QMouseEvent *const event)
{
    m_longPressTimer.stop();
    m_longPressPos.reset();
    m_touchPressPos.reset();
    m_touchScrolling = false;

    // A single finger (delivered as a synthesized left press) scrolls the
    // output rather than selecting text, and a held finger opens the
    // context menu, since touch never synthesizes a right-click. The press
    // is not passed on, so no selection starts; the mouse is unaffected.
    if (event->button() == Qt::LeftButton && event->source() != Qt::MouseEventNotSynthesized) {
        const QPoint pos = event->position().toPoint();
        m_longPressPos = pos;
        m_longPressTimer.start();
        m_touchPressPos = pos;
        QScroller::scroller(viewport())
            ->handleInput(QScroller::InputPress,
                          event->position(),
                          static_cast<qint64>(event->timestamp()));
        event->accept();
        return;
    }
    QTextBrowser::mousePressEvent(event);
}

void DisplayWidget::mouseMoveEvent(QMouseEvent *const event)
{
    if (m_touchPressPos) {
        if (!m_touchScrolling
            && (event->position().toPoint() - *m_touchPressPos).manhattanLength()
                   > QApplication::startDragDistance()) {
            m_touchScrolling = true;
            m_longPressTimer.stop();
            m_longPressPos.reset();
        }
        QScroller::scroller(viewport())
            ->handleInput(QScroller::InputMove,
                          event->position(),
                          static_cast<qint64>(event->timestamp()));
        event->accept();
        return;
    }
    QTextBrowser::mouseMoveEvent(event);
}

void DisplayWidget::mouseReleaseEvent(QMouseEvent *const event)
{
    m_longPressTimer.stop();
    m_longPressPos.reset();
    if (m_touchPressPos) {
        m_touchPressPos.reset();
        m_touchScrolling = false;
        QScroller::scroller(viewport())
            ->handleInput(QScroller::InputRelease,
                          event->position(),
                          static_cast<qint64>(event->timestamp()));
        event->accept();
        return;
    }
    QTextBrowser::mouseReleaseEvent(event);

    // A plain click sends the user back to typing; a click that leaves a selection keeps
    // focus here (see copyAvailable) so the selection can be copied.
    if (event->button() == Qt::LeftButton && !textCursor().hasSelection()) {
        getOutput().returnFocusToInput();
    }
}

void DisplayWidget::resizeEvent(QResizeEvent *const event)
{
    auto &vscroll = deref(verticalScrollBar());
    const bool wasAtBottom = vscroll.sliderPosition() == vscroll.maximum();

    const QFontMetricsF fm{getDefaultFont()};
    const qreal lineHeight = getLaidOutLineHeight(getDefaultFont());
    const qreal docMargins = 2.0 * document()->documentMargin();

    // excludes frame, margins and scrollbar
    const QSize viewportSize = maximumViewportSize();
    const qreal widthAvailable = viewportSize.width() - docMargins;
    const qreal heightAvailable = viewportSize.height() - docMargins;

    // QFontMetrics::averageCharWidth() rounds down, overestimating the columns
    const int x = std::max(1, static_cast<int>(widthAvailable / getCharAdvance(fm)));
    const int y = std::max(1, static_cast<int>(heightAvailable / lineHeight));

    // Set the line wrap width/height; the wrap width includes the document margins
    setLineWrapColumnOrWidth(static_cast<int>(std::ceil(x * getCharAdvance(fm) + docMargins)));
    vscroll.setPageStep(y);

    // Inform user of new dimensions
    QString message = QString("Dimensions: %1x%2").arg(x).arg(y);
    QFontMetrics fmToolTip(QToolTip::font());
    QPoint messageDiff(fmToolTip.horizontalAdvance(message) / 2, fmToolTip.lineSpacing() / 2);
    QToolTip::showText(mapToGlobal(rect().center() - messageDiff), message, this, rect(), 1000);

    const auto &settings = getConfig().integratedClient;
    if (settings.autoResizeTerminal) {
        getOutput().windowSizeChanged(x, y);
    }

    QTextEdit::resizeEvent(event);

    // Qt keeps the top line in place, so shrinking would scroll away from the bottom.
    if (wasAtBottom) {
        vscroll.setSliderPosition(vscroll.maximum());
    }
    updatePreview();
}

void DisplayWidget::keyPressEvent(QKeyEvent *event)
{
    bool isModifier = event->modifiers() != Qt::NoModifier;
    auto isNavigationKey = [&event]() {
        switch (event->key()) {
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
        case Qt::Key_Home:
        case Qt::Key_End:
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
            return true;
        default:
            return false;
        }
    };
    auto isAllowedKeySequence = [&event]() {
        return event->matches(QKeySequence::Copy) || event->matches(QKeySequence::Paste)
               || event->matches(QKeySequence::Cut) || event->matches(QKeySequence::SelectAll);
    };

    if (isModifier || isNavigationKey() || isAllowedKeySequence()) {
        QTextBrowser::keyPressEvent(event);
    } else {
        getOutput().returnFocusToInput();
        event->accept();
    }
}

void DisplayWidget::slot_displayText(const QStringView str)
{
    const int lineLimit = getConfig().integratedClient.linesOfScrollback;

    auto &vscroll = deref(verticalScrollBar());
    constexpr int ALMOST_ALL_THE_WAY = 4;
    const bool wasAtBottom = (vscroll.sliderPosition() >= vscroll.maximum() - ALMOST_ALL_THE_WAY);

    auto on_bell = [this]() {
        const auto &settings = getConfig().integratedClient;
        if (settings.audibleBell) {
            QApplication::beep();
        }
        if (settings.visualBell) {
            auto setBackgroundColor = [this](const QColor &color) {
                QTextFrameFormat frameFormat = document()->rootFrame()->frameFormat();
                frameFormat.setBackground(color);
                document()->rootFrame()->setFrameFormat(frameFormat);
            };

            QColor flashColor = getConfig().integratedClient.backgroundColor;
            flashColor.setRed(std::min(255, flashColor.red() + 80));
            setBackgroundColor(flashColor);

            m_timer->start(250);
        }
    };

    // Hold back an escape sequence that continues in the next chunk.
    QString chunk = std::exchange(m_pendingEscape, {});
    chunk.append(str);
    if (const qsizetype cut = mmqt::findIncompleteAnsiSuffix(chunk); cut >= 0) {
        m_pendingEscape = chunk.mid(cut);
        chunk.truncate(cut);
    }

    const QString text = replaceOscBelWithSt(chunk);
    foreach_char(mmqt::QC_ALERT, text, on_bell, [this](const QStringView nonBellText) {
        m_ansiTextHelper.displayText(nonBellText);
    });

    // REVISIT: include option to limit scrollback in the displayText function,
    // so it can choose to remove lines from the top when the overflow occurs,
    // to improve performance for massive inserts.
    m_ansiTextHelper.limitScrollback(lineLimit);

    // Detecting the keyboard Scroll Lock status would be preferable, but we'll have to live with
    // this because Qt is apparently the only windowing system in existence that doesn't provide
    // a way to query CapsLock/NumLock/ScrollLock ?!?
    //
    // REVISIT: should this be user-configurable?
    if (wasAtBottom) {
        vscroll.setSliderPosition(vscroll.maximum());
    }
}

void setAnsiText(QTextEdit *const pEdit, const std::string_view text)
{
    QTextEdit &edit = deref(pEdit);

    edit.clear();
    edit.setReadOnly(true);
    edit.setOverwriteMode(true);
    edit.setUndoRedoEnabled(false);
    edit.setTextInteractionFlags(Qt::TextSelectableByMouse);

    // REVISIT: Is this necessary to do in both places?
    deref(edit.document()).setUndoRedoEnabled(false);

    AnsiTextHelper helper{edit};
    helper.init();
    helper.displayText(mmqt::toQStringUtf8(text));

    // FIXME: why don't the scroll bars work?
    if (QScrollBar *const vs = edit.verticalScrollBar()) {
        vs->setEnabled(true);
    }
}
