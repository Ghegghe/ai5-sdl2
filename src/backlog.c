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

/*
 * The backlog of the games whose scripts have one (the Windows games of elf):
 * the engine gives the functions (System.function[18]/[19] and the text
 * statements with logging), the scripts decide when to open it and draw it.
 * The ring of entries lives here (backlog_ring.h). The backlog driven by the
 * engine itself, for games without one in their scripts, is in
 * backlog_native.c and uses the same ring code.
 */

#include <string.h>

#include "nulib.h"
#include "ai5.h"
#include "ai5/mes.h"

#include "backlog.h"
#include "backlog_ring.h"
#include "game.h"
#include "memory.h"
#include "vm.h"

#if 0
#define BACKLOG_LOG(...) NOTICE(__VA_ARGS__)
#else
#define BACKLOG_LOG(...)
#endif

// the backlog driven by the game's scripts (System.function[18]/[19]); it lives
// in the VM memory, where the scripts read it
static struct backlog_entry script_entries[MEMORY_BACKLOG_NR_ENTRIES];
static struct backlog_ring script_ring = {
	.entries = script_entries,
	.data = memory.backlog,
	.nr = MEMORY_BACKLOG_NR_ENTRIES,
	.data_size = MEMORY_BACKLOG_DATA_SIZE,
	.empty = true,
};

static struct backlog_ring *ring = &script_ring;

void backlog_ring_use(struct backlog_ring *r)
{
	ring = r;
}

unsigned backlog_ring_slot(const struct backlog_ring *r, unsigned no)
{
	return (r->tail + no) % r->nr;
}

uint8_t *backlog_ring_data(const struct backlog_ring *r, unsigned slot)
{
	return r->data + slot * r->data_size;
}

static inline uint8_t *backlog_data(unsigned no)
{
	return backlog_ring_data(ring, no);
}

static unsigned translate_index(unsigned no)
{
	return backlog_ring_slot(ring, no);
}

void backlog_clear(void)
{
	BACKLOG_LOG("backlog_clear()");
	memset(ring->entries, 0, ring->nr * sizeof(struct backlog_entry));
	memset(ring->data, 0, ring->nr * ring->data_size);
	ring->head = 0;
	ring->tail = 0;
	ring->empty = true;
}

void backlog_prepare_old(void)
{
	if (!vm_flag_is_on(FLAG_LOG_ENABLE) || vm_flag_is_on(FLAG_LOG_TEXT) || vm_flag_is_on(FLAG_LOG))
		return;

	BACKLOG_LOG("backlog_prepare_old()");

	if (ring->entries[ring->head].present) {
		ring->head = (ring->head + 1) % ring->nr;
		if (ring->head == ring->tail) {
			ring->tail = (ring->tail + 1) % ring->nr;
		}
	}

	ring->entries[ring->head].ptr = 0;
	ring->entries[ring->head].present = true;
	ring->entries[ring->head].has_voice = false;
	ring->empty = false;
	vm_flag_on(FLAG_LOG_TEXT);
}

void backlog_prepare(void)
{
	if (!vm_flag_is_on(FLAG_LOG_ENABLE) || vm_flag_is_on(FLAG_LOG_TEXT))
		return;

	BACKLOG_LOG("backlog_prepare()");

	if (ring->head == ring->tail && !ring->empty) {
		ring->tail = (ring->tail + 1) % ring->nr;
	}

	ring->entries[ring->head].ptr = 0;
	ring->entries[ring->head].present = false;
	ring->entries[ring->head].has_voice = false;
	vm_flag_on(FLAG_LOG_TEXT);
}

void backlog_commit_old(void)
{
	if (!vm_flag_is_on(FLAG_LOG_ENABLE))
		return;

	BACKLOG_LOG("backlog_commit_old()");
	vm_flag_off(FLAG_LOG_TEXT);
	vm_flag_off(FLAG_LOG);
}

void backlog_commit(void)
{
	if (!vm_flag_is_on(FLAG_LOG_ENABLE) || !vm_flag_is_on(FLAG_LOG_TEXT))
		return;

	BACKLOG_LOG("backlog_commit()");
	ring->entries[ring->head].present = 1;
	ring->head = (ring->head + 1) % ring->nr;
	ring->empty = false;
	vm_flag_off(FLAG_LOG_TEXT);
}

unsigned backlog_count(void)
{
	if (ring->empty || !ring->entries[ring->tail].present)
		return 0;
	unsigned count = 0;
	unsigned i = ring->tail;
	do {
		count++;
		i = (i + 1) % ring->nr;
	} while (i != ring->tail && ring->entries[i].present);
	BACKLOG_LOG("backlog_count() -> %u", count);
	return count;
}

uint32_t backlog_get_pointer(unsigned no)
{
	BACKLOG_LOG("backlog_get_pointer(%u)", no);
	if (ring != &script_ring) {
		WARNING("Backlog pointer requested with the native backlog");
		return 0;
	}
	if (no >= ring->nr) {
		WARNING("Invalid backlog index: %u", no);
		return 0;
	}
	no = translate_index(no);
	if (!ring->entries[no].present)
		return 0;
	return offsetof(struct memory, backlog) + no * ring->data_size;
}

bool backlog_has_voice(unsigned no)
{
	BACKLOG_LOG("backlog_has_voice(%u)", no);
	if (no >= ring->nr) {
		WARNING("Invalid backlog index: %u", no);
		return 0;
	}
	no = translate_index(no);
	if (!ring->entries[no].present)
		return 0;
	return ring->entries[no].has_voice;
}

void backlog_set_has_voice(void)
{
	BACKLOG_LOG("backlog_set_has_voice()");
	ring->entries[ring->head].has_voice = true;
}

void backlog_push_byte(uint8_t b)
{
	struct backlog_entry *e = &ring->entries[ring->head];
	if (ring->cut_long_entries && e->ptr + 1 >= ring->data_size) {
		// a page that does not fit is cut, not an error (keeps the terminator)
		WARNING("Backlog entry too long: text cut");
		return;
	}
	if (e->ptr >= ring->data_size)
		VM_ERROR("Backlog buffer overflow");

	uint8_t *data = backlog_data(ring->head);
	data[e->ptr++] = b;
	data[e->ptr] = 0;
}
