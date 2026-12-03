#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/RuleOf5.h"
#include "../global/macros.h"

#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <QImage>
#include <QString>

// What the GL texture doesn't have yet: one fixed-size image per dirty layer.
struct NODISCARD PortraitAtlasUpload final
{
    // the texture must be (re)allocated with this many layers, and then every
    // layer in use is included below
    bool resized = false;
    int layers = 0;
    // RGBA8888, straight alpha, already flipped for the texture's orientation
    std::vector<std::pair<int, QImage>> images;
};

// CPU-side set of portrait images, one fixed-size cell (layer) per distinct image file,
// meant to back a single GL array texture (see GLPortraits). It never touches GL,
// so the whole thing can be unit tested.
//
// Layer 0 is always the built-in fallback image.
//
// Like the glyph atlas, the GL side asks takePendingUpload() what changed since
// the last call, so adding or replacing one portrait only uploads one layer.
class NODISCARD PortraitAtlas final
{
public:
    static constexpr int CELL = 64;
    static constexpr uint32_t FALLBACK_SLOT = 0;
    static constexpr int MIN_LAYERS = 16;

private:
    const int m_maxLayers;
    QImage m_fallback;
    std::vector<QString> m_paths; // index = slot; slot 0 has no path
    std::unordered_map<QString, uint32_t> m_slots;
    std::unordered_set<QString> m_failed; // paths that couldn't be read; not retried per frame
    std::vector<bool> m_dirty;
    int m_layers = 0; // layers the GL texture should have
    bool m_resized = true;

public:
    explicit PortraitAtlas(int maxLayers = 256);
    ~PortraitAtlas();
    DELETE_CTORS_AND_ASSIGN_OPS(PortraitAtlas);

public:
    // the image shown for slot 0 (and for any image that can't be read)
    void setFallback(const QImage &image);

    // The layer holding the image at `path`, which is read the first time it's asked for.
    // An empty path, an unreadable file, or running out of layers gives FALLBACK_SLOT.
    NODISCARD uint32_t slotFor(const QString &path);

    // The files changed on disk, so every image has to be read again.
    void invalidateAll();

    // The set of files changed, so forget every path (and slot) except the fallback and
    // start over. Slots handed out before this are no longer valid.
    void reset();

    // The texture was lost (e.g. a new GL context), so the next upload has to be complete.
    void requireFullUpload() { m_resized = true; }

    NODISCARD std::optional<PortraitAtlasUpload> takePendingUpload();

    NODISCARD int getNumSlots() const { return static_cast<int>(m_paths.size()); }
    NODISCARD int getMaxLayers() const { return m_maxLayers; }

public:
    // scaled to fit a CELL x CELL square, centered, with a transparent border
    NODISCARD static QImage makeCell(const QImage &source);

private:
    NODISCARD QImage cellForSlot(uint32_t slot);
};
