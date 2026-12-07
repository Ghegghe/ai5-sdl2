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

#ifndef AI5_AUTOMODE_H
#define AI5_AUTOMODE_H

#include <stdbool.h>

#include "audio.h"
#include "input.h"

// auto mode (AUTOMODE=1): the text goes on by itself, A switches it on and off
bool automode_is_on(void);
void automode_off(void);
void automode_key_reset(bool *a_was_down);
void automode_key_check(bool *a_was_down);

// what the engine tells it: a character written, a sound played
void automode_char(void);
void automode_voice(enum audio_channel ch);
void automode_sound(enum audio_channel ch);

// a wait for a click: start, end, and whether the page can go on by itself
void automode_wait_start(void);
void automode_wait_end(void);
bool automode_ready(void);

// the next wait for a click returns at once (the click the engine gives to an
// empty menu)
void automode_skip_next_wait(bool skip);
bool automode_take_skip(void);

// the key that turns the page now (click, Enter, or space with SPACEADVANCE), or
// INPUT_NONE
enum input_event_type automode_advance_key(void);

// the AUTO label, drawn by gfx_update
void automode_draw(void);

#endif // AI5_AUTOMODE_H
