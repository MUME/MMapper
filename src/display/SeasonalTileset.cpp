// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "SeasonalTileset.h"

#include "../configuration/configuration.h"
#include "../global/utils.h"
#include "../opengl/OpenGL.h"
#include "Filenames.h"

#include <algorithm>
#include <utility>

MumeSeasonEnum SeasonalTileset::resolve(const SeasonalTilesetEnum setting,
                                        const bool seasonalTilesAvailable,
                                        const MumeSeasonEnum clockSeason)
{
    if (!seasonalTilesAvailable) {
        return MumeSeasonEnum::UNKNOWN;
    }
    switch (setting) {
    case SeasonalTilesetEnum::Off:
        return MumeSeasonEnum::UNKNOWN;
    case SeasonalTilesetEnum::Spring:
        return MumeSeasonEnum::SPRING;
    case SeasonalTilesetEnum::Summer:
        return MumeSeasonEnum::SUMMER;
    case SeasonalTilesetEnum::Autumn:
        return MumeSeasonEnum::AUTUMN;
    case SeasonalTilesetEnum::Winter:
        return MumeSeasonEnum::WINTER;
    case SeasonalTilesetEnum::Auto:
        break;
    }
    // Before the MUME clock is known, show summer rather than the original tileset
    // to avoid a needless crossfade once the real season is observed.
    return (clockSeason == MumeSeasonEnum::UNKNOWN) ? MumeSeasonEnum::SUMMER : clockSeason;
}

MumeSeasonEnum SeasonalTileset::resolve(const MumeSeasonEnum clockSeason)
{
    return resolve(getConfig().canvas.seasonalTileset.get(),
                   areSeasonalTilesetsAvailable(),
                   clockSeason);
}

void SeasonalTileset::update(OpenGL &opengl,
                             MapCanvasTextures &textures,
                             const MumeSeasonEnum clockSeason,
                             const float now,
                             const bool wantTrilinear)
{
    if (std::exchange(m_pending, false)) {
        const MumeSeasonEnum season = resolve(clockSeason);
        if (season != m_active) {
            changeSeason(opengl, textures, season, now, wantTrilinear);
        }
    }
    if (m_fading && now - m_fadeStart >= FADE_SECONDS) {
        finishFade(textures);
    }
}

SeasonCrossfade SeasonalTileset::crossfade(const MapCanvasTextures &textures, const float now) const
{
    SeasonCrossfade result;
    if (m_fading && textures.prev_terrain_Array) {
        const float t = std::clamp((now - m_fadeStart) / FADE_SECONDS, 0.f, 1.f);
        result.blend = t * t * (3.f - 2.f * t); // smoothstep
        result.prevTerrain = textures.prev_terrain_Array->getId();
    }
    return result;
}

void SeasonalTileset::finishFade(MapCanvasTextures &textures)
{
    if (auto &prev = textures.prev_terrain_Array; prev && prev->get() && prev->get()->isCreated()) {
        prev->get()->destroy();
    }
    m_fading = false;
}

void SeasonalTileset::changeSeason(OpenGL &opengl,
                                   MapCanvasTextures &textures,
                                   const MumeSeasonEnum season,
                                   const float now,
                                   const bool wantTrilinear)
{
    // A season change during a fade completes that fade first (the display jumps to the
    // previous target) so the swap below never reuses a still-visible array.
    if (m_fading) {
        finishFade(textures);
    }

    // Swap the active and previous arrays but keep each texture id, so existing meshes
    // keep pointing at the "active" array while the old tiles stay available to fade from.
    SharedMMTexture &activeSlot = textures.terrain_Array;
    SharedMMTexture &prevSlot = textures.prev_terrain_Array;
    const MMTextureId activeId = activeSlot->getId();
    const MMTextureId prevId = prevSlot->getId();
    std::swap(activeSlot, prevSlot);
    activeSlot->clearId();
    prevSlot->clearId();
    activeSlot->setId(activeId);
    prevSlot->setId(prevId);
    opengl.setTextureLookup(activeId, activeSlot);
    opengl.setTextureLookup(prevId, prevSlot);
    textures.road_Array = textures.trail_Array = textures.terrain_Array;

    reloadTerrainArray(opengl, textures.terrain_Array, season, wantTrilinear);

    m_active = season;
    m_fading = true;
    m_fadeStart = now;
}
