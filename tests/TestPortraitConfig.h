// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors
#pragma once

#include "../src/global/macros.h"

#include <QObject>

class NODISCARD_QOBJECT TestPortraitConfig final : public QObject
{
    Q_OBJECT

public:
    TestPortraitConfig();
    ~TestPortraitConfig() final;

private Q_SLOTS:
    static void keyNormalizationTest();
    static void groupConfigRoundTripTest();
    static void resolverTest();
    static void urlTest();
    static void atlasSlotsTest();
    static void atlasUploadTest();
    static void atlasLimitsTest();
    static void atlasResetTest();
};
