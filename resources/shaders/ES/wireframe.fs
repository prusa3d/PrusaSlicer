#version 300 es

// see for reference: https://stackoverflow.com/questions/7361582/opengl-debugging-single-pass-wireframe-rendering

precision highp float;

uniform vec4 uniform_color;

in vec3 barycentric;

out vec4 out_color;

void main()
{
    float min_dist = min(min(barycentric.x, barycentric.y), barycentric.z);
	if (min_dist > 0.5 * fwidth(min_dist))
		discard;

    out_color = uniform_color;
}