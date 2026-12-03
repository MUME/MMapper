#pragma once
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

#include "../global/RuleOf5.h"
#include "../global/macros.h"
#include "../opengl/OpenGLTypes.h"

class OpenGL;
class PortraitAtlas;

// The GL texture behind a PortraitAtlas: one array texture with a layer per portrait.
// Like GLFont, it has a single fixed texture id for its whole life, and it
// reallocates the texture in place when the atlas needs more layers.
class NODISCARD GLPortraits final
{
private:
    OpenGL &m_gl;
    MMTextureId m_id = INVALID_MM_TEXTURE_ID;
    SharedMMTexture m_texture;

public:
    explicit GLPortraits(OpenGL &gl);
    ~GLPortraits();
    DELETE_CTORS_AND_ASSIGN_OPS(GLPortraits);

public:
    // needs a current GL context; call cleanup() before the context goes away
    void init();
    void cleanup();

    // uploads whatever the atlas has gained since the last call
    void sync(PortraitAtlas &atlas);

    NODISCARD MMTextureId getId() const { return m_id; }
};
