#version 450
// A line in mode 7: one layer of 128x128 tiles turned and scaled, with sprites. Lines' texels 4 to 7:
//   across and down where the line starts in the field, 1/256ths of a pixel + 2^31, low byte first
//   the steps across and down a pixel takes, + 32768
//   the picture is flipped across; nothing repeats past the field's edge; tile 0 fills there; the mosaic's size
// (ppu_common.glsl goes here: engine_sources.cmake, smw_picture_shaders)
@PPU_COMMON@

// The field's whole pixel, after x steps: the start's fraction apart, so that no sum passes 2^24
float field_pixel(vec4 start, float step_word, float x)
{
	return floor((start.x + (step_word - 32768.0) * x) / 256.0) + (start.y + 256.0 * start.z + 65536.0 * start.w)
		- 8388608.0;
}

void main()
{
	float x = floor(gl_FragCoord.x);
	float y = floor(gl_FragCoord.y);
	vec4 fixed_color = line_texel(0.0, y);
	vec4 math = line_texel(1.0, y);
	vec4 effects = line_texel(2.0, y);
	vec4 rows = line_texel(3.0, y);
	vec2 mask = table_word(u_masks, x, rows.y);
	vec2 sprite = table_word(u_sprites, x, rows.z);

	vec4 steps = line_texel(6.0, y);
	vec4 flags = line_texel(7.0, y);
	float across = floor((x + 0.5) / flags.w) * flags.w;
	across += flags.x * (255.0 - 2.0 * across);
	vec2 at = vec2(field_pixel(line_texel(4.0, y), steps.x + 256.0 * steps.y, across),
		field_pixel(line_texel(5.0, y), steps.z + 256.0 * steps.w, across));
	vec2 screen = floor(at / 1024.0);
	float outside = flags.y * max(step(0.5, abs(screen.x)), step(0.5, abs(screen.y)));
	at -= screen * 1024.0;
	vec2 tile_at = floor(at / 8.0);
	at -= tile_at * 8.0;
	float tile = video_word(tile_at.y * 128.0 + tile_at.x).x * (1.0 - outside);
	float entry = video_word(tile * 64.0 + at.y * 8.0 + at.x).y * (1.0 - outside * (1.0 - flags.z));

	float sprite_math = math.w * step(sprite.y - 16.0 * floor(sprite.y / 16.0), 4.5);
	vec4 shown = low_bits(mask.x);
	vec3 front = vec3(0.0, 5.0, effects.x);
	front = in_front(front, entry, 80.0, math.x, shown.x);
	front = in_front(front, sprite.x, sprite.y, sprite_math, shown.w);
	shown = low_bits(mask.y);
	vec3 under = vec3(0.0, 5.0, 0.0);
	under = in_front(under, entry, 80.0, 0.0, shown.x);
	under = in_front(under, sprite.x, sprite.y, 0.0, shown.w);
	o_color = finish(front, under, fixed_color, effects, rows.x, mask.x);
}
