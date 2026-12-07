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

#ifndef AI5_UI_FRAME_H
#define AI5_UI_FRAME_H

#include <stdbool.h>

struct SDL_Surface;

struct ui_frame_insets {
	int l, t, r, b;
};

// the game's own box (game->ui_frame) is there and could be read
bool ui_frame_available(void);
// the width of its borders
struct ui_frame_insets ui_frame_insets(void);
// a w x h box (ARGB8888); the inside is the game's pattern if fill, otherwise
// transparent
struct SDL_Surface *ui_frame_make(int w, int h, bool fill);

#endif // AI5_UI_FRAME_H
