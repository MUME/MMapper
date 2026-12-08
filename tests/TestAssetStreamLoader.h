#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../src/global/macros.h"

#include <QObject>

class NODISCARD_QOBJECT TestAssetStreamLoader final : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void unlistedTilesUseOriginalWithoutFetching();
    void limitsTilesInFlightUntilTaken();
    void failedFetchYieldsEmptyBytes();
    void supersededLoadIgnoresStaleCallbacks();
    void destroyedLoaderIgnoresLateCallbacks();
    void doneOnlyAfterEveryLayerTaken();
};
