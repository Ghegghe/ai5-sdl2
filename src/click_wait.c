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
 * The engine's commands in a wait for a click (see click_wait.h). What each
 * wait does with the result is its own business: sys_wait returns, the empty
 * menu calls the procedure of the click.
 */

#include "nulib.h"
#include "ai5.h"

#include "automode.h"
#include "backlog.h"
#include "click_wait.h"
#include "input.h"

void click_wait_start(struct click_wait *w)
{
	w->up_was_down = false;
	w->a_was_down = false;
	backlog_view_reset(&w->up_was_down);
	automode_key_reset(&w->a_was_down);
	automode_wait_start();
}

enum click_wait_step click_wait_step(struct click_wait *w, enum input_event_type *key)
{
	// up arrow or wheel up: the native backlog (BACKLOG=1); it pauses the auto
	// mode, whose time starts again when it closes
	if (backlog_view_check(true, &w->up_was_down)) {
		automode_wait_start();
		return CLICK_WAIT_HANDLED;
	}
	// A: auto mode on/off (AUTOMODE=1)
	automode_key_check(&w->a_was_down);
	if (input_down(INPUT_CTRL))
		return CLICK_WAIT_SKIP;
	// click, Enter, or space (SPACEADVANCE=1): next page; with the auto mode on,
	// they only switch it off
	*key = automode_advance_key();
	if (*key != INPUT_NONE && automode_is_on()) {
		automode_off();
		_input_wait_until_up(*key);
		return CLICK_WAIT_HANDLED;
	}
	if (*key != INPUT_NONE)
		return CLICK_WAIT_KEY;
	if (automode_ready())
		return CLICK_WAIT_AUTO;
	return CLICK_WAIT_NONE;
}
