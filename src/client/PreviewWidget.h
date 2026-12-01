#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2024 The MMapper Authors

#include "displaywidget.h"

#include <QPointer>
#include <QString>
#include <QTextEdit>

class QWheelEvent;

class NODISCARD_QOBJECT PreviewWidget final : public QTextEdit
{
    Q_OBJECT

private:
    AnsiTextHelper helper;
    QPointer<QWidget> m_wheelTarget;

public:
    explicit PreviewWidget(QWidget *parent = nullptr);
    ~PreviewWidget() final = default;

    void init(const QFont &mainDisplayFont);

public:
    void displayText(const QString &fullText);
    // The preview doesn't scroll; wheel events go to this widget instead.
    void setWheelTarget(QWidget *target) { m_wheelTarget = target; }

protected:
    void wheelEvent(QWheelEvent *event) override;
};
