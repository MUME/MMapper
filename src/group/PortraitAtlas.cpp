// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "PortraitAtlas.h"

#include <algorithm>
#include <cassert>

#include <QDebug>
#include <QPainter>

PortraitAtlas::PortraitAtlas(const int maxLayers)
    : m_maxLayers{std::max(maxLayers, MIN_LAYERS)}
    , m_layers{MIN_LAYERS}
{
    m_paths.emplace_back(); // slot 0: fallback
    m_dirty.push_back(true);
}

PortraitAtlas::~PortraitAtlas() = default;

QImage PortraitAtlas::makeCell(const QImage &source)
{
    QImage cell(CELL, CELL, QImage::Format_RGBA8888);
    cell.fill(Qt::transparent);
    if (source.isNull()) {
        return cell;
    }

    const QImage scaled = source.scaled(CELL, CELL, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    {
        QPainter painter(&cell);
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.drawImage((CELL - scaled.width()) / 2, (CELL - scaled.height()) / 2, scaled);
    }
    // the quads' texture coordinates have v running the other way (flip vertically only)
    return cell.mirrored(false, true);
}

void PortraitAtlas::setFallback(const QImage &image)
{
    m_fallback = image;
    m_dirty[FALLBACK_SLOT] = true;
}

uint32_t PortraitAtlas::slotFor(const QString &path)
{
    if (path.isEmpty()) {
        return FALLBACK_SLOT;
    }
    if (const auto it = m_slots.find(path); it != m_slots.end()) {
        return it->second;
    }
    if (m_failed.count(path) != 0) {
        return FALLBACK_SLOT;
    }

    if (getNumSlots() >= m_maxLayers) {
        qWarning() << "PortraitAtlas: out of layers, using the fallback for" << path;
        m_failed.insert(path);
        return FALLBACK_SLOT;
    }

    // Read it now, so a bad file never takes up a layer.
    if (QImage(path).isNull()) {
        qWarning() << "PortraitAtlas: unable to read" << path;
        m_failed.insert(path);
        return FALLBACK_SLOT;
    }

    const auto slot = static_cast<uint32_t>(m_paths.size());
    m_paths.push_back(path);
    m_dirty.push_back(true);
    m_slots.emplace(path, slot);

    if (getNumSlots() > m_layers) {
        m_layers = std::min(m_layers * 2, m_maxLayers);
        m_resized = true;
    }
    return slot;
}

void PortraitAtlas::reset()
{
    m_failed.clear();
    m_slots.clear();
    m_paths.resize(1);
    m_dirty.assign(1, true);
    m_resized = true; // layers in use may have been reordered, so upload them all again
}

void PortraitAtlas::invalidateAll()
{
    m_failed.clear();
    std::fill(m_dirty.begin(), m_dirty.end(), true);
}

QImage PortraitAtlas::cellForSlot(const uint32_t slot)
{
    if (slot != FALLBACK_SLOT) {
        const QImage image(m_paths.at(slot));
        if (!image.isNull()) {
            return makeCell(image);
        }
        qWarning() << "PortraitAtlas: unable to read" << m_paths.at(slot);
    }
    return makeCell(m_fallback);
}

std::optional<PortraitAtlasUpload> PortraitAtlas::takePendingUpload()
{
    const bool anyDirty = std::any_of(m_dirty.begin(), m_dirty.end(), [](bool b) { return b; });
    if (!anyDirty && !m_resized) {
        return std::nullopt;
    }

    PortraitAtlasUpload upload;
    upload.resized = m_resized;
    upload.layers = m_layers;
    for (uint32_t slot = 0; slot < m_paths.size(); ++slot) {
        // a reallocated texture is empty, so everything in use has to be uploaded again
        if (m_resized || m_dirty[slot]) {
            upload.images.emplace_back(static_cast<int>(slot), cellForSlot(slot));
        }
    }
    std::fill(m_dirty.begin(), m_dirty.end(), false);
    m_resized = false;
    return upload;
}
