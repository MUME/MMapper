// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "SeasonalTileset.h"

#include "../configuration/configuration.h"
#include "../global/ConfigConsts-Computed.h"
#include "../global/utils.h"
#include "../opengl/OpenGL.h"
#include "Filenames.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <QBuffer>
#include <QDebug>
#include <QImage>
#include <QImageReader>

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

namespace { // anonymous
// Decodes a streamed PNG, refusing anything whose dimensions would not fit a tile array
// (so a huge or hostile image can't exhaust memory or blow the frame budget). The size is
// read from the header before any pixel data is decoded. Null means "use the original".
NODISCARD QImage decodeTile(const QByteArray &bytes)
{
    if (bytes.isEmpty()) {
        return {};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly)) {
        return {};
    }
    QImageReader reader(&buffer);
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > MAX_ARRAY_TILE_SIZE
        || size.height() > MAX_ARRAY_TILE_SIZE) {
        qWarning() << "Ignoring streamed tile with unsupported dimensions" << size;
        return {};
    }
    return reader.read();
}
} // namespace

bool SeasonalTileset::isStreaming()
{
    return CURRENT_PLATFORM == PlatformEnum::Wasm && getAssetSource() != nullptr;
}

void SeasonalTileset::update(OpenGL &opengl,
                             MapCanvasTextures &textures,
                             const MumeSeasonEnum clockSeason,
                             const float now,
                             const bool wantTrilinear)
{
    if (std::exchange(m_pending, false)) {
        const MumeSeasonEnum season = resolve(clockSeason);
        if (isStreaming() && season != MumeSeasonEnum::UNKNOWN) {
            if (season == m_active) {
                // Back to what is already shown: abandon any load in progress.
                if (isLoading()) {
                    m_loader->cancel();
                    releaseStaging(textures);
                }
            } else if (!isLoading() || m_loadingSeason != season) {
                beginStreaming(opengl, textures, season, now);
            }
        } else {
            // The original tileset is bundled, so it never needs streaming.
            if (isLoading()) {
                m_loader->cancel();
                releaseStaging(textures);
            }
            if (season != m_active) {
                changeSeason(opengl, textures, season, now, wantTrilinear);
            }
        }
    }
    if (isLoading()) {
        pumpStreaming(opengl, textures, now, wantTrilinear);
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

void SeasonalTileset::releaseStaging(MapCanvasTextures &textures)
{
    // Only valid outside a fade: the previous array is the blend source during one.
    if (m_fading) {
        return;
    }
    if (auto &prev = textures.prev_terrain_Array; prev && prev->get() && prev->get()->isCreated()) {
        prev->get()->destroy();
    }
}

void SeasonalTileset::finishFade(MapCanvasTextures &textures)
{
    if (auto &prev = textures.prev_terrain_Array; prev && prev->get() && prev->get()->isCreated()) {
        prev->get()->destroy();
    }
    m_fading = false;
}

void SeasonalTileset::swapArrays(OpenGL &opengl, MapCanvasTextures &textures)
{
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

    swapArrays(opengl, textures);
    reloadTerrainArray(opengl, textures.terrain_Array, season, wantTrilinear);

    m_active = season;
    m_fading = true;
    m_fadeStart = now;
}

void SeasonalTileset::beginStreaming(OpenGL &,
                                     MapCanvasTextures &textures,
                                     const MumeSeasonEnum season,
                                     const float)
{
    // The previous array is the on-screen blend source until a fade ends.
    if (m_fading) {
        finishFade(textures);
    }

    m_tiles = listSeasonalTiles();
    std::vector<QString> paths;
    paths.reserve(m_tiles.size());
    for (const SeasonalTileInfo &tile : m_tiles) {
        paths.push_back(
            QString("pixmaps/%1/%2").arg(QString::fromLatin1(seasonSubdir(season)), tile.name));
    }

    // Seasonal tiles are drawn from the same set as the original tileset, so use its size.
    // Differently sized tiles are resized as they are uploaded.
    const int size = deref(deref(textures.terrain_Array).get()).width();
    prepareTerrainArray(textures.prev_terrain_Array, size, static_cast<int>(paths.size()));

    if (!m_loader) {
        m_loader = std::make_unique<AssetStreamLoader>(
            [](const QString &path, std::function<void(QByteArray)> cb) {
                if (const AssetSource *const src = getAssetSource(); src != nullptr && src->fetch) {
                    src->fetch(path, std::move(cb));
                } else {
                    cb({});
                }
            },
            [](const QString &path) {
                const AssetSource *const src = getAssetSource();
                return src != nullptr && src->isListed && src->isListed(path);
            },
            [this]() {
                if (m_requestRepaint) {
                    m_requestRepaint();
                }
            });
    }
    m_loadingSeason = season;
    m_loader->begin(paths);
}

void SeasonalTileset::pumpStreaming(OpenGL &opengl,
                                    MapCanvasTextures &textures,
                                    const float now,
                                    const bool wantTrilinear)
{
    const SharedMMTexture &staging = textures.prev_terrain_Array;
    const auto start = std::chrono::steady_clock::now();
    while (!m_loader->isDone()) {
        std::vector<AssetStreamLoader::Item> items = m_loader->take(1);
        if (items.empty()) {
            break; // waiting for the network; a fetch completion repaints
        }
        for (AssetStreamLoader::Item &item : items) {
            QImage image = decodeTile(item.bytes);
            item.bytes = QByteArray{}; // release the compressed tile before uploading
            if (image.isNull()) {
                // Not listed, failed, or corrupt: use the original (bundled) tile.
                image = QImage{m_tiles[static_cast<size_t>(item.index)].originalPath};
            }
            if (image.isNull()) {
                image = QImage(1, 1, QImage::Format_RGBA8888);
                image.fill(Qt::transparent);
            }
            uploadTerrainArrayLayer(opengl, staging, item.index, std::move(image));
        }
        if (std::chrono::steady_clock::now() - start >= STREAM_BUDGET) {
            break; // spread the rest over the next frames
        }
    }

    if (!m_loader->isDone()) {
        return;
    }

    // Every layer is in: only now does the new season replace the displayed one.
    const MumeSeasonEnum season = m_loadingSeason;
    m_loader->cancel();
    finishTerrainArray(opengl, staging, wantTrilinear);
    swapArrays(opengl, textures);
    m_active = season;
    m_fading = true;
    m_fadeStart = now;
}
