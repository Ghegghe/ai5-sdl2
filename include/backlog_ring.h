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


#ifndef AI5_BACKLOG_RING_H
#define AI5_BACKLOG_RING_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The ring of backlog entries (backlog.c), shared by the backlog of the game's
 * scripts and the native backlog (backlog_native.c). Only for those two files.
 *
 * A circular buffer of entries. Each entry is a piece of mes code (the text
 * statements, and system calls if FLAG_LOG_SYS is on), plus, in the native
 * backlog, its own marks (BACKLOG_ESC in backlog.h).
 *
 * XXX: `head == tail` is a valid non-empty state. A boolean is used to
 *      distinguish the actual empty state.
 */
struct backlog_entry {
	unsigned ptr;
	bool present;
	bool has_voice;
};

struct backlog_ring {
	struct backlog_entry *entries;
	uint8_t *data;
	unsigned nr;
	unsigned data_size;
	unsigned head;
	unsigned tail;
	bool empty;
	// an entry that does not fit is cut (native), instead of a VM error
	bool cut_long_entries;
};

/*
 * The ring the VM writes to: the scripts' one (in the VM memory), unless the
 * native backlog takes its own at start (backlog_native_init). Chosen once.
 */
void backlog_ring_use(struct backlog_ring *r);
// slot of entry `no` (0 = the oldest), and its data
unsigned backlog_ring_slot(const struct backlog_ring *r, unsigned no);
uint8_t *backlog_ring_data(const struct backlog_ring *r, unsigned slot);

#endif // AI5_BACKLOG_RING_H
