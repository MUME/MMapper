// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2024 The MMapper Authors

#include "PreviewWidget.h"

#include "../configuration/configuration.h"
#include "displaywidget.h"

#include <cmath>

#include <QCoreApplication>
#include <QFont>
#include <QScrollBar>
#include <QTextEdit>
#include <QWheelEvent>

PreviewWidget::PreviewWidget(QWidget *parent)
    : QTextEdit(parent)
    , helper{*this}
{
    const auto &settings = getConfig().integratedClient;

    helper.init();

    // Set properties for non-interactive, non-scrollable display
    setReadOnly(true);
    setTextInteractionFlags(Qt::NoTextInteraction);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
    setVisible(false);

    // Fit exactly the configured number of lines, plus document margins and frame
    const int lineCount = qMax(1, settings.linesOfPeekPreview);
    const qreal textHeight = lineCount * getLaidOutLineHeight(helper.core.format.font())
                             + 2.0 * document()->documentMargin();
    const int chrome = size().height() - maximumViewportSize().height();
    setMaximumHeight(static_cast<int>(std::ceil(textHeight)) + chrome);
}

void PreviewWidget::wheelEvent(QWheelEvent *const event)
{
    if (m_wheelTarget) {
        QCoreApplication::sendEvent(m_wheelTarget, event);
    } else {
        event->ignore();
    }
}

void PreviewWidget::displayText(const QString &textToShow)
{
    helper.displayText(textToShow);
    helper.limitScrollback(getConfig().integratedClient.linesOfPeekPreview);
    ensureCursorVisible();
}
