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

void TestPortraitConfig::resolverTest()
{
    const QMap<QString, QString> available{{"gandalf", "/p/Gandalf.png"},
                                           {"orc_m", "/p/Orc-M.png"},
                                           {"bear_m", "/p/Bear-M.png"},
                                           {"bear_f", "/p/Bear-F.png"}};
    QVariantMap overrides;
    QVariantMap bearOverrides;
    QString defaultBear;
    const auto resolve = [&](const QString &name, const bool bear) {
        const PortraitLookupData data{overrides, bearOverrides, defaultBear, available};
        return resolvePortrait(data, name, bear);
    };

    // matches by the character's own name, ignoring case and punctuation
    QCOMPARE(resolve("Gandalf", false).path, QString("/p/Gandalf.png"));
    QCOMPARE(resolve("  GANDALF ", false).path, QString("/p/Gandalf.png"));

    // no match: fallback image, flagged as missing
    PortraitChoice none = resolve("Nobody", false);
    QVERIFY(none.path.isEmpty());
    QVERIFY(none.missing);

    // override wins, and is found regardless of case or whitespace in the name
    overrides[portraitOverrideKey("Nobody")] = "Orc-M";
    QCOMPARE(resolve(" nobody", false).path, QString("/p/Orc-M.png"));

    // forced fallback: fallback image, but not "missing"
    overrides[portraitOverrideKey("Gandalf")] = kForceFallback;
    PortraitChoice forced = resolve("Gandalf", false);
    QVERIFY(forced.path.isEmpty());
    QVERIFY(!forced.missing);
    overrides.clear();

    // bear form: built-in Bear-M, then default bear, then per-character override
    QCOMPARE(resolve("Gandalf", true).path, QString("/p/Bear-M.png"));
    defaultBear = "Bear-F";
    QCOMPARE(resolve("Gandalf", true).path, QString("/p/Bear-F.png"));
    bearOverrides[portraitOverrideKey("Gandalf")] = "Orc-M";
    QCOMPARE(resolve("Gandalf", true).path, QString("/p/Orc-M.png"));

    // a bear override naming a missing image falls through to the default bear
    bearOverrides[portraitOverrideKey("Gandalf")] = "Missing";
    QCOMPARE(resolve("Gandalf", true).path, QString("/p/Bear-F.png"));

    // a bear override of "use default" is ignored
    bearOverrides[portraitOverrideKey("Gandalf")] = kForceFallback;
    QCOMPARE(resolve("Gandalf", true).path, QString("/p/Bear-F.png"));

    // no bear images at all: the character keeps their normal portrait
    defaultBear.clear();
    const QMap<QString, QString> noBears{{"gandalf", "/p/Gandalf.png"}};
    const PortraitLookupData data{overrides, bearOverrides, defaultBear, noBears};
    QCOMPARE(resolvePortrait(data, "Gandalf", true).path, QString("/p/Gandalf.png"));
}

void TestPortraitConfig::urlTest()
{
    QCOMPARE(portraitUrl("Bob/Smith", false), QString("image://groupicons/std/portrait/bob_smith"));
    QCOMPARE(portraitUrl("Bob", true), QString("image://groupicons/std/bear_portrait/bob"));
    QCOMPARE(normalizePortraitName("Orc-M"), QString("orc_m"));
    QCOMPARE(normalizePortraitName("Ünï"), QString("_n_"));
}

QTEST_MAIN(TestPortraitConfig)
