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

#include <stdlib.h>
#include <string.h>

#include "nulib.h"
#include "nulib/string.h"
#include "ai5.h"
#include "ai5/mes.h"

#include "backlog.h"
#include "charmap.h"
#include "game.h"
#include "gfx.h"
#include "memory.h"
#include "vm.h"

#if 0
#define BACKLOG_LOG(...) NOTICE(__VA_ARGS__)
#else
#define BACKLOG_LOG(...)
#endif

struct backlog_entry {
	unsigned ptr;
	bool present;
	bool has_voice;
};

/*
 * A circular buffer of entries. Each entry is a piece of mes code (the text
 * statements, and system calls if FLAG_LOG_SYS is on), so it can be executed
 * again to draw the text again.
 *
 * XXX: `head == tail` is a valid non-empty state. A boolean is used to
 *      distinguish the actual empty state.
 */
struct backlog_ring {
	struct backlog_entry *entries;
	uint8_t *data;
	unsigned nr;
	unsigned data_size;
	unsigned head;
	unsigned tail;
	bool empty;
};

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

// the backlog driven by the engine (BACKLOG=1, for games without one in their
// scripts); it lives outside the VM memory
static struct backlog_ring native_ring;
static bool native = false;
static bool native_hold = false;
static unsigned native_mute = 0;
// voice file of each native entry (NULL: no voice), and the voice played before the
// text of the next entry
static char **native_voice = NULL;
static char *native_voice_pending = NULL;
// last color written in the open entry
static uint8_t native_color[3];
static bool native_color_pushed = false;

static struct backlog_ring *ring = &script_ring;

static inline uint8_t *backlog_data(unsigned no)
{
	return ring->data + no * ring->data_size;
}

