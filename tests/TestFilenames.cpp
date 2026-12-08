// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "TestFilenames.h"

#include "../src/clock/mumemoment.h"
#include "../src/configuration/configuration.h"
#include "../src/display/Filenames.h"
#include "../src/global/utils.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QImage>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest/QtTest>

namespace { // anonymous

void touchFile(const QString &path)
{
    const QFileInfo info(path);
    QVERIFY(QDir().mkpath(info.absolutePath()));
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("stub");
}

} // namespace

TestFilenames::TestFilenames() = default;

TestFilenames::~TestFilenames() = default;

namespace { // anonymous

constexpr const MumeSeasonEnum ALL_SEASONS[] = {MumeSeasonEnum::SPRING,
                                                MumeSeasonEnum::SUMMER,
                                                MumeSeasonEnum::AUTUMN,
                                                MumeSeasonEnum::WINTER};

NODISCARD QString resolve(const QString &name,
                          const MumeSeasonEnum season,
                          const QString &custom = {},
                          const QString &assets = {})
{
    return resolveResourceFilename("pixmaps", name, season, custom, assets);
}

} // namespace

void TestFilenames::bundledOriginalTilesetIsInQrc()
{
    // The original tileset is bundled in the QRC and is what "Off" (UNKNOWN) resolves to.
    for (const char *const name : {"terrain-forest.png",
                                   "terrain-city.png",
                                   "road-ns.png",
                                   "trail-ns.png",
                                   "mob-shop.png",
                                   "wall-north.png"}) {
        const QString expected = QStringLiteral(":/pixmaps/") + name;
        QVERIFY2(QFile::exists(expected), qPrintable(expected));
        QCOMPARE(resolve(name, MumeSeasonEnum::UNKNOWN), expected);
        // No seasonal art anywhere => every season falls back to the original tileset.
        for (const MumeSeasonEnum season : ALL_SEASONS) {
            QCOMPARE(resolve(name, season), expected);
        }
    }

    // The seasonal art is not bundled in the QRC; it ships in the images assets.
    QVERIFY(!QFile::exists(QStringLiteral(":/pixmaps/summer/terrain-forest.png")));
}

void TestFilenames::offIgnoresSeasonalAssets()
{
    QTemporaryDir assetsDir;
    QVERIFY(assetsDir.isValid());
    for (const char *const season : {"spring", "summer", "autumn", "winter"}) {
        touchFile(assetsDir.filePath(QStringLiteral("pixmaps/%1/terrain-forest.png").arg(season)));
    }
    QCOMPARE(resolve("terrain-forest.png", MumeSeasonEnum::UNKNOWN, {}, assetsDir.path()),
             QStringLiteral(":/pixmaps/terrain-forest.png"));
}

void TestFilenames::seasonalAssetsAreSideloaded()
{
    QTemporaryDir assetsDir;
    QVERIFY(assetsDir.isValid());
    // Trailing slash matches getAssetsPath().
    const QString assetsPath = assetsDir.path() + "/";

    const QString winterForest = assetsDir.filePath("pixmaps/winter/terrain-forest.png");
    const QString winterCity = assetsDir.filePath("pixmaps/winter/terrain-city.png");
    touchFile(winterForest);
    touchFile(winterCity);

    QCOMPARE(resolve("terrain-forest.png", MumeSeasonEnum::WINTER, {}, assetsPath), winterForest);
    QCOMPARE(resolve("terrain-city.png", MumeSeasonEnum::WINTER, {}, assetsPath), winterCity);

    // Seasons without sideloaded art, and non-seasonal files, use the QRC original.
    QCOMPARE(resolve("terrain-forest.png", MumeSeasonEnum::SUMMER, {}, assetsPath),
             QStringLiteral(":/pixmaps/terrain-forest.png"));
    QCOMPARE(resolve("terrain-city.png", MumeSeasonEnum::AUTUMN, {}, assetsPath),
             QStringLiteral(":/pixmaps/terrain-city.png"));
    for (const MumeSeasonEnum season : ALL_SEASONS) {
        QCOMPARE(resolve("mob-shop.png", season, {}, assetsPath),
                 QStringLiteral(":/pixmaps/mob-shop.png"));
    }
}

void TestFilenames::rootModsReplaceNonSeasonalOnly()
{
    QTemporaryDir assetsDir;
    QTemporaryDir customDir;
    QVERIFY(assetsDir.isValid());
    QVERIFY(customDir.isValid());

    const QString shippedSummer = assetsDir.filePath("pixmaps/summer/terrain-forest.png");
    const QString rootForest = customDir.filePath("pixmaps/terrain-forest.png");
    touchFile(shippedSummer);
    touchFile(rootForest);

    // Off: the root mod replaces the original tileset.
    QCOMPARE(resolve("terrain-forest.png",
                     MumeSeasonEnum::UNKNOWN,
                     customDir.path(),
                     assetsDir.path()),
             rootForest);
    // A seasonal tileset with shipped art is NOT replaced by the root mod.
    QCOMPARE(resolve("terrain-forest.png",
                     MumeSeasonEnum::SUMMER,
                     customDir.path(),
                     assetsDir.path()),
             shippedSummer);
    // No shipped art for that season (e.g. WITH_IMAGES=OFF): the root mod is the fallback.
    QCOMPARE(resolve("terrain-forest.png",
                     MumeSeasonEnum::SPRING,
                     customDir.path(),
                     assetsDir.path()),
             rootForest);
    QCOMPARE(resolve("terrain-forest.png", MumeSeasonEnum::WINTER, customDir.path(), ""),
             rootForest);
}

