#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../clock/mumemoment.h"
#include "../global/ConfigEnums.h"
#include "../global/macros.h"
#include "../opengl/OpenGLTypes.h"
#include "Textures.h"

class OpenGL;

// Blend of the previous and current terrain+road+trail arrays, applied in the room shader.
struct NODISCARD SeasonCrossfade final
{
    MMTextureId prevTerrain = INVALID_MM_TEXTURE_ID;
    float blend = 1.0f;

    NODISCARD GLRenderState apply(const GLRenderState &state) const
    {
        return (prevTerrain != INVALID_MM_TEXTURE_ID && blend < 1.0f)
                   ? state.withTextureBlend(prevTerrain, blend)
                   : state;
    }
};

// Owns everything about the seasonal tileset that MapCanvas needs to know: which season is
// shown, when to reload the tiles, and the crossfade between two seasons.
// All members except resolve() must be used with the GL context current.
class NODISCARD SeasonalTileset final
{
public:
    static constexpr const float FADE_SECONDS = 2.0f;

private:
    MumeSeasonEnum m_active = MumeSeasonEnum::UNKNOWN;
    bool m_pending = false;
    bool m_fading = false;
    float m_fadeStart = 0.f;

public:
    // The season to display (UNKNOWN = original tileset) given the user's setting, whether
    // seasonal tiles are installed, and the season reported by the MUME clock.
    NODISCARD static MumeSeasonEnum resolve(SeasonalTilesetEnum setting,
                                            bool seasonalTilesAvailable,
                                            MumeSeasonEnum clockSeason);
    // Same, reading the setting and tile availability from the configuration.
    NODISCARD static MumeSeasonEnum resolve(MumeSeasonEnum clockSeason);

    NODISCARD MumeSeasonEnum active() const { return m_active; }
    NODISCARD bool isFading() const { return m_fading; }

    // Before the textures are first loaded.
    void init(const MumeSeasonEnum clockSeason) { m_active = resolve(clockSeason); }
    // The setting or the clock season changed; applied by the next update().
    void requestUpdate() { m_pending = true; }
    // Reloads the tiles if the season changed and finishes expired fades.
    void update(OpenGL &opengl,
                MapCanvasTextures &textures,
                MumeSeasonEnum clockSeason,
                float now,
                bool wantTrilinear);
    NODISCARD SeasonCrossfade crossfade(const MapCanvasTextures &textures, float now) const;
    void finishFade(MapCanvasTextures &textures);

private:
    void changeSeason(OpenGL &opengl,
                      MapCanvasTextures &textures,
                      MumeSeasonEnum season,
                      float now,
                      bool wantTrilinear);
};
