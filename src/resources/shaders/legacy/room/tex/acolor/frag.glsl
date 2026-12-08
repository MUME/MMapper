// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 The MMapper Authors

uniform sampler2DArray uTexture;
uniform sampler2DArray uTexturePrev;
uniform vec4 uColor;
uniform float uSeasonBlend;

in vec4 vColor;
in vec3 vTexCoord;

out vec4 vFragmentColor;

void main()
{
    vec4 texColor = texture(uTexture, vTexCoord);
    if (uSeasonBlend < 1.0) {
        vec4 prevColor = texture(uTexturePrev, vTexCoord);
        texColor = mix(prevColor, texColor, uSeasonBlend);
    }
    vFragmentColor = vColor * uColor * texColor;
}
