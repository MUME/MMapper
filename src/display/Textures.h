#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "../clock/mumemoment.h"
#include "../global/Badge.h"
#include "../global/EnumIndexedArray.h"
#include "../map/mmapper2room.h"
#include "../opengl/OpenGLTypes.h"
#include "RoadIndex.h"

#include <functional>
#include <memory>
#include <vector>

#include <QImage>
#include <QOpenGLTexture>
#include <QString>
#include <QtGui/qopengl.h>

namespace Legacy {
struct TexturesBinder;
}

NODISCARD MMTextureId allocateTextureId();

struct NODISCARD MMTexArrayPosition final
{
    MMTextureId array = INVALID_MM_TEXTURE_ID;
    int position = 0;
};

// currently forward declared in OpenGLTypes.h
// so it can define SharedMMTexture
class NODISCARD MMTexture final : public std::enable_shared_from_this<MMTexture>
{
private:
    QOpenGLTexture m_qt_texture;
    MMTextureId m_id = INVALID_MM_TEXTURE_ID;
    std::optional<MMTexArrayPosition> m_arrayPos;
    bool m_forbidUpdates = false;
    QString m_name;
    int m_sourceWidth = 0;
    int m_sourceHeight = 0;

    // Decoded-image-only texture: owns no GL storage; used to measure and upload array layers.
    struct NODISCARD ArraySourceTag final
    {};

    struct NODISCARD SourceData final
    {
        std::vector<QImage> m_images;

        SourceData() = default;
        explicit SourceData(std::vector<QImage> images)
            : m_images{std::move(images)}
        {}
    };
    std::unique_ptr<SourceData> m_sourceData;

public:
    NODISCARD static std::shared_ptr<MMTexture> alloc(const QString &name)
    {
        return std::make_shared<MMTexture>(Badge<MMTexture>{}, name);
    }
    NODISCARD static std::shared_ptr<MMTexture> allocArraySource(const QString &name,
                                                                 const QString &fallbackName)
    {
        return std::make_shared<MMTexture>(Badge<MMTexture>{}, ArraySourceTag{}, name, fallbackName);
    }
    NODISCARD static std::shared_ptr<MMTexture> alloc(std::vector<QImage> images,
                                                      bool forbidUpdates = false)
    {
        return std::make_shared<MMTexture>(Badge<MMTexture>{}, std::move(images), forbidUpdates);
    }
    NODISCARD static std::shared_ptr<MMTexture> alloc(
        const QOpenGLTexture::Target target,
        const std::function<void(QOpenGLTexture &)> &init,
        const bool forbidUpdates)
    {
        return std::make_shared<MMTexture>(Badge<MMTexture>{}, target, init, forbidUpdates);
    }

public:
    MMTexture() = delete;
    MMTexture(Badge<MMTexture>, const QString &name);
    MMTexture(Badge<MMTexture>, ArraySourceTag, const QString &name, const QString &fallbackName);
    MMTexture(Badge<MMTexture>, std::vector<QImage> images, bool forbidUpdates = false);
    MMTexture(Badge<MMTexture>,
              const QOpenGLTexture::Target target,
              const std::function<void(QOpenGLTexture &)> &init,
              const bool forbidUpdates)
        : m_qt_texture{target}
        , m_forbidUpdates{forbidUpdates}
        , m_sourceData{std::make_unique<SourceData>()}
    {
        init(m_qt_texture);
    }
    DELETE_CTORS_AND_ASSIGN_OPS(MMTexture);

public:
    NODISCARD const QString &getName() const { return m_name; }
    // Array sources have no GL storage and report their decoded size; everything else
    // reports the GL texture's size (as before).
    NODISCARD int width() const
    {
        return (m_sourceWidth > 0) ? m_sourceWidth : m_qt_texture.width();
    }
    NODISCARD int height() const
    {
        return (m_sourceHeight > 0) ? m_sourceHeight : m_qt_texture.height();
    }
    NODISCARD const std::vector<QImage> &getImages() const
    {
        if (!m_sourceData) {
            throw std::logic_error("source data has been cleared");
        }
        return m_sourceData->m_images;
    }
    void clearSourceData() { m_sourceData.reset(); }

