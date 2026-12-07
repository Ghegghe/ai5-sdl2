/* Copyright (C) 2023 Nunuhara Cabbage <nunuhara@haniwa.technology>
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

#include <string.h>

#include "nulib.h"
#include "ai5/mes.h"

#include "automode.h"
#include "backlog.h"
#include "click_wait.h"
#include "game.h"
#include "input.h"
#include "memory.h"
#include "menu.h"
#include "texthook.h"
#include "vm.h"

static bool menu_initialized = false;
static int menu_index = 0;

// table mapping menu numbers (defmenu argument) to address indices
static unsigned menu_no_to_index_table[MEMORY_MENU_ENTRY_MAX] = {0};

static unsigned count_entries(void)
{
	for (unsigned i = 0; i < MEMORY_MENU_ENTRY_MAX; i++) {
		if (!memory.menu_entry_addresses[i])
			return i;
	}
	return MEMORY_MENU_ENTRY_MAX;
}

void menu_define(unsigned menu_no, bool empty)
{
	if (!menu_initialized) {
		memset(memory.menu_entry_addresses, 0, sizeof(memory.menu_entry_addresses));
		memset(menu_no_to_index_table, 0xff, sizeof(menu_no_to_index_table));
		menu_index = 0;
		menu_initialized = true;
	}

	// XXX: if menu entry is empty, nothing is written to menu_entry_numbers
	//      or menu_entry_addresses
	if (empty)
		return;

	if (menu_index >= MEMORY_MENU_ENTRY_MAX)
		VM_ERROR("Too many menu entries");

	// compute virtual address of current IP (will be farcall'd from bytecode)
	uint8_t *ip = vm.ip.code + vm.ip.ptr;
	assert(ip >= memory_raw && ip < memory_raw + sizeof(struct memory));

	// XXX: menu_nos are written to menu_entry_numbers sequentially, regardless
	//      of the current contents
	memory.menu_entry_numbers[menu_index++] = menu_no;

	// XXX: addresses are pushed to the first free slot in menu_entry_addresses
	unsigned i = count_entries();
	if (i >= MEMORY_MENU_ENTRY_MAX)
		VM_ERROR("Too many menu entries");
	memory.menu_entry_addresses[i] = ip - memory_raw;

	// keep track of which menu_no corresponds to which address index
	// (for menu_get_no)
	menu_no_to_index_table[menu_no] = i;
}

/*
 * A menu with no entries is a wait for a click (YU-NO's full screen pages): the
 * engine's commands work there as in System.wait (click_wait.c). The auto mode
 * and space turn the page as the click does, with procedure 32; the System.wait
 * that procedure runs returns at once, as with the click (the key is still down).
 * The click and Enter, and Ctrl, are left to the menu, as before. Returns true
 * if the step is done.
 */
static bool empty_menu_wait(struct click_wait *w)
{
	enum input_event_type key;
	enum click_wait_step step = click_wait_step(w, &key);
	if (step == CLICK_WAIT_HANDLED)
		return true;
	bool space = step == CLICK_WAIT_KEY && key == INPUT_SPACE;
	if (!space && step != CLICK_WAIT_AUTO)
		return false;
	automode_skip_next_wait(true);
	vm_call_procedure(32);
	automode_skip_next_wait(false);
	automode_wait_end();
	automode_wait_start();
	if (space)
		input_wait_until_up(INPUT_SPACE);
	return true;
}

