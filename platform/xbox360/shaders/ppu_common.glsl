// What the SNES picture shaders share: reading the tables smw_picture.c makes, and putting a line's layers together as
// the picture chip does (snesrecomp's snes/ppu.c, PpuDrawWholeLine). Every number is a whole one held in a float: Xenos
// has no integers, and its floats hold them exactly to 2^24. Divisions are by powers of two, or half a step off whole.
//
// The table of lines, 4 bytes a texel:
//   0  the fixed colour's red, green, blue (0-31); brightness (0-15, 0 when blanked)
//   1  colour math on BG1, BG2, BG3, sprites
//   2  ... on the backdrop; math takes the subscreen, subtracts, halves
//   3  the line's row of palettes, masks, sprites; BG3's priority for tiles marked high
//   4  what the line's mode needs
layout(set = 0, binding = 0) uniform sampler2D u_video;    // 256x128 words of video memory: low byte, high byte
layout(set = 0, binding = 1) uniform sampler2D u_lines;    // 32x256
layout(set = 0, binding = 2) uniform sampler2D u_sprites;  // 256x256: palette entry; priority * 16 + 4, or 6 for no math
layout(set = 0, binding = 3) uniform sampler2D u_masks;    // 256x256: smw_picture.c, mask_row
layout(set = 0, binding = 4) uniform sampler2D u_palettes; // 256x256 colours
layout(location = 0) out vec4 o_color;

vec4 line_texel(float number, float y)
{
	return floor(texture(u_lines, vec2((number + 0.5) / 32.0, (y + 0.5) / 256.0)) * 255.0 + 0.5);
}

vec2 video_word(float address)
{
	float row = floor(address / 256.0);
	vec2 at = vec2(address - row * 256.0 + 0.5, row - 128.0 * floor(row / 128.0) + 0.5);
	return floor(texture(u_video, at / vec2(256.0, 128.0)).rg * 255.0 + 0.5);
}

vec2 table_word(sampler2D table, float x, float row)
{
	return floor(texture(table, vec2((x + 0.5) / 256.0, (row + 0.5) / 256.0)).rg * 255.0 + 0.5);
}

vec3 palette_color(float entry, float row)
{
	return floor(texture(u_palettes, vec2((entry + 0.5) / 256.0, (row + 0.5) / 256.0)).rgb * 31.0 + 0.5);
}

// Bits 0 to 3 of a byte
vec4 low_bits(float value)
{
	return step(0.5, fract(value / vec4(2.0, 4.0, 8.0, 16.0)));
}

// The pixel in front: palette entry (0 is none), priority, and whether colour math applies to it
vec3 in_front(vec3 front, float entry, float priority, float math, float shown)
{
	return mix(front, vec3(entry, priority, math), step(front.y + 0.5, priority) * step(0.5, entry) * shown);
}

vec4 finish(vec3 main_pixel, vec3 sub_pixel, vec4 fixed_color, vec4 effects, float palette, float mask)
{
	vec2 window = step(0.5, fract(vec2(mask / 32.0, mask / 64.0))); // keep the main colour; allow math
	vec3 color = palette_color(main_pixel.x, palette) * window.x;
	float subscreen = effects.y * step(0.5, sub_pixel.x);
	vec3 other = mix(fixed_color.rgb, palette_color(sub_pixel.x, palette), subscreen);
	vec3 result = mix(color + other, max(color - other, vec3(0.0)), effects.z);
	// No halving of a colour the window took away, nor where the subscreen was wanted and empty
	float halve = effects.w * window.x * (1.0 - effects.y + subscreen);
	result = mix(min(result, vec3(31.0)), floor(result / 2.0), halve);
	color = mix(color, result, main_pixel.z * window.y);
	// Brightness in 5 bits, rounded, then 8 bits (snes/ppu_brightness.h)
	color = floor((2.0 * color * fixed_color.a + 15.5) / 30.0);
	return vec4((color * 8.0 + floor(color / 4.0)) / 255.0, 1.0);
}
