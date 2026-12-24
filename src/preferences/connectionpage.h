#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/macros.h"

#include <QWidget>

namespace Ui {
class ConnectionPage;
}

class NODISCARD_QOBJECT ConnectionPage final : public QWidget
{
    Q_OBJECT

private:
    Ui::ConnectionPage *const ui;

public:
    explicit ConnectionPage(QWidget *parent);
    ~ConnectionPage() final;

public slots:
    void slot_loadConfig();
};
