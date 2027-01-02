#version 450
// A line the engine drew itself (smw_picture.h): its pixels as they are.
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_pixels;

void main()
{
	o_color = vec4(texture(u_pixels, vec2(gl_FragCoord.x / 256.0, gl_FragCoord.y / 256.0)).rgb, 1.0);
}
