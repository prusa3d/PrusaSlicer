#version 300 es

precision highp float;

uniform sampler2D color_range_palette_tex;
uniform float color_range_min;
/// 1 / (max - min) of the color range, 0 for an empty range.
uniform float color_range_inv_span;

in vec3 color;
flat in int use_color_range_palette;
in float interpolated_color_range_value;
out vec4 fragment_color;

// Inverse of to_interpolated_value() of the vertex shader.
// MSAA can extrapolate the interpolated value below zero.
float from_interpolated_value(float interpolated_value)
{
    return sqrt(max(interpolated_value, 0.0));
}

// Color of the interpolated value from the palette, white when the vertices carry the color.
vec3 palette_color()
{
    if (use_color_range_palette == 0) {
        return vec3(1.0);
    }

    float value            = from_interpolated_value(interpolated_color_range_value);
    float normalized_value = clamp((value - color_range_min) * color_range_inv_span, 0.0, 1.0);
    float palette_size     = float(textureSize(color_range_palette_tex, 0).x);

    // 0 and 1 map to the centers of the first and last texel.
    vec2 palette_coord = vec2((normalized_value * (palette_size - 1.0) + 0.5) / palette_size, 0.5);
    return textureLod(color_range_palette_tex, palette_coord, 0.0).rgb;
}

void main()
{
    fragment_color = vec4(palette_color() * color, 1.0);
}