static unsigned translate_index(unsigned no)
{
	return (ring->tail + no) % ring->nr;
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
	if (native) {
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
	if (native && e->ptr + 1 >= ring->data_size) {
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

/*
 * Native backlog (BACKLOG=1).
 *
 * For games whose scripts have no backlog (YU-NO): the engine opens an entry at
 * the first text after a click and closes it at the click (System.wait), in
 * place of the script calls of the games that have one. The game marks
 * FLAG_LOG_ENABLE and FLAG_LOG_TEXT as FLAG_ENGINE in its flag table.
 */

bool backlog_native_supported(void)
{
	return game->flags[FLAG_LOG_ENABLE] == FLAG_ENGINE
		&& game->flags[FLAG_LOG_TEXT] == FLAG_ENGINE;
}

void backlog_native_init(unsigned nr_entries)
{
	if (!backlog_native_supported()) {
		WARNING("BACKLOG=1: this game has no native backlog");
		return;
	}
	native_ring.nr = nr_entries;
	native_ring.data_size = MEMORY_BACKLOG_DATA_SIZE;
	native_ring.entries = xcalloc(nr_entries, sizeof(struct backlog_entry));
	native_ring.data = xcalloc(nr_entries, MEMORY_BACKLOG_DATA_SIZE);
	native_voice = xcalloc(nr_entries, sizeof(char*));
	native_ring.empty = true;
	ring = &native_ring;
	native = true;
	// FLAG_LOG goes to the engine too, so the script's flag bits are never touched
	game->flags[FLAG_LOG] = FLAG_ENGINE;
	vm_flag_on(FLAG_LOG_ENABLE);
}

bool backlog_native_enabled(void)
{
	return native;
}

// before a text statement: open an entry if none is open
void backlog_native_text(void)
{
	if (!native || native_mute || vm_flag_is_on(FLAG_LOG_TEXT))
		return;
	backlog_prepare();
	// the voice played before the text belongs to this entry
	free(native_voice[ring->head]);
	native_voice[ring->head] = native_voice_pending;
	native_voice_pending = NULL;
	// the entry starts in the color of the text now
	native_color_pushed = false;
	backlog_native_color();
}

/*
 * The color of the text (System.set_text_colors), as RGB at the time it is set:
 * the palette changes, the backlog keeps the color the player saw. A private
 * mark, BACKLOG_COLOR, then red, green, blue.
 */
void backlog_native_color(void)
{
	if (!native || native_mute || !vm_flag_is_on(FLAG_LOG_TEXT))
		return;
	uint8_t rgb[3];
	gfx_text_fg_rgb(&rgb[0], &rgb[1], &rgb[2]);
	if (native_color_pushed && !memcmp(rgb, native_color, 3))
		return;
	backlog_push_byte(BACKLOG_ESC);
	backlog_push_byte(BACKLOG_COLOR);
	for (int i = 0; i < 3; i++)
		backlog_push_byte(rgb[i]);
	memcpy(native_color, rgb, 3);
	native_color_pushed = true;
}

/*
 * A line break of the script (`line 0;`) inside an entry. Entries are only read by
 * the engine (backlog_native_entry), so it is a private mark, BACKLOG_NEWLINE, that
 * cannot be a byte of a text statement.
 */
void backlog_native_newline(void)
{
	if (!native || native_mute || !vm_flag_is_on(FLAG_LOG_TEXT))
		return;
	backlog_push_byte(BACKLOG_ESC);
	backlog_push_byte(BACKLOG_NEWLINE);
}

/*
 * A voice file played by the script (the game decides which sound effects are
 * voices). It goes with the open entry, or with the next one if none is open:
 * the voice comes before its text.
 */
void backlog_native_voice(const char *name)
{
	if (!native || native_mute)
		return;
	if (vm_flag_is_on(FLAG_LOG_TEXT)) {
		if (!native_voice[ring->head])
			native_voice[ring->head] = xstrdup(name);
		return;
	}
	free(native_voice_pending);
	native_voice_pending = xstrdup(name);
}

// entries for the viewer: the closed ones, then the open one if it has text
unsigned backlog_native_count(void)
{
	if (!native)
		return 0;
	unsigned count = backlog_count();
	if (vm_flag_is_on(FLAG_LOG_TEXT) && ring->entries[ring->head].ptr > 0)
		count++;
	return count;
}

// entry `no` (0 = the oldest): its data and length
const uint8_t *backlog_native_entry(unsigned no, unsigned *len)
{
	no = translate_index(no);
	*len = ring->entries[no].ptr;
	return backlog_data(no);
}

const char *backlog_native_entry_voice(unsigned no)
{
	return native_voice[translate_index(no)];
}

/*
 * While a menu runs (menuexec), its text is not a line of dialogue: the entries
 * are drawn by the script's menu procedures. Text is not logged, but a click
 * still closes the open entry (YU-NO waits for the click of full screen pages
 * in an empty menu). Nested menus count.
 */
void backlog_native_mute(bool mute)
{
	if (!native)
		return;
	if (mute)
		native_mute++;
	else if (native_mute)
		native_mute--;
}

bool backlog_native_muted(void)
{
	return native_mute > 0;
}

// while true, a click does not close the entry (the extra pages of AUTOPAGE)
void backlog_native_hold(bool hold)
{
	native_hold = hold;
}

static void backlog_native_dump(unsigned no);

// at a click: close the open entry
void backlog_native_commit(void)
{
	if (!native || native_hold)
		return;
	if (!vm_flag_is_on(FLAG_LOG_TEXT)) {
		// a voice with no text before the click is not kept for the next entry
		free(native_voice_pending);
		native_voice_pending = NULL;
		return;
	}
	unsigned no = ring->head;
	backlog_commit();
	if (config.texthook_stdout)
		backlog_native_dump(no);
}

// when a save is loaded: the old text does not belong to the new game
void backlog_native_clear(void)
{
	if (!native)
		return;
	vm_flag_off(FLAG_LOG_TEXT);
	vm_flag_off(FLAG_LOG);
	native_mute = 0;
	backlog_clear();
	for (unsigned i = 0; i < ring->nr; i++) {
		free(native_voice[i]);
		native_voice[i] = NULL;
	}
	free(native_voice_pending);
	native_voice_pending = NULL;
}

/*
 * Debug: print an entry (with --texthook-stdout). Text statements as UTF-8 in
 * quotes, any other byte in hex.
 */
static void backlog_native_dump(unsigned no)
{
	const uint8_t *data = ring->data + no * ring->data_size;
	const unsigned len = ring->entries[no].ptr;
	const uint8_t zen = mes_code_tables.stmt_op_to_int[MES_STMT_ZENKAKU];
	const uint8_t han = mes_code_tables.stmt_op_to_int[MES_STMT_HANKAKU];

	string out = string_new("");
	char hex[8];
	unsigned i = 0;
	while (i < len) {
		if (data[i] == BACKLOG_ESC && i + 4 < len && data[i+1] == BACKLOG_COLOR) {
			snprintf(hex, sizeof(hex), "#%02x%02x%02x", data[i+2], data[i+3], data[i+4]);
			out = string_concat_cstring(out, "[colore ");
			out = string_concat_cstring(out, hex);
			out = string_concat_cstring(out, "] ");
			i += 5;
		} else if (data[i] == BACKLOG_ESC && i + 1 < len) {
			out = string_concat_cstring(out, data[i+1] == BACKLOG_NEWLINE ? "[a capo] " : "[?] ");
			i += 2;
		} else if ((data[i] == zen || data[i] == han) && i + 1 < len) {
			unsigned start = ++i;
			while (i < len && data[i])
				i++;
			string utf8 = charmap_sjis_cstring_to_utf8((const char*)data + start, i - start);
			out = string_concat_cstring(out, "\"");
			out = string_concat(out, utf8);
			out = string_concat_cstring(out, "\" ");
			string_free(utf8);
			i++; // terminator
		} else {
			snprintf(hex, sizeof(hex), "%02x ", data[i]);
			out = string_concat_cstring(out, hex);
			i++;
		}
	}
	NOTICE("BACKLOG[%u] (%u bytes)%s%s: %s", backlog_count(), len,
			native_voice[no] ? " voice " : "", native_voice[no] ? native_voice[no] : "", out);
	string_free(out);
}
