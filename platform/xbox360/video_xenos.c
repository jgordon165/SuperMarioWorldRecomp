// The display through xsdk's GPU layer (video_xenos.h). One frame:
//   xsdk_present_begin (waits for a front buffer to come off screen)
//   the screen texture's quad, then the text, into eDRAM
//   xsdk_gpu_resolve into the front buffer (eDRAM cleared for the next frame)
//   xsdk_present_end (shown at a vblank)
// as xsdk's samples/hello does (xsdk docs/GUIDE.md, "A title's life"). Two screen textures take turns: with two
// front buffers, the frame that last drew a texture is off screen, so the GPU is done with it when
// xsdk_present_begin returns and the CPU may write it again (docs/GUIDE.md, "Memory the GPU reads").
//
// The SNES's picture comes as pixels (x360_video_screen) or as the picture chip's tables (x360_video_picture), which
// shaders/ppu_*.frag turn into a 256x224 texture first, in eDRAM past the display's; two sets of tables take turns as
// the screen textures do.
//
// Adapted from jgordon165/daytona-arcade-recomp's platform/xbox360/video_xenos.c (BSD-3-Clause, Copyright (c)
// 2026, Ben Templeman and contributors; THIRD_PARTY.md), by way of jgordon165/cannonball-outrun: one layer, and the
// quad shaped by the picture's aspect rather than square pixels.
#include "video_xenos.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// xsdk_add_shaders' header, named after the CMake target (CMakeLists.txt).
#ifndef SMW_X360_SHADERS_HEADER
#define SMW_X360_SHADERS_HEADER "default_shaders.h"
#endif
#include SMW_X360_SHADERS_HEADER
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/shader.h"
#include "xsdk/text.h"
#include "xsdk/texture.h"

enum {
	BUFFERS = 2,
	SWAP_INTERVAL = 1,
	// The Guide's first opening held a frame up 2.7 s (xsdk docs/HARDWARE.md, "The Guide, milestone 37").
	BEGIN_TIMEOUT_MS = 5000,
	TEXTURES = 2,
	VERTEX_FLOATS = 4, // x, y, u, v
	VERTICES = 4,      // a triangle strip
	STRIDE_BYTES = VERTEX_FLOATS * 4,
	UV_OFFSET_BYTES = 8,
	QUAD_BYTES = VERTICES * STRIDE_BYTES,
	// The SNES's 256x224, with room for a wider view later
	TEXTURE_WIDTH = 512,
	TEXTURE_HEIGHT = 256,
	FENCE_TIMEOUT_MS = 1000,
	VIDEO_ROWS = SMW_VRAM_WORDS / 256,
	BAND_FLOATS = 8, // a band of lines' four corners
};

// A frame's tables, and what its textures hold already: only rows that changed are copied.
typedef struct {
	XsdkTexture video[SMW_VRAM_COPIES], lines, sprites, masks, palettes, pixels;
	uint32_t video_serial[SMW_VRAM_COPIES];
	uint16_t (*held)[SMW_VRAM_WORDS]; // SMW_VRAM_COPIES of them
	volatile uint32_t *bands;
} Tables;

static const XsdkVertexElement layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = UV_OFFSET_BYTES },
};
static const XsdkVertexElement band_layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
};
static const XsdkBuiltShader *const line_shaders[SMW_LINE_KINDS] = { &ppu_tiles_frag, &ppu_mode7_frag, &ppu_pixels_frag };

static struct {
	bool gpu, present, text, shaders;
	uint32_t width, height, address;
	XsdkShader vertex, pixel;
	XsdkSamplerState smooth, sharp;
	XsdkTexture textures[TEXTURES];
	uint32_t next;
	float quad_u, quad_v, quad_aspect;
	bool quad_stretch;
	volatile uint32_t *quad;
	XsdkShader band, line[SMW_LINE_KINDS];
	Tables tables[TEXTURES];
	uint32_t next_tables, drawn; // drawn: the serial of the picture in the texture below
	XsdkTexture picture;
	uint32_t *staging; // TEXTURE_WIDTH x TEXTURE_HEIGHT, CPU memory
} v;

