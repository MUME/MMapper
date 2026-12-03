// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestPortraitConfig.h"

#include "../src/configuration/GroupConfig.h"
#include "../src/group/PortraitKey.h"

#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QtTest>

TestPortraitConfig::TestPortraitConfig() = default;
TestPortraitConfig::~TestPortraitConfig() = default;

void TestPortraitConfig::keyNormalizationTest()
{
    QCOMPARE(portraitOverrideKey("Gandalf"), QString("gandalf"));
    QCOMPARE(portraitOverrideKey("  Gandalf \n"), QString("gandalf"));
    QCOMPARE(portraitOverrideKey("GANDALF"), portraitOverrideKey("gandalf"));
    QCOMPARE(portraitOverrideKey("A/B\\C"), QString("a_b_c"));
}

void TestPortraitConfig::groupConfigRoundTripTest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("settings.ini");

    // a mixed-case name containing '/' must survive as one flat key
    const QString key = portraitOverrideKey(" Some/Name ");
    {
        GroupConfig out("Portraits");
        out.setData(QVariantMap{{key, "Orc-M"}, {portraitOverrideKey("Bob"), "Elf-F"}});
        QSettings settings(path, QSettings::IniFormat);
        settings.beginGroup(out.getName());
        out.write(settings);
        settings.endGroup();
        settings.sync();
    }
    {
        GroupConfig in("Portraits");
        QSettings settings(path, QSettings::IniFormat);
        settings.beginGroup(in.getName());
        in.read(settings);
        settings.endGroup();

        QCOMPARE(in.data().size(), 2);
        QCOMPARE(in.data().value(key).toString(), QString("Orc-M"));
        QCOMPARE(in.data().value("bob").toString(), QString("Elf-F"));
    }
}

QTEST_MAIN(TestPortraitConfig)
