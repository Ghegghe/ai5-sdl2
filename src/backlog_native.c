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
 * The native backlog (BACKLOG=1): the lines of dialogue recorded by the engine,
 * for games whose scripts have no backlog (YU-NO). The scripts are not
 * touched; the engine hooks where the text goes through it:
 *
 *   - a text statement (vm.c, vm_stmt_*_new_log): opens an entry if none is
 *     open (backlog_native_text), then the VM writes the statement in it, as
 *     for the scripts' backlog (FLAG_LOG_ENABLE, FLAG_LOG_TEXT and FLAG_LOG are
 *     the engine's own flags here, FLAG_ENGINE);
 *   - a line break of the script, `line 0;` (vm.c, vm_stmt_line):
 *     backlog_native_newline;
 *   - a text color (text.c, gfx_text_set_colors): backlog_native_color;
 *   - a voice (yuno.c, yuno_audio: sound effects VOICE_*): backlog_native_voice;
 *   - the click (sys.c, sys_wait): closes the entry, backlog_native_commit;
 *     not in the extra pages of AUTOPAGE (vm.c, text_newline:
 *     backlog_native_hold), which stay in the same entry;
 *   - a menu (menu.c, menu_exec): its text is not recorded,
 *     backlog_native_mute;
 *   - a saved game loaded (savedata.c, yuno.c): backlog_native_clear.
 *
 * The entries are read by the backlog screen (backlog_view.c) with
 * backlog_native_count / _entry / _entry_voice.
 */

#include <stdlib.h>
#include <string.h>

#include "nulib.h"
#include "nulib/string.h"
#include "ai5.h"
#include "ai5/mes.h"

#include "backlog.h"
#include "backlog_ring.h"
#include "charmap.h"
#include "game.h"
#include "gfx.h"
#include "memory.h"
#include "vm.h"

static struct backlog_ring native_ring;
static bool native = false;
static bool native_hold = false;
static unsigned native_mute = 0;
// voice file of each entry (NULL: no voice), and the voice played before the
// text of the next entry
static char **native_voice = NULL;
static char *native_voice_pending = NULL;
// last color written in the open entry
static uint8_t native_color[3];
static bool native_color_pushed = false;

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
	native_ring.cut_long_entries = true;
	backlog_ring_use(&native_ring);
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
	free(native_voice[native_ring.head]);
	native_voice[native_ring.head] = native_voice_pending;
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
		if (!native_voice[native_ring.head])
			native_voice[native_ring.head] = xstrdup(name);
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
	if (vm_flag_is_on(FLAG_LOG_TEXT) && native_ring.entries[native_ring.head].ptr > 0)
		count++;
	return count;
}

// entry `no` (0 = the oldest): its data and length
const uint8_t *backlog_native_entry(unsigned no, unsigned *len)
{
	no = backlog_ring_slot(&native_ring, no);
	*len = native_ring.entries[no].ptr;
	return backlog_ring_data(&native_ring, no);
}

const char *backlog_native_entry_voice(unsigned no)
{
	return native_voice[backlog_ring_slot(&native_ring, no)];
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
	unsigned no = native_ring.head;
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
	for (unsigned i = 0; i < native_ring.nr; i++) {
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
	const uint8_t *data = backlog_ring_data(&native_ring, no);
	const unsigned len = native_ring.entries[no].ptr;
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
