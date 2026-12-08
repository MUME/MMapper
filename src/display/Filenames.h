#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors
// Author: Nils Schimmelmann <nschimme@gmail.com> (Jahara)

#include "../global/macros.h"
#include "../group/mmapper2character.h"
#include "../map/mmapper2room.h"
#include "RoadIndex.h"

#include <cstdint>

#include <QString>

enum class MumeSeasonEnum : uint8_t; // see clock/mumemoment.h

NODISCARD extern QString getAssetsPath();

// Seasonal tilesets (terrain, road and trail tiles only). MumeSeasonEnum::UNKNOWN means the
// original, non-seasonal tileset. Lookup order for a season:
//   custom/<season> -> assets/<season> -> custom/root -> assets/root -> qrc root
// so root mods replace the original tileset and season mods replace that season.
NODISCARD extern QString resolveResourceFilename(const QString &dir,
                                                 const QString &name,
                                                 MumeSeasonEnum season,
                                                 const QString &customResourcesDir,
                                                 const QString &assetsDir,
                                                 const QString &qrcPrefix = QStringLiteral(":"));
// Directory name of a season under pixmaps/ ("summer" for UNKNOWN).
NODISCARD extern const char *seasonSubdir(MumeSeasonEnum season);
NODISCARD extern bool areSeasonalTilesetsAvailable();
NODISCARD extern QString getSeasonalPixmapFilename(RoomTerrainEnum, MumeSeasonEnum);
NODISCARD extern QString getSeasonalPixmapFilename(TaggedRoad, MumeSeasonEnum);
NODISCARD extern QString getSeasonalPixmapFilename(TaggedTrail, MumeSeasonEnum);

NODISCARD extern QString getResourceFilenameRaw(const QString &dir, const QString &name);
NODISCARD extern QString getPixmapFilenameRaw(const QString &name);
NODISCARD extern QString getPixmapFilename(RoomTerrainEnum);
NODISCARD extern QString getPixmapFilename(RoomLoadFlagEnum);
NODISCARD extern QString getPixmapFilename(RoomMobFlagEnum);
NODISCARD extern QString getPixmapFilename(TaggedRoad);
NODISCARD extern QString getPixmapFilename(TaggedTrail);
NODISCARD extern QString getIconFilename(CharacterPositionEnum);
NODISCARD extern QString getIconFilename(CharacterAffectEnum);
