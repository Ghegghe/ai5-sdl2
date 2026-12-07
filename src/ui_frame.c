/* Copyright (C) 2026
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <http://gnu.org/licenses/>.
 */

/*
 * The game's own box (game->ui_frame, e.g. SWAKU2.GP8 in YU-NO) for the boxes
 * the engine draws by itself: the native backlog and the auto mode mark.
 *
 * The picture is a small box: corners, borders and an inside, with the mask
 * color as transparent. It is stretched to any size by repeating the borders
 * and the inside ("9-slice"). The borders are found from the picture itself:
 * the inside is where the mask color starts on the middle row and column.
 */

#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "nulib.h"
#include "ai5.h"
#include "ai5/cg.h"

#include "asset.h"
#include "game.h"
#include "gfx_layer.h"
#include "gfx_private.h"
#include "ui_frame.h"

static bool tried = false;
static SDL_Surface *piece = NULL; // ARGB8888, mask color = transparent
static struct ui_frame_insets in;
static int tile_w, tile_h; // the part of the inside that is repeated

static uint32_t piece_px(int x, int y)
{
	return ((uint32_t*)((uint8_t*)piece->pixels + y * piece->pitch))[x];
}

static void load(void)
{
	tried = true;
	if (!game->ui_frame || game->bpp != 8)
		return;
	// loading a CG records its name (saved games): keep the game's one
	char *saved_name = asset_cg_name ? xstrdup(asset_cg_name) : NULL;
	struct cg *cg = asset_cg_load(game->ui_frame);
	free(asset_cg_name);
	asset_cg_name = saved_name;
	if (!cg) {
		WARNING("Failed to load UI frame \"%s\"", game->ui_frame);
		return;
	}
	if (!cg->palette || cg->metrics.w < 3 || cg->metrics.h < 3) {
		cg_free(cg);
		return;
	}

	// the picture's own colors (not the screen's, which may be fading); the
	// color of the top left corner is the transparent one
	const int w = cg->metrics.w, h = cg->metrics.h;
	const uint8_t mask = cg->pixels[0];
	SDL_CTOR(SDL_CreateRGBSurfaceWithFormat, piece, 0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	for (int y = 0; y < h; y++) {
		uint32_t *dst = (uint32_t*)((uint8_t*)piece->pixels + y * piece->pitch);
		for (int x = 0; x < w; x++) {
			uint8_t i = cg->pixels[y * w + x];
			const uint8_t *c = cg->palette + i * 4; // BGRx
			dst[x] = i == mask ? 0 : (0xffu << 24) | (c[2] << 16) | (c[1] << 8) | c[0];
		}
	}
	cg_free(cg);

	// the inside: from the first to the last transparent pixel of the two
	// middle rows and columns (the inside may be a checker pattern)
	int x0 = w, x1 = -1, y0 = h, y1 = -1;
	for (int x = 1; x < w - 1; x++) {
		if (!piece_px(x, h / 2) || !piece_px(x, h / 2 - 1)) {
			x0 = min(x0, x);
			x1 = x + 1;
		}
	}
	for (int y = 1; y < h - 1; y++) {
		if (!piece_px(w / 2, y) || !piece_px(w / 2 - 1, y)) {
			y0 = min(y0, y);
			y1 = y + 1;
		}
	}
	if (x1 <= x0 || y1 <= y0) {
		WARNING("UI frame \"%s\": no inside", game->ui_frame);
		SDL_FreeSurface(piece);
		piece = NULL;
		return;
	}
	in = (struct ui_frame_insets) { x0, y0, w - x1, h - y1 };
	// what is repeated: a multiple of 4 pixels, so that the patterns of the
	// borders (period 2 or 4) go on without a seam
	tile_w = (x1 - x0) >= 4 ? (x1 - x0) & ~3 : x1 - x0;
	tile_h = (y1 - y0) >= 4 ? (y1 - y0) & ~3 : y1 - y0;
}

bool ui_frame_available(void)
{
	if (!tried)
		load();
	return piece != NULL;
}

struct ui_frame_insets ui_frame_insets(void)
{
	if (!ui_frame_available())
		return (struct ui_frame_insets) { 0, 0, 0, 0 };
	return in;
}

// fill dst (x,y,w,h) by repeating src (sx,sy,sw,sh) of the piece
static void tile(SDL_Surface *dst, int sx, int sy, int sw, int sh, int x, int y, int w, int h)
{
	if (sw <= 0 || sh <= 0)
		return;
	for (int ty = 0; ty < h; ty += sh) {
		for (int tx = 0; tx < w; tx += sw) {
			SDL_Rect src = { sx, sy, min(sw, w - tx), min(sh, h - ty) };
			SDL_Rect d = { x + tx, y + ty, src.w, src.h };
			SDL_CALL(SDL_BlitSurface, piece, &src, dst, &d);
		}
	}
}

SDL_Surface *ui_frame_make(int w, int h, bool fill)
{
	if (!ui_frame_available())
		return NULL;
	// a picture of the engine's layer: the pixels of the box are either
	// transparent or opaque, so they are already premultiplied
	SDL_Surface *s = gfx_layer_surface(w, h);
	// copy the pixels as they are, alpha included
	SDL_CALL(SDL_SetSurfaceBlendMode, piece, SDL_BLENDMODE_NONE);

	const int pw = piece->w, ph = piece->h;
	const int l = in.l, t = in.t, r = in.r, b = in.b;
	// corners
	tile(s, 0, 0, l, t, 0, 0, l, t);
	tile(s, pw - r, 0, r, t, w - r, 0, r, t);
	tile(s, 0, ph - b, l, b, 0, h - b, l, b);
	tile(s, pw - r, ph - b, r, b, w - r, h - b, r, b);
	// borders
	tile(s, l, 0, tile_w, t, l, 0, w - l - r, t);
	tile(s, l, ph - b, tile_w, b, l, h - b, w - l - r, b);
	tile(s, 0, t, l, tile_h, 0, t, l, h - t - b);
	tile(s, pw - r, t, r, tile_h, w - r, t, r, h - t - b);
	// inside
	if (fill)
		tile(s, l, t, tile_w, tile_h, l, t, w - l - r, h - t - b);
	return s;
}
