/* Copyright (C) 2024 Nunuhara Cabbage <nunuhara@haniwa.technology>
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

#ifndef AI5_BACKLOG_H
#define AI5_BACKLOG_H

#include <stdbool.h>
#include <stdint.h>

void backlog_clear(void);
void backlog_prepare_old(void);
void backlog_prepare(void);
void backlog_commit_old(void);
void backlog_commit(void);
unsigned backlog_count(void);
uint32_t backlog_get_pointer(unsigned no);
bool backlog_has_voice(unsigned no);
void backlog_set_has_voice(void);
void backlog_push_byte(uint8_t b);

// native backlog (BACKLOG=1): driven by the engine, for games without one
bool backlog_native_supported(void);
void backlog_native_init(unsigned nr_entries);
bool backlog_native_enabled(void);
void backlog_native_text(void);
void backlog_native_hold(bool hold);
void backlog_native_commit(void);
void backlog_native_clear(void);
void backlog_native_mute(bool mute);
bool backlog_native_muted(void);
void backlog_native_newline(void);
void backlog_native_color(void);
void backlog_native_voice(const char *name);
unsigned backlog_native_count(void);
const uint8_t *backlog_native_entry(unsigned no, unsigned *len);
const char *backlog_native_entry_voice(unsigned no);

// marks inside a native entry: BACKLOG_ESC, then what it marks (never a byte of
// Shift-JIS text, nor a text statement)
#define BACKLOG_ESC 0xff
#define BACKLOG_NEWLINE 'n'
#define BACKLOG_COLOR 'c' // then red, green, blue

// the backlog screen (backlog_view.c)
void backlog_view_reset(bool *up_was_down);
bool backlog_view_check(bool up_key, bool *up_was_down);
void backlog_view_draw(void);
bool backlog_view_is_open(void);

#endif // AI5_BACKLOG_H
