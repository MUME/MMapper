// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../clock/mumemoment.h"
#include "Filenames.h"

#include <QtCore/QDebug>
#include <QtCore/QFile>

namespace { // anonymous

NODISCARD const char *seasonSubdir(const MumeSeasonEnum season)
{
    switch (season) {
    case MumeSeasonEnum::SPRING:
        return "spring";
    case MumeSeasonEnum::SUMMER:
        return "summer";
    case MumeSeasonEnum::UNKNOWN:
        break;
    case MumeSeasonEnum::AUTUMN:
        return "autumn";
    case MumeSeasonEnum::WINTER:
        return "winter";
    }
    return "summer";
}

NODISCARD QString stripTrailingSlash(QString path)
{
    while (path.size() > 1 && path.endsWith('/')) {
        path.chop(1);
    }
    return path;
}

} // namespace

QString resolveResourceFilename(const QString &dir,
                                const QString &name,
                                const MumeSeasonEnum season,
                                const QString &customResourcesDir,
                                const QString &assetsDir,
                                const QString &qrcPrefix)
{
    const QString relDefault = QString("/%1/%2").arg(dir, name);

    const auto tryRoot = [](const QString &base, const QString &rel) -> QString {
        if (base.isEmpty()) {
            return {};
        }
        const QString path = stripTrailingSlash(base) + rel;
        return QFile::exists(path) ? path : QString{};
    };

    // Seasonal tilesets: season-specific mods and shipped art replace the seasonal
    // tiles; non-seasonal (root) mods only replace the non-seasonal tileset.
    //   custom/<season> -> assets/<season> -> custom/root -> assets/root -> :/root
    // MumeSeasonEnum::UNKNOWN means "no seasonal tileset" and skips the season lookups.
    if (season != MumeSeasonEnum::UNKNOWN) {
        const QString relSeasonal = QString("/%1/%2/%3")
                                        .arg(dir, QString::fromLatin1(seasonSubdir(season)), name);
        if (const QString p = tryRoot(customResourcesDir, relSeasonal); !p.isEmpty()) {
            return p;
        }
        if (const QString p = tryRoot(assetsDir, relSeasonal); !p.isEmpty()) {
            return p;
        }
    }

    if (const QString p = tryRoot(customResourcesDir, relDefault); !p.isEmpty()) {
        return p;
    }
    if (const QString p = tryRoot(assetsDir, relDefault); !p.isEmpty()) {
        return p;
    }

    const QString qrc = stripTrailingSlash(qrcPrefix) + relDefault;
    if (!QFile::exists(qrc)) {
        qWarning() << "WARNING:" << dir << relDefault << "does not exist.";
    }
    return qrc;
}