    NODISCARD QOpenGLTexture *get() { return &m_qt_texture; }
    NODISCARD const QOpenGLTexture *get() const { return &m_qt_texture; }
    NODISCARD QOpenGLTexture *operator->() { return &m_qt_texture; }

    void bind(Badge<Legacy::TexturesBinder>, const GLuint unit) { m_qt_texture.bind(unit); }
    void release(Badge<Legacy::TexturesBinder>, const GLuint unit) { m_qt_texture.release(unit); }

    NODISCARD QOpenGLTexture::Target target() const { return m_qt_texture.target(); }
    NODISCARD bool canBeUpdated() const { return !m_forbidUpdates; }

    NODISCARD bool hasArrayPosition() const { return m_arrayPos.has_value(); }
    NODISCARD MMTexArrayPosition getArrayPosition() const
    {
        if (hasArrayPosition()) {
            return deref(m_arrayPos);
        }

        return MMTexArrayPosition{getId(), 0};
    }
    void setArrayPosition(const MMTexArrayPosition &pos) { m_arrayPos = pos; }

    NODISCARD SharedMMTexture getShared() { return shared_from_this(); }
    NODISCARD MMTexture *getRaw() { return this; }

    NODISCARD MMTextureId getId() const
    {
        assert(m_id != INVALID_MM_TEXTURE_ID);
        return m_id;
    }

    // only called by MapCanvas::initTextures() and GLFont::init();
    // don't forget to call OpenGL::setTextureLookup(), too.
    void setId(const MMTextureId id)
    {
        assert(m_id == INVALID_MM_TEXTURE_ID);
        m_id = id;
    }

    void clearId()
    {
        assert(m_id != INVALID_MM_TEXTURE_ID);
        m_id = INVALID_MM_TEXTURE_ID;
    }
};

template<typename E>
using texture_array = EnumIndexedArray<SharedMMTexture, E>;

template<RoadTagEnum Tag>
struct NODISCARD road_texture_array : private texture_array<RoadIndexMaskEnum>
{
    using base = texture_array<RoadIndexMaskEnum>;
    using base::index_type;
    using base::SIZE;
    using base::value_type;
    decltype(auto) operator[](TaggedRoadIndex<Tag> x) { return base::operator[](x.index); }
    using base::operator[];
    using base::begin;
    using base::end;
    using base::for_each;
    using base::size;
};

using TextureArrayNESW = EnumIndexedArray<SharedMMTexture, ExitDirEnum, NUM_EXITS_NESW>;
using TextureArrayNESWUD = EnumIndexedArray<SharedMMTexture, ExitDirEnum, NUM_EXITS_NESWUD>;

// X(_Type, _Name)
#define XFOREACH_MAPCANVAS_TEXTURES(X) \
    X(texture_array<RoomTerrainEnum>, terrain) \
    X(road_texture_array<RoadTagEnum::ROAD>, road) \
    X(road_texture_array<RoadTagEnum::TRAIL>, trail) \
    X(texture_array<RoomMobFlagEnum>, mob) \
    X(texture_array<RoomLoadFlagEnum>, load) \
    X(TextureArrayNESW, wall) \
    X(TextureArrayNESW, dotted_wall) \
    X(TextureArrayNESWUD, stream_in) \
    X(TextureArrayNESWUD, stream_out) \
    X(TextureArrayNESWUD, door) \
    X(SharedMMTexture, char_arrows) \
    X(SharedMMTexture, char_room_sel) \
    X(SharedMMTexture, exit_climb_down) \
    X(SharedMMTexture, exit_climb_up) \
    X(SharedMMTexture, exit_down) \
    X(SharedMMTexture, exit_up) \
    X(SharedMMTexture, no_ride) \
    X(SharedMMTexture, room_sel) \
    X(SharedMMTexture, room_sel_distant) \
    X(SharedMMTexture, room_sel_move_bad) \
    X(SharedMMTexture, room_sel_move_good) \
    X(SharedMMTexture, room_highlight) \
    X(SharedMMTexture, white_pixel) \
    X(SharedMMTexture, noise)

