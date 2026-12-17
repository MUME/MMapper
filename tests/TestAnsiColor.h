#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../src/global/macros.h"

#include <QObject>

class NODISCARD_QOBJECT TestAnsiColor final : public QObject
{
    Q_OBJECT

private slots:
    static void initTestCase();
    static void testRoundTrip();
    static void testRgbPicker();
    static void testSwatch();
    static void testSampleMatchesClient();
    static void test16ColorsUnchanged();
};
