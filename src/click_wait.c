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
 * The engine's wait for a click.
 *
 * The engine has no central input loop: the VM runs the script, and calls
 * vm_peek (events, animations, audio, drawing) after each statement. A
 * statement that waits has a loop of its own. The game waits for the player to
 * go on in two places, both in the engine:
 *
 *   - System.wait() with no time: sys_wait (sys.c). It returns at a click, and
 *     the script goes on; the script never sees which key it was.
 *   - YU-NO's full screen pages: call(60) in DEF.SMES runs menuexec with a menu
 *     of no entries: menu_exec (menu.c), when the game declares it
 *     (game->empty_menu_is_click_wait). The menu loop reads the keys and calls
 *     the script's procedures: a click calls procedure[32], which runs
 *     System.wait() (it returns at once: the key is still down) and clears the
 *     text box.
 *
 * Both loops call click_wait_step, the one place for the engine's own commands
 * while it waits for a click, checked in this order:
 *   1. up arrow or wheel up: the native backlog (BACKLOG=1, backlog_view.c);
 *      it runs until it closes, then the wait goes on;
 *   2. A: auto mode on/off (AUTOMODE=1);
 *   3. Ctrl: skip;
 *   4. a click: with the auto mode on, a click of the player only switches it
 *      off; otherwise the wait goes on to the next page;
 *   5. the auto mode is ready: the page turns by itself.
 *
 * While a wait is on, a click (INPUT_ACTIVATE, in input.c) is also:
 *   - space, with SPACEADVANCE=1: so space turns the page wherever a click
 *     does, and nowhere else (in a menu with entries it chooses nothing);
 *   - the engine's virtual click: in the empty menu the auto mode gives one
 *     (click_wait_give_click), and the menu, procedure[32] and its System.wait
 *     see it as the player's click. It is taken back at the next step of the
 *     menu's wait, or when a wait ends.
 */

#include "nulib.h"
#include "ai5.h"

#include "automode.h"
#include "backlog.h"
#include "click_wait.h"
#include "input.h"

// waits in progress (they nest)
static unsigned depth = 0;

void click_wait_begin(struct click_wait *w)
{
	w->up_was_down = false;
	w->a_was_down = false;
	w->gave_click = false;
	depth++;
	input_click_aliases(true);
	backlog_view_reset(&w->up_was_down);
	automode_key_reset(&w->a_was_down);
	automode_page_start();
}

void click_wait_end(struct click_wait *w)
{
	input_virtual_click(false);
	w->gave_click = false;
	if (depth)
		depth--;
	input_click_aliases(depth > 0);
}

void click_wait_give_click(struct click_wait *w)
{
	input_virtual_click(true);
	w->gave_click = true;
}

enum click_wait_step click_wait_step(struct click_wait *w)
{
	// the click given at the last step has been handled: take it back, and
	// the time of the page starts again (if the page did not turn, as with
	// the window hidden, the auto mode tries again later)
	if (w->gave_click) {
		input_virtual_click(false);
		w->gave_click = false;
		automode_page_end();
		automode_page_start();
	}

	// 1. the backlog; inside it space is not a click
	input_click_aliases(false);
	const bool backlog = backlog_view_check(&w->up_was_down);
	input_click_aliases(true);
	if (backlog) {
		// the auto mode was paused: its time starts again
		automode_page_start();
		return CLICK_WAIT_HANDLED;
	}
	// 2. auto mode on/off
	automode_key_check(&w->a_was_down);
	// 3. skip
	if (input_down(INPUT_CTRL))
		return CLICK_WAIT_SKIP;
	// 4. a click
	if (input_down(INPUT_ACTIVATE)) {
		if (input_virtual_click_down())
			return CLICK_WAIT_CLICK;
		if (automode_is_on()) {
			automode_off();
			_input_wait_until_up(INPUT_ACTIVATE);
			return CLICK_WAIT_HANDLED;
		}
		return CLICK_WAIT_CLICK;
	}
	// 5. the auto mode
	if (automode_ready())
		return CLICK_WAIT_AUTO;
	return CLICK_WAIT_NONE;
}
