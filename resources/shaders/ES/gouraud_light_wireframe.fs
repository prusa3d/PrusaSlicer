#version 300 es

precision highp float;

uniform vec4 uniform_color;
uniform vec4 wireframe_color;
uniform float wireframe_width;

// x = tainted, y = specular;
in vec2 intensity;

in vec3 barycentric;

out vec4 out_color;

void main()
{
    // Wireframe detection using barycentric coordinates and fwidth()
    float min_dist = min(min(barycentric.x, barycentric.y), barycentric.z);
    float edge_width = wireframe_width * fwidth(min_dist);
    float mix_val = 1.0 - smoothstep(edge_width - fwidth(min_dist), edge_width + fwidth(min_dist), min_dist);

    vec4 color = mix(uniform_color, wireframe_color, mix_val);
    out_color = vec4(vec3(intensity.y) + color.rgb * intensity.x, color.a);
}
