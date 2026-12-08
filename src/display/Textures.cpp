// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2019 The MMapper Authors

#include "Textures.h"

#include "../configuration/configuration.h"
#include "../global/TextUtils.h"
#include "../global/thread_utils.h"
#include "../global/utils.h"
#include "../opengl/OpenGLTypes.h"
#include "../opengl/Weather.h"
#include "Filenames.h"
#include "RoadIndex.h"
#include "mapcanvas.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtx/compatibility.hpp>

#include <QFileInfo>

MMTextureId allocateTextureId()
{
    ABORT_IF_NOT_ON_MAIN_THREAD();
    static MMTextureId next{0};
    return next++;
}

namespace { // anonymous

struct NODISCARD Measurements final
{
    int max_input_w = 0;
    int max_input_h = 0;
    int total_layers = 0;
    int max_manual_mip_levels = 0;
    bool has_file = false;
    bool has_image = false;
    std::map<int, int> counts;

    void add(const std::string_view groupName, const SharedMMTexture &pTex)
    {
        const MMTexture &tex = deref(pTex);

        const int w = tex.width();
        const int h = tex.height();
        const int s = std::max(w, h);

        max_input_w = std::max(max_input_w, w);
        max_input_h = std::max(max_input_h, h);
        total_layers += 1;

        const bool useImages = tex.getName().isEmpty();
        if (useImages) {
            has_image = true;
            const int numImages = static_cast<int>(pTex->getImages().size());
            max_manual_mip_levels = std::max(max_manual_mip_levels, numImages);
        } else {
            has_file = true;
        }

        const int nearest = static_cast<int>(utils::nearestPowerOfTwo(static_cast<uint32_t>(s)));
        counts[nearest]++;

        const std::string name = mmqt::toStdStringUtf8(tex.getName());
        if (w != h) {
            MMLOG_WARNING() << "[Textures] Warning in group '" << groupName << "': Image '" << name
                            << "' is not square (" << w << "x" << h << ").";
            if (useImages) {
                throw std::runtime_error("image must be square");
            }
        }
        if (!utils::isPowerOfTwo(static_cast<uint32_t>(w))
            || !utils::isPowerOfTwo(static_cast<uint32_t>(h))) {
            MMLOG_WARNING() << "[Textures] Warning in group '" << groupName << "': Image '" << name
                            << "' is not a power of two (" << w << "x" << h << ").";
            if (useImages) {
                throw std::runtime_error("image size must be a power of two");
            }
        }
    }

    NODISCARD int getWinner() const
    {
        int winner = 0;
        int maxCount = 0;
        for (auto const &[size, count] : counts) {
            if (count > maxCount || (count == maxCount && size > winner)) {
                winner = size;
                maxCount = count;
            }
        }
        // Mods may supply oversized tiles; stay well within GL_MAX_TEXTURE_SIZE (>= 1024).
        if (winner > MAX_ARRAY_TILE_SIZE) {
            MMLOG_WARNING() << "[initTextures] Clamping texture array size from " << winner
                            << " to " << MAX_ARRAY_TILE_SIZE;
            return MAX_ARRAY_TILE_SIZE;
        }
        return winner;
    }

    void validate(const std::string_view groupName) const
    {
        if (total_layers == 0) {
            throw std::runtime_error("Empty texture group: " + std::string(groupName));
        }
        if (has_file && has_image) {
            throw std::runtime_error("Mixed file and image textures in group: "
                                     + std::string(groupName));
        }
    }

    void log(const std::string_view groupName, const int winner) const
    {
        auto &&os = MMLOG();
        os << "[initTextures] Picking " << winner << "x" << winner << " for array group '"
           << groupName << "' (distribution: ";
        bool first = true;
        for (auto const &[size, count] : counts) {
            if (!first) {
                os << ", ";
            }
            os << size << "x" << size << ":" << count;
            first = false;
        }
        os << ")\n";
    }
};
} // namespace

MMTexture::MMTexture(Badge<MMTexture>,
                     ArraySourceTag,
                     const QString &name,
                     const QString &fallbackName)
    : m_qt_texture{QOpenGLTexture::Target2D}
    , m_name{name}
    , m_sourceData{std::make_unique<SourceData>()}
{
    QImage image{name};
    if (image.isNull() && !fallbackName.isEmpty()) {
        qWarning() << "failed to load" << name << "; falling back to" << fallbackName;
        m_name = fallbackName;
        image = QImage{fallbackName};
    }
    QImage converted;
    if (!image.isNull()) {
        converted = image.mirrored().convertToFormat(QImage::Format_RGBA8888);
    } else {
        qWarning() << "failed to load array source:" << m_name;
        converted = QImage(1, 1, QImage::Format_RGBA8888);
        converted.fill(Qt::transparent);
    }
    m_sourceWidth = converted.width();
    m_sourceHeight = converted.height();
    m_sourceData->m_images.emplace_back(std::move(converted));
}

