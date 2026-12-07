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

#ifndef AI5_GFX_LAYER_H
#define AI5_GFX_LAYER_H

#include <stdbool.h>
#include <stdint.h>
#include <SDL.h>

/*
 * The engine's layer over the screen.
 *
 * The game draws on its own surfaces (8 bit, palette: no transparency). At each
 * frame gfx_update copies the screen surface to the renderer, which has true
 * colors and blending, and then draws this layer over it. What the engine adds
 * (marks, the backlog, a game's retouches) is drawn here and only here: the
 * game's surfaces are never touched, and nothing has to be put back when a
 * thing stops being drawn.
 *
 * Pictures of the layer are built premultiplied (each color already multiplied
 * by its alpha): then a picture made of blended pieces (text with its shadow on
 * a transparent surface) keeps the right edges, instead of darkening them twice.
 *   - make one with gfx_layer_surface (all transparent);
 *   - draw on it with gfx_layer_fill, ui_frame_make pieces, or SDL_BlitSurface
 *     of ordinary pictures with alpha (glyphs): the result stays premultiplied;
 *   - turn it into a texture with gfx_layer_texture (which makes it ordinary
 *     again) and draw it with gfx_layer_copy.
 */

// the whole layer, in its fixed order (gfx_layer.c); called by gfx_update
void gfx_layer_draw(void);

// black over r, alpha 0-255 (0 = nothing, 255 = black)
void gfx_layer_dim(const SDL_Rect *r, uint8_t alpha);

// a transparent w x h picture for the layer (ARGB8888)
SDL_Surface *gfx_layer_surface(int w, int h);
// fill r of a layer picture with c (c.a = its alpha); NULL = all of it
void gfx_layer_fill(SDL_Surface *s, const SDL_Rect *r, SDL_Color c);
// a texture from a layer picture (s is changed: free it after)
SDL_Texture *gfx_layer_texture(SDL_Surface *s);
// the blending of the layer, for a texture made elsewhere (streaming, with
// ordinary alpha)
void gfx_layer_texture_mode(SDL_Texture *t);
// draw a texture of the layer at dst (NULL: the whole screen)
void gfx_layer_copy(SDL_Texture *t, const SDL_Rect *dst);

#endif // AI5_GFX_LAYER_H