void TestFilenames::seasonModsReplaceSeasonalOnly()
{
    QTemporaryDir assetsDir;
    QTemporaryDir customDir;
    QVERIFY(assetsDir.isValid());
    QVERIFY(customDir.isValid());

    const QString shippedWinter = assetsDir.filePath("pixmaps/winter/terrain-forest.png");
    const QString shippedSummer = assetsDir.filePath("pixmaps/summer/terrain-forest.png");
    const QString modWinter = customDir.filePath("pixmaps/winter/terrain-forest.png");
    touchFile(shippedWinter);
    touchFile(shippedSummer);
    touchFile(modWinter);

    QCOMPARE(resolve("terrain-forest.png",
                     MumeSeasonEnum::WINTER,
                     customDir.path() + "/",
                     assetsDir.path()),
             modWinter);
    QCOMPARE(resolve("terrain-forest.png",
                     MumeSeasonEnum::SUMMER,
                     customDir.path(),
                     assetsDir.path()),
             shippedSummer);
    // A winter mod never affects Off.
    QCOMPARE(resolve("terrain-forest.png",
                     MumeSeasonEnum::UNKNOWN,
                     customDir.path(),
                     assetsDir.path()),
             QStringLiteral(":/pixmaps/terrain-forest.png"));

    // Root mod for a non-seasonal file applies in every mode.
    const QString rootShop = customDir.filePath("pixmaps/mob-shop.png");
    touchFile(rootShop);
    for (const MumeSeasonEnum season : {MumeSeasonEnum::UNKNOWN,
                                        MumeSeasonEnum::SPRING,
                                        MumeSeasonEnum::SUMMER,
                                        MumeSeasonEnum::AUTUMN,
                                        MumeSeasonEnum::WINTER}) {
        QCOMPARE(resolve("mob-shop.png", season, customDir.path(), assetsDir.path()), rootShop);
    }
}

void TestFilenames::bundledOriginalAssetsValid()
{
    int count = 0;
    for (const QString &prefix :
         {QStringLiteral("terrain"), QStringLiteral("road"), QStringLiteral("trail")}) {
        QDirIterator it(QStringLiteral(":/pixmaps"), {prefix + "-*.png"}, QDir::Files);
        while (it.hasNext()) {
            const QString path = it.next();
            const QImage img(path);
            QVERIFY2(!img.isNull(), qPrintable(path));
            QCOMPARE(img.width(), img.height());
            QVERIFY2(utils::isPowerOfTwo(static_cast<uint32_t>(img.width())), qPrintable(path));
            ++count;
        }
    }
    // 25 terrains (incl. city) + 16 roads + 16 trails would be wrong to hardcode; require a sane minimum.
    QVERIFY2(count >= 40, qPrintable(QString::number(count)));
}

void TestFilenames::sideloadedSeasonalAssetsValid()
{
    const QString dir = qEnvironmentVariable("MMAPPER_TEST_ASSETS_DIR");
    if (dir.isEmpty()) {
        QSKIP("MMAPPER_TEST_ASSETS_DIR not set (path to the images repo / assets directory)");
    }
    int count = 0;
    for (const QString &season : {"spring", "summer", "autumn", "winter"}) {
        QDirIterator it(QStringLiteral("%1/pixmaps/%2").arg(dir, season), QDir::Files);
        while (it.hasNext()) {
            const QString path = it.next();
            const QImage img(path);
            QVERIFY2(!img.isNull(), qPrintable(path));
            QCOMPARE(img.width(), 128);
            QCOMPARE(img.height(), 128);
            const QString base = it.fileName();
            if (base.startsWith("road-") || base.startsWith("trail-")) {
                QVERIFY2(img.hasAlphaChannel(), qPrintable(path));
            }
            ++count;
        }
    }
    QCOMPARE(count, 161);
}

void TestFilenames::seasonalConfigRoundTripAndSanitization()
{
    setEnteredMain();
    const SeasonalTilesetEnum original = getConfig().canvas.seasonalTileset.get();
    const auto restore = qScopeGuard(
        [original]() { setConfig().canvas.seasonalTileset.set(original); });

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString iniPath = tmpDir.filePath("test.ini");

    // Seasons follow the MUME clock by default.
    QCOMPARE(Configuration::CanvasSettings{}.seasonalTileset.get(), SeasonalTilesetEnum::Auto);

    {
        setConfig().canvas.seasonalTileset.set(SeasonalTilesetEnum::Winter);
        QSettings settings(iniPath, QSettings::IniFormat);
        setConfig().writeTo(settings);
        settings.sync();
    }

    {
        setConfig().canvas.seasonalTileset.set(SeasonalTilesetEnum::Off);
        QSettings settings(iniPath, QSettings::IniFormat);
        setConfig().readFrom(settings);
        QCOMPARE(getConfig().canvas.seasonalTileset.get(), SeasonalTilesetEnum::Winter);
    }

    {
        QSettings settings(iniPath, QSettings::IniFormat);
        settings.setValue(QStringLiteral("Canvas/canvas.seasonalTileset"), 999);
        settings.sync();

        setConfig().readFrom(settings);
        QCOMPARE(getConfig().canvas.seasonalTileset.get(), SeasonalTilesetEnum::Auto);
    }
}

QTEST_MAIN(TestFilenames)

#include "TestFilenames.moc"