MMTexture::MMTexture(Badge<MMTexture>, const QString &name)
    : m_qt_texture{QOpenGLTexture::Target2D}
    , m_name{name}
    , m_sourceData{std::make_unique<SourceData>()}
{
    auto &tex = m_qt_texture;
    QImage image{name};
    if (!image.isNull()) {
        const QImage converted = image.mirrored().convertToFormat(QImage::Format_RGBA8888);
        tex.setFormat(QOpenGLTexture::TextureFormat::RGBA8_UNorm);
        tex.setSize(converted.width(), converted.height());
        tex.setMipLevels(tex.maximumMipLevels());
        tex.allocateStorage();
        tex.setData(0,
                    QOpenGLTexture::PixelFormat::RGBA,
                    QOpenGLTexture::PixelType::UInt8,
                    converted.constBits());
        tex.generateMipMaps();
    }
    tex.setWrapMode(QOpenGLTexture::WrapMode::MirroredRepeat);
    tex.setMinMagFilters(QOpenGLTexture::Filter::LinearMipMapLinear, QOpenGLTexture::Filter::Linear);
}

MMTexture::MMTexture(Badge<MMTexture>, std::vector<QImage> images, bool forbidUpdates)
    : m_qt_texture{QOpenGLTexture::Target2D}
    , m_id{INVALID_MM_TEXTURE_ID}
    , m_forbidUpdates{forbidUpdates}
    , m_sourceData{std::make_unique<SourceData>(std::move(images))}
{
    if (m_sourceData->m_images.empty()) {
        throw std::logic_error("cannot construct MMTexture from empty vector of images");
    }

    const auto &front = m_sourceData->m_images.front();
    size_t level = 0;
    for (const auto &im : m_sourceData->m_images) {
        assert(im.width() == im.height());
        assert(im.width() == (front.width() >> level));
        assert(im.height() == (front.height() >> level));
        ++level;
    }

    auto &tex = m_qt_texture;
    tex.setFormat(QOpenGLTexture::TextureFormat::RGBA8_UNorm);
    const int numLevels = static_cast<int>(level);
    tex.setMipLevels(numLevels);
    tex.setMipMaxLevel(numLevels - 1);
    tex.setAutoMipMapGenerationEnabled(false);
    tex.setWrapMode(QOpenGLTexture::WrapMode::MirroredRepeat);
    tex.setMinMagFilters(QOpenGLTexture::Filter::NearestMipMapNearest,
                         QOpenGLTexture::Filter::Nearest);
    tex.setSize(front.width(), front.height());
    tex.allocateStorage();

    for (int i = 0; i < numLevels; ++i) {
        const QImage img = m_sourceData->m_images[static_cast<size_t>(i)].convertToFormat(
            QImage::Format_RGBA8888);
        tex.setData(i,
                    QOpenGLTexture::PixelFormat::RGBA,
                    QOpenGLTexture::PixelType::UInt8,
                    img.constBits());
    }
}

void MapCanvasTextures::destroyAll()
{
    for_each([](SharedMMTexture &tex) -> void { tex.reset(); });

    // volatile to avoid warning about unused capture.
    static volatile bool verbose_logging = false;

    auto &&os = MMLOG_DEBUG();
    os << "Restting textures...\n";
    const auto reset_one_array = [&os](const std::string_view name, SharedMMTexture &tex) {
        if (verbose_logging) {
            const QOpenGLTexture &qtex = deref(deref(tex).get());
            const auto layers = qtex.layers();
            os << "... " << name;
            os << " w/ " << layers << " layer" << ((layers == 1) ? "" : "s");
            os << " at " << qtex.width() << "x" << qtex.height();
            os << "\n";
        }
        tex.reset();
    };
    for_each_array(reset_one_array);
    prev_terrain_Array.reset();
}

NODISCARD static SharedMMTexture loadTexture(const QString &name)
{
    auto mmtex = MMTexture::alloc(name);
    auto *texture = mmtex->get();
    if (!texture->isCreated()) {
        qWarning() << "failed to create: " << name;
        texture->setSize(1);
        texture->create();

        if (!texture->isCreated()) {
            throw std::runtime_error(mmqt::toStdStringUtf8("failed to create: " + name));
        }
    }

    texture->setWrapMode(QOpenGLTexture::WrapMode::MirroredRepeat);
    return mmtex;
}