void menu_exec(void)
{
	for (int i = 32; i < 40; i++) {
		if (!vm.procedures[i].code)
			VM_ERROR("Procedure %d is undefined in menuexec", i);
	}

	mem_set_sysvar16(mes_sysvar16_nr_menu_entries, count_entries());

	// the text of a menu does not go in the native backlog
	backlog_native_mute(true);

	// initialize menu
	texthook_commit();
	texthook_set_buffered(false);
	vm_call_procedure(38);
	texthook_set_buffered(true);
	// a menu with no entries is a wait for a click (YU-NO's full screen pages):
	// the native backlog opens there too
	const bool empty_menu = count_entries() == 0;
	struct click_wait w;
	if (empty_menu)
		click_wait_start(&w);
	while (true) {
		if (vm_flag_is_on(FLAG_MENU_RETURN) || vm_flag_is_on(FLAG_RETURN))
			break;
		if (empty_menu && empty_menu_wait(&w))
			continue;
		// update menu
		vm_call_procedure(39);
		if (input_down(INPUT_ACTIVATE)) {
			vm_call_procedure(32);
			if (game->id != GAME_DOUKYUUSEI2 || mem_get_var4(2035) == 0)
				input_wait_until_up(INPUT_ACTIVATE);
		} else if (input_down(INPUT_CANCEL)) {
			if (game->id == GAME_DOUKYUUSEI2)
				input_wait_until_up(INPUT_CANCEL);
			vm_call_procedure(33);
			input_wait_until_up(INPUT_CANCEL);
		} else if (input_down(INPUT_UP)) {
			vm_call_procedure(34);
			input_wait_until_up(INPUT_UP);
		} else if (input_down(INPUT_DOWN)) {
			vm_call_procedure(35);
			input_wait_until_up(INPUT_DOWN);
		} else if (input_down(INPUT_LEFT)) {
			vm_call_procedure(36);
			input_wait_until_up(INPUT_LEFT);
		} else if (input_down(INPUT_RIGHT)) {
			vm_call_procedure(37);
			input_wait_until_up(INPUT_RIGHT);
		} else {
			vm_delay(16);
		}
	}
	menu_initialized = false;
	backlog_native_mute(false);
}

/*
 * Width of the widest entry of the menu being run, in half-width cells: a zenkaku
 * character counts 2, a hankaku one 1. Reads the text statements at the start of
 * each entry body as the VM would run them (with or without the text prefix), and
 * stops at the first statement that is not text. For scripts that size their menu window to its entries (fan
 * translations, where the entries are longer than the window the original drew).
 */
unsigned menu_max_entry_width(void)
{
	const uint8_t *mem_end = memory_raw + sizeof(struct memory);
	const uint8_t zen_op = mes_code_tables.stmt_op_to_int[MES_STMT_ZENKAKU];
	const uint8_t han_op = mes_code_tables.stmt_op_to_int[MES_STMT_HANKAKU];
	unsigned max_w = 0;
	unsigned n = count_entries();
	for (unsigned i = 0; i < n; i++) {
		uint32_t addr = memory.menu_entry_addresses[i];
		if (addr >= sizeof(struct memory))
			continue;
		const uint8_t *p = memory_raw + addr;
		const uint8_t *end = min(mem_end, p + 1024);
		unsigned w = 0;
		while (p < end) {
			uint8_t op = *p;
			bool han;
			if (op == game->vm.end_code)
				break;
			// text statement with its prefix, or unprefixed text
			if (op == zen_op || op == han_op) {
				han = op == han_op;
				p++;
			} else if (game->stmt_op[op]) {
				break;
			} else {
				han = mes_char_is_hankaku(op);
			}
			if (han) {
				for (; p < end && *p && mes_char_is_hankaku(*p); p++)
					w++;
			} else {
				for (; p + 1 < end && *p && mes_char_is_zenkaku(*p); p += 2)
					w += 2;
			}
			// string terminator
			if (p < end && *p == 0)
				p++;
		}
		max_w = max(max_w, w);
	}
	return max_w;
}

/* Common code pattern ("selected" = var16[18]):
 *     System.get_menu_no(selected); // puts menu_no of selected index into System.var16[22]
 *     selected = System.var16[22] + 1; // set selected index to menu_no + 1
 */
void menu_get_no(unsigned index)
{
	for (int no = 0; no < MEMORY_MENU_ENTRY_MAX; no++) {
		if (menu_no_to_index_table[no] == index) {
			mem_set_sysvar16(mes_sysvar16_menu_no, no);
			return;
		}
	}
	mem_set_sysvar16(mes_sysvar16_menu_no, 200);
}
