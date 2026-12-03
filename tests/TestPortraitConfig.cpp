// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestPortraitConfig.h"

#include "../src/configuration/GroupConfig.h"
#include "../src/group/PortraitAtlas.h"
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

namespace {
QString savePng(const QTemporaryDir &dir, const QString &name, const int w, const int h, QColor c)
{
    QImage image(w, h, QImage::Format_RGBA8888);
    image.fill(c);
    const QString path = dir.filePath(name);
    if (!image.save(path)) {
        qFatal("unable to save %s", qPrintable(path));
    }
    return path;
}
} // namespace

void TestPortraitConfig::atlasSlotsTest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = savePng(dir, "a.png", 32, 32, Qt::red);
    const QString b = savePng(dir, "b.png", 100, 40, Qt::blue);

    PortraitAtlas atlas;
    QCOMPARE(atlas.getNumSlots(), 1); // the fallback

    // an empty path or an unreadable file is the fallback, and doesn't use a layer
    QCOMPARE(atlas.slotFor(QString()), PortraitAtlas::FALLBACK_SLOT);
    QCOMPARE(atlas.slotFor(dir.filePath("missing.png")), PortraitAtlas::FALLBACK_SLOT);
    QCOMPARE(atlas.getNumSlots(), 1);

    // distinct files get distinct layers, and asking again finds the same one
    const uint32_t slotA = atlas.slotFor(a);
    const uint32_t slotB = atlas.slotFor(b);
    QVERIFY(slotA != PortraitAtlas::FALLBACK_SLOT);
    QVERIFY(slotB != PortraitAtlas::FALLBACK_SLOT);
    QVERIFY(slotA != slotB);
    QCOMPARE(atlas.slotFor(a), slotA);
    QCOMPARE(atlas.getNumSlots(), 3);
}

void TestPortraitConfig::atlasUploadTest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString a = savePng(dir, "a.png", 32, 32, Qt::red);
    const QString b = savePng(dir, "b.png", 100, 40, Qt::blue);

    PortraitAtlas atlas;
    QImage fallback(8, 8, QImage::Format_RGBA8888);
    fallback.fill(Qt::green);
    atlas.setFallback(fallback);

    // the first upload allocates the texture and has everything in use
    auto first = atlas.takePendingUpload();
    QVERIFY(first.has_value());
    QVERIFY(first->resized);
    QCOMPARE(first->layers, PortraitAtlas::MIN_LAYERS);
    QCOMPARE(first->images.size(), size_t{1});
    QCOMPARE(first->images[0].second.size(), QSize(PortraitAtlas::CELL, PortraitAtlas::CELL));
    QVERIFY(!atlas.takePendingUpload().has_value());

    // a new portrait only uploads its own layer
    const uint32_t slotA = atlas.slotFor(a);
    auto second = atlas.takePendingUpload();
    QVERIFY(second.has_value());
    QVERIFY(!second->resized);
    QCOMPARE(second->images.size(), size_t{1});
    QCOMPARE(second->images[0].first, static_cast<int>(slotA));
    // fully opaque square fills the whole cell
    QCOMPARE(second->images[0].second.pixelColor(PortraitAtlas::CELL / 2, PortraitAtlas::CELL / 2),
             QColor(Qt::red));
    QVERIFY(!atlas.takePendingUpload().has_value());

    // a wide image is scaled to fit and centered, leaving a transparent border
    const uint32_t slotB = atlas.slotFor(b);
    auto third = atlas.takePendingUpload();
    QVERIFY(third.has_value());
    QCOMPARE(third->images[0].first, static_cast<int>(slotB));
    const QImage &wide = third->images[0].second;
    QCOMPARE(wide.pixelColor(PortraitAtlas::CELL / 2, PortraitAtlas::CELL / 2), QColor(Qt::blue));
    QCOMPARE(wide.pixelColor(PortraitAtlas::CELL / 2, 0).alpha(), 0);

    // a lost texture needs everything again, in a reallocated texture
    atlas.requireFullUpload();
    auto lost = atlas.takePendingUpload();
    QVERIFY(lost.has_value());
    QVERIFY(lost->resized);
    QCOMPARE(lost->images.size(), size_t{3});
    QVERIFY(!atlas.takePendingUpload().has_value());

    // files changed on disk: everything is read and uploaded again, nothing reallocated
    savePng(dir, "a.png", 32, 32, Qt::yellow);
    atlas.invalidateAll();
    auto fourth = atlas.takePendingUpload();
    QVERIFY(fourth.has_value());
    QVERIFY(!fourth->resized);
    QCOMPARE(fourth->images.size(), size_t{3});
    for (const auto &[layer, image] : fourth->images) {
        if (layer == static_cast<int>(slotA)) {
            // the new pixels, not the cached ones
            QCOMPARE(image.pixelColor(PortraitAtlas::CELL / 2, PortraitAtlas::CELL / 2),
                     QColor(Qt::yellow));
        }
    }
}