template<typename E>
static void loadPixmapArray(texture_array<E> &textures)
{
    const auto N = textures.size();
    for (size_t i = 0u; i < N; ++i) {
        const auto x = static_cast<E>(i);
        textures[x] = loadTexture(getPixmapFilename(x));
    }
}

template<RoadTagEnum Tag>
static void loadPixmapArray(road_texture_array<Tag> &textures)
{
    const auto N = textures.size();
    for (size_t i = 0u; i < N; ++i) {
        const auto x = TaggedRoadIndex<Tag>{static_cast<RoadIndexMaskEnum>(i)};
        textures[x] = loadTexture(getPixmapFilename(x));
    }
}

// Terrain, road and trail tiles are the only seasonal textures.
// Calls fn(path, originalPath) in array layer order: terrain, then roads, then trails, each in
// index order. This must match combine(terrain, road, trail) in initTextures().
template<typename Fn>
static void forEachSeasonalTile(const MumeSeasonEnum season, Fn &&fn)
{
    for (size_t i = 0; i < texture_array<RoomTerrainEnum>::SIZE; ++i) {
        fn(getSeasonalPixmapFilename(static_cast<RoomTerrainEnum>(i), season),
           getSeasonalPixmapFilename(static_cast<RoomTerrainEnum>(i), MumeSeasonEnum::UNKNOWN));
    }
    for (size_t i = 0; i < NUM_ROAD_INDICES; ++i) {
        const auto index = static_cast<RoadIndexMaskEnum>(i);
        fn(getSeasonalPixmapFilename(TaggedRoadIndex<RoadTagEnum::ROAD>{index}, season),
           getSeasonalPixmapFilename(TaggedRoadIndex<RoadTagEnum::ROAD>{index},
                                     MumeSeasonEnum::UNKNOWN));
    }
    for (size_t i = 0; i < NUM_ROAD_INDICES; ++i) {
        const auto index = static_cast<RoadIndexMaskEnum>(i);
        fn(getSeasonalPixmapFilename(TaggedRoadIndex<RoadTagEnum::TRAIL>{index}, season),
           getSeasonalPixmapFilename(TaggedRoadIndex<RoadTagEnum::TRAIL>{index},
                                     MumeSeasonEnum::UNKNOWN));
    }
}

static void loadSeasonalPixmapArrays(MapCanvasTextures &textures, const MumeSeasonEnum season)
{
    for (size_t i = 0; i < texture_array<RoomTerrainEnum>::SIZE; ++i) {
        const auto x = static_cast<RoomTerrainEnum>(i);
        textures.terrain[x] = loadTexture(getSeasonalPixmapFilename(x, season));
    }
    for (size_t i = 0; i < NUM_ROAD_INDICES; ++i) {
        const auto index = static_cast<RoadIndexMaskEnum>(i);
        const TaggedRoadIndex<RoadTagEnum::ROAD> road{index};
        textures.road[road] = loadTexture(getSeasonalPixmapFilename(road, season));
        const TaggedRoadIndex<RoadTagEnum::TRAIL> trail{index};
        textures.trail[trail] = loadTexture(getSeasonalPixmapFilename(trail, season));
    }
}

// Technically only the "minifying" filter can be trilinear.
//
// GL_NEAREST = 1 sample from level 0 (no mipmapping).
// GL_LINEAR = 4 samples from level 0 (no mipmapping).
//
// GL_NEAREST_MIPMAP_NEAREST = 1 sample (nearest mip).
// GL_NEAREST_MIPMAP_LINEAR = 2 samples (samples 2 nearest mips).
//
// GL_LINEAR_MIPMAP_NEAREST = 4 samples (nearest mip).
// GL_LINEAR_MIPMAP_LINEAR = 8 samples (trilinear).
//
static void setTrilinear(const SharedMMTexture &mmtex, const bool trilinear)
{
    if (mmtex == nullptr || !mmtex->canBeUpdated()) {
        return;
    }

    if (QOpenGLTexture *const qtex = mmtex->get()) {
        if (!qtex->isCreated() || !qtex->isStorageAllocated()) {
            return; // e.g. the idle previous-season array
        }
        qtex->setMinMagFilters(
            /* "minifying" filter */
            trilinear ? QOpenGLTexture::LinearMipMapLinear /* 8 samples */
                      : QOpenGLTexture::NearestMipMapLinear /* 2 samples (default) */,
            /* magnifying filter */
            QOpenGLTexture::Linear /* 4 samples (default) */);
    }
}

