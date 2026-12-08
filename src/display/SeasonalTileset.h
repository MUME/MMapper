#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../clock/mumemoment.h"
#include "../global/ConfigEnums.h"
#include "../global/macros.h"
#include "../opengl/OpenGLTypes.h"
#include "AssetStreamLoader.h"
#include "Textures.h"

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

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

    // WASM: tiles are streamed over HTTP into the idle previous array across many frames,
    // then swapped in. m_active only changes once every layer is uploaded, so the current
    // season keeps showing (and no frame does more than a small time budget of work).
    std::unique_ptr<AssetStreamLoader> m_loader;
    MumeSeasonEnum m_loadingSeason = MumeSeasonEnum::UNKNOWN;
    std::vector<SeasonalTileInfo> m_tiles;
    std::function<void()> m_requestRepaint;

public:
    NODISCARD static bool isStreaming();

    // Time budget for decoding+uploading streamed tiles in one frame.
    static constexpr const std::chrono::milliseconds STREAM_BUDGET{4};

    // Called when streamed data arrives so the canvas paints (and uploads) another frame.
    void setRepaintCallback(std::function<void()> fn) { m_requestRepaint = std::move(fn); }
    // True while a season is being streamed in; the canvas keeps animating until it is done.
    NODISCARD bool isLoading() const { return m_loader && m_loader->isActive(); }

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
    void init(const MumeSeasonEnum clockSeason)
    {
        cancelLoad();
        if (isStreaming()) {
            // Only the bundled original tiles are loaded synchronously; the season (if any)
            // is streamed in by the next update().
            m_active = MumeSeasonEnum::UNKNOWN;
            m_pending = true;
        } else {
            m_active = resolve(clockSeason);
        }
    }
    // Abandons a streaming load (e.g. before the GL textures are destroyed).
    void cancelLoad()
    {
        if (m_loader) {
            m_loader->cancel();
        }
    }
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
    void beginStreaming(OpenGL &opengl,
                        MapCanvasTextures &textures,
                        MumeSeasonEnum season,
                        float now);
    void pumpStreaming(OpenGL &opengl, MapCanvasTextures &textures, float now, bool wantTrilinear);
    void releaseStaging(MapCanvasTextures &textures);
    void swapArrays(OpenGL &opengl, MapCanvasTextures &textures);
    void changeSeason(OpenGL &opengl,
                      MapCanvasTextures &textures,
                      MumeSeasonEnum season,
                      float now,
                      bool wantTrilinear);
};