void TestPortraitConfig::atlasResetTest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // portraits that were removed must not keep using up layers across rescans
    PortraitAtlas atlas(/*maxLayers=*/PortraitAtlas::MIN_LAYERS);
    for (int round = 0; round < 3; ++round) {
        atlas.reset();
        QCOMPARE(atlas.getNumSlots(), 1);
        for (int i = 0; i < PortraitAtlas::MIN_LAYERS - 1; ++i) {
            const QString path = savePng(dir, QString("r%1_%2.png").arg(round).arg(i), 4, 4, Qt::red);
            QVERIFY(atlas.slotFor(path) != PortraitAtlas::FALLBACK_SLOT);
        }
        QCOMPARE(atlas.getNumSlots(), PortraitAtlas::MIN_LAYERS);
    }

    // after a reset the texture is rebuilt from scratch with everything in use
    atlas.reset();
    auto upload = atlas.takePendingUpload();
    QVERIFY(upload.has_value());
    QVERIFY(upload->resized);
    QCOMPARE(upload->images.size(), size_t{1});
}

void TestPortraitConfig::atlasLimitsTest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    // growing doubles the layer count, and reuploads everything
    PortraitAtlas atlas(/*maxLayers=*/32);
    for (int i = 0; i < PortraitAtlas::MIN_LAYERS - 1; ++i) {
        QVERIFY(atlas.slotFor(savePng(dir, QString("p%1.png").arg(i), 4, 4, Qt::red)) != 0);
    }
    QCOMPARE(atlas.getNumSlots(), PortraitAtlas::MIN_LAYERS);
    auto upload = atlas.takePendingUpload();
    QVERIFY(upload.has_value());
    QCOMPARE(upload->layers, PortraitAtlas::MIN_LAYERS);

    QVERIFY(atlas.slotFor(savePng(dir, "grow.png", 4, 4, Qt::red)) != 0);
    auto grown = atlas.takePendingUpload();
    QVERIFY(grown.has_value());
    QVERIFY(grown->resized);
    QCOMPARE(grown->layers, 32);
    QCOMPARE(grown->images.size(), static_cast<size_t>(atlas.getNumSlots()));

    // at the cap: the fallback is used, and it isn't retried
    while (atlas.getNumSlots() < atlas.getMaxLayers()) {
        QVERIFY(
            atlas.slotFor(savePng(dir, QString("q%1.png").arg(atlas.getNumSlots()), 4, 4, Qt::red))
            != 0);
    }
    const QString extra = savePng(dir, "extra.png", 4, 4, Qt::red);
    QCOMPARE(atlas.slotFor(extra), PortraitAtlas::FALLBACK_SLOT);
    QCOMPARE(atlas.getNumSlots(), atlas.getMaxLayers());
}

QTEST_MAIN(TestPortraitConfig)
