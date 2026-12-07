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

#ifndef AI5_CLICK_WAIT_H
#define AI5_CLICK_WAIT_H

#include <stdbool.h>

#include "input.h"

/*
 * The engine's commands in a wait for a click, in one place for the two waits
 * there are: System.wait (sys_wait) and the empty menu of YU-NO's full screen
 * pages (menu_exec). Start with click_wait_start, then call click_wait_step at
 * each step of the wait.
 */
struct click_wait {
	bool up_was_down;
	bool a_was_down;
};

enum click_wait_step {
	CLICK_WAIT_NONE,    // nothing: go on waiting
	CLICK_WAIT_HANDLED, // the engine did something (backlog, auto mode off)
	CLICK_WAIT_SKIP,    // Ctrl is held: skip the text
	CLICK_WAIT_KEY,     // click, Enter or space (SPACEADVANCE): next page
	CLICK_WAIT_AUTO,    // the auto mode turns the page
};

void click_wait_start(struct click_wait *w);
// *key is set for CLICK_WAIT_KEY
enum click_wait_step click_wait_step(struct click_wait *w, enum input_event_type *key);

#endif // AI5_CLICK_WAIT_H