struct NODISCARD MapCanvasTextures final
{
#define X_DECL(_Type, _Name) _Type _Name;
    XFOREACH_MAPCANVAS_TEXTURES(X_DECL)
#undef X_DECL
#define X_DECL(_Type, _Name) SharedMMTexture _Name##_Array;
    XFOREACH_MAPCANVAS_TEXTURES(X_DECL)
#undef X_DECL

    // Previous seasonal terrain array, kept only while crossfading to a new season.
    SharedMMTexture prev_terrain_Array;

private:
    template<typename Callback>
    static void apply_callback(SharedMMTexture &tex, Callback &&callback)
    {
        callback(tex);
    }

    template<typename T, typename Callback>
    static void apply_callback(T &x, Callback &&callback)
    {
        x.for_each(callback);
    }

public:
    template<typename Callback>
    void for_each(Callback &&callback)
    {
#define X_EACH(_Type, _Name) apply_callback(_Name, callback);
        XFOREACH_MAPCANVAS_TEXTURES(X_EACH)
#undef X_EACH
    }
    template<typename Callback>
    void for_each_array(Callback &&callback)
    {
        static_assert(std::is_invocable_v<Callback, std::string_view, SharedMMTexture &>
                      or std::is_invocable_v<Callback, std::string_view, const SharedMMTexture &>);
#define X_EACH(_Type, _Name) callback(std::string_view{#_Name "_Array"}, _Name##_Array);
        XFOREACH_MAPCANVAS_TEXTURES(X_EACH)
#undef X_EACH
    }

    void destroyAll();
};

class OpenGL;

// Replaces the contents of the terrain+road+trail array with the tiles for `season`.
// Tiles that cannot be decoded fall back to the original tileset; tiles with unexpected
// dimensions (e.g. from mods) are resized to the array's tile size.
void reloadTerrainArray(OpenGL &opengl,
                        const SharedMMTexture &target,
                        MumeSeasonEnum season,
                        bool wantTrilinear);

// Incremental variant of reloadTerrainArray for streaming a season in over many frames
// (WASM). Allocate the target once, upload layers as they arrive, then finish.
// Largest tile edge accepted for texture arrays (stays well within GL_MAX_TEXTURE_SIZE).
inline constexpr const int MAX_ARRAY_TILE_SIZE = 1024;

struct NODISCARD SeasonalTileInfo final
{
    QString name;         // e.g. "terrain-forest.png"
    QString originalPath; // the non-seasonal tile; fallback when the seasonal one is unavailable
};
// One entry per array layer, in layer order (terrain, then roads, then trails).
NODISCARD std::vector<SeasonalTileInfo> listSeasonalTiles();
// Creates GL storage for a size x size, numLayers array unless it already matches.
void prepareTerrainArray(const SharedMMTexture &target, int size, int numLayers);
// Uploads one decoded tile (resized if its dimensions differ from the array's).
void uploadTerrainArrayLayer(OpenGL &opengl, const SharedMMTexture &target, int layer, QImage image);
// Generates mipmaps and applies the filtering mode once every layer has been uploaded.
void finishTerrainArray(OpenGL &opengl, const SharedMMTexture &target, bool wantTrilinear);

namespace mctp {

namespace detail {
// converts from EnumIndexedArray<SharedMMTexture, ...> to EnumIndexedArray<MMTexArrayPosition, ...>
template<typename T>
    requires(std::is_same_v<typename T::value_type, SharedMMTexture>)
auto typeHack(const T &) -> EnumIndexedArray<MMTexArrayPosition, typename T::index_type, T::SIZE>;

template<typename T>
struct NODISCARD Proxy
{
    using type = decltype(typeHack(std::declval<T>()));
};

template<>
struct NODISCARD Proxy<SharedMMTexture>
{
    using type = MMTexArrayPosition;
};

template<typename T>
using proxy_t = typename Proxy<T>::type;
} // namespace detail

struct NODISCARD MapCanvasTexturesProxy final
{
#define X_DECL_PROXY(_Type, _Name) mctp::detail::proxy_t<_Type> _Name;
    XFOREACH_MAPCANVAS_TEXTURES(X_DECL_PROXY)
#undef X_DECL_PROXY
};

NODISCARD extern MapCanvasTexturesProxy getProxy(const MapCanvasTextures &mct);

} // namespace mctp
