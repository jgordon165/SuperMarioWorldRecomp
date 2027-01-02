#version 450
// A line in mode 1: two layers of 16-colour tiles and one of 4, with sprites. Lines' texels 4 to 9, two a layer:
//   scroll's low byte; its high bits + 4 for a map two screens wide + 8 for 16-pixel tiles; the map row's address / 32
//   the row in the tile; the tiles' address / 4096; the mosaic's size, 1 for none
// (ppu_common.glsl goes here: engine_sources.cmake, smw_picture_shaders)
@PPU_COMMON@

// The layer's palette entry here, 0 for none, and its tile's priority bit
vec2 tile_layer(vec4 where, vec4 what, float x, float words, float colors, vec4 planes)
{
	float flags = floor(where.y / 4.0);
	float big = floor(flags / 2.0);
	float wide = flags - 2.0 * big;
	float size = 8.0 + 8.0 * big;
	float across = floor((x + 0.5) / what.z) * what.z + where.x + 256.0 * (where.y - 4.0 * flags);
	float column = floor(across * (0.125 - 0.0625 * big));
	float px = across - column * size;
	float screen = floor(column / 32.0);
	column -= 32.0 * screen;
	screen -= 2.0 * floor(screen / 2.0);
	vec2 entry = video_word((where.z + 256.0 * where.w) * 32.0 + screen * wide * 1024.0 + column);
	// The map's word: flip down, flip across, priority, 3 bits of palette, 10 of tile
	float flip_y = step(128.0, entry.y);
	float rest = entry.y - 128.0 * flip_y;
	float flip_x = step(64.0, rest);
	rest -= 64.0 * flip_x;
	float priority = step(32.0, rest);
	rest -= 32.0 * priority;
	float palette = floor(rest / 4.0);
	float tile = entry.x + 256.0 * (rest - 4.0 * palette);
	px += flip_x * (size - 1.0 - 2.0 * px);
	float py = what.x + flip_y * (size - 1.0 - 2.0 * what.x);
	// A 16-pixel tile is four: the next one across, and 16 on for the two below
	vec2 half_tile = step(8.0, vec2(px, py));
	px -= 8.0 * half_tile.x;
	py -= 8.0 * half_tile.y;
	tile += half_tile.x + 16.0 * half_tile.y;
	tile -= 1024.0 * floor(tile / 1024.0);
	float address = what.y * 4096.0 + tile * words + py;
	vec4 bytes = vec4(video_word(address), video_word(address + 8.0));
	// Pixel px is bit 7 - px of each byte: 2^px / 256 brings it to the first place after the point
	float four = step(4.0, px);
	float two = step(2.0, px - 4.0 * four);
	float one = px - 4.0 * four - 2.0 * two;
	float scale = (1.0 + 15.0 * four) * (1.0 + 3.0 * two) * (1.0 + one) / 256.0;
	float pixel = dot(step(vec4(0.5), fract(bytes * scale)), planes);
	return vec2(step(0.5, pixel) * (pixel + palette * colors), priority);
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
	vec2 bg1 = tile_layer(line_texel(4.0, y), line_texel(5.0, y), x, 16.0, 16.0, vec4(1.0, 2.0, 4.0, 8.0));
	vec2 bg2 = tile_layer(line_texel(6.0, y), line_texel(7.0, y), x, 16.0, 16.0, vec4(1.0, 2.0, 4.0, 8.0));
	vec2 bg3 = tile_layer(line_texel(8.0, y), line_texel(9.0, y), x, 8.0, 4.0, vec4(1.0, 2.0, 0.0, 0.0));
	float sprite_math = math.w * step(sprite.y - 16.0 * floor(sprite.y / 16.0), 4.5);
	vec3 priority = vec3(128.0 + 64.0 * bg1.y, 113.0 + 64.0 * bg2.y, mix(18.0, rows.w, bg3.y));

	vec4 shown = low_bits(mask.x);
	vec3 front = vec3(0.0, 5.0, effects.x);
	front = in_front(front, sprite.x, sprite.y, sprite_math, shown.w);
	front = in_front(front, bg1.x, priority.x, math.x, shown.x);
	front = in_front(front, bg2.x, priority.y, math.y, shown.y);
	front = in_front(front, bg3.x, priority.z, math.z, shown.z);
	shown = low_bits(mask.y);
	vec3 under = vec3(0.0, 5.0, 0.0);
	under = in_front(under, sprite.x, sprite.y, 0.0, shown.w);
	under = in_front(under, bg1.x, priority.x, 0.0, shown.x);
	under = in_front(under, bg2.x, priority.y, 0.0, shown.y);
	under = in_front(under, bg3.x, priority.z, 0.0, shown.z);
	o_color = finish(front, under, fixed_color, effects, rows.x, mask.x);
}
