#version 300 es

precision highp float;
precision highp int;
precision highp sampler2D;

out vec4 out_color;

#define MAX_LIGHTS 4

struct Light
{
    int system;
    vec3 direction;
    bool shadows;
    float ambient;
    float diffuse;
    float specular;
    float shininess;
};

uniform float shadows_intensity;
uniform int num_lights;
uniform Light lights[MAX_LIGHTS];
uniform int light_shadows_id;
uniform mat4 view_matrix;

uniform sampler2D shadowsmap;
uniform sampler2D color_range_palette_tex;
uniform float color_range_min;
/// 1 / (max - min) of the color range, 0 for an empty range.
uniform float color_range_inv_span;

in vec3 eye_position;
in vec3 eye_normal;
in vec4 light_position;
in vec4 var_color;
flat in int use_color_range_palette;
in float interpolated_color_range_value;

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

vec3 light_direction(Light light)
{
    // return light direction in eye coordinates
    return (light.system == 0) ? (view_matrix * vec4(-light.direction, 0.0)).xyz : -light.direction;
}

float shadow_pcf(vec4 position, float NdotL)
{
    // perform perspective divide
    vec3 proj_coords = position.xyz / position.w;
    // transform to [0,1] range
    proj_coords = proj_coords * 0.5 + 0.5;

    if (proj_coords.x < 0.0 || proj_coords.x > 1.0 || proj_coords.y < 0.0 || proj_coords.y > 1.0)
        // Fully lit
        return 1.0;

    float bias = max(0.0025 * (1.0 - NdotL), 0.00025);

    // PCF
    float shadow = 0.0;
    vec2 texel_size = 1.0 / vec2(textureSize(shadowsmap, 0));
    for (int x = -1; x <= 1; ++x) {
        for (int y = -1; y <= 1; ++y) {
            float pcf_depth = texture(shadowsmap, clamp(proj_coords.xy + vec2(float(x), float(y)) * texel_size, 0.0, 1.0)).r;
            // Unified test: 
            // If z > 1, use the shadowsmap as a silhouette
            // If z <= 1, use the standard biased depth test
            float compare_val = (proj_coords.z > 1.0) ? 1.0 : proj_coords.z - bias;
            shadow += (compare_val > pcf_depth) ? 1.0 : 0.0;
        }    
    }
    shadow /= 9.0;

    return 1.0 - shadows_intensity * shadow;
}

vec4 lighting_phong(float shadow)
{
    vec3 normal = normalize(eye_normal);

    float ambient = 0.0;
    float diffuse = 0.0;
    float specular = 0.0;
    vec3 v = -normalize(eye_position);
    for (int i = 0; i < MAX_LIGHTS; ++i) {
        if (i >= num_lights)
            break;
        ambient += lights[i].ambient;
        vec3 dir = light_direction(lights[i]);
        float NdotL = max(dot(normal, dir), 0.0);
        float shadow_factor = (i == light_shadows_id) ? shadow : 1.0;
        diffuse += shadow_factor * lights[i].diffuse * NdotL;
        specular += shadow_factor * lights[i].specular * pow(max(dot(v, reflect(-dir, normal)), 0.0), lights[i].shininess);
    }

    return vec4(var_color.rgb * (ambient + diffuse + specular), var_color.a);
}

void main()
{
    float shadow = lights[light_shadows_id].shadows ?
        shadow_pcf(light_position, max(dot(eye_normal, light_direction(lights[light_shadows_id])), 0.0)) : 1.0;
    out_color = lighting_phong(shadow) * vec4(palette_color(), 1.0);
}