NODISCARD static std::vector<QImage> createDottedWallImages(const ExitDirEnum dir)
{
    static constexpr uint32_t MAX_BITS = 7;
    // MAYBE_UNUSED static constexpr int SIZE = 1 << MAX_BITS;

    const QColor OPAQUE_WHITE = Qt::white;
    const QColor TRANSPARENT_BLACK = QColor::fromRgbF(0.0, 0.0, 0.0, 0.0);
    std::vector<QImage> images;
    images.reserve(MAX_BITS + 1);

    for (auto i = 0u; i <= MAX_BITS; ++i) {
        const int size = 1 << (MAX_BITS - i);
        QImage &image = images.emplace_back(size, size, QImage::Format::Format_RGBA8888);
        image.fill(TRANSPARENT_BLACK);

        if (size >= 16) {
            // 64 and 128:
            // ##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..
            // ##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..
            // ##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..
            // ##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..##..
            // 32:
            // ##..##..##..##..##..##..##..##..
            // ##..##..##..##..##..##..##..##..
            // 16:
            // ##..##..##..##..

            const int width = std::invoke([i]() -> int {
                switch (MAX_BITS - i) {
                case 4:
                    return 1;
                case 5:
                    return 2;
                case 6:
                case 7:
                    return 4;
                default:
                    assert(false);
                    return 4;
                }
            });

            assert(isClamped(width, 1, 4));

            for (int y = 0; y < width; ++y) {
                for (int x = 0; x < size; x += 4) {
                    image.setPixelColor(x + 0, y, OPAQUE_WHITE);
                    image.setPixelColor(x + 1, y, OPAQUE_WHITE);
                }
            }
        } else if (size == 8) {
            // #...#...
            image.setPixelColor(1, 0, OPAQUE_WHITE);
            image.setPixelColor(5, 0, OPAQUE_WHITE);
        } else if (size == 4) {
            // -.-.
            image.setPixelColor(0, 0, QColor::fromRgbF(1.0, 1.0, 1.0, 0.5));
            image.setPixelColor(2, 0, QColor::fromRgbF(1.0, 1.0, 1.0, 0.5));
        } else if (size == 2) {
            // ..
            image.setPixelColor(0, 0, QColor::fromRgbF(1.0, 1.0, 1.0, 0.25));
            image.setPixelColor(1, 0, QColor::fromRgbF(1.0, 1.0, 1.0, 0.25));
        }

        if (dir == ExitDirEnum::EAST || dir == ExitDirEnum::WEST) {
            const auto halfSize = static_cast<double>(size) * 0.5;
            QTransform matrix;
            matrix.translate(halfSize, halfSize);
            matrix.rotate(90);
            matrix.translate(-halfSize, -halfSize);
            image = std::move(image).transformed(matrix, Qt::FastTransformation);
        }

        if (dir == ExitDirEnum::NORTH || dir == ExitDirEnum::WEST) {
            image = std::move(image).mirrored(true, true);
        }
    }
    return images;
}

NODISCARD static QImage createTileableValueNoiseImage(const int size)
{
    QImage img(size, size, QImage::Format_RGBA8888);

    // Constants 127.1/311.7 provide high-frequency distribution to prevent Moire patterns
    static auto hash = [](const float x, const float y) -> float {
        const float dot = x * 127.1f + y * 311.7f;
        const float fract = std::sin(dot) * 43758.5453123f;
        return fract - std::floor(fract);
    };

    // https://en.wikipedia.org/wiki/Smoothstep#Variations
    // Perlin's quintic curve ($6t^5-15t^4+10t^3$) ensures smooth C2 continuity at grid boundaries
    static auto smootherstep = [](const float t) -> float {
        return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
    };

    // Double modulo ensures positive wrapping for seamless tiling
    auto get_wrapped_hash = [size](const int i, const int j) -> float {
        const auto wi = static_cast<float>((i % size + size) % size);
        const auto wj = static_cast<float>((j % size + size) % size);
        return hash(wi, wj);
    };

    for (int y = 0; y < size; ++y) {
        // scanLine avoids QImage's internal per-pixel coordinate-to-pointer overhead
        uchar *line = img.scanLine(y);

        for (int x = 0; x < size; ++x) {
            const auto xx = static_cast<float>(x);
            const auto yy = static_cast<float>(y);

            const float ix = std::floor(xx);
            const float iy = std::floor(yy);
            const float fx = xx - ix;
            const float fy = yy - iy;

            const float sx = smootherstep(fx);
            const float sy = smootherstep(fy);

            const int iix = static_cast<int>(ix);
            const int iiy = static_cast<int>(iy);

            // Fetch corners for bilinear interpolation
            const float a = get_wrapped_hash(iix, iiy);
            const float b = get_wrapped_hash(iix + 1, iiy);
            const float c = get_wrapped_hash(iix, iiy + 1);
            const float d = get_wrapped_hash(iix + 1, iiy + 1);

            const float v = glm::lerp(glm::lerp(a, b, sx), glm::lerp(c, d, sx), sy);

            // Casting to uchar provides implicit floor and branchless clamping
            const auto val = static_cast<uchar>(std::clamp(v * 255.0f, 0.0f, 255.0f));

            // Direct pointer offset for RGBA8888 interleaved memory
            const int offset = x * 4;
            line[offset] = val;     // R
            line[offset + 1] = val; // G
            line[offset + 2] = val; // B
            line[offset + 3] = 255; // A
        }
    }

    return img;
}

