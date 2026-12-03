// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "GLPortraits.h"

#include "../global/utils.h"
#include "../group/PortraitAtlas.h"
#include "../opengl/OpenGL.h"
#include "Textures.h"

#include <array>
#include <cassert>

#include <QDebug>
#include <QOpenGLTexture>

GLPortraits::GLPortraits(OpenGL &gl)
    : m_gl{gl}
{}

GLPortraits::~GLPortraits() = default;

void GLPortraits::init()
{
    assert(m_id == INVALID_MM_TEXTURE_ID);
    m_id = allocateTextureId();

    // NOTE: created empty; sync() allocates the storage, and grows it in place later,
    // so anything holding this MMTexture stays valid.
    m_texture = MMTexture::alloc(
        QOpenGLTexture::Target::Target2DArray,
        [](QOpenGLTexture &tex) -> void {
            tex.setMinMagFilters(QOpenGLTexture::Filter::LinearMipMapLinear,
                                 QOpenGLTexture::Filter::Linear);
            tex.setWrapMode(QOpenGLTexture::ClampToEdge);
        },
        /*forbidUpdates=*/true);
    m_texture->setId(m_id);
    m_texture->setArrayPosition(MMTexArrayPosition{m_id, 0});
    m_gl.setTextureLookup(m_id, m_texture);
}

void GLPortraits::cleanup()
{
    if (m_id != INVALID_MM_TEXTURE_ID) {
        m_gl.setTextureLookup(m_id, {});
    }
    m_texture.reset();
    m_id = INVALID_MM_TEXTURE_ID;
}

void GLPortraits::sync(PortraitAtlas &atlas)
{
    if (!m_texture) {
        return;
    }

    QOpenGLTexture &tex = deref(m_texture->get());

    // A new texture (first frame, or after the GL context was recreated) is empty,
    // even though the atlas thinks it already handed everything out.
    if (!tex.isStorageAllocated()) {
        atlas.requireFullUpload();
    }

    const std::optional<PortraitAtlasUpload> upload = atlas.takePendingUpload();
    if (!upload) {
        return;
    }

    if (upload->resized || !tex.isStorageAllocated()) {
        if (tex.isCreated()) {
            tex.destroy();
        }
        tex.setFormat(QOpenGLTexture::TextureFormat::RGBA8_UNorm);
        tex.setSize(PortraitAtlas::CELL, PortraitAtlas::CELL);
        tex.setLayers(upload->layers);
        tex.setMipLevels(tex.maximumMipLevels());
        tex.setMinMagFilters(QOpenGLTexture::Filter::LinearMipMapLinear,
                             QOpenGLTexture::Filter::Linear);
        tex.setWrapMode(QOpenGLTexture::ClampToEdge);
        tex.allocateStorage(QOpenGLTexture::PixelFormat::RGBA, QOpenGLTexture::PixelType::UInt8);
        if (!tex.isStorageAllocated()) {
            qWarning() << "Unable to allocate" << upload->layers << "layer portrait texture";
            return;
        }
    }

    // the same way the other array textures write a layer
    for (const auto &[layer, image] : upload->images) {
        assert(image.format() == QImage::Format_RGBA8888);
        assert(image.width() == PortraitAtlas::CELL && image.height() == PortraitAtlas::CELL);
        m_gl.uploadArrayLayer(m_texture, layer, std::array{image});
    }
    m_gl.generateMipmaps(m_texture);
}