// GPU memory takes 32-bit stores (xsdk docs/PITFALLS.md, "Plain stores to GPU memory").
static void write_gpu(volatile uint32_t *memory, const float *data, uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		uint32_t word;
		memcpy(&word, &data[i], 4);
		memory[i] = word;
	}
	xsdk_gpu_invalidate(xsdk_gpu_address(memory), count * 4);
}

// What smw_picture.c keeps as 16-bit words is low byte first to the shaders; the CPU has the high byte first.
static bool word_texture(XsdkTexture *texture, uint32_t rows)
{
	if (!NT_SUCCESS(xsdk_texture_create(texture, XSDK_FORMAT_R8G8, 256, rows, 1, true)))
		return false;
	xsdk_texture_swizzle(
		texture, (const uint32_t[4]){ XSDK_CHANNEL_GREEN, XSDK_CHANNEL_RED, XSDK_CHANNEL_ZERO, XSDK_CHANNEL_ONE });
	return true;
}

static bool open_picture(void)
{
	NTSTATUS status = xsdk_shader_load(&v.band, ppu_vert.container, ppu_vert.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_set_vertex_layout(&v.band, band_layout, 1, (const uint32_t[]){ 2 * sizeof(float) });
	for (uint32_t i = 0; i < SMW_LINE_KINDS && NT_SUCCESS(status); i++)
		status = xsdk_shader_load(&v.line[i], line_shaders[i]->container, line_shaders[i]->container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_texture_create(&v.picture, XSDK_FORMAT_A8R8G8B8, 256, SMW_LINES, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("video: the picture's shaders or texture failed: 0x%08X", (unsigned)status);
		return false;
	}
	for (uint32_t i = 0; i < TEXTURES; i++) {
		Tables *const t = &v.tables[i];
		bool made = word_texture(&t->sprites, SMW_TABLE_ROWS) && word_texture(&t->masks, SMW_TABLE_ROWS) &&
			NT_SUCCESS(xsdk_texture_create(&t->lines, XSDK_FORMAT_R8G8B8A8, SMW_LINE_TEXELS, 256, 1, true)) &&
			NT_SUCCESS(xsdk_texture_create(&t->palettes, XSDK_FORMAT_A1R5G5B5, 256, SMW_TABLE_ROWS, 1, true)) &&
			NT_SUCCESS(xsdk_texture_create(&t->pixels, XSDK_FORMAT_A8R8G8B8, 256, 256, 1, true));
		for (uint32_t j = 0; j < SMW_VRAM_COPIES && made; j++)
			made = word_texture(&t->video[j], VIDEO_ROWS);
		t->held = malloc(SMW_VRAM_COPIES * sizeof *t->held);
		t->bands = xsdk_gpu_alloc(SMW_LINES * BAND_FLOATS * sizeof(float));
		if (!made || !t->held || !t->bands) {
			xsdk_log_write("video: out of memory for the picture's tables");
			return false;
		}
		// The SNES's colours have red in the low bits
		xsdk_texture_swizzle(&t->palettes,
			(const uint32_t[4]){ XSDK_CHANNEL_BLUE, XSDK_CHANNEL_GREEN, XSDK_CHANNEL_RED, XSDK_CHANNEL_ONE });
	}
	return true;
}

static void close_picture(void)
{
	for (uint32_t i = 0; i < TEXTURES; i++) {
		Tables *const t = &v.tables[i];
		XsdkTexture *const textures[] = { &t->video[0], &t->video[1], &t->video[2], &t->lines, &t->sprites, &t->masks,
			&t->palettes, &t->pixels };
		for (uint32_t j = 0; j < sizeof textures / sizeof textures[0]; j++)
			if (textures[j]->texels)
				xsdk_texture_free(textures[j]);
		free(t->held);
		if (t->bands)
			xsdk_gpu_free(t->bands);
	}
	if (v.picture.texels)
		xsdk_texture_free(&v.picture);
	if (v.band.microcode)
		xsdk_shader_free(&v.band);
	for (uint32_t i = 0; i < SMW_LINE_KINDS; i++)
		if (v.line[i].microcode)
			xsdk_shader_free(&v.line[i]);
}

bool x360_video_open(uint32_t *width, uint32_t *height)
{
	NTSTATUS status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("video: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	v.gpu = true;
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &v.width, &v.height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("video: xsdk_present_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	v.present = true;
	status = xsdk_text_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("video: xsdk_text_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	v.text = true;
	status = xsdk_shader_load(&v.vertex, blit_vert.container, blit_vert.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_load(&v.pixel, blit_frag.container, blit_frag.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_set_vertex_layout(
			&v.vertex, layout, sizeof layout / sizeof layout[0], (const uint32_t[]){ STRIDE_BYTES });
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("video: loading the shaders failed: 0x%08X", (unsigned)status);
		return false;
	}
	v.shaders = true;
	const XsdkSampler smooth = { .mag_filter = XSDK_FILTER_LINEAR, .min_filter = XSDK_FILTER_LINEAR,
		.mip_filter = XSDK_FILTER_POINT, .address_u = XSDK_ADDRESS_CLAMP, .address_v = XSDK_ADDRESS_CLAMP };
	const XsdkSampler sharp = { .mag_filter = XSDK_FILTER_POINT, .min_filter = XSDK_FILTER_POINT,
		.mip_filter = XSDK_FILTER_POINT, .address_u = XSDK_ADDRESS_CLAMP, .address_v = XSDK_ADDRESS_CLAMP };
	xsdk_texture_sampler_state(&v.smooth, &smooth);
	xsdk_texture_sampler_state(&v.sharp, &sharp);
	v.quad = xsdk_gpu_alloc(QUAD_BYTES);
	v.staging = calloc((size_t)TEXTURE_WIDTH * TEXTURE_HEIGHT, 4);
	if (!v.quad || !v.staging) {
		xsdk_log_write("video: out of memory for the screen");
		return false;
	}
	for (uint32_t i = 0; i < TEXTURES; i++) {
		status = xsdk_texture_create(&v.textures[i], XSDK_FORMAT_A8R8G8B8, TEXTURE_WIDTH, TEXTURE_HEIGHT, 1, true);
		if (!NT_SUCCESS(status)) {
			xsdk_log_write("video: xsdk_texture_create failed: 0x%08X", (unsigned)status);
			return false;
		}
	}
	if (!open_picture())
		return false;
	xsdk_log_write("video: the display is %ux%u", (unsigned)v.width, (unsigned)v.height);
	*width = v.width;
	*height = v.height;
	return true;
}

void x360_video_close(void)
{
	if (v.present)
		xsdk_present_close(); // waits for the queued frames, so nothing still reads what is freed below
	for (uint32_t i = 0; i < TEXTURES; i++)
		if (v.textures[i].texels)
			xsdk_texture_free(&v.textures[i]);
	close_picture();
	free(v.staging);
	if (v.quad)
		xsdk_gpu_free(v.quad);
	if (v.shaders) {
		xsdk_shader_free(&v.vertex);
		xsdk_shader_free(&v.pixel);
	}
	if (v.text)
		xsdk_text_close();
	if (v.gpu)
		xsdk_gpu_close();
	memset(&v, 0, sizeof v);
}

bool x360_video_begin(void)
{
	const NTSTATUS status = xsdk_present_begin(&v.address, BEGIN_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("video: xsdk_present_begin failed: 0x%08X", (unsigned)status);
		return false;
	}
	xsdk_gpu_set_target(v.width, v.height);
	return true;
}

// The quad for a screen of this size and shape: as tall as the display, as wide as its aspect asks (or the
// display's width when stretched), centred. Written only when something changes; the frames still queued may
// read the old quad, so it waits for them (rare: at start and on a menu change).
static void fit_quad(const XsdkTexture *texture, uint32_t width, uint32_t height, float aspect, bool stretch)
{
	const float u = (float)width / (float)texture->width, vv = (float)height / (float)texture->height;
	if (u == v.quad_u && vv == v.quad_v && aspect == v.quad_aspect && stretch == v.quad_stretch)
		return;
	const float shown_width = (float)v.height * aspect;
	const float x = stretch || shown_width >= (float)v.width ? 1.0f : shown_width / (float)v.width;
	// Clip space is y up; texture v = 0 is the first row (docs/GUIDE.md, "Textures, render targets and resolves").
	const float quad[VERTICES * VERTEX_FLOATS] = {
		-x, 1.0f, 0.0f, 0.0f, //
		x, 1.0f, u, 0.0f,     //
		-x, -1.0f, 0.0f, vv,  //
		x, -1.0f, u, vv,      //
	};
	xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	write_gpu(v.quad, quad, VERTICES * VERTEX_FLOATS);
	v.quad_u = u;
	v.quad_v = vv;
	v.quad_aspect = aspect;
	v.quad_stretch = stretch;
}

// A texture's first width x height texels on the screen.
static void show(
	const XsdkTexture *texture, uint32_t width, uint32_t height, float aspect, bool smooth, bool stretch)
{
	fit_quad(texture, width, height, aspect, stretch);
	xsdk_gpu_set_shaders(&v.vertex, &v.pixel);
	xsdk_built_shader_set_literals(&blit_vert);
	xsdk_built_shader_set_literals(&blit_frag);
	xsdk_gpu_set_texture(BLIT_FRAG_SAMPLER_0_0, texture, smooth ? &v.smooth : &v.sharp);
	xsdk_gpu_set_vertices(0, xsdk_gpu_address(v.quad), QUAD_BYTES);
	xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_STRIP, VERTICES);
}

static void upload(XsdkTexture *texture, const void *data, int rows, uint32_t row_bytes)
{
	if (rows <= 0)
		return;
	xsdk_texture_upload_rows(texture, 0, 0, (uint32_t)rows, data, row_bytes);
	xsdk_gpu_invalidate(texture->address, texture->size_bytes);
}

// Video memory: the rows of 256 words that differ from what the texture holds, in runs.
static void upload_video(Tables *t, const SmwPicture *p, uint32_t copy)
{
	if (t->video_serial[copy] == p->video_serial[copy])
		return;
	const bool all = !t->video_serial[copy];
	const uint16_t *const now = p->video[copy];
	uint16_t *const held = t->held[copy];
	bool changed = false;
	for (uint32_t row = 0, first = 0; row <= VIDEO_ROWS; row++) {
		if (row < VIDEO_ROWS && (all || memcmp(&held[row * 256], &now[row * 256], 512)))
			continue;
		if (row > first) {
			memcpy(&held[first * 256], &now[first * 256], (row - first) * 512);
			xsdk_texture_upload_rows(&t->video[copy], 0, first, row - first, &now[first * 256], 512);
			changed = true;
		}
		first = row + 1;
	}
	if (changed)
		xsdk_gpu_invalidate(t->video[copy].address, t->video[copy].size_bytes);
	t->video_serial[copy] = p->video_serial[copy];
}

static void draw_picture(const SmwPicture *p)
{
	Tables *const t = &v.tables[v.next_tables];
	v.next_tables = (v.next_tables + 1) % TEXTURES;
	upload(&t->lines, p->lines, SMW_LINES, sizeof p->lines[0]);
	upload(&t->sprites, p->sprites, p->sprite_rows, sizeof p->sprites[0]);
	upload(&t->masks, p->masks, p->mask_rows, sizeof p->masks[0]);
	upload(&t->palettes, p->palettes, p->palette_rows, sizeof p->palettes[0]);
	if (p->any_pixels)
		upload(&t->pixels, p->pixels, SMW_LINES, sizeof p->pixels[0]);

	// Past the display's own colour and depth, so this leaves what the display's last resolve cleared
	const uint32_t tile = 2 * xsdk_gpu_target_tiles(v.width, v.height);
	xsdk_gpu_set_target_at(256, SMW_LINES, tile, tile + xsdk_gpu_target_tiles(256, SMW_LINES));
	// Lines alike in kind and video memory go in one draw. Edges sit between pixel centres, a quarter pixel up and left
	// of the lines', so the rasteriser's rule for a centre on an edge never comes into it.
	const float left = -1.0f - 0.25f / 128.0f, right = 1.0f - 0.25f / 128.0f;
	uint32_t count = 0;
	for (uint32_t y = 0, end; y < SMW_LINES; y = end, count++) {
		const uint32_t kind = p->kind[y], copy = p->vram[y];
		for (end = y + 1; end < SMW_LINES && p->kind[end] == kind && p->vram[end] == copy; end++) {
		}
		const float top = 1.0f - ((float)y - 0.25f) / 112.0f, bottom = 1.0f - ((float)end - 0.25f) / 112.0f;
		const float corners[BAND_FLOATS] = { left, top, right, top, left, bottom, right, bottom };
		volatile uint32_t *const band = &t->bands[count * BAND_FLOATS];
		write_gpu(band, corners, BAND_FLOATS);
		xsdk_gpu_set_shaders(&v.band, &v.line[kind]);
		xsdk_built_shader_set_literals(&ppu_vert);
		xsdk_built_shader_set_literals(line_shaders[kind]);
		if (kind == SMW_LINE_PIXELS)
			xsdk_gpu_set_texture(PPU_PIXELS_FRAG_SAMPLER_0_0, &t->pixels, &v.sharp);
		else {
			upload_video(t, p, copy);
			_Static_assert((int)PPU_TILES_FRAG_SAMPLER_0_4 == (int)PPU_MODE7_FRAG_SAMPLER_0_4, "the two take the same slots");
			xsdk_gpu_set_texture(PPU_TILES_FRAG_SAMPLER_0_0, &t->video[copy], &v.sharp);
			xsdk_gpu_set_texture(PPU_TILES_FRAG_SAMPLER_0_1, &t->lines, &v.sharp);
			xsdk_gpu_set_texture(PPU_TILES_FRAG_SAMPLER_0_2, &t->sprites, &v.sharp);
			xsdk_gpu_set_texture(PPU_TILES_FRAG_SAMPLER_0_3, &t->masks, &v.sharp);
			xsdk_gpu_set_texture(PPU_TILES_FRAG_SAMPLER_0_4, &t->palettes, &v.sharp);
		}
		xsdk_gpu_set_vertices(0, xsdk_gpu_address(band), BAND_FLOATS * sizeof(float));
		xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_STRIP, VERTICES);
	}
	xsdk_gpu_resolve_texture(&v.picture, 0xFF000000);
	xsdk_gpu_set_target(v.width, v.height);
	v.drawn = p->serial;
}

void x360_video_picture(const SmwPicture *picture, float aspect, bool smooth, bool stretch)
{
	if (!picture->serial)
		return; // no picture yet
	if (picture->serial != v.drawn)
		draw_picture(picture);
	show(&v.picture, 256, SMW_LINES, aspect, smooth, stretch);
}

void x360_video_screen(const uint32_t *pixels, uint32_t width, uint32_t height, uint32_t stride, float aspect,
	bool smooth, bool stretch)
{
	if (!width || !height || width > TEXTURE_WIDTH || height > TEXTURE_HEIGHT)
		return;
	XsdkTexture *const texture = &v.textures[v.next];
	v.next = (v.next + 1) % TEXTURES;
	for (uint32_t y = 0; y < height; y++)
		memcpy(&v.staging[(size_t)y * TEXTURE_WIDTH], &pixels[(size_t)y * stride], (size_t)width * 4);
	xsdk_texture_upload_rows(texture, 0, 0, height, v.staging, TEXTURE_WIDTH * 4);
	xsdk_gpu_invalidate(texture->address, texture->size_bytes);
	show(texture, width, height, aspect, smooth, stretch);
}

void x360_video_text(int32_t x, int32_t y, uint32_t scale, uint32_t argb, const char *utf8)
{
	xsdk_text_draw(x, y, scale, argb, utf8);
}

void x360_video_end(uint32_t clear_argb)
{
	xsdk_gpu_resolve(v.address, v.width, v.height, clear_argb);
	xsdk_present_end();
}