template<typename Type>
static void appendAll(std::vector<SharedMMTexture> &v, Type &&thing)
{
    if constexpr (std::is_same_v<std::decay_t<Type>, SharedMMTexture>) {
        v.emplace_back(std::forward<Type>(thing));
    } else {
        for (const SharedMMTexture &t : thing) {
            v.emplace_back(t);
        }
    }
}

template<typename... Types>
NODISCARD static std::vector<SharedMMTexture> combine(Types &&...things)
{
    std::vector<SharedMMTexture> tmp;
    (appendAll(tmp, things), ...);
    return tmp;
}

void MapCanvas::initTextures()
{
    MapCanvasTextures &textures = this->m_textures;
    auto &opengl = this->getOpenGL();

    // terrain, road and trail (64 or 128) are seasonal
    loadSeasonalPixmapArrays(textures, m_seasonal.active());
    loadPixmapArray(textures.mob);  // 128
    loadPixmapArray(textures.load); // 128

    for (const ExitDirEnum dir : ALL_EXITS_NESW) {
        textures.dotted_wall[dir] = MMTexture::alloc(createDottedWallImages(dir));
        textures.wall[dir] = loadTexture(
            getPixmapFilenameRaw(QString::asprintf("wall-%s.png", lowercaseDirection(dir))));
    }
    for (const ExitDirEnum dir : ALL_EXITS_NESWUD) {
        // doors are 256
        textures.door[dir] = loadTexture(
            getPixmapFilenameRaw(QString::asprintf("door-%s.png", lowercaseDirection(dir))));
        // streams are 128
        textures.stream_in[dir] = loadTexture(
            getPixmapFilenameRaw(QString::asprintf("stream-in-%s.png", lowercaseDirection(dir))));
        textures.stream_out[dir] = loadTexture(
            getPixmapFilenameRaw(QString::asprintf("stream-out-%s.png", lowercaseDirection(dir))));
    }
    {
        // 1x1
        QImage whitePixel(1, 1, QImage::Format_RGBA8888);
        whitePixel.fill(Qt::white);
        textures.white_pixel = MMTexture::alloc(std::vector<QImage>{whitePixel}, true);
    }
    {
        // weather noise texture
        QImage noiseImage = createTileableValueNoiseImage(WeatherConstants::WEATHER_NOISE_SIZE);
        textures.noise = MMTexture::alloc(std::vector<QImage>{noiseImage}, false);
    }

    // char images are 256
    textures.char_arrows = loadTexture(getPixmapFilenameRaw("char-arrows.png"));
    textures.char_room_sel = loadTexture(getPixmapFilenameRaw("char-room-sel.png"));
    // exits are 128
    textures.exit_climb_down = loadTexture(getPixmapFilenameRaw("exit-climb-down.png"));
    textures.exit_climb_up = loadTexture(getPixmapFilenameRaw("exit-climb-up.png"));
    textures.exit_down = loadTexture(getPixmapFilenameRaw("exit-down.png"));
    textures.exit_up = loadTexture(getPixmapFilenameRaw("exit-up.png"));
    textures.no_ride = loadTexture(getPixmapFilenameRaw("no-ride.png"));
    // room are 256
    textures.room_sel = loadTexture(getPixmapFilenameRaw("room-sel.png"));
    textures.room_sel_distant = loadTexture(getPixmapFilenameRaw("room-sel-distant.png"));
    textures.room_sel_move_bad = loadTexture(getPixmapFilenameRaw("room-sel-move-bad.png"));
    textures.room_sel_move_good = loadTexture(getPixmapFilenameRaw("room-sel-move-good.png"));
    // 256
    textures.room_highlight = loadTexture(getPixmapFilenameRaw("room-highlight.png"));

    auto assignId = [this](SharedMMTexture &pTex) -> MMTextureId {
        auto &tex = deref(pTex);
        assert(tex.get()); // make sure we didn't forget to initialize one

        auto id = allocateTextureId();
        tex.setId(id);
        m_opengl.setTextureLookup(id, pTex);
        return id;
    };

    Measurements global_m;
    textures.for_each([&assignId, &global_m](SharedMMTexture &pTex) {
        MAYBE_UNUSED auto ignored = assignId(pTex);
        global_m.add("global", pTex);
    });

    {
        auto maybeCreateArray2 = [&assignId, &opengl](const std::string_view groupName,
                                                      const auto &thing,
                                                      SharedMMTexture &pArrayTex) {
            Measurements group_m;
            for (const SharedMMTexture &x : thing) {
                group_m.add(groupName, x);
            }

            group_m.validate(groupName);

            const int targetWidth = group_m.getWinner();
            const int targetHeight = targetWidth;

            group_m.log(groupName, targetWidth);

            auto &first = deref(thing.front()->get());
            const bool useImages = !group_m.has_file;
            const int manualMipLevels = group_m.max_manual_mip_levels;

            auto init2dTextureArray = [useImages,
                                       numLayers = static_cast<int>(thing.size()),
                                       targetWidth,
                                       targetHeight,
                                       manualMipLevels,
                                       &first](QOpenGLTexture &tex) {
                using Dir = QOpenGLTexture::CoordinateDirection;
                tex.setWrapMode(Dir::DirectionS, first.wrapMode(Dir::DirectionS));
                tex.setWrapMode(Dir::DirectionT, first.wrapMode(Dir::DirectionT));
                tex.setMinMagFilters(first.minificationFilter(), first.magnificationFilter());
                tex.setAutoMipMapGenerationEnabled(false);
                tex.create();
                tex.setSize(targetWidth, targetHeight, 1);
                tex.setLayers(numLayers);
                tex.setMipLevels(useImages ? manualMipLevels : tex.maximumMipLevels());
                tex.setFormat(first.format());
                tex.allocateStorage(QOpenGLTexture::PixelFormat::RGBA,
                                    QOpenGLTexture::PixelType::UInt8);
            };

            const bool forbidUpdates = useImages;
            pArrayTex = MMTexture::alloc(QOpenGLTexture::Target2DArray,
                                         init2dTextureArray,
                                         forbidUpdates);
            assert(pArrayTex->canBeUpdated() == !forbidUpdates);
            const auto id = assignId(pArrayTex);

            int pos = 0;
            for (const SharedMMTexture &x : thing) {
                if (useImages) {
                    auto images = x->getImages();
                    for (size_t level = 0; level < images.size(); ++level) {
                        const int tw = std::max(1, targetWidth >> level);
                        const int th = std::max(1, targetHeight >> level);
                        if (images[level].width() != tw || images[level].height() != th) {
                            throw std::runtime_error("image size wrong for level");
                        }
                        images[level] = images[level].convertToFormat(QImage::Format_RGBA8888);
                    }
                    opengl.uploadArrayLayer(pArrayTex, pos, images);
                } else {
                    QImage image = QImage{x->getName()}.mirrored().convertToFormat(
                        QImage::Format_RGBA8888);
                    if (image.width() != targetWidth || image.height() != targetHeight) {
                        MMLOG_WARNING()
                            << "[initTextures] Group '" << groupName << "': Image '"
                            << mmqt::toStdStringUtf8(x->getName()) << "' has dimensions "
                            << image.width() << "x" << image.height() << ", but the array expects "
                            << targetWidth << "x" << targetHeight << ". Resizing.";

                        image = image.scaled(targetWidth,
                                             targetHeight,
                                             Qt::IgnoreAspectRatio,
                                             Qt::SmoothTransformation);
                    }

                    opengl.uploadArrayLayer(pArrayTex, pos, std::array{std::move(image)});
                }
                x->setArrayPosition(MMTexArrayPosition{id, pos});
                pos += 1;
            }

            if (!useImages) {
                opengl.generateMipmaps(pArrayTex);
            }
        };

        auto initGroup = [&maybeCreateArray2]<typename... Sources>
            requires(sizeof...(Sources) > 0)
        (const std::string_view groupName, Sources &&...sources) -> SharedMMTexture {
            SharedMMTexture pArrayTex;
            auto thing = combine(std::forward<Sources>(sources)...);
            maybeCreateArray2(groupName, thing, pArrayTex);
            return pArrayTex;
        };

        textures.load_Array = textures.mob_Array = textures.no_ride_Array
            = initGroup("load+mob+no_ride", textures.load, textures.mob, textures.no_ride);

        // One array so a season change swaps all three and crossfades with a single blend.
        textures.terrain_Array = textures.road_Array = textures.trail_Array
            = initGroup("terrain+road+trail", textures.terrain, textures.road, textures.trail);
        // Upload the tiles again through the shared seasonal path so a missing or corrupt tile
        // falls back to the original tileset, and mod tiles of the wrong size are resized,
        // the same way as when the season changes.
        reloadTerrainArray(opengl,
                           textures.terrain_Array,
                           m_seasonal.active(),
                           getConfig().canvas.trilinearFiltering.get());

        textures.white_pixel_Array = initGroup("white_pixel", textures.white_pixel);

        textures.exit_climb_down_Array = textures.exit_climb_up_Array = textures.exit_down_Array
            = textures.exit_up_Array = initGroup("exits",
                                                 textures.exit_climb_down,
                                                 textures.exit_climb_up,
                                                 textures.exit_down,
                                                 textures.exit_up);

        auto maybeCreateArray = [&initGroup](const std::string_view groupName,
                                             auto &thing,
                                             SharedMMTexture &pArrayTex) {
            if (pArrayTex) {
                return;
            }
            pArrayTex = initGroup(groupName, thing);
        };

#define XTEX(_TYPE, _NAME) maybeCreateArray(#_NAME, textures._NAME, textures._NAME##_Array);
        XFOREACH_MAPCANVAS_TEXTURES(XTEX)
#undef XTEX

        {
            auto &&os = MMLOG();
            os << "[initTextures] Global measurement summary:\n";

#define PRINT(x) \
    do { \
        os << "  global_m." #x " = " << (global_m.x) << "\n"; \
    } while (false)

            PRINT(max_input_w);
            PRINT(max_input_h);
            PRINT(total_layers);
            PRINT(max_manual_mip_levels);

#undef PRINT

            os << " Global size distribution:\n";
            for (auto const &[size, count] : global_m.counts) {
                os << "  - " << size << "x" << size << ": " << count << " image(s)\n";
            }
        }
    }

    if constexpr (IS_DEBUG_BUILD) {
        auto &&os = MMLOG();

        auto report = [&os](std::string_view what, const SharedMMTexture &tex) {
            os << what << " is " << tex->getId().value();
            if (tex->hasArrayPosition()) {
                const MMTexArrayPosition &pos = tex->getArrayPosition();
                os << " and is in " << pos.array.value();
                os << " at " << pos.position;
            }
            os << "\n";
        };

        auto wat = [&report](std::string_view what, const auto &thing) {
            if constexpr (std::is_same_v<std::decay_t<decltype(thing)>, SharedMMTexture>) {
                report(what, thing);
            } else
                for (const SharedMMTexture &tex : thing) {
                    report(what, tex);
                }
        };

#define XTEX(_TYPE, _NAME) wat(#_NAME, m_textures._NAME);
        XFOREACH_MAPCANVAS_TEXTURES(XTEX)
#undef XTEX
    }

    {
        // Empty transition slot (no GPU storage while idle) so a season change can swap the
        // active and previous arrays under fixed texture ids.
        textures.prev_terrain_Array
            = MMTexture::alloc(QOpenGLTexture::Target2DArray, [](QOpenGLTexture &) {}, false);
        std::ignore = assignId(textures.prev_terrain_Array);

        // calling updateTextures() here depends on current multisampling status being reset.
        updateTextures();
    }

    textures.for_each([](SharedMMTexture &tex) { tex->clearSourceData(); });
}

