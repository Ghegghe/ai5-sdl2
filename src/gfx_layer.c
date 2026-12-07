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
 * The engine's layer over the screen (see gfx_layer.h): the order in which its
 * pieces are drawn, and the functions they share.
 */

#include <SDL.h>

#include "nulib.h"
#include "ai5.h"

#include "automode.h"
#include "backlog.h"
#include "game.h"
#include "gfx_layer.h"
#include "gfx_private.h"

/*
 * The order, from the bottom:
 *   1. the game's own retouches (YU-NO: its full screen text window), which may
 *      hide the text window while the backlog is open;
 *   2. the "continues" mark of AUTOPAGEMARK, not over a hidden text window;
 *   3. the auto mode mark;
 *   4. the backlog, over everything.
 */
void gfx_layer_draw(void)
{
	const bool backlog_open = backlog_view_is_open();
	const bool window_hidden = game->draw_layer && game->draw_layer(backlog_open);
	gfx_page_mark_draw(!window_hidden);
	automode_draw();
	backlog_view_draw();
}

void gfx_layer_dim(const SDL_Rect *r, uint8_t alpha)
{
	if (!alpha)
		return;
	SDL_CALL(SDL_SetRenderDrawBlendMode, gfx.renderer, SDL_BLENDMODE_BLEND);
	SDL_CALL(SDL_SetRenderDrawColor, gfx.renderer, 0, 0, 0, alpha);
	SDL_CALL(SDL_RenderFillRect, gfx.renderer, r);
	SDL_CALL(SDL_SetRenderDrawColor, gfx.renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);
	SDL_CALL(SDL_SetRenderDrawBlendMode, gfx.renderer, SDL_BLENDMODE_NONE);
}

SDL_Surface *gfx_layer_surface(int w, int h)
{
	SDL_Surface *s;
	SDL_CTOR(SDL_CreateRGBSurfaceWithFormat, s, 0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
	SDL_CALL(SDL_FillRect, s, NULL, 0);
	return s;
}

void gfx_layer_fill(SDL_Surface *s, const SDL_Rect *r, SDL_Color c)
{
	// premultiplied: the color counts as much as its alpha
	const uint8_t red = c.r * c.a / 255, green = c.g * c.a / 255, blue = c.b * c.a / 255;
	SDL_CALL(SDL_FillRect, s, r, SDL_MapRGBA(s->format, red, green, blue, c.a));
}

// ordinary blending: dst = src * src alpha + dst * (1 - src alpha)
void gfx_layer_texture_mode(SDL_Texture *t)
{
	SDL_CALL(SDL_SetTextureBlendMode, t, SDL_BLENDMODE_BLEND);
}

/*
 * The picture is premultiplied, the texture is not: each color is divided back
 * by its alpha (in place: s is changed), and the texture blends as usual. No
 * custom blend mode, so it works with any renderer.
 */
SDL_Texture *gfx_layer_texture(SDL_Surface *s)
{
	SDL_CALL(SDL_LockSurface, s);
	for (int y = 0; y < s->h; y++) {
		uint32_t *p = (uint32_t*)((uint8_t*)s->pixels + y * s->pitch);
		for (int x = 0; x < s->w; x++) {
			const uint32_t a = p[x] >> 24;
			if (a == 0 || a == 255)
				continue;
			const uint32_t r = min(255u, ((p[x] >> 16) & 0xff) * 255 / a);
			const uint32_t g = min(255u, ((p[x] >> 8) & 0xff) * 255 / a);
			const uint32_t b = min(255u, (p[x] & 0xff) * 255 / a);
			p[x] = (a << 24) | (r << 16) | (g << 8) | b;
		}
	}
	SDL_UnlockSurface(s);
	SDL_Texture *t;
	SDL_CTOR(SDL_CreateTextureFromSurface, t, gfx.renderer, s);
	gfx_layer_texture_mode(t);
	return t;
}

void gfx_layer_copy(SDL_Texture *t, const SDL_Rect *dst)
{
	SDL_CALL(SDL_RenderCopy, gfx.renderer, t, NULL, dst);
}
