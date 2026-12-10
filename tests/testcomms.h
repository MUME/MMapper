#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../src/global/macros.h"

#include <QObject>

class NODISCARD_QOBJECT TestComms final : public QObject
{
    Q_OBJECT

private slots:
    static void initTestCase();
    static void testPanelChangeKeepsPendingPreferences();
    static void testLinesStayOneBlock();
    static void testReadableOnGray();
    static void testPreferencesFollowHeardTalkers();
    static void testPreferencesRefreshWaits();
    static void testLearnedChannels();
    static void testCommTrackerChannels();
    static void testCommTrackerMessages();
    static void testCommTrackerIgnoresBadInput();
    static void testCommTrackerQuotedWords();
    static void testLogModel();
    static void testLogFilterModel();
    static void testLogFormat();
    static void testLogView();
    static void testChannelSettings();
    static void testCommunicationsPanelPage();
    static void testShortChannelTags();
    static void testTalkerTypeFilter();
    static void testTalkerTypeSettings();
    static void testChannelColors();
    static void testTabModel();
    static void testPanelTeardown();
};