namespace mctp {

namespace detail {

NODISCARD static MMTexArrayPosition copy_proxy(const SharedMMTexture &pTex)
{
    if (!pTex) {
        return MMTexArrayPosition{};
    }

    MMTexture &tex = *pTex;
    auto id = tex.getId();

    if ((false)) {
        MAYBE_UNUSED QOpenGLTexture *qtex = tex.get();
        QOpenGLTexture::Target target = tex.target();
        bool canBeUpdated = tex.canBeUpdated();

        qInfo() << "target:" << target << "/ id:" << id.value()
                << "/ canBeUpdated:" << canBeUpdated;
    }

    return tex.getArrayPosition();
}

template<typename T>
auto copy_proxy(const T &input) -> ::mctp::detail::proxy_t<T>
{
    using Output = ::mctp::detail::proxy_t<T>;
    using E = typename Output::index_type;
    constexpr size_t SIZE = Output::SIZE;
    Output output;
    for (size_t i = 0; i < SIZE; ++i) {
        const auto e = static_cast<E>(i);
        output[e] = copy_proxy(input[e]);
    }
    return output;
}

} // namespace detail

MapCanvasTexturesProxy getProxy(const MapCanvasTextures &mct)
{
    MapCanvasTexturesProxy result;
#define X_COPY_PROXY(_Type, _Name) result._Name = detail::copy_proxy(mct._Name);
    XFOREACH_MAPCANVAS_TEXTURES(X_COPY_PROXY)
#undef X_COPY_PROXY
    return result;
}
} // namespace mctp

std::vector<SeasonalTileInfo> listSeasonalTiles()
{
    std::vector<SeasonalTileInfo> result;
    forEachSeasonalTile(MumeSeasonEnum::UNKNOWN, [&result](const QString &, const QString &orig) {
        result.push_back(SeasonalTileInfo{QFileInfo(orig).fileName(), orig});
    });
    return result;
}

void prepareTerrainArray(const SharedMMTexture &target, const int size, const int numLayers)
{
    QOpenGLTexture &tex = deref(deref(target).get());
    if (tex.isStorageAllocated() && tex.width() == size && tex.height() == size
        && tex.layers() == numLayers) {
        return;
    }
    if (tex.isCreated()) {
        tex.destroy();
    }
    using Dir = QOpenGLTexture::CoordinateDirection;
    tex.setWrapMode(Dir::DirectionS, QOpenGLTexture::WrapMode::MirroredRepeat);
    tex.setWrapMode(Dir::DirectionT, QOpenGLTexture::WrapMode::MirroredRepeat);
    tex.setAutoMipMapGenerationEnabled(false);
    tex.create();
    tex.setSize(size, size, 1);
    tex.setLayers(numLayers);
    tex.setMipLevels(tex.maximumMipLevels());
    tex.setFormat(QOpenGLTexture::TextureFormat::RGBA8_UNorm);
    tex.allocateStorage(QOpenGLTexture::PixelFormat::RGBA, QOpenGLTexture::PixelType::UInt8);
}

void uploadTerrainArrayLayer(OpenGL &opengl,
                             const SharedMMTexture &target,
                             const int layer,
                             QImage image)
{
    const QOpenGLTexture &tex = deref(deref(target).get());
    const int size = tex.width();
    image = image.convertToFormat(QImage::Format_RGBA8888).mirrored();
    if (image.width() != size || image.height() != size) {
        MMLOG_WARNING() << "[uploadTerrainArrayLayer] Layer " << layer << " has dimensions "
                        << image.width() << "x" << image.height() << ", but the array expects "
                        << size << "x" << size << ". Resizing.";
        image = image.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    opengl.uploadArrayLayer(target, layer, std::array{std::move(image)});
}

void finishTerrainArray(OpenGL &opengl, const SharedMMTexture &target, const bool wantTrilinear)
{
    opengl.generateMipmaps(target);
    ::setTrilinear(target, wantTrilinear);
}

void reloadTerrainArray(OpenGL &opengl,
                        const SharedMMTexture &target,
                        const MumeSeasonEnum season,
                        const bool wantTrilinear)
{
    static constexpr const std::string_view GROUP = "terrain+road+trail";

    std::vector<SharedMMTexture> sources;
    forEachSeasonalTile(season, [&sources](const QString &path, const QString &fallback) {
        sources.emplace_back(MMTexture::allocArraySource(path, fallback));
    });

    // Same size selection as initTextures(): the most common size wins, others are resized.
    Measurements measurements;
    for (const SharedMMTexture &src : sources) {
        measurements.add(GROUP, src);
    }
    const int targetSize = measurements.getWinner();

    prepareTerrainArray(target, targetSize, static_cast<int>(sources.size()));

    int pos = 0;
    for (const SharedMMTexture &src : sources) {
        QImage image = src->getImages().front();
        if (image.width() != targetSize || image.height() != targetSize) {
            MMLOG_WARNING() << "[reloadTerrainArray] Image '"
                            << mmqt::toStdStringUtf8(src->getName()) << "' has dimensions "
                            << image.width() << "x" << image.height() << ", but the array expects "
                            << targetSize << "x" << targetSize << ". Resizing.";
            image = image.scaled(targetSize,
                                 targetSize,
                                 Qt::IgnoreAspectRatio,
                                 Qt::SmoothTransformation);
        }
        opengl.uploadArrayLayer(target, pos++, std::array{std::move(image)});
    }

    finishTerrainArray(opengl, target, wantTrilinear);
}

void MapCanvas::updateTextures()
{
    const bool wantTrilinear = getConfig().canvas.trilinearFiltering.get();
    m_textures.for_each(
        [wantTrilinear](SharedMMTexture &tex) -> void { ::setTrilinear(tex, wantTrilinear); });
    m_textures.for_each_array(
        [wantTrilinear](std::string_view /*array_name*/, const SharedMMTexture &arr) {
            ::setTrilinear(arr, wantTrilinear);
        });

    // called to trigger an early error
    std::ignore = mctp::getProxy(m_textures);
}
